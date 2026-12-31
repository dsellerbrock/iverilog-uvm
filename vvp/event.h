#ifndef IVL_event_H
#define IVL_event_H
/*
 * Copyright (c) 2004-2025 Stephen Williams (steve@icarus.com)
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

# include  "vvp_net.h"
# include  "vvp_object.h"
# include  "array.h"
# include  "vthread.h"
# include  "config.h"
# include  <set>
# include  <map>
# include  <functional>
# include  <cstdint>
# include  <vector>

class scalar_event_history;
class vvp_fun_wait_order;
class vvp_named_event;
class vvp_object_t;
struct waitable_hooks_s;
struct event_bridge_s;

/* A source update is one signal/object publication and all combinational
   fanout caused by it. Event-cone functors settle once at the boundary;
   separate publications in the same time slot retain separate boundaries. */
extern void vvp_event_source_begin();
extern void vvp_event_source_end();
extern void vvp_event_callback_begin();
extern void vvp_event_callback_end();
extern bool vvp_event_defer_callback_cone(const std::function<void()>&);
extern void vvp_event_enqueue_comb(void*, vvp_context_t,
                                   const std::function<void()>&);
extern void vvp_event_enqueue_valid(void*, vvp_context_t,
                                   const std::function<void()>&);
extern void vvp_event_enqueue_edge(void*, vvp_context_t, unsigned,
                                  const std::function<void()>&);
extern bool vvp_event_cone_dispatch_active();

struct event_bridge_s {
      event_bridge_s(vvp_net_t*t, vvp_code_t r, __vpiScope*s)
      : target(t), recipe(r), scope(s) { }
      vvp_net_t*target;
      vvp_code_t recipe;
      __vpiScope*scope;
};

class evctl;
struct evctl_recipe_state_s {
      evctl_recipe_state_s()
      : recipe(0), scope(0), owned_context(0), edge(0), have_last(false),
        owner(0) { }
      ~evctl_recipe_state_s();
      vvp_code_t recipe;
      __vpiScope*scope;
      vvp_context_t owned_context;
      unsigned edge;
      std::map<unsigned,vvp_vector4_t> frozen_vecs;
      vvp_vector4_t last_value;
      bool have_last;
      evctl*owner;
      std::vector<std::pair<vvp_net_t*,vvp_net_t*> > vif_relays;
};

class evctl {

    public:
      explicit evctl(unsigned long ecount, bool reactive);
      bool dec_and_run();
      virtual void run_run() = 0;
      virtual ~evctl();
      void unlink_from_hooks();
      evctl*next;
      evctl**link;
      waitable_hooks_s*hooks;
      evctl_recipe_state_s*recipe_state;

    protected:
      const bool reactive_;
      const uint64_t order_;

    private:
      unsigned long ecount_;
};

class evctl_real : public evctl {

    public:
      explicit evctl_real(class __vpiHandle*handle, double value,
                          unsigned long ecount, bool reactive);
      virtual ~evctl_real() override {}
      void run_run() override;

    private:
      class __vpiHandle*handle_;
      double value_;
};

class evctl_vector : public evctl {

    public:
      explicit evctl_vector(vvp_net_ptr_t ptr, const vvp_vector4_t&value,
                            unsigned off, unsigned wid, unsigned long ecount,
                            bool reactive);
      virtual ~evctl_vector() override {}
      void run_run() override;

    private:
      vvp_net_ptr_t ptr_;
      vvp_vector4_t value_;
      unsigned off_;
      unsigned wid_;
};

class evctl_array : public evctl {

    public:
      explicit evctl_array(vvp_array_t memory, unsigned index,
                           const vvp_vector4_t&value, unsigned off,
                           unsigned long ecount, bool reactive);
      virtual ~evctl_array() override {}
      virtual void run_run() override;

    private:
      vvp_array_t mem_;
      unsigned idx_;
      vvp_vector4_t value_;
      unsigned off_;
};

