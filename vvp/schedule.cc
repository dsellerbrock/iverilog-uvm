/*
 * Copyright (c) 2001-2026 Stephen Williams (steve@icarus.com)
 *
 *    This source code is free software; you can redistribute it
 *    and/or modify it in source code form under the terms of the GNU
 *    General Public License as published by the Free Software
 *    Foundation; either version 2 of the License, or (at your option)
 *    any later version.
 *
 *    This program is distributed in the hope that it will be useful,
 *    but WITHOUT ANY WARRANTY; without even the implied warranty of
 *    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *    GNU General Public License for more details.
 *
 *    You should have received a copy of the GNU General Public License
 *    along with this program; if not, write to the Free Software
 *    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
 */

# include  "config.h"
# include  "schedule.h"
# include  "vthread.h"
# include  "event.h"
# include  "vpi_priv.h"
# include  "vvp_net_sig.h"
# include  "slab.h"
# include  "vvp_perf_stats.h"
# include  "compile.h"
# include  <new>
# include  <typeinfo>
# include  <csignal>
# include  <cstdlib>
# include  <cstring>
# include  <cassert>
# include  <iostream>
# include  <algorithm>
# include  "vvp_cobject.h"
# include  "vvp_vinterface.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
# include  "ivl_alloc.h"
#endif

using namespace std;

unsigned long count_assign_events = 0;
unsigned long count_gen_events = 0;
unsigned long count_thread_events = 0;
  // Count the time events (A time cell created)
unsigned long count_time_events = 0;

  // Current simulation time (defined early so the region-tagging
  // helpers below can report it).
static vvp_time64_t schedule_time;



/*
 * Scheduler event regions (IEEE 1800-2017 clause 4.4.2 stratified
 * event queue).  The enum order is the drain/promotion order within a
 * time slot: Start, then the design region loop (Active, the internal
 * ActiveSync settling queue, Inactive, NBA), then the reactive region loop
 * (Reactive, Re-Inactive, Re-NBA),
 * then Pre-Postponed (RWSync) and Postponed (ROSync), with thread
 * reaping last.  schedule_event_ stamps each event with its region so
 * the run loop can trace region sequencing and enforce region-transition
 * invariants (M6 remediation item 1).
 */
typedef enum event_queue_e { SEQ_START, SEQ_PREPONED, SEQ_ACTIVE,
                             SEQ_ACTIVE_SYNC, SEQ_INACTIVE,
			     SEQ_NBASSIGN, SEQ_NBASYNC, SEQ_OBSERVED,
			     SEQ_REACTIVE, SEQ_RE_INACTIVE, SEQ_RE_NBASSIGN,
			     SEQ_RWSYNC, SEQ_ROSYNC, DEL_THREAD,
			     SEQ_OBSERVED_DISABLE } event_queue_t;

/*
 * The event_s and event_time_s structures implement the Verilog
 * stratified event queue.
 *
 * The event_time_s objects are one per time step. Each time step in
 * turn contains a list of event_s objects that are the actual events.
 *
 * The event_s objects are base classes for the more specific sort of
 * event.
 */
struct event_s {
      struct event_s*next;
	// IEEE 1800-2017 4.4.2 region this event was scheduled into.
	// Stamped by schedule_event_ / schedule_event_push_; used by
	// the run loop for region tracing and transition invariants.
      event_queue_t region = SEQ_ACTIVE;
	// Set on insertion into the NBA or Re-NBA queue.
      uint64_t nba_order;
      virtual ~event_s() { }
      virtual void run_run(void) =0;

	// Write something about the event to stderr
      virtual void single_step_display(void);

	// Fallback new/delete
      static void*operator new (size_t size) { return ::new char[size]; }
      static void operator delete(void*ptr)  { ::delete[]( static_cast<char*>(ptr) ); }
};

void event_s::single_step_display(void)
{
      std::cerr << "event_s: Step into event " << typeid(*this).name() << std::endl;
}

struct event_time_s {
      event_time_s() {
	    count_time_events += 1;
	    delay = 0;
	    start = 0;
	    preponed = 0;
	    active = 0;
	    active_sync = 0;
	    inactive = 0;
	    nbassign = 0;
	    nbasync = 0;
	    observed = 0;
	    observed_disable = 0;
	    reactive = 0;
	    re_inactive = 0;
	    re_nbassign = 0;
	    held_active = 0;
	    rwsync = 0;
	    rosync = 0;
	    del_thr = 0;
	    next = NULL;
      }
      vvp_time64_t delay;

      struct event_s*start;
      struct event_s*preponed;
      struct event_s*active;
      struct event_s*active_sync;
      struct event_s*inactive;
      struct event_s*nbassign;
      struct event_s*nbasync;
      struct event_s*observed;
      struct event_s*observed_disable;
      struct event_s*reactive;
      struct event_s*re_inactive;
      struct event_s*re_nbassign;
	/* Active-region work scheduled while the reactive region set runs
	   waits until that set is empty (IEEE 1800-2023 4.5). */
      struct event_s*held_active;
      struct event_s*rwsync;
      struct event_s*rosync;
      struct event_s*del_thr;

      struct event_time_s*next;
      bool nbassign_needs_sort = false;
      bool re_nbassign_needs_sort = false;

      static void* operator new (size_t);
      static void operator delete(void*obj, size_t s);
};

vvp_gen_event_s::~vvp_gen_event_s()
{
}

void vvp_gen_event_s::single_step_display(void)
{
      cerr << "vvp_gen_event_s: Step into event " << typeid(*this).name() << endl;
}

/*
 * Derived event types
 */