class evctl_array_r : public evctl {

    public:
      explicit evctl_array_r(vvp_array_t memory, unsigned index,
                           double value, unsigned long ecount, bool reactive);
      virtual ~evctl_array_r() override {}
      virtual void run_run() override;

    private:
      vvp_array_t mem_;
      unsigned idx_;
      double value_;
};

extern void vvp_evctl_prepare(evctl*cur);
extern bool vvp_evctl_recipe_fire(evctl_recipe_state_s*state);
extern void vvp_evctl_recipe_cleanup(evctl_recipe_state_s*state);

extern void schedule_evctl(class __vpiHandle*handle, double value,
                           vvp_net_t*event, unsigned long ecount, bool reactive);

extern void schedule_evctl(vvp_net_ptr_t ptr, const vvp_vector4_t&value,
                           unsigned offset, unsigned wid,
                           vvp_net_t*event, unsigned long ecount, bool reactive);

extern void schedule_evctl(vvp_array_t memory, unsigned index,
                           const vvp_vector4_t&value, unsigned offset,
                           vvp_net_t*event, unsigned long ecount, bool reactive);

extern void schedule_evctl(vvp_array_t memory, unsigned index,
                           double value,
                           vvp_net_t*event, unsigned long ecount, bool reactive);

extern void schedule_evctl_prop_vec4(const vvp_object_t&obj, unsigned pid,
                                     const vvp_vector4_t&value,
                                     const vvp_object_t&root_obj,
                                     vvp_net_t*event, unsigned long ecount,
                                     bool reactive);
extern void schedule_evctl_prop_vec4(const vvp_object_t&obj, unsigned pid,
                                     const vvp_vector4_t&value,
                                     const vvp_object_t&root_obj,
                                     waitable_hooks_s*event,
                                     unsigned long ecount, bool reactive);
extern void schedule_evctl_prop_vec4_bits(const vvp_object_t&obj, unsigned pid,
                                          uint64_t bitoff,
                                          const vvp_vector4_t&value,
                                          const vvp_object_t&root_obj,
                                          vvp_net_t*event,
                                          unsigned long ecount,
                                          bool reactive,
                                          bool signed_offset = false,
                                          size_t elem = 0);
extern void schedule_evctl_prop_vec4_bits(const vvp_object_t&obj, unsigned pid,
                                          uint64_t bitoff,
                                          const vvp_vector4_t&value,
                                          const vvp_object_t&root_obj,
                                          waitable_hooks_s*event,
                                          unsigned long ecount,
                                          bool reactive,
                                          bool signed_offset = false,
                                          size_t elem = 0);

/*
 *  Event / edge detection functors
 */

/*
 * A "waitable" functor is one that the %wait instruction can wait
 * on. This includes the infrastructure needed to hold threads.
 */
struct waitable_hooks_s {

    public:
      waitable_hooks_s() : event_ctls(0) { last = &event_ctls; }
      virtual ~waitable_hooks_s() {}

      virtual vthread_t add_waiting_thread(vthread_t thread) = 0;

      void add_event_bridge(vvp_net_t*target, vvp_code_t recipe,
			    __vpiScope*scope);
      void attach_vif_validity();
      void recv_vif_validity(const vvp_vector4_t&value,
                             vvp_context_t context);

      evctl*event_ctls;
      evctl**last;
      std::vector<event_bridge_s*>event_bridges_;

    protected:
      void run_waiting_threads_(vthread_t&threads);
      bool validate_vif_arm_(vvp_context_t context);
      void clear_vif_validity_(vvp_context_t context);
      virtual bool vif_has_waiters_(vvp_context_t) const { return false; }
      virtual void vif_cancel_waiters_(vvp_context_t) { }
      virtual vvp_context_t vif_context_(vvp_context_t context) const
            { return context; }
      virtual bool vif_context_live_(vvp_context_t) const { return true; }
      virtual void vif_each_context_(
            const std::function<void(vvp_context_t)>&visit) const
            { visit(0); }

    private:
      bool has_vif_validity_ = false;
      bool has_default_vif_validity_ = false;
      bool default_vif_validity_ = false;
      std::map<vvp_context_t,bool> vif_validity_;
};

/* Remove THR from every VIF multi-event side-table registration. Ordinary
 * one-list event waits use vthread_add_event_wait()'s intrusive backlink. */
extern bool vvp_cancel_multi_waiting_thread(vthread_t thread);

/* Delimit one statically proven side-effect-free always_comb evaluation.
 * Signal storage, VPI callbacks, and non-combinational event observers keep
 * their ordinary behavior; only redundant wakes of other proven-pure
 * combinational processes are coalesced. */
extern void vvp_pure_comb_evaluation_begin(vthread_t source);
extern void vvp_pure_comb_evaluation_end(vthread_t source);
extern void vvp_pure_comb_evaluation_abort(vthread_t source);
extern void vvp_pure_comb_evaluation_finish(void);
extern void vvp_pure_comb_evaluation_discard(void);
extern bool vvp_pure_comb_evaluation_active(vthread_t source);

/*
 * This is the base object for storing state information for each instance
 * of an automatically allocated event. In the general case, all that is
 * needed is the list of threads waiting on that instance.
 */
struct waitable_state_s {
      waitable_state_s() : threads(0) {}

      vthread_t threads;
};

struct named_event_aa_state_s : waitable_state_s {
      named_event_aa_state_s() : triggered_change_threads(0),
            triggered_parked_threads(0),
            last_trigger_time(0), ever_triggered(false), context(0) {}
      vthread_t triggered_change_threads;
      /* Waiters armed while triggered was already true. IEEE 1800-2017/
         2023 15.5.3 does not reevaluate the property at slot end, so these
         waiters stay blocked until they are cancelled or torn down. */
      vthread_t triggered_parked_threads;
      vvp_time64_t last_trigger_time;
      bool ever_triggered;
      vvp_context_t context;
};

/*
 * The vvp_fun_edge functor detects events that are edges of various
 * types. This should be hooked to a vvp_net_t that is connected to
 * the output of a signal that we wish to watch for edges.
 */
class vvp_fun_edge : public vvp_net_fun_t, public waitable_hooks_s {

    public:
      waitable_hooks_s*as_waitable() override { return this; }
      typedef unsigned short edge_t;
      explicit vvp_fun_edge(edge_t e);
      virtual ~vvp_fun_edge() override;

    protected:
      bool recv_vec4_(const vvp_vector4_t&bit,
                      vvp_bit4_t&old_bit, vthread_t&threads);

      vvp_bit4_t bits_[4];

    private:
      edge_t edge_;
};

inline vvp_fun_edge::edge_t VVP_EDGE(vvp_bit4_t from, vvp_bit4_t to)
{
      return 1 << ((from << 2) | to);
}

extern const vvp_fun_edge::edge_t vvp_edge_edge;
extern const vvp_fun_edge::edge_t vvp_edge_posedge;
extern const vvp_fun_edge::edge_t vvp_edge_negedge;
extern const vvp_fun_edge::edge_t vvp_edge_none;

/*
 * Statically allocated vvp_fun_edge.
 */
class vvp_fun_edge_sa : public vvp_fun_edge {

    public:
      explicit vvp_fun_edge_sa(edge_t e);
      virtual ~vvp_fun_edge_sa() override;

      vthread_t add_waiting_thread(vthread_t thread) override;
      void add_multi_waiting_thread(vthread_t thread);

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;
      void recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t context) override;

    private:
      bool vif_has_waiters_(vvp_context_t) const override
            { return threads_ || !multi_threads_.empty(); }
      void vif_cancel_waiters_(vvp_context_t) override;
      friend bool vvp_cancel_multi_waiting_thread(vthread_t thread);
      void run_multi_waiting_threads_();
      vthread_t threads_;
      std::set<vthread_t>multi_threads_;
};