struct vthread_event_s : public event_s {
      vthread_t thr;
      void run_run(void) override;
      void single_step_display(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void vthread_event_s::run_run(void)
{
      count_thread_events += 1;
      vthread_run(thr);
}

void vthread_event_s::single_step_display(void)
{
      __vpiScope*scope = vthread_scope(thr);
      cerr << "vthread_event: Resume thread"
	   << " scope=" << scope->vpi_get_str(vpiFullName)
	   << endl;
}

static const size_t VTHR_CHUNK_COUNT = 8192 / sizeof(struct vthread_event_s);
static slab_t<sizeof(vthread_event_s),VTHR_CHUNK_COUNT> vthread_event_heap;

inline void* vthread_event_s::operator new(size_t size)
{
      assert(size == sizeof(vthread_event_s));
      return vthread_event_heap.alloc_slab();
}

void vthread_event_s::operator delete(void*dptr)
{
      vthread_event_heap.free_slab(dptr);
}

struct observed_disable_event_s : public vthread_event_s {
      uint64_t order;

      static void* operator new(size_t size) { return event_s::operator new(size); }
      static void operator delete(void*ptr) { event_s::operator delete(ptr); }
};

struct del_thr_event_s : public event_s {
      vthread_t thr;
      void run_run(void) override;
      void single_step_display(void) override;
};

void del_thr_event_s::run_run(void)
{
      vthread_delete(thr);
}

void del_thr_event_s::single_step_display(void)
{
      __vpiScope*scope = vthread_scope(thr);
      cerr << "del_thr_event: Reap completed thread"
	   << " scope=" << scope->vpi_get_str(vpiFullName) << endl;
}

struct assign_vector4_event_s  : public event_s {
	/* The default constructor. */
      explicit assign_vector4_event_s(const vvp_vector4_t&that) : val(that) {
	    base = 0;
	    vwid = 0;
	    context = 0;
	    next = NULL;
      }

	/* Where to do the assign. */
      vvp_net_ptr_t ptr;
	/* Value to assign. */
      vvp_vector4_t val;
	/* Offset of the part into the destination. */
      unsigned base;
	/* Width of the destination vector. */
      unsigned vwid;
	/* Automatic activation context for event-handle triggers. */
      vvp_context_t context;
      void run_run(void) override;
      void single_step_display(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void assign_vector4_event_s::run_run(void)
{
      count_assign_events += 1;
      if (vwid > 0)
	    vvp_send_vec4_pv(ptr, val, base, vwid, context);
      else
	    vvp_send_vec4(ptr, val, context);
}

void assign_vector4_event_s::single_step_display(void)
{
      cerr << "assign_vector4_event: Propagate val=" << val
	   << ", vwid=" << vwid << ", base=" << base << endl;
}

static const size_t ASSIGN4_CHUNK_COUNT = 524288 / sizeof(struct assign_vector4_event_s);
static slab_t<sizeof(assign_vector4_event_s),ASSIGN4_CHUNK_COUNT> assign4_heap;

inline void* assign_vector4_event_s::operator new(size_t size)
{
      assert(size == sizeof(assign_vector4_event_s));
      return assign4_heap.alloc_slab();
}

void assign_vector4_event_s::operator delete(void*dptr)
{
      assign4_heap.free_slab(dptr);
}

unsigned long count_assign4_pool(void) { return assign4_heap.pool; }

struct assign_vector8_event_s  : public event_s {
      vvp_net_ptr_t ptr;
      vvp_vector8_t val;
      void run_run(void) override;
      void single_step_display(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void assign_vector8_event_s::run_run(void)
{
      count_assign_events += 1;
      vvp_send_vec8(ptr, val);
}

void assign_vector8_event_s::single_step_display(void)
{
      cerr << "assign_vector8_event: Propagate val=" << val << endl;
}

static const size_t ASSIGN8_CHUNK_COUNT = 8192 / sizeof(struct assign_vector8_event_s);
static slab_t<sizeof(assign_vector8_event_s),ASSIGN8_CHUNK_COUNT> assign8_heap;

inline void* assign_vector8_event_s::operator new(size_t size)
{
      assert(size == sizeof(assign_vector8_event_s));
      return assign8_heap.alloc_slab();
}

void assign_vector8_event_s::operator delete(void*dptr)
{
      assign8_heap.free_slab(dptr);
}

unsigned long count_assign8_pool() { return assign8_heap.pool; }

struct assign_real_event_s  : public event_s {
      vvp_net_ptr_t ptr;
      double val;
      void run_run(void) override;
      void single_step_display(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void assign_real_event_s::run_run(void)
{
      count_assign_events += 1;
      vvp_send_real(ptr, val, 0);
}

void assign_real_event_s::single_step_display(void)
{
      cerr << "assign_real_event: Propagate val=" << val << endl;
}

static const size_t ASSIGNR_CHUNK_COUNT = 8192 / sizeof(struct assign_real_event_s);
static slab_t<sizeof(assign_real_event_s),ASSIGNR_CHUNK_COUNT> assignr_heap;

inline void* assign_real_event_s::operator new (size_t size)
{
      assert(size == sizeof(assign_real_event_s));
      return assignr_heap.alloc_slab();
}

void assign_real_event_s::operator delete(void*dptr)
{
      assignr_heap.free_slab(dptr);
}

unsigned long count_assign_real_pool(void) { return assignr_heap.pool; }

struct assign_array_word_s  : public event_s {
      vvp_array_t mem;
      unsigned adr;
      vvp_vector4_t val;
      unsigned off;
      void run_run(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void assign_array_word_s::run_run(void)
{
      count_assign_events += 1;
      mem->set_word(adr, off, val);
}

static const size_t ARRAY_W_CHUNK_COUNT = 8192 / sizeof(struct assign_array_word_s);
static slab_t<sizeof(assign_array_word_s),ARRAY_W_CHUNK_COUNT> array_w_heap;

inline void* assign_array_word_s::operator new (size_t size)
{
      assert(size == sizeof(assign_array_word_s));
      return array_w_heap.alloc_slab();
}

void assign_array_word_s::operator delete(void*ptr)
{
      array_w_heap.free_slab(ptr);
}

unsigned long count_assign_aword_pool(void) { return array_w_heap.pool; }

struct force_vector4_event_s  : public event_s {
	/* The default constructor. */
      explicit force_vector4_event_s(const vvp_vector4_t&that): val(that) {
	    net = NULL;
	    base = 0;
	    vwid = 0;
	    next = NULL;
      }
	/* Where to do the force. */
      vvp_net_t*net;
	/* Value to force. */
      vvp_vector4_t val;
	/* Offset of the part into the destination. */
      unsigned base;
	/* Width of the destination vector. */
      unsigned vwid;

      void run_run(void) override;
      void single_step_display(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void force_vector4_event_s::run_run(void)
{
      count_assign_events += 1;

      unsigned wid = val.size();
      if ((base + wid) > vwid)
	    wid = vwid - base;

	// Make a mask of which bits are to be forced, 0 for unforced
	// bits and 1 for forced bits.
      vvp_vector2_t mask (vvp_vector2_t::FILL0, vwid);
      for (unsigned idx = 0 ; idx < wid ; idx += 1)
	    mask.set_bit(base+idx, 1);

      vvp_vector4_t tmp (vwid, BIT4_Z);

	// vvp_net_t::force_vec4 propagates all the bits of the
	// forced vector value, regardless of the mask. This
	// ensures the unforced bits retain their current value.
      vvp_signal_value*sig = vvp_fil_signal_value(net->fil);
      assert(sig);
      sig->vec4_value(tmp);

      tmp.set_vec(base, val);
      net->force_vec4(tmp, mask);
}

void force_vector4_event_s::single_step_display(void)
{
      cerr << "force_vector4_event: Force val=" << val
	   << ", vwid=" << vwid << ", base=" << base << endl;
}

static const size_t FORCE4_CHUNK_COUNT = 8192 / sizeof(struct force_vector4_event_s);
static slab_t<sizeof(force_vector4_event_s),FORCE4_CHUNK_COUNT> force4_heap;

inline void* force_vector4_event_s::operator new(size_t size)
{
      assert(size == sizeof(force_vector4_event_s));
      return force4_heap.alloc_slab();
}

void force_vector4_event_s::operator delete(void*dptr)
{
      force4_heap.free_slab(dptr);
}

unsigned long count_force4_pool(void) { return force4_heap.pool; }

/*
 * This class supports the propagation of vec4 outputs from a
 * vvp_net_t object.
 */
struct propagate_vector4_event_s : public event_s {
	/* The default constructor. */
      explicit propagate_vector4_event_s(const vvp_vector4_t&that) : val(that) {
	    net = NULL;
	    next = NULL;
      }
	/* A constructor that makes the val directly. */
      propagate_vector4_event_s(const vvp_vector4_t&that, unsigned adr, unsigned wid)
      : val(that,adr,wid) {
	    net = NULL;
	    next = NULL;
      }

	/* Propagate the output of this net. */
      vvp_net_t*net;
	/* value to propagate */
      vvp_vector4_t val;
	/* Action */
      void run_run(void) override;
      void single_step_display(void) override;
};

void propagate_vector4_event_s::run_run(void)
{
      net->send_vec4(val, 0);
}

void propagate_vector4_event_s::single_step_display(void)
{
      cerr << "propagate_vector4_event: Propagate val=" << val << endl;
}

/*
 * This class supports the initial propagation of a strength-aware
 * vec8 output from a vvp_net_t object, through its filter.
 */
struct propagate_vector8_event_s : public event_s {
      explicit propagate_vector8_event_s(const vvp_vector8_t&that) : val(that) {
	    net = NULL;
	    next = NULL;
      }

      vvp_net_t*net;
      vvp_vector8_t val;
      void run_run(void) override;
      void single_step_display(void) override;
};

void propagate_vector8_event_s::run_run(void)
{
      net->send_vec8(val);
}

void propagate_vector8_event_s::single_step_display(void)
{
      cerr << "propagate_vector8_event: Propagate val=" << val << endl;
}

/*
 * This class supports the propagation of real outputs from a
 * vvp_net_t object.
 */
struct propagate_real_event_s : public event_s {
	/* Propagate the output of this net. */
      vvp_net_t*net;
	/* value to propagate */
      double val;
	/* Action */
      void run_run(void) override;
      void single_step_display(void) override;
};

void propagate_real_event_s::run_run(void)
{
      net->send_real(val, 0);
}

void propagate_real_event_s::single_step_display(void)
{
      cerr << "propagate_real_event: Propagate val=" << val << endl;
}

/* Typed initial propagation for fixed-array read ports. String and object
 * ports must not be seeded through the vec4 channel: doing so gives an
 * anyedge receiver the wrong run-time value kind before its first real word
 * update. */
struct propagate_string_event_s : public event_s {
      vvp_net_t*net;
      std::string val;
      void run_run(void) override { net->send_string(val, 0); }
      void single_step_display(void) override
      { cerr << "propagate_string_event: Propagate val=" << val << endl; }
};

struct propagate_object_event_s : public event_s {
      vvp_net_t*net;
      vvp_object_t val;
      void run_run(void) override { net->send_object(val, 0); }
      void single_step_display(void) override
      { cerr << "propagate_object_event: Propagate object" << endl; }
};

struct assign_array_r_word_s  : public event_s {
      vvp_array_t mem;
      unsigned adr;
      double val;
      void run_run(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void assign_array_r_word_s::run_run(void)
{
      count_assign_events += 1;
      mem->set_word(adr, val);
}
static const size_t ARRAY_R_W_CHUNK_COUNT = 8192 / sizeof(struct assign_array_r_word_s);
static slab_t<sizeof(assign_array_r_word_s),ARRAY_R_W_CHUNK_COUNT> array_r_w_heap;

inline void* assign_array_r_word_s::operator new(size_t size)
{
      assert(size == sizeof(assign_array_r_word_s));
      return array_r_w_heap.alloc_slab();
}

void assign_array_r_word_s::operator delete(void*ptr)
{
      array_r_w_heap.free_slab(ptr);
}

unsigned long count_assign_arword_pool(void) { return array_r_w_heap.pool; }

struct generic_event_s : public event_s {
      vvp_gen_event_t obj;
      bool delete_obj_when_done;
      void run_run(void) override;
      void single_step_display(void) override;

      static void* operator new(size_t);
      static void operator delete(void*);
};

void generic_event_s::run_run(void)
{
      count_gen_events += 1;
      if (obj) {
	    obj->run_run();
	    if (delete_obj_when_done)
		  delete obj;
      }
}

void generic_event_s::single_step_display(void)
{
      obj->single_step_display();
}

static const size_t GENERIC_CHUNK_COUNT = 131072 / sizeof(struct generic_event_s);
static slab_t<sizeof(generic_event_s),GENERIC_CHUNK_COUNT> generic_event_heap;

inline void* generic_event_s::operator new(size_t size)
{
      assert(size == sizeof(generic_event_s));
      return generic_event_heap.alloc_slab();
}

void generic_event_s::operator delete(void*ptr)
{
      generic_event_heap.free_slab(ptr);
}

unsigned long count_gen_pool(void) { return generic_event_heap.pool; }

/*
** These event_time_s will be required a lot, at high frequency.
** Once allocated, we never free them, but stash them away for next time.
*/


static const size_t TIME_CHUNK_COUNT = 8192 / sizeof(struct event_time_s);
static slab_t<sizeof(event_time_s),TIME_CHUNK_COUNT> event_time_heap;

inline void* event_time_s::operator new (size_t size)
{
      assert(size == sizeof(struct event_time_s));
      void*ptr = event_time_heap.alloc_slab();
      return ptr;
}

inline void event_time_s::operator delete(void*ptr, size_t)
{
      event_time_heap.free_slab(ptr);
}

unsigned long count_time_pool(void) { return event_time_heap.pool; }

/*
 * This is the head of the list of pending events. This includes all
 * the events that have not been executed yet, and reaches into the
 * future.
 */
static struct event_time_s* sched_list = 0;

/*
 * This is a list of initialization events. The setup puts
 * initializations in this list so that they happen before the
 * simulation as a whole starts. This prevents time-0 triggers of
 * certain events.
 */
static struct event_s* schedule_init_list = 0;

/*
 * This is the head of the list of final events.
 */
static struct event_s* schedule_final_list = 0;

/* Assertion publishers run once before user final procedures. */
static struct event_s* schedule_sva_finish_list = 0;

/* Passive events pinned by a final procedure run after all final procedures,
 * followed by thread reaping. Neither list belongs to a new time slot. */
static struct event_s* schedule_post_final_list = 0;
static struct event_s* schedule_post_final_delete_list = 0;
static bool sim_in_final_phase = false;

/*
 * This flag is true until a VPI task or function finishes the
 * simulation.
 */
static bool schedule_runnable = true;
static bool schedule_stopped_flag  = false;
static bool schedule_single_step_flag = false;
static bool no_signals_flag = false;

void schedule_finish(int)
{
      vthread_dump_running_thread("schedule-finish");
      vthread_dump_live_threads("schedule-finish");
      vvp_pure_comb_evaluation_finish();
      schedule_runnable = false;
}

void schedule_stop(int)
{
      schedule_stopped_flag = true;
}

void schedule_single_step(int)
{
      schedule_single_step_flag = true;
}

bool schedule_finished(void)
{
      return !schedule_runnable;
}

bool schedule_stopped(void)
{
      return schedule_stopped_flag;
}

extern "C" void vvp_no_signals(void)
{
      no_signals_flag = true;
}

/*
 * These are the signal handling infrastructure. The SIGINT signal
 * leads to an implicit $stop. The SIGHUP and SIGTERM signals lead
 * to an implicit $finish.
 */
extern bool stop_is_finish;

extern "C" void signals_handler(int signum)
{
#ifdef __MINGW32__
	// Windows implements the original UNIX semantics for signal,
	// so we have to re-establish the signal handler each time a
	// signal is caught.
      signal(signum, &signals_handler);
#endif
	/* A signal a VPI application trapped with cbSignal is theirs: run
	   their callbacks at a safe point instead of stopping (38.36.3). */
      if (vpip_signal_trapped(signum)) {
	    vpip_note_signal(signum);
	    return;
      }
      if (signum != SIGINT)
	    stop_is_finish = true;
      schedule_stopped_flag = true;
}

static void signals_capture(void)
{
      if (no_signals_flag)
	   return;
#ifndef __MINGW32__
      signal(SIGHUP,  &signals_handler);
#endif
      signal(SIGINT,  &signals_handler);
      signal(SIGTERM, &signals_handler);
}

static void signals_revert(void)
{
      if (no_signals_flag)
	   return;
#ifndef __MINGW32__
      signal(SIGHUP,  SIG_DFL);
#endif
      signal(SIGINT,  SIG_DFL);
      signal(SIGTERM, SIG_DFL);
}

/*
 * This function puts an event on the end of the pre-simulation event queue.
 */
static void schedule_init_event(struct event_s*cur)
{
      if (schedule_init_list == 0) {
            cur->next = cur;
      } else {
            cur->next = schedule_init_list->next;
            schedule_init_list->next = cur;
      }
      schedule_init_list = cur;
}

/* Append to one of the end-of-simulation event queues. */
static void schedule_end_event(struct event_s*&list, struct event_s*cur)
{
      if (list == 0) {
            cur->next = cur;
      } else {
            cur->next = list->next;
            list->next = cur;
      }
      list = cur;
}

/*
 * Region tagging / tracing support (M6 remediation item 1).  All three
 * are env-gated so there is no overhead in normal runs.
 *
 *   IVL_REGION_TRACE=1  print "REGION @ <time> ps <region>: <event>" as
 *                       each event runs, making the stratified drain
 *                       order (and the wholesale-promotion approximation
 *                       noted for the reactive regions) directly
 *                       observable.
 *   IVL_REGION_ASSERT=1 abort on an illegal region transition instead of
 *                       only warning (audit point 9: invariants/debug
 *                       assertions for illegal transitions).
 */
static const char* region_name_(event_queue_t r)
{
      switch (r) {
	  case SEQ_START:       return "Start";
	  case SEQ_PREPONED:    return "Preponed";
	  case SEQ_ACTIVE:      return "Active";
	  case SEQ_ACTIVE_SYNC: return "ActiveSync";
	  case SEQ_INACTIVE:    return "Inactive";
	  case SEQ_NBASSIGN:    return "NBA";
	  case SEQ_NBASYNC:     return "NBASync";
	  case SEQ_OBSERVED:    return "Observed";
	  case SEQ_OBSERVED_DISABLE: return "Observed";
	  case SEQ_REACTIVE:    return "Reactive";
	  case SEQ_RE_INACTIVE: return "Re-Inactive";
	  case SEQ_RE_NBASSIGN: return "Re-NBA";
	  case SEQ_RWSYNC:      return "RWSync";
	  case SEQ_ROSYNC:      return "ROSync";
	  case DEL_THREAD:      return "DelThread";
      }
      return "?";
}

static int region_trace_enabled_(void)
{
      static int enabled = -1;
      if (enabled < 0) {
	    const char*env = getenv("IVL_REGION_TRACE");
	    enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      return enabled;
}

static int region_assert_enabled_(void)
{
      static int enabled = -1;
      if (enabled < 0) {
	    const char*env = getenv("IVL_REGION_ASSERT");
	    enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      return enabled;
}

/*
 * The region currently being drained by the run loop (SEQ_START before
 * simulation and between time slots).  Used to detect illegal
 * region-transition scheduling — specifically a Postponed (read-only
 * ROSync) event that tries to create a write/thread event, which the
 * LRM forbids (4.4.2.10).
 */
static event_queue_t sched_current_region = SEQ_START;
/* True while the events being drained came from the Reactive, Re-Inactive
   or Re-NBA region. IEEE 1800-2023 4.5 runs that inner loop to completion
   before control returns to the Active region set. */
static bool sched_reactive_set_ = false;
static bool sched_in_start_of_simtime = false;

bool schedule_in_start_of_simtime(void)
{
      return sched_in_start_of_simtime;
}

/* True while the cbStartOfSimulation callbacks of time zero run. The
   scheduler has already set the simulation-started flag, but the
   Active region has not run, so time-zero staged deliveries are still
   pending (IEEE 1800-2017/2023 4.9.1 preload staging). */
static bool sched_in_start_of_sim_callbacks = false;

bool schedule_in_start_of_sim_callbacks(void)
{
      return sched_in_start_of_sim_callbacks;
}

static void region_check_schedule_(event_queue_t target, vvp_time64_t delay)
{
	// Only same-slot (delay==0) transitions are region-ordered; a
	// delayed event belongs to a future slot's regions.
      if (delay != 0)
	    return;
      if (sched_current_region != SEQ_ROSYNC)
	    return;
	// A Postponed-region callback may only create more Postponed
	// work or thread reaping; anything else is an illegal write from
	// the read-only region.
      if (target == SEQ_ROSYNC || target == DEL_THREAD)
	    return;

      cerr << "SCHEDULER ERROR: Postponed (ROSync) region event created a "
	   << region_name_(target) << " event at time " << schedule_time
	   << " (IEEE 1800-2017 4.4.2.10 forbids writes in the read-only "
	      "region)." << endl;
      if (region_assert_enabled_())
	    assert(0 && "illegal region transition from ROSync");
}

/*
 * Called immediately before an event runs: records the region now
 * being drained (so region_check_schedule_ can validate events the
 * running event creates) and, when tracing is enabled, prints the
 * event's true region.  The tag travels with the event, so an event
 * promoted wholesale into the active queue (e.g. from Inactive or a
 * reactive region) still reports the region it was scheduled into —
 * which is exactly the visibility M6 item 1 provides into the
 * wholesale-promotion approximation.
 */
static inline void region_enter_(struct event_s*cur)
{
      sched_current_region = cur->region;
#ifdef VVP_PERF_STATS
      vvp_perf_stats_event_region(cur->region, region_name_(cur->region));
#endif
      if (region_trace_enabled_()) {
	    cerr << "REGION @ " << schedule_time << " ps "
		 << region_name_(cur->region) << ": ";
	    cur->single_step_display();
      }
}

uint64_t schedule_nba_order()
{
      static uint64_t order = 0;
      return ++order;
}

/*
 * This function does all the hard work of putting an event into the
 * event queue. The event delay is taken from the event structure
 * itself, and the structure is placed in the right place in the
 * queue.
 */
static void schedule_event_(struct event_s*cur, vvp_time64_t delay,
			    event_queue_t select_queue, uint64_t nba_order = 0)
{
#ifdef VVP_PERF_STATS
      unsigned time_list_walk = 0;
#endif
      cur->region = select_queue == SEQ_OBSERVED_DISABLE
	    ? SEQ_OBSERVED : select_queue;
      region_check_schedule_(select_queue, delay);

      cur->next = cur;
      struct event_time_s*ctim = sched_list;

      if (sched_list == 0) {
	      /* Is the event_time list completely empty? Create the
		 first event_time object. */
	    ctim = new struct event_time_s;
	    ctim->delay = delay;
	    ctim->next  = 0;
	    sched_list = ctim;

      } else if (sched_list->delay > delay) {

	      /* Am I looking for an event before the first event_time?
		 If so, create a new event_time to go in front. */
	    struct event_time_s*tmp = new struct event_time_s;
	    tmp->delay = delay;
	    tmp->next = ctim;
	    ctim->delay -= delay;
	    ctim = tmp;
	    sched_list = ctim;

      } else {
	    struct event_time_s*prev = 0;

	    while (ctim->next && (ctim->delay < delay)) {
#ifdef VVP_PERF_STATS
		  time_list_walk += 1;
#endif
		  delay -= ctim->delay;
		  prev = ctim;
		  ctim = ctim->next;
	    }

	    if (ctim->delay > delay) {
		  struct event_time_s*tmp = new struct event_time_s;
		  tmp->delay = delay;
		  tmp->next  = prev->next;
		  prev->next = tmp;

		  tmp->next->delay -= delay;
		  ctim = tmp;

	    } else if (ctim->delay == delay) {

	    } else {
		  assert(ctim->next == 0);
		  struct event_time_s*tmp = new struct event_time_s;
		  tmp->delay = delay - ctim->delay;
		  tmp->next = 0;
		  ctim->next = tmp;

		  ctim = tmp;
	    }
      }

#ifdef VVP_PERF_STATS
      vvp_perf_stats_time_list_walk(time_list_walk);
#endif

	/* By this point, ctim is the event_time structure that is to
	   receive the event at hand. Put the event in to the
	   appropriate list for the kind of assign we have at hand. */

      struct event_s** q = 0;

      switch (select_queue) {
	  case SEQ_START:
	    q = &ctim->start;
	    break;

	  case SEQ_PREPONED:
	    q = &ctim->preponed;
	    break;

	  case SEQ_ACTIVE:
	    q = (delay == 0 && sched_reactive_set_)
		  ? &ctim->held_active : &ctim->active;
	    break;

	  case SEQ_ACTIVE_SYNC:
	    assert(delay == 0);
	    q = &ctim->active_sync;
	    break;

	  case SEQ_INACTIVE:
	    assert(delay == 0);
	    q = &ctim->inactive;
	    break;

	  case SEQ_NBASSIGN:
	    q = &ctim->nbassign;
	    cur->nba_order = nba_order ? nba_order : schedule_nba_order();
	    if (*q && (*q)->nba_order > cur->nba_order)
		  ctim->nbassign_needs_sort = true;
	    break;

	  case SEQ_NBASYNC:
	    q = &ctim->nbasync;
	    break;

	  case SEQ_OBSERVED:
	    q = &ctim->observed;
	    break;

	  case SEQ_OBSERVED_DISABLE:
	    q = &ctim->observed_disable;
	    if (*q && static_cast<observed_disable_event_s*>(*q)->order
			> static_cast<observed_disable_event_s*>(cur)->order) {
		  // Earlier clock domains must issue coincident ##0 handoffs
		  // before later domains consume them. Equal orders are FIFO.
		  // The tail's greater order bounds the search.
		  uint64_t order = static_cast<observed_disable_event_s*>(cur)->order;
		  event_s*prev = *q;
		  while (static_cast<observed_disable_event_s*>(prev->next)->order <= order)
			prev = prev->next;
		  cur->next = prev->next;
		  prev->next = cur;
		  return;
	    }
	    break;

	  case SEQ_REACTIVE:
	    q = &ctim->reactive;
	    break;

	  case SEQ_RE_INACTIVE:
	    assert(delay == 0);
	    q = &ctim->re_inactive;
	    break;

	  case SEQ_RE_NBASSIGN:
	    q = &ctim->re_nbassign;
	    cur->nba_order = nba_order ? nba_order : schedule_nba_order();
	    if (*q && (*q)->nba_order > cur->nba_order)
		  ctim->re_nbassign_needs_sort = true;
	    break;

	  case SEQ_RWSYNC:
	    q = &ctim->rwsync;
	    break;

	  case SEQ_ROSYNC:
	    q = &ctim->rosync;
	    break;

	  case DEL_THREAD:
	    q = &ctim->del_thr;
	    break;
      }

      if (q) {
	    if (*q) {
		  /* Put the cur event on the end of the queue. */
		  cur->next = (*q)->next;
		  (*q)->next = cur;
	    }
	    *q = cur;
      }
}

static void schedule_event_push_(struct event_s*cur)
{
      cur->region = SEQ_ACTIVE;

	/* While the reactive set drains, a wakeup is held with the other
	   Active work in arrival order: before 4.5 ordering it would have run
	   at once, so FIFO keeps the wake order. */
      if ((sched_list == 0) || (sched_list->delay > 0)
	  || sched_reactive_set_) {
	    schedule_event_(cur, 0, SEQ_ACTIVE);
	    return;
      }

      struct event_time_s*ctim = sched_list;

      if (ctim->active == 0) {
	    cur->next = cur;
	    ctim->active = cur;
	    return;
      }

      cur->next = ctim->active->next;
      ctim->active->next = cur;
}

void schedule_vthread(vthread_t thr, vvp_time64_t delay, bool push_flag)
{
      struct vthread_event_s*cur = new vthread_event_s;

      cur->thr = thr;
      vthread_mark_scheduled(thr);

      if (push_flag && (delay == 0)) {
	      /* Special case: If the delay is 0, the push_flag means
		 I can push this event in front of everything. This is
		 used by the %fork statement, for example, to perform
		 task calls. */
	    schedule_event_push_(cur);

      } else {
	      /* Program-block processes resume in the Reactive region
		 of the target time slot (IEEE 1800-2017 4.4.2.5). */
	    schedule_event_(cur, delay,
			    vthread_is_reactive(thr) ? SEQ_REACTIVE
						     : SEQ_ACTIVE);
      }
}

void schedule_vthread_observed(vthread_t thr)
{
      struct vthread_event_s*cur = new vthread_event_s;
      cur->thr = thr;
      vthread_mark_scheduled(thr);
      schedule_event_(cur, 0, SEQ_OBSERVED);
}

void schedule_vthread_observed_disable(vthread_t thr, uint64_t order)
{
      observed_disable_event_s*cur = new observed_disable_event_s;
      cur->thr = thr;
      cur->order = order;
      vthread_mark_scheduled(thr);
      schedule_event_(cur, 0, SEQ_OBSERVED_DISABLE);
}

void schedule_vthread_reactive_front(vthread_t thr)
{
      if (!sched_list || sched_list->delay > 0
	  || (sched_current_region != SEQ_REACTIVE
	      && sched_current_region != SEQ_RE_INACTIVE)) {
	    schedule_vthread(thr, 0, false);
	    return;
      }
      struct vthread_event_s*cur = new vthread_event_s;
      cur->thr = thr;
      vthread_mark_scheduled(thr);
      cur->region = sched_current_region;
      /* The scheduler drains the current region through active. Keep a
         task call or return in its caller's region, ahead of other reports. */
      struct event_s**q = &sched_list->active;
      if (!*q) {
            cur->next = cur;
            *q = cur;
      } else {
            cur->next = (*q)->next;
            (*q)->next = cur;
      }
}

void schedule_vthread_at_end_of_simtime(vthread_t thr)
{
      struct vthread_event_s*cur = new vthread_event_s;
      cur->thr = thr;
      vthread_mark_scheduled(thr);
      schedule_event_(cur, 0, SEQ_RWSYNC);
}

void schedule_t0_trigger(vvp_net_ptr_t ptr)
{
      vvp_vector4_t bit (1, BIT4_X);
      struct assign_vector4_event_s*cur = new struct assign_vector4_event_s(bit);
      cur->ptr = ptr;
      schedule_event_(cur, 0, SEQ_INACTIVE);
}

void schedule_inactive(vthread_t thr)
{
      struct vthread_event_s*cur = new vthread_event_s;

      cur->thr = thr;
      vthread_mark_scheduled(thr);
	/* #0 in a program-block process defers to the Re-Inactive
	   region (IEEE 1800-2017 4.4.2.6). */
      schedule_event_(cur, 0, vthread_is_reactive(thr) ? SEQ_RE_INACTIVE
						       : SEQ_INACTIVE);
}

void schedule_init_vthread(vthread_t thr)
{
      struct vthread_event_s*cur = new vthread_event_s;

      cur->thr = thr;
      vthread_mark_scheduled(thr);

      schedule_init_event(cur);
}

void schedule_final_vthread(vthread_t thr)
{
      struct vthread_event_s*cur = new vthread_event_s;

      cur->thr = thr;
      vthread_mark_final(thr);
      vthread_mark_scheduled(thr);

      schedule_end_event(schedule_final_list, cur);
}

void schedule_sva_finish_vthread(vthread_t thr)
{
      struct vthread_event_s*cur = new vthread_event_s;

      cur->thr = thr;
      cur->region = SEQ_OBSERVED;
      /* The end-of-simulation check runs in the Observed region, but its
	 failure action defers through Reactive.  Give it Reactive affinity
	 so that the finish-time Reactive drain resumes it instead of
	 parking the wake in held_active behind the design region. */
      vthread_mark_reactive(thr);
      vthread_mark_scheduled(thr);
      schedule_end_event(schedule_sva_finish_list, cur);
}

struct assign_prop_vec4_event_s : public event_s {
      explicit assign_prop_vec4_event_s(const vvp_object_t&o, unsigned p,
					const vvp_vector4_t&v,
					const vvp_object_t&r)
      : obj(o), pid(p), val(v), root_obj(r) { next = NULL; }
      vvp_object_t obj;
      unsigned pid;
      vvp_vector4_t val;
      vvp_object_t root_obj;
      void run_run(void) override
      {
	    vvp_vector4_t current;
	    if (vvp_cobject*cobj = obj.peek<vvp_cobject>()) {
		  cobj->get_vec4(pid, current, 0);
		  if (current.size() == val.size() && current.eeq(val))
			return;
		  cobj->set_vec4(pid, val, 0);
	    } else if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
		  vif->get_vec4(pid, current, 0);
		  if (current.size() == val.size() && current.eeq(val)) {
			vif->reject_continuous_write(pid);
			return;
		  }
		  vif->set_vec4(pid, val, 0);
		  obj.touch();
	    } else {
		  return;
	    }
	    obj.notify_signal_aliases();
	    if (!root_obj.test_nil() && root_obj != obj)
		  root_obj.notify_alias_mutation();
	    /* A nested property's value changed, not its root handle. The class
	       setter above emitted the pid/word/bit mutation. Preserve root alias
	       delivery without a wildcard root touch that would spuriously wake
	       unrelated @(root.property) controls. */
      }
      void single_step_display(void) override
      { std::cerr << "assign_prop_vec4_event: pid=" << pid << std::endl; }
};

void schedule_assign_prop_vec4(const vvp_object_t&obj, unsigned pid,
			       const vvp_vector4_t&val,
			       const vvp_object_t&root_obj,
			       vvp_time64_t delay, bool reactive, uint64_t order)
{
      struct assign_prop_vec4_event_s*cur =
	    new assign_prop_vec4_event_s(obj, pid, val, root_obj);
	  schedule_event_(cur, delay, reactive ? SEQ_RE_NBASSIGN
					       : SEQ_NBASSIGN, order);
}

struct assign_prop_vec4_bits_event_s : public event_s {
      explicit assign_prop_vec4_bits_event_s(const vvp_object_t&o, unsigned p,
					     uint64_t b,
					     const vvp_vector4_t&v,
					     const vvp_object_t&r, bool s,
					     size_t e)
      : obj(o), pid(p), bitoff(b), val(v), root_obj(r), signed_offset(s),
	elem(e)
      { next = NULL; }
      vvp_object_t obj;
      unsigned pid;
      uint64_t bitoff;
      vvp_vector4_t val;
      vvp_object_t root_obj;
      bool signed_offset;
	// The unpacked-array element of the property, captured with the
	// value at the statement (IEEE 1800 10.4.2).
      size_t elem;
      void run_run(void) override
      {
	    vvp_vector4_t current;
	    vvp_cobject*cobj = obj.peek<vvp_cobject>();
	    vvp_vinterface*vif = obj.peek<vvp_vinterface>();
	    if (cobj)
		  cobj->get_vec4(pid, current, elem);
	    else if (vif)
		  vif->get_vec4(pid, current, elem);
	    else
		  return;

	    bool changed = false;
	    bool selected = false;
	    for (uint64_t idx = 0 ; idx < val.size() ; idx += 1) {
		  uint64_t dst;
		  if (signed_offset && (bitoff >> 63)) {
			uint64_t below = ~bitoff + 1;
			if (idx < below)
			      continue;
			dst = idx - below;
		  } else {
			if (idx > UINT64_MAX - bitoff)
			      continue;
			dst = bitoff + idx;
		  }
		  if (dst >= current.size())
			continue;
		  selected = true;
		  vvp_bit4_t bit = val.value((unsigned)idx);
		  if (current.value((unsigned)dst) != bit) {
			current.set_bit((unsigned)dst, bit);
			changed = true;
		  }
	    }
	    if (!changed) {
		  if (vif && selected)
			vif->reject_continuous_write(pid);
		  return;
	    }

	    if (cobj)
		  cobj->set_vec4(pid, current, elem);
	    else {
		  vif->set_vec4(pid, current, elem);
		  obj.touch();
	    }
	    obj.notify_signal_aliases();
	    if (!root_obj.test_nil() && root_obj != obj)
		  root_obj.notify_alias_mutation();
	    /* See assign_prop_vec4_event_s: do not widen this selected property
	       update into a mutation of every property on the provenance root. */
      }
      void single_step_display(void) override
      { std::cerr << "assign_prop_vec4_bits_event: pid=" << pid
		  << " bitoff=" << bitoff << std::endl; }
};

void schedule_assign_prop_vec4_bits(const vvp_object_t&obj, unsigned pid,
				    uint64_t bitoff,
				    const vvp_vector4_t&val,
				    const vvp_object_t&root_obj,
				    vvp_time64_t delay, bool reactive,
				    bool signed_offset, size_t elem, uint64_t order)
{
      struct assign_prop_vec4_bits_event_s*cur =
	    new assign_prop_vec4_bits_event_s(obj, pid, bitoff, val, root_obj,
					       signed_offset, elem);
      schedule_event_(cur, delay, reactive ? SEQ_RE_NBASSIGN
					  : SEQ_NBASSIGN, order);
}

void schedule_assign_vector(vvp_net_ptr_t ptr,
			    unsigned base, unsigned vwid,
			    const vvp_vector4_t&bit,
			    vvp_time64_t delay, bool reactive, uint64_t order,
			    vvp_context_t context)
{
      struct assign_vector4_event_s*cur = new struct assign_vector4_event_s(bit);
      cur->ptr = ptr;
      cur->base = base;
      cur->vwid = vwid;
      cur->context = context;
	/* Nonblocking assignments from program-block processes
	   schedule in the Re-NBA region (IEEE 1800-2017 4.4.2.8). */
      schedule_event_(cur, delay, reactive ? SEQ_RE_NBASSIGN
					   : SEQ_NBASSIGN, order);
}

struct assign_real_handle_event_s : public event_s {
      __vpiHandle*handle;
      double val;
      void run_run() override
      {
	    count_assign_events += 1;
	    t_vpi_value value;
	    value.format = vpiRealVal;
	    value.value.real = val;
	    vpi_put_value(handle, &value, 0, vpiNoDelay);
      }
};

void schedule_assign_real_handle(__vpiHandle*handle, double val,
                                 vvp_time64_t delay, bool reactive,
                                 uint64_t order)
{
      assign_real_handle_event_s*cur = new assign_real_handle_event_s;
      cur->handle = handle;
      cur->val = val;
      schedule_event_(cur, delay, reactive ? SEQ_RE_NBASSIGN : SEQ_NBASSIGN,
                      order);
}

void schedule_force_vector(vvp_net_t*net,
			    unsigned base, unsigned vwid,
			    const vvp_vector4_t&bit,
			    vvp_time64_t delay)
{
      struct force_vector4_event_s*cur = new struct force_vector4_event_s(bit);
      cur->net = net;
      cur->base = base;
      cur->vwid = vwid;
      schedule_event_(cur, delay, SEQ_NBASSIGN);
}

void schedule_propagate_vector(vvp_net_t*net,
			       vvp_time64_t delay,
			       const vvp_vector4_t&src)
{
      struct propagate_vector4_event_s*cur
	    = new struct propagate_vector4_event_s(src);
      cur->net = net;
      schedule_event_(cur, delay, SEQ_NBASSIGN);
}

// FIXME: This needs to create a non-blocking event, but only one per time slot.
//        Is schedule_event_ or execution actually filtering since the net is
//        already X because this is not triggering?
void schedule_propagate_event(vvp_net_t*net,
                              vvp_time64_t delay)
{
      vvp_vector4_t tmp (1, BIT4_X);
      struct propagate_vector4_event_s*cur
	    = new struct propagate_vector4_event_s(tmp);
      cur->net = net;
      schedule_event_(cur, delay, SEQ_NBASSIGN);
}

void schedule_assign_array_word(vvp_array_t mem,
				unsigned word_addr,
				unsigned off,
				const vvp_vector4_t&val,
				vvp_time64_t delay, bool reactive, uint64_t order)
{
      struct assign_array_word_s*cur = new struct assign_array_word_s;
      cur->mem = mem;
      cur->adr = word_addr;
      cur->off = off;
      cur->val = val;
      schedule_event_(cur, delay, reactive ? SEQ_RE_NBASSIGN
					   : SEQ_NBASSIGN, order);
}

void schedule_assign_array_word(vvp_array_t mem,
				unsigned word_addr,
				double val,
				vvp_time64_t delay, bool reactive, uint64_t order)
{
      struct assign_array_r_word_s*cur = new struct assign_array_r_word_s;
      cur->mem = mem;
      cur->adr = word_addr;
      cur->val = val;
      schedule_event_(cur, delay, reactive ? SEQ_RE_NBASSIGN
					   : SEQ_NBASSIGN, order);
}

void schedule_set_vector(vvp_net_ptr_t ptr, const vvp_vector4_t&bit)
{
      struct assign_vector4_event_s*cur = new struct assign_vector4_event_s(bit);
      cur->ptr = ptr;
      cur->base = 0;
      cur->vwid = 0;
      schedule_event_(cur, 0, SEQ_ACTIVE);
}

/*
 * Deliver a variable's current value to its fanout at time 0, after the
 * static variable initializers have run. The value is read when the event
 * runs, not when it is queued, so an initialized variable sends the
 * initializer value rather than the compile-time default.
 */
struct assign_current_vector4_event_s : public event_s {
      vvp_net_t*net = nullptr;
      void run_run(void) override;
      void single_step_display(void) override;
};

void assign_current_vector4_event_s::run_run(void)
{
      count_assign_events += 1;
      vvp_signal_value*sig = vvp_fil_signal_value(net->fil);
      if (!sig)
	    return;
      vvp_vector4_t val;
      sig->vec4_value(val);
      vvp_send_vec4(vvp_net_ptr_t(net, 0), val, 0);
}

void assign_current_vector4_event_s::single_step_display(void)
{
      cerr << "assign_current_vector4_event: net=" << net << endl;
}

void schedule_set_current_vector(vvp_net_t*net)
{
      struct assign_current_vector4_event_s*cur =
	    new struct assign_current_vector4_event_s;
      cur->net = net;
      schedule_event_(cur, 0, SEQ_ACTIVE);
}

void schedule_set_vector(vvp_net_ptr_t ptr, const vvp_vector8_t&bit)
{
      struct assign_vector8_event_s*cur = new struct assign_vector8_event_s;
      cur->ptr = ptr;
      cur->val = bit;
      schedule_event_(cur, 0, SEQ_ACTIVE);
}

void schedule_set_vector(vvp_net_ptr_t ptr, double bit)
{
      struct assign_real_event_s*cur = new struct assign_real_event_s;
      cur->ptr = ptr;
      cur->val = bit;
      schedule_event_(cur, 0, SEQ_ACTIVE);
}

void schedule_init_vector(vvp_net_ptr_t ptr, const vvp_vector4_t&bit)
{
      struct assign_vector4_event_s*cur = new struct assign_vector4_event_s(bit);
      cur->ptr = ptr;
      cur->base = 0;
      cur->vwid = 0;
      schedule_init_event(cur);
}

void schedule_init_vector(vvp_net_ptr_t ptr, const vvp_vector8_t&bit)
{
      struct assign_vector8_event_s*cur = new struct assign_vector8_event_s;
      cur->ptr = ptr;
      cur->val = bit;
      schedule_init_event(cur);
}

void schedule_init_vector(vvp_net_ptr_t ptr, double bit)
{
      struct assign_real_event_s*cur = new struct assign_real_event_s;
      cur->ptr = ptr;
      cur->val = bit;
      schedule_init_event(cur);
}

void schedule_init_propagate(vvp_net_t*net, vvp_vector4_t bit)
{
      struct propagate_vector4_event_s*cur = new struct propagate_vector4_event_s(bit);
      cur->net = net;
      schedule_init_event(cur);
}

void schedule_init_propagate(vvp_net_t*net, double bit)
{
      struct propagate_real_event_s*cur = new struct propagate_real_event_s;
      cur->net = net;
      cur->val = bit;
      schedule_init_event(cur);
}

void schedule_init_propagate(vvp_net_t*net, const vvp_vector8_t&bit)
{
      struct propagate_vector8_event_s*cur = new struct propagate_vector8_event_s(bit);
      cur->net = net;
      schedule_init_event(cur);
}

void schedule_init_propagate(vvp_net_t*net, const std::string&bit)
{
      propagate_string_event_s*cur = new propagate_string_event_s;
      cur->net = net;
      cur->val = bit;
      schedule_init_event(cur);
}

void schedule_init_propagate(vvp_net_t*net, const vvp_object_t&bit)
{
      propagate_object_event_s*cur = new propagate_object_event_s;
      cur->net = net;
      cur->val = bit;
      schedule_init_event(cur);
}

void schedule_del_thr(vthread_t thr)
{
      struct del_thr_event_s*cur = new del_thr_event_s;

      cur->thr = thr;

      if (sim_in_final_phase) {
            cur->region = DEL_THREAD;
            schedule_end_event(schedule_post_final_delete_list, cur);
      } else {
            schedule_event_(cur, 0, DEL_THREAD);
      }
}

void schedule_generic(vvp_gen_event_t obj, vvp_time64_t delay,
		      bool sync_flag, bool ro_flag, bool delete_when_done)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = delete_when_done;
      schedule_event_(cur, delay,
		      sync_flag? (ro_flag?SEQ_ROSYNC:SEQ_RWSYNC) : SEQ_ACTIVE);

      if (sync_flag)
	    vthread_delay_delete();
}

void schedule_postponed_capture(vvp_gen_event_t obj)
{
      auto*cur = new generic_event_s;
      cur->obj = obj;
      cur->delete_obj_when_done = true;
      schedule_event_(cur, 0, SEQ_ROSYNC);
}

void schedule_post_final(vvp_gen_event_t obj)
{
      struct generic_event_s*cur = new generic_event_s;
      cur->obj = obj;
      cur->delete_obj_when_done = true;
      cur->region = SEQ_ROSYNC;
      schedule_end_event(schedule_post_final_list, cur);
}

static bool sim_started;
static bool init_events_running;
static bool startup_done;
/* True while the design is being loaded and the pre-simulation
   initialization events run. A time-zero continuous-assignment driver
   that stages its preload delivery must stay staged through this window
   and the cbStartOfSimulation callbacks, and only deliver in the
   time-zero Active region (IEEE 1800-2017/2023 4.9.1). */
static bool time_zero_preload_window = false;

bool schedule_simulation_started(void)
{
      return sim_started;
}

bool schedule_in_startup(void)
{
      return !startup_done;
}

bool schedule_time_zero_preload_window(void)
{
      return time_zero_preload_window;
}

bool schedule_in_nba_update_region(void)
{
      return sched_current_region == SEQ_NBASSIGN
          || sched_current_region == SEQ_RE_NBASSIGN;
}

void schedule_functor(vvp_gen_event_t obj)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      if (!sim_started && !init_events_running) {
            schedule_init_event(cur);
      } else {
            schedule_event_(cur, 0, SEQ_ACTIVE);
      }
}

void schedule_active_event(vvp_gen_event_t obj)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      /* Always the time-zero ACTIVE queue, never the pre-simulation
	 initialization list: the delivery must run after the
	 cbStartOfSimulation callbacks (IEEE 1800-2017/2023 4.9.1). */
      schedule_event_(cur, 0, SEQ_ACTIVE);
}

void schedule_at_active_sync(vvp_gen_event_t obj)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      if (!sim_started && !init_events_running) {
            schedule_init_event(cur);
      } else {
            schedule_event_(cur, 0, SEQ_ACTIVE_SYNC);
      }
}

void schedule_at_start_of_simtime(vvp_gen_event_t obj, vvp_time64_t delay)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      schedule_event_(cur, delay, SEQ_START);
}

/*
 * Preponed region (IEEE 1800-2017 4.4.2.1): schedule a sampling event
 * to run at slot entry, before the Active region.  The SVA/clocking
 * engines (M8/M9) use this to snapshot signal values for concurrent
 * assertions and clocking-block inputs.
 */
void schedule_at_preponed(vvp_gen_event_t obj, vvp_time64_t delay)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      schedule_event_(cur, delay, SEQ_PREPONED);
}

/*
 * Observed region (IEEE 1800-2017 4.4.2.4): schedule a concurrent
 * assertion evaluation event to run after the design NBA updates settle
 * and before the reactive region.  The SVA engine (M9) uses this.
 */
void schedule_at_observed(vvp_gen_event_t obj, vvp_time64_t delay)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      schedule_event_(cur, delay, SEQ_OBSERVED);
}

/* Like schedule_at_observed(obj, 0), but ahead of every Observed event
   already queued for the current time step. */
void schedule_at_observed_front(vvp_gen_event_t obj)
{
      struct generic_event_s*cur = new generic_event_s;
      cur->obj = obj;
      cur->delete_obj_when_done = false;
      cur->region = SEQ_OBSERVED;
      if (sched_list == 0 || sched_list->delay > 0) {
	    schedule_event_(cur, 0, SEQ_OBSERVED);
	    return;
      }
      struct event_s*&q = sched_list->observed;
      if (q == 0) {
	    cur->next = cur;
	    q = cur;
	    return;
      }
	/* The list is circular with q at its tail: insert after the tail
	   without moving it. */
      cur->next = q->next;
      q->next = cur;
}

/*
 * Pre-NBA PLI callback point (cbNBASynch, IEEE 1800 4.4.3.3/4.10 and
 * 38.36.2): run immediately before the slot's nonblocking assignments.
 */
void schedule_at_nba_sync(vvp_gen_event_t obj, vvp_time64_t delay)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      schedule_event_(cur, delay, SEQ_NBASYNC);
}

/*
 * Reactive region (IEEE 1800-2017 4.4.2.5): schedule an event to run
 * after the design regions of this slot have settled.  Concurrent
 * assertion pass/fail ACTION blocks run here, one region after the
 * Observed region their verdict was computed in.
 */
void schedule_at_reactive(vvp_gen_event_t obj, vvp_time64_t delay)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      schedule_event_(cur, delay, SEQ_REACTIVE);
}

/*
 * True while the run loop can still reach the Reactive region of the
 * current time slot.  It goes false once the loop has exited — final
 * blocks (IVL_PR_FINAL) and post-simulation callbacks run with no slot
 * around them — and while the Postponed (ROSync) region is draining,
 * which 4.4.2.10 forbids creating non-Postponed events from.
 *
 * A deferral into the Reactive region (%wait/reactive) consults this
 * and runs its work inline when the region is unreachable, so an
 * end-of-simulation verdict is reported one region early rather than
 * dropped.  Losing a failure report is the worse error.
 */
static bool sched_regions_live = true;
bool schedule_regions_live(void)
{
      return sched_regions_live && sched_current_region != SEQ_ROSYNC;
}

bool schedule_in_final_phase(void)
{
      return sim_in_final_phase;
}

/*
 * In the vvp runtime of Icarus Verilog, the SEQ_RWSYNC time step is
 * after all of the non-blocking assignments, so is effectively the
 * same as the ReadWriteSync time.
 */
void schedule_at_end_of_simtime(vvp_gen_event_t obj, vvp_time64_t delay)
{
      struct generic_event_s*cur = new generic_event_s;

      cur->obj = obj;
      cur->delete_obj_when_done = false;
      schedule_event_(cur, delay, SEQ_RWSYNC);
}

vvp_time64_t schedule_simtime(void)
{ return schedule_time; }

void schedule_get_time_queue(vector<vvp_time64_t>& times)
{
      vvp_time64_t time = schedule_time;

      for (struct event_time_s* ctim = sched_list; ctim; ctim = ctim->next) {
            time += ctim->delay;
            bool before_rosync = ctim->start || ctim->preponed || ctim->active
                  || ctim->active_sync || ctim->inactive || ctim->nbassign
                  || ctim->nbasync || ctim->observed || ctim->observed_disable
                  || ctim->reactive
                  || ctim->re_inactive || ctim->re_nbassign
                  || ctim->held_active || ctim->rwsync;
            bool any_event = before_rosync || ctim->rosync || ctim->del_thr;

            if (any_event && (time != schedule_time || before_rosync))
                  times.push_back(time);
      }
}

static bool sim_at_rosync = false;
bool schedule_at_rosync(void)
{ return sim_at_rosync; }


/*
 * The scheduler uses this function to drain the rosync events of the
 * current time. The ctim object is still in the event queue, because
 * it is legal for a rosync callback to create other rosync
 * callbacks. It is *not* legal for them to create any other kinds of
 * events, and that is why the rosync is treated specially.
 *
 * Once all the rosync callbacks are done we can safely delete any
 * threads that finished during this time step.
 */
static void run_rosync(struct event_time_s*ctim)
{
      sim_at_rosync = true;
      while (ctim->rosync) {
	    struct event_s*cur = ctim->rosync->next;
	    if (cur->next == cur) {
		  ctim->rosync = 0;
	    } else {
		  ctim->rosync->next = cur->next;
	    }

	    region_enter_(cur);
	    cur->run_run();
	    delete cur;
      }
      sim_at_rosync = false;

      sched_current_region = DEL_THREAD;
      while (ctim->del_thr) {
	    struct event_s*cur = ctim->del_thr->next;
	    if (cur->next == cur) {
		  ctim->del_thr = 0;
	    } else {
		  ctim->del_thr->next = cur->next;
	    }

	    region_enter_(cur);
	    cur->run_run();
	    delete cur;
      }
      sched_current_region = SEQ_START;

      if (ctim->preponed || ctim->active || ctim->active_sync
          || ctim->inactive || ctim->nbassign
	  || ctim->nbasync
	  || ctim->observed || ctim->observed_disable
	  || ctim->reactive || ctim->re_inactive
	  || ctim->re_nbassign || ctim->held_active || ctim->rwsync) {
	    cerr << "SCHEDULER ERROR: read-only sync events "
		 << "created RW events!" << endl;
      }
}

/* A released event control can arrive after a later statement's update.
 * Restore IEEE 1800 4.6 execution order within this promotion only. Events
 * released while the promoted queue drains belong to the next round. */
static event_s* take_nba_queue_(event_s*&queue, bool&needs_sort)
{
      event_s*tail = queue;
      queue = 0;
      if (!needs_sort)
	    return tail;

      assert(tail);
      needs_sort = false;
      vector<event_s*> ordered;
      event_s*cur = tail;
      do {
	    cur = cur->next;
	    ordered.push_back(cur);
      } while (cur != tail);
      sort(ordered.begin(), ordered.end(), [](event_s*a, event_s*b) {
	    return a->nba_order < b->nba_order;
      });

      cur = ordered.back();
      for (event_s*event : ordered) {
	    cur->next = event;
	    cur = event;
      }
      return cur;
}

/* The scheduler drains the current region through the active queue.
 * Keep this promotion order for the finish dispatcher as well. */
static bool promote_reactive_(struct event_time_s*ctim)
{
      struct event_s**queues[] = { &ctim->reactive, &ctim->re_inactive };
      for (struct event_s**queue : queues) {
	    if (!*queue) continue;
	    ctim->active = *queue;
	    *queue = 0;
	    return true;
      }
      ctim->active = take_nba_queue_(ctim->re_nbassign,
				   ctim->re_nbassign_needs_sort);
      return ctim->active != 0;
}

static struct event_s* pop_event_(struct event_s*&queue)
{
      struct event_s*cur = queue->next;
      if (cur->next == cur)
	    queue = 0;
      else
	    queue->next = cur->next;
      return cur;
}

/*
 * Region-pipeline self-test (IVL_REGION_SELFTEST=1): inject one labeled
 * no-op event into each delay-permitting stratified region at time +1,
 * in REVERSE region order, so a IVL_REGION_TRACE run proves the
 * scheduler drains them in forward IEEE 1800-2017 4.4.2 order regardless
 * of insertion order.  Env-gated and one-shot: zero effect on normal
 * runs.  (Inactive / Re-Inactive are omitted here because they are #0
 * regions that assert delay==0; their ordering is covered behaviorally
 * by tests/m6_sched_litmus_test.sv.)
 */
struct selftest_event_s : public event_s {
      const char*label;
      void run_run(void) override { }
      void single_step_display(void) override
      { cerr << "selftest: " << label << endl; }
};

static void region_selftest_(void)
{
      const char*env = getenv("IVL_REGION_SELFTEST");
      if (!(env && *env && strcmp(env, "0") != 0))
	    return;

      static const struct { event_queue_t r; const char*l; } regs[] = {
	    { SEQ_ROSYNC,      "ROSync"   },
	    { SEQ_RWSYNC,      "RWSync"   },
	    { SEQ_RE_NBASSIGN, "Re-NBA"   },
	    { SEQ_REACTIVE,    "Reactive" },
	    { SEQ_OBSERVED,    "Observed" },
	    { SEQ_NBASYNC,     "NBASync"  },
	    { SEQ_NBASSIGN,    "NBA"      },
	    { SEQ_ACTIVE,      "Active"   },
	    { SEQ_PREPONED,    "Preponed" },
      };
      for (unsigned i = 0 ; i < sizeof(regs)/sizeof(regs[0]) ; i += 1) {
	    struct selftest_event_s*cur = new selftest_event_s;
	    cur->label = regs[i].l;
	    schedule_event_(cur, 1, regs[i].r);
      }
}

void schedule_simulate(void)
{
      bool run_finals;
      sim_started = false;
      startup_done = false;

      schedule_time = 0;

      vpip_init_toggle_coverage();

      if (verbose_flag) {
	    vpi_mcd_printf(1, " ...execute EndOfCompile callbacks\n");
      }

      // Execute end of compile callbacks
      vpiEndOfCompile();

	/* A compiletf or similar compile-time error finishes the simulation
	 * here, before any initialization event runs; such an aborted run must
	 * not execute final procedures. Capture that decision now: a $finish
	 * reached later, including one from a static variable initializer, is
	 * an explicit end of simulation, and IEEE 1800-2017/2023 9.2.3 still
	 * requires its final procedures to run. */
      run_finals = schedule_runnable;

      if (verbose_flag) {
	    vpi_mcd_printf(1, " ...propagate initialization events\n");
      }

      // Execute the events queued while loading the design. Fanout produced
      // by these events belongs to the time-zero slot, where it can run
      // alongside procedural initial blocks. Draining newly generated
      // events here could otherwise starve those blocks indefinitely if a
      // continuous-assignment cone has feedback.
      struct event_s*initial_events = schedule_init_list;
      schedule_init_list = 0;
      init_events_running = true;
      time_zero_preload_window = true;
      while (initial_events) {
	    struct event_s*cur = initial_events->next;
	    if (cur->next == cur) {
		  initial_events = 0;
	    } else {
		  initial_events->next = cur->next;
	    }
	    cur->run_run();
	    delete cur;
      }
      init_events_running = false;
      time_zero_preload_window = false;

      // Initialization requests made while executing the original list are
      // also time-zero events, not another pre-simulation propagation pass.
      while (schedule_init_list) {
	    struct event_s*cur = schedule_init_list->next;
	    if (cur->next == cur) {
		  schedule_init_list = 0;
	    } else {
		  schedule_init_list->next = cur->next;
	    }
	    schedule_event_(cur, 0, SEQ_ACTIVE);
      }

      sim_started = true;

      region_selftest_();

      if (verbose_flag) {
	    vpi_mcd_printf(1, " ...execute StartOfSim callbacks\n");
      }

      // Execute start of simulation callbacks
      sched_in_start_of_sim_callbacks = true;
      vpiStartOfSim();
      sched_in_start_of_sim_callbacks = false;

      signals_capture();
      startup_done = true;

      if (verbose_flag) {
	    vpi_mcd_printf(1, " ...run scheduler\n");
      }


      // Phase 59 diagnostics (env-gated, no overhead when disabled):
      // IVL_SAME_TIME_LIMIT=N: bail out after N consecutive events at the
      //   same sim time (zero-time spin detection).  Default 0 = disabled.
      // IVL_TIME_TRACE_NS=N: print "TIMETRACE @ N ps" every time sim time
      //   advances by N ns.  Default 0 = disabled.
      unsigned long same_time_count = 0;
      static unsigned long same_time_limit = (unsigned long)-1;
      if (same_time_limit == (unsigned long)-1) {
            const char*env = getenv("IVL_SAME_TIME_LIMIT");
            same_time_limit = env && *env ? strtoul(env, 0, 10) : 0;
      }
      static unsigned long time_trace_step_ns = (unsigned long)-1;
      if (time_trace_step_ns == (unsigned long)-1) {
            const char*env = getenv("IVL_TIME_TRACE_NS");
            time_trace_step_ns = env && *env ? strtoul(env, 0, 10) : 0;
      }
      vvp_time64_t last_trace_time = 0;
      vvp_time64_t last_sim_time = schedule_time;

      auto same_time_watchdog = [&]() {
	    if (same_time_limit == 0 || ++same_time_count != same_time_limit)
		  return false;
	    fprintf(stderr, "Watchdog: %lu events at sim time %llu ps -- bailing out\n",
		    same_time_count, (unsigned long long)schedule_time);
	    vthread_dump_live_threads("watchdog-zero-time-spin");
	    vvp_pure_comb_evaluation_discard();
	    schedule_runnable = false;
	    return true;
      };

      if (schedule_runnable) while (sched_list) {

	    if (vpip_signal_pending()) {
		  vpi_mode_t saved = vpi_mode_flag;
		  vpi_mode_flag = VPI_MODE_RWSYNC;
		  vpip_run_signal_callbacks();
		  vpi_mode_flag = saved;
	    }

	    if (schedule_stopped_flag) {
		  schedule_stopped_flag = false;
		  stop_handler(0);
		  // You can finish from the debugger without a time change.
		  if (!schedule_runnable) break;
		  continue;
	    }

	      /* ctim is the current time step. */
	    struct event_time_s* ctim = sched_list;

	    if (ctim->delay > 0) {
		  if (schedule_time != last_sim_time) {
			last_sim_time = schedule_time;
			same_time_count = 0;
		  }
	    } else if (same_time_watchdog()) {
		  break;
	    }

	      /* If the time is advancing, then first run the
		 postponed sync events. Run them all. */
	    if (ctim->delay > 0) {

		  if (!schedule_runnable) break;
		  // Simulation time is a 64-bit unsigned value.  An event
		  // beyond its maximum cannot be represented; advancing by
		  // its relative delay must not wrap the simulation into the
		  // past.  Equality is allowed so an event at UINT64_MAX runs.
		  if (ctim->delay > static_cast<vvp_time64_t>(-1) - schedule_time) {
			schedule_runnable = false;
			break;
		  }
		  schedule_time += ctim->delay;
		  if (time_trace_step_ns > 0
		      && schedule_time >= last_trace_time + time_trace_step_ns * 1000) {
			fprintf(stderr, "TIMETRACE @ %llu ps\n",
				(unsigned long long)schedule_time);
			last_trace_time = schedule_time;
		  }
		    /* When the design is being traced (we are emitting
		     * file/line information) also print any time changes. */
		  if (show_file_line) {
			cerr << "Advancing to simulation time: "
			     << schedule_time << endl;
		  }
		  ctim->delay = 0;
		  vvp_named_event_triggered_time_advance();
		  global_past_time_advance();

		  vpiNextSimTime();
	    // Process the cbAtStartOfSimTime callbacks.
		  sched_in_start_of_simtime = true;
		  while (ctim->start) {
			struct event_s*cur = ctim->start->next;
			if (cur->next == cur) {
			      ctim->start = 0;
			} else {
			      ctim->start->next = cur->next;
			}
			region_enter_(cur);
			cur->run_run();
			delete (cur);
		  }
		  sched_in_start_of_simtime = false;

		    /* Preponed region (IEEE 1800-2017 4.4.2.1): sampling
		       for concurrent assertions and clocking blocks runs
		       at slot entry, BEFORE any Active-region change this
		       slot, so sampled values reflect the state left by the
		       previous slot.  Drained here as a sibling of the Start
		       queue (both are slot-entry regions that fire only on a
		       time advance — the intended consumers are future clock
		       edges, always at delay>0).  Consumers arrive with the
		       SVA/clocking engines (M8/M9); the region and its
		       scheduling entry point exist now as their foundation. */
		  while (ctim->preponed) {
			struct event_s*cur = ctim->preponed->next;
			if (cur->next == cur) {
			      ctim->preponed = 0;
			} else {
			      ctim->preponed->next = cur->next;
			}
			region_enter_(cur);
			cur->run_run();
			delete (cur);
		  }
	    }


	      /* If there are no more active events, advance the event
		 queues. If there are not events at all, then release
		 the event_time object. */
	    if (ctim->active == 0 && sched_reactive_set_
		&& !promote_reactive_(ctim)) {
		  sched_reactive_set_ = false;
		  ctim->active = ctim->held_active;
		  ctim->held_active = 0;
	    }
	    if (ctim->active == 0) {
		  ctim->active = ctim->active_sync;
		  ctim->active_sync = 0;

		  if (ctim->active == 0) {
			ctim->active = ctim->inactive;
			ctim->inactive = 0;

			if (ctim->active == 0) {
			      ctim->active = ctim->nbasync;
			      ctim->nbasync = 0;
			}

			if (ctim->active == 0) {
			      ctim->active = take_nba_queue_(
				    ctim->nbassign, ctim->nbassign_needs_sort);

			  /* Observed region (IEEE 1800-2017 4.4.2.4):
			     concurrent assertions are evaluated after the
			     design NBA updates have settled and before the
			     reactive region runs their pass/fail action
			     blocks.  Consumers arrive with the SVA engine
			     (M9); the region exists now as its foundation. */
			if (ctim->active == 0) {
			      ctim->active = ctim->observed;
			      ctim->observed = 0;
			}

			  /* Sequence-endpoint publication can make disable
			     aborts runnable. Let both settle before resuming a
			     dependent checker, then check the earlier queues
			     again before each subsequent continuation. */
			if (!ctim->active && ctim->observed_disable) {
			      ctim->active = pop_event_(ctim->observed_disable);
			      ctim->active->next = ctim->active;
			}

			  /* Reactive region set (IEEE 1800-2017
			     4.4.2.5-4.4.2.7): program-block processes,
			     their #0 continuations, and their
			     nonblocking updates run after the design
			     regions have settled. */
			if (ctim->active == 0 && promote_reactive_(ctim))
			      sched_reactive_set_ = true;

			if (ctim->active == 0) {
			      ctim->active = ctim->rwsync;
			      ctim->rwsync = 0;

				/* If out of rw events, then run the rosync
				   events and delete this time step. This also
				   deletes threads as needed. */
			      if (ctim->active == 0) {
				    run_rosync(ctim);
				    sched_list = ctim->next;
				    delete ctim;
				    continue;
			      }
			}
			}
		  }
	    }

	      /* Pull the first item off the list. If this is the last
		 cell in the list, then clear the list. Execute that
		 event type, and delete it. */
	    struct event_s*cur = pop_event_(ctim->active);

	    if (schedule_single_step_flag) {
		  cur->single_step_display();
		  schedule_stopped_flag = true;
		  schedule_single_step_flag = false;
	    }

	    region_enter_(cur);
	    cur->run_run();

	    delete (cur);
      }
      if (schedule_runnable && !sched_list)
            vthread_dump_live_threads("scheduler-quiesce");

      if (run_finals && schedule_sva_finish_list) {
	      /* Publishers wake the same Reactive dispatchers as clock-time
		 verdicts. Let this region set settle at the finish time while
		 keeping design-region work and future slots out of the drain. */
	    schedule_runnable = true;
	    if (!sched_reactive_set_ && sched_list && sched_list->delay == 0) {
		  assert(!sched_list->held_active);
		  sched_list->held_active = sched_list->active;
		  sched_list->active = 0;
	    }
	    sched_reactive_set_ = true;
	    while (schedule_sva_finish_list) {
		  struct event_s*cur = pop_event_(schedule_sva_finish_list);
		  region_enter_(cur);
		  cur->run_run();
		  delete cur;
	    }

	    same_time_count = 0;
	    while (sched_list && sched_list->delay == 0) {
		  if (schedule_stopped_flag) {
			schedule_stopped_flag = false;
			stop_handler(0);
			if (!schedule_runnable) break;
		  }
		  if (!sched_list->active && !promote_reactive_(sched_list))
			break;
		  if (same_time_watchdog()) break;
		  struct event_s*cur = pop_event_(sched_list->active);
		  region_enter_(cur);
		  cur->run_run();
		  delete cur;
	    }
      }
      sched_current_region = SEQ_START;
      sched_reactive_set_ = false;

	// Execute final events.  There is no time slot around them, so
	// the stratified regions are no longer reachable: work deferred
	// with %wait/reactive runs inline from here on.
      sched_regions_live = false;
      schedule_runnable = run_finals;
      sim_in_final_phase = true;
      while (schedule_runnable && schedule_final_list) {
	    struct event_s*cur = schedule_final_list->next;
	    if (cur->next == cur) {
		  schedule_final_list = 0;
	    } else {
		  schedule_final_list->next = cur->next;
	    }
	    cur->run_run();
	    delete cur;
      }

	/* IEEE 1800-2017 16.4.2 permits a final-deferred assertion in a
	 * final procedure. Its expression and selected arm are fixed while that
	 * procedure runs, but the passive action runs only after every final
	 * procedure. Drain this dedicated Postponed list even if $finish was
	 * called in the same final procedure; it must never re-enter Active or
	 * Reactive. */
      sim_at_rosync = true;
      while (schedule_post_final_list) {
	    struct event_s*cur = schedule_post_final_list->next;
	    if (cur->next == cur) {
		  schedule_post_final_list = 0;
	    } else {
		  schedule_post_final_list->next = cur->next;
	    }
	    region_enter_(cur);
	    cur->run_run();
	    delete cur;
      }
      sim_at_rosync = false;

      sched_current_region = DEL_THREAD;
      while (schedule_post_final_delete_list) {
	    struct event_s*cur = schedule_post_final_delete_list->next;
	    if (cur->next == cur) {
		  schedule_post_final_delete_list = 0;
	    } else {
		  schedule_post_final_delete_list->next = cur->next;
	    }
	    region_enter_(cur);
	    cur->run_run();
	    delete cur;
      }
      sched_current_region = SEQ_START;
      sim_in_final_phase = false;

      signals_revert();

      if (verbose_flag) {
	    vpi_mcd_printf(1, " ...execute Postsim callbacks\n");
      }

      // Execute post-simulation callbacks
      vpiPostsim();
#ifdef CHECK_WITH_VALGRIND
      schedule_delete();
#endif
}

#ifdef CHECK_WITH_VALGRIND
void schedule_delete(void)
{
      vthread_event_heap.delete_pool();
      assign4_heap.delete_pool();
      assign8_heap.delete_pool();
      assignr_heap.delete_pool();
      array_w_heap.delete_pool();
      array_r_w_heap.delete_pool();
      generic_event_heap.delete_pool();
      event_time_heap.delete_pool();
}
#endif