/*
 * Automatically allocated vvp_fun_edge.
 */
class vvp_fun_edge_aa : public vvp_fun_edge, public automatic_hooks_s {

    public:
      explicit vvp_fun_edge_aa(edge_t e);
      virtual ~vvp_fun_edge_aa() override;

      void alloc_instance(vvp_context_t context) override;
      void reset_instance(vvp_context_t context) override;
#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override;
#endif

      vthread_t add_waiting_thread(vthread_t thread) override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;
      // Silently ignore object values on automatic edge events (e.g. VIF
      // handle changes from compile-progress stubs hooked to events).
      void recv_object(vvp_net_ptr_t port, vvp_object_t val,
                       vvp_context_t context) override;

    private:
      bool vif_has_waiters_(vvp_context_t) const override;
      void vif_cancel_waiters_(vvp_context_t) override;
      vvp_context_t vif_context_(vvp_context_t) const override;
      bool vif_context_live_(vvp_context_t) const override;
      void vif_each_context_(
            const std::function<void(vvp_context_t)>&) const override;
      __vpiScope*context_scope_;
      unsigned context_idx_;
      scalar_event_history*history_;
};

/*
 * This is the base object for storing the last received values for a
 * vvp_fun_anyedge functor.
 */
class anyedge_value;

/*
 * The vvp_fun_anyedge functor checks to see if any value in an input
 * vector changes. Unlike the vvp_fun_edge, which watches for the LSB
 * of its inputs to change in a particular direction, the anyedge
 * functor looks at the entire input vector for any change.
 *
 * The anyedge is also different in that it can receive real
 * values. In this case, any detectable change in the real value leads
 * to an event trigger.
 */
class vvp_fun_anyedge : public vvp_net_fun_t, public waitable_hooks_s {

    public:
      waitable_hooks_s*as_waitable() override { return this; }
      explicit vvp_fun_anyedge(bool object_handle_change = false);
      virtual ~vvp_fun_anyedge() override;

    protected:
      anyedge_value*last_value_[4];
      bool object_handle_change_;
};

/*
 * Statically allocated vvp_fun_anyedge.
 */
class vvp_fun_anyedge_sa : public vvp_fun_anyedge {

    public:
      explicit vvp_fun_anyedge_sa(bool object_handle_change = false);
      virtual ~vvp_fun_anyedge_sa() override;

      vthread_t add_waiting_thread(vthread_t thread) override;
      void add_multi_waiting_thread(vthread_t thread);

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;
      void recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
			unsigned base, unsigned vwid, vvp_context_t context) override;

      void recv_real(vvp_net_ptr_t port, double bit,
                     vvp_context_t context) override;

      void recv_string(vvp_net_ptr_t port, const std::string&bit,
		       vvp_context_t context) override;
      void recv_object(vvp_net_ptr_t port, vvp_object_t bit,
		       vvp_context_t context) override;

    private:
      bool vif_has_waiters_(vvp_context_t) const override
            { return threads_ || !multi_threads_.empty(); }
      void vif_cancel_waiters_(vvp_context_t) override;
      friend bool vvp_cancel_multi_waiting_thread(vthread_t thread);
      void run_multi_waiting_threads_();
      vthread_t threads_;
      std::set<vthread_t>multi_threads_;
};

/*
 * Automatically allocated vvp_fun_anyedge.
 */
class vvp_fun_anyedge_aa : public vvp_fun_anyedge, public automatic_hooks_s {

    public:
      explicit vvp_fun_anyedge_aa(bool object_handle_change = false);
      virtual ~vvp_fun_anyedge_aa() override;

      void alloc_instance(vvp_context_t context) override;
      void reset_instance(vvp_context_t context) override;
#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override;
#endif

      vthread_t add_waiting_thread(vthread_t thread) override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;

      void recv_real(vvp_net_ptr_t port, double bit,
                     vvp_context_t context) override;

      void recv_string(vvp_net_ptr_t port, const std::string&bit,
		       vvp_context_t context) override;

      void recv_object(vvp_net_ptr_t port, vvp_object_t bit,
		       vvp_context_t context) override;

    private:
      bool vif_has_waiters_(vvp_context_t) const override;
      void vif_cancel_waiters_(vvp_context_t) override;
      vvp_context_t vif_context_(vvp_context_t) const override;
      bool vif_context_live_(vvp_context_t) const override;
      void vif_each_context_(
            const std::function<void(vvp_context_t)>&) const override;
      __vpiScope*context_scope_;
      unsigned context_idx_;
      scalar_event_history*history_;
};

/*
 * This functor triggers anytime any input is set, no matter what the
 * value. This is similar to a named event, but it has no handle. It
 * supports wide (more than 4) inputs, so needs a pointer to the base
 * net that is used for output.
 */
class vvp_fun_event_or : public vvp_net_fun_t, public waitable_hooks_s {

    public:
      waitable_hooks_s*as_waitable() override { return this; }
      explicit vvp_fun_event_or(vvp_net_t*base_net);
      ~vvp_fun_event_or() override;

    protected:
      vvp_net_t*base_net_;
};

/* Ordered named-event observer used by SystemVerilog wait_order. */
class vvp_fun_wait_order : public vvp_net_fun_t {
    public:
      struct dynamic_event_s {
	    vvp_named_event*event;
	    vvp_context_t context;
      };
      explicit vvp_fun_wait_order(unsigned nevents);
      ~vvp_fun_wait_order() override;
      vvp_net_t*&event_ref(unsigned idx) { return events_[idx]; }
      void set_dynamic_count(unsigned count) { dynamic_count_ = count; }
      unsigned dynamic_count() const { return dynamic_count_; }
      bool arm(vthread_t thread, vvp_code_t success, vvp_code_t failure,
	       vvp_code_t&immediate);
      bool arm_dynamic(vthread_t thread, vvp_code_t success,
		       vvp_code_t failure,
		       const std::vector<dynamic_event_s>&events,
		       vvp_code_t&immediate);
      void trigger(class vvp_named_event*source, vvp_context_t context);
      void cancel_context(vvp_context_t context);

    private:
      struct waiter_s {
	    vthread_t thread;
	    std::vector<vvp_named_event*> events;
	    std::vector<vvp_context_t> event_contexts;
	    std::vector<uint64_t> event_generations;
	    size_t next;
	    vvp_context_t context;
	    uint64_t context_generation;
	    vvp_code_t success;
	    vvp_code_t failure;
      };
      bool bind_sources_();
      void register_observers_();
      void unregister_observers_();
      static void cancel_waiter_(void*owner, vthread_t thread);

      std::vector<vvp_net_t*> events_;
      std::set<class vvp_named_event*> sources_;
      bool sources_bound_ = false;
      bool registered_ = false;
      unsigned dynamic_count_ = 0;
      std::vector<waiter_s> waiters_;
};

/*
 * Statically allocated vvp_fun_event_or.
 */
class vvp_fun_event_or_sa : public vvp_fun_event_or {

    public:
      explicit vvp_fun_event_or_sa(vvp_net_t*base_net);
      ~vvp_fun_event_or_sa() override;

      vthread_t add_waiting_thread(vthread_t thread) override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;

    private:
      bool vif_has_waiters_(vvp_context_t) const override
            { return threads_ != 0; }
      void vif_cancel_waiters_(vvp_context_t) override;
      vthread_t threads_;
};

/*
 * Automatically allocated vvp_fun_event_or.
 */
class vvp_fun_event_or_aa : public vvp_fun_event_or, public automatic_hooks_s {

    public:
      explicit vvp_fun_event_or_aa(vvp_net_t*base_net);
      ~vvp_fun_event_or_aa() override;

      void alloc_instance(vvp_context_t context) override;
      void reset_instance(vvp_context_t context) override;
#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override;
#endif

      vthread_t add_waiting_thread(vthread_t thread) override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;

    private:
      bool vif_has_waiters_(vvp_context_t) const override;
      void vif_cancel_waiters_(vvp_context_t) override;
      vvp_context_t vif_context_(vvp_context_t) const override;
      bool vif_context_live_(vvp_context_t) const override;
      void vif_each_context_(
            const std::function<void(vvp_context_t)>&) const override;
      __vpiScope*context_scope_;
      unsigned context_idx_;
};

/*
 * A named event is simpler than a vvp_fun_edge in that it triggers on
 * any input at all to port-0. The idea here is that behavioral code
 * can use a %set/v instruction to trigger the event.
 */
class vvp_named_event : public vvp_net_fun_t, public waitable_hooks_s {

    public:
      waitable_hooks_s*as_waitable() override { return this; }
      explicit vvp_named_event(class __vpiHandle*eh);
      ~vvp_named_event() override;

	// IEEE 1800-2017 15.5.3 triggered property: record each trigger
	// and report whether the event fired in the current time step.
      void note_triggered(void);
      virtual bool triggered_now(void) const;
	// Private source for assertion disable observers on this queue.
      vvp_net_t* triggered_observer_source();
      virtual void triggered_time_advance();
      virtual void collect_waiting_threads(std::vector<vthread_t>&threads) const = 0;
      void add_wait_order_observer(vvp_fun_wait_order*observer);
      void remove_wait_order_observer(vvp_fun_wait_order*observer);

    protected:
      void notify_wait_order_observers(vvp_context_t context);
      void cancel_wait_order_context(vvp_context_t context);
      void notify_triggered_observers();
      bool has_triggered_observer_source() const
      { return triggered_observer_source_ != nullptr; }
      class __vpiHandle*handle_;

    private:
      vvp_time64_t last_trigger_time_ = 0;
      bool ever_triggered_ = false;
      vvp_net_t*triggered_observer_source_ = nullptr;
      std::set<vvp_fun_wait_order*> wait_order_observers_;
};

/*
 * Statically allocated vvp_named_event.
 */
class vvp_named_event_sa : public vvp_named_event {

    public:
      explicit vvp_named_event_sa(class __vpiHandle*eh);
      ~vvp_named_event_sa() override;

      vthread_t add_waiting_thread(vthread_t thread) override;
      vthread_t add_triggered_change_waiter(vthread_t thread);
      void triggered_time_advance() override;
      bool triggered_now(void) const override;
      vvp_net_t* triggered_binding_source();

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void collect_waiting_threads(std::vector<vthread_t>&threads) const override;

	// IEEE 1800-2017/2023 15.5.5: this event variable's synchronization
	// queue is the queue owned by QUEUE_NET's event (its own net unless
	// assigned), or none after `= null'. SELF is this functor's net.
      static void assign(vvp_net_t*dst, vvp_net_t*src);
      vvp_net_t* queue(vvp_net_t*self) const
      { return detached_ ? nullptr : alias_ ? alias_ : self; }

    private:
	// Operations on the queue this functor owns, whichever event
	// variable currently names it.
      void deliver_(vvp_net_ptr_t port, const vvp_vector4_t&bit);
      vthread_t add_local_waiter_(vthread_t thread);
      static vvp_named_event_sa* queue_owner_(vvp_net_t*net);
      static class vvp_named_event_dyn* element_owner_(vvp_net_t*net);

      vthread_t threads_;
      vthread_t triggered_change_threads_;
      vthread_t triggered_parked_threads_ = 0;
      std::set<vvp_named_event_sa*> alias_watchers_;
      vvp_net_t*triggered_binding_source_ = nullptr;
      vvp_net_t*alias_ = nullptr;
      bool detached_ = false;
};

/* Notify triggered-property observers only when simulation time advances. */
extern void vvp_named_event_triggered_time_advance();

/*
 * Automatically allocated vvp_named_event.
 */
class vvp_named_event_aa : public vvp_named_event, public automatic_hooks_s {

    public:
      explicit vvp_named_event_aa(class __vpiHandle*eh);
      ~vvp_named_event_aa() override;

      void alloc_instance(vvp_context_t context) override;
      void reset_instance(vvp_context_t context) override;
#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override;
#endif

      vthread_t add_waiting_thread(vthread_t thread) override;
      vthread_t add_triggered_change_waiter(vthread_t thread);
      vvp_context_t capture_context(vvp_context_t candidate) const;
      bool add_waiting_thread_at_context(vthread_t thread,
						 vvp_context_t context,
						 vthread_t&next);
      bool triggered_now(void) const override;
      bool triggered_now_at_context(vvp_context_t context) const;
      void collect_waiting_threads(std::vector<vthread_t>&threads) const override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t context) override;

    private:
      __vpiScope*context_scope_;
      unsigned context_idx_;
      std::set<named_event_aa_state_s*> active_states_;
};

/* An event task formal carries the named event supplied by its caller.
 * Automatic named events also retain the activation that owns their state. */
class vvp_event_handle : public vvp_object {
    public:
      vvp_event_handle(vvp_net_t*net, vvp_context_t context);
      ~vvp_event_handle() override;
      vvp_net_t*net() const { return net_; }
      vvp_context_t context() const { return context_; }
      vvp_object*duplicate() const override;
      void shallow_copy(const vvp_object*that) override;
    private:
      vvp_net_t*net_;
      vvp_context_t context_;
};

/*
 * Per-instance dynamic named event (IEEE 1800-2017 15.5): the runtime
 * backing for a non-static class `event` property. Each class object
 * instance owns its own vvp_net_t whose functor is one of these, so a
 * trigger on one object's event wakes only that object's waiters. Class
 * events have no static VPI handle; named-event array elements may attach
 * one after indexed VPI access. It reuses the standard waitable_hooks_s
 * wait list and triggered_now() bookkeeping so @, ->, ->>, and .triggered
 * all work.
 */
class vvp_named_event_dyn : public vvp_named_event {

    public:
      vvp_named_event_dyn();
      ~vvp_named_event_dyn() override;

      vthread_t add_waiting_thread(vthread_t thread) override;

      void recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                     vvp_context_t) override;
      void collect_waiting_threads(std::vector<vthread_t>&threads) const override;
      void set_vpi_handle(class __vpiHandle*handle) { handle_ = handle; }

    private:
      vthread_t threads_;
};

/*
 * Named-event array element storage (IEEE 1800-2017 6.20). Maps a
 * compiler-assigned design-global slot (one per array element) to a
 * lazily-allocated vvp_net_t whose functor is a vvp_named_event_dyn, so
 * ->arr[i], @(arr[i]) and (eventually) arr[i].triggered all share the
 * normal named-event wait/trigger machinery. See vvp/event.cc.
 */
extern class vvp_net_t* event_array_slot_net(uint32_t slot);

/* Resolve one element of a named-event array. Static arrays use the flat
 * slot table; an AUTOMATIC array resolves per-activation element state
 * through the automatic context hooks (IEEE 1800-2017 6.21, 1800-2023
 * 6.20), so two overlapping activations never share an element's queue.
 * CANDIDATE is the caller's context (may be 0). Returns 0 when an
 * automatic array has no live owner activation. */
extern class vvp_net_t* event_array_element_net(vvp_context_t candidate,
					       uint32_t base, unsigned index);

/* The null event used when an event-array read has an invalid index. */
extern class vvp_net_t* event_array_null_net();

extern void compile_vif_proxy(char*label, char*valid_label, unsigned width,
                              char*root,
                              unsigned root_word, unsigned member,
                              unsigned word, unsigned path_count, long*path);
extern void compile_event_valid(char*event_label, char*valid_label);

#endif /* IVL_event_H */
