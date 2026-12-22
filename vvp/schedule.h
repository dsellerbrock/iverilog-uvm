#ifndef IVL_schedule_H
#define IVL_schedule_H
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

# include  "vthread.h"
# include  "vvp_net.h"
# include  "array.h"
# include  <vector>

/*
 * This causes a thread to be scheduled for execution. The schedule
 * puts the event into the event queue after any existing events for a
 * given time step. The delay is a relative time.
 *
 * If the delay is zero, the push_flag can be used to force the event
 * to the front of the queue. %fork uses this to get the thread
 * execution ahead of non-blocking assignments.
 */
extern void schedule_vthread(vthread_t thr, vvp_time64_t delay,
			     bool push_flag =false);
extern void schedule_vthread_reactive_front(vthread_t thr);
extern void schedule_vthread_observed(vthread_t thr);
extern void schedule_vthread_observed_disable(vthread_t thr, uint64_t order);
extern void schedule_vthread_at_end_of_simtime(vthread_t thr);

extern void schedule_inactive(vthread_t thr);

extern void schedule_init_vthread(vthread_t thr);

extern void schedule_sva_finish_vthread(vthread_t thr);
extern void schedule_final_vthread(vthread_t thr);

/* Reserve statement execution order for an NBA waiting on an event.
 * A zero order passed to an assignment helper reserves it at enqueue time. */
extern uint64_t schedule_nba_order();

/*
 * Create an assignment event. The val passed here will be assigned to
 * the specified input when the delay times out. This is scheduled
 * like a non-blocking assignment. This is in fact mostly used to
 * implement the non-blocking assignment.
 */
/*
 * Schedule an NBA-region store to a class-object / virtual-interface
 * property. The receiver handle and value are captured at schedule time
 * (IEEE 1800-2017 10.4.2); the store applies in the NBA region after
 * <delay> ticks. A nil receiver is a no-op.
 */
extern void schedule_assign_prop_vec4(const vvp_object_t&obj, unsigned pid,
				      const vvp_vector4_t&val,
				      const vvp_object_t&root_obj,
				      vvp_time64_t delay, bool reactive,
				      uint64_t order = 0);
extern void schedule_assign_prop_vec4_bits(const vvp_object_t&obj, unsigned pid,
					   uint64_t bitoff,
					   const vvp_vector4_t&val,
					   const vvp_object_t&root_obj,
					   vvp_time64_t delay,
					   bool reactive,
					   bool signed_offset = false,
					   size_t elem = 0,
					   uint64_t order = 0);

extern void schedule_assign_vector(vvp_net_ptr_t ptr,
				   unsigned base, unsigned vwid,
				   const vvp_vector4_t&val,
				   vvp_time64_t  delay,
				   bool reactive =false, uint64_t order = 0,
				   vvp_context_t context = 0);

extern void schedule_assign_real_handle(class __vpiHandle*handle, double val,
                                        vvp_time64_t delay, bool reactive,
                                        uint64_t order = 0);

extern void schedule_assign_array_word(vvp_array_t mem,
				       unsigned word_address,
				       unsigned off,
				       const vvp_vector4_t&val,
				       vvp_time64_t delay,
				       bool reactive =false, uint64_t order = 0);

extern void schedule_assign_array_word(vvp_array_t mem,
				       unsigned word_address,
				       double val,
				       vvp_time64_t delay,
				       bool reactive =false, uint64_t order = 0);

/*
 * Create an event to force the output of a net.
 */
extern void schedule_force_vector(vvp_net_t*net,
				  unsigned base, unsigned vwid,
				  const vvp_vector4_t&val,
				  vvp_time64_t delay);

/*
 * Create an event to propagate the output of a net.
 */
extern void schedule_propagate_vector(vvp_net_t*ptr,
				      vvp_time64_t delay,
				      const vvp_vector4_t&val);

/*
 * Create an event to propagate the output of an event.
 */
extern void schedule_propagate_event(vvp_net_t*ptr,
				     vvp_time64_t delay);

/*
 * This is very similar to schedule_assign_vector, but generates an
 * event in the active queue. It is used at link time to assign a
 * constant value (i.e. C4<...>) to the input of a functor. This
 * creates an event in the active queue.
 */
extern void schedule_set_vector(vvp_net_ptr_t ptr, const vvp_vector4_t&val);
extern void schedule_set_vector(vvp_net_ptr_t ptr, const vvp_vector8_t&val);
extern void schedule_set_vector(vvp_net_ptr_t ptr, double val);
/* Deliver the net's current value to its fanout at time 0. */
extern void schedule_set_current_vector(vvp_net_t*net);

/*
 * Create a T0 event for always_comb/latch processes. This is the first
 * event in the first inactive region.
 */
extern void schedule_t0_trigger(vvp_net_ptr_t ptr);

/*
 * The schedule_init_vector function assigns an initial value to a
 * functor. The assignment is put into a pre-simulation queue that is
 * run before the rest of the simulation runs. This is used to assign
 * initial values to variables and have them propagate through the
 * net. Doing the init before the rest of the scheduler starts
 * prevents threads being triggered by the initialization of the
 * variable, but still allows the initial value to be driven
 * (propagated as events) through the rest of the net.
 */
extern void schedule_init_vector(vvp_net_ptr_t ptr, const vvp_vector4_t&val);
extern void schedule_init_vector(vvp_net_ptr_t ptr, const vvp_vector8_t&val);
extern void schedule_init_vector(vvp_net_ptr_t ptr, double val);
/*
 * The schedule_init_propagate function is similar to the above but
 * propagates an initial value from a net output (i.e. without passing
 * through the net functor).
 */
extern void schedule_init_propagate(vvp_net_t*net, vvp_vector4_t val);
extern void schedule_init_propagate(vvp_net_t*net, const vvp_vector8_t&val);
extern void schedule_init_propagate(vvp_net_t*net, double val);
extern void schedule_init_propagate(vvp_net_t*net, const std::string&val);
extern void schedule_init_propagate(vvp_net_t*net, const vvp_object_t&val);

/*
 * Create a generic event. This supports scheduled events that are not
 * any of the specific types above. The vvp_get_event_t points to a
 * function to be executed when the scheduler gets to the event. It is
 * up to the user to allocate/free the vvp_get_event_s object. The
 * object is never referenced by the scheduler after the run method is
 * called.
 *
 * The sync_flag is true if this is intended to be a sync event. These
 * are placed in the stratified event queue after nb assigns. If the
 * ro_flag is true as well, then it is a Read-only sync event, with
 * all that means.
 *
 * If the sync_flag is false, then the event is ACTIVE, and the
 * ro_flag is ignored.
 */

typedef struct vvp_gen_event_s *vvp_gen_event_t;

extern void schedule_generic(vvp_gen_event_t obj, vvp_time64_t delay,
			     bool sync_flag, bool ro_flag =true,
			     bool delete_obj_when_done =false);

/* Queue an owned simulator-only capture in the current read-only region. */
extern void schedule_postponed_capture(vvp_gen_event_t obj);
/* Wake expression observers when a stored global tick becomes eligible. */
extern void global_past_time_advance();

/* Queue passive work after every final procedure has completed. This is the
 * end-of-simulation Postponed drain used by final-deferred assertions that are
 * evaluated from inside a final procedure. */
extern void schedule_post_final(vvp_gen_event_t obj);
extern bool schedule_in_final_phase(void);

/* Create a functor output event. This is placed in the pre-simulation
 * event queue if the scheduler is still processing pre-simulation
 * events, otherwise it is placed in the stratified event queue as an
 * ACTIVE event with a delay of 0. It is up to the user to allocate/free
 * the vvp_get_event_s object. The object is never referenced by the
 * scheduler after the run method is called.
*/
extern void schedule_functor(vvp_gen_event_t obj);

/* Queue one time-zero ACTIVE delivery of a functor run method. Unlike
 * schedule_functor(), an event queued before the simulation starts (while
 * loading the design or in a cbEndOfCompile callback) is placed on the
 * time-zero ACTIVE queue and runs there — after the cbStartOfSimulation
 * callbacks — instead of on the pre-simulation initialization list.
 * (IEEE 1800-2017/2023 4.9.1 time-zero Active preload staging.) */
extern void schedule_active_event(vvp_gen_event_t obj);

/*
 * Coalesce derived-net delivery at the end of the current Active iteration,
 * before Inactive (#0) and NBA work. This is an internal simulator phase,
 * not an additional IEEE event region.
 */
extern void schedule_at_active_sync(vvp_gen_event_t obj);

/* True after all pre-simulation initialization events have drained. */
extern bool schedule_simulation_started(void);

/* Static initialization and start-of-simulation callbacks precede
 * time-zero evaluation in the scheduler. */
extern bool schedule_in_startup(void);
/* True only while an NBA or Re-NBA update event is executing. */
extern bool schedule_in_nba_update_region(void);

extern void schedule_at_start_of_simtime(vvp_gen_event_t obj, vvp_time64_t delay);
extern void schedule_at_end_of_simtime(vvp_gen_event_t obj, vvp_time64_t delay);

/* Schedule an event into the Preponed (sampling, slot entry) or
 * Observed (concurrent-assertion evaluation, after NBA) region — the
 * IEEE 1800-2017 4.4.2 foundation for the SVA and clocking engines. */
extern void schedule_at_preponed(vvp_gen_event_t obj, vvp_time64_t delay);
extern void schedule_at_observed(vvp_gen_event_t obj, vvp_time64_t delay);
extern void schedule_at_observed_front(vvp_gen_event_t obj);

/* Pre-NBA callback point (cbNBASynch, IEEE 1800-2017/2023 38.36.2):
 * immediately before the slot's nonblocking assignments are processed. */
extern void schedule_at_nba_sync(vvp_gen_event_t obj, vvp_time64_t delay);

/* Reactive region (4.4.2.5): assertion action blocks run here, one
 * region after the Observed region their verdict is computed in. */
extern void schedule_at_reactive(vvp_gen_event_t obj, vvp_time64_t delay);

/* False once the run loop can no longer reach the Reactive region of a
 * time slot (final blocks, post-simulation callbacks, and the read-only
 * Postponed region).  A Reactive deferral runs inline instead of being
 * dropped when this is false. */
extern bool schedule_regions_live(void);

/* Use this is schedule thread deletion (after rosync). */
extern void schedule_del_thr(vthread_t thr);

struct vvp_gen_event_s
{
      virtual ~vvp_gen_event_s() =0;
      virtual void run_run() =0;
      virtual void single_step_display(void);
};

/*
 * This runs the simulator. It runs until all the functors run out or
 * the simulation is otherwise finished.
 */
extern void schedule_simulate(void);

/*
 * Get the current absolute simulation time. This is not used
 * internally by the scheduler (which uses time differences instead)
 * but is used for printouts and stuff.
 */
extern vvp_time64_t schedule_simtime(void);
extern bool schedule_in_start_of_simtime(void);
/* True while the cbStartOfSimulation callbacks of time zero run
   (before the first Active-region delivery). */
extern bool schedule_in_start_of_sim_callbacks(void);
/* True while the design loads and the pre-simulation initialization
   events run. A time-zero continuous-assignment driver that stages its
   preload delivery must stay staged through this window and the
   cbStartOfSimulation callbacks, delivering only in the time-zero
   Active region (IEEE 1800-2017/2023 4.9.1). */
extern bool schedule_time_zero_preload_window(void);

/* Return pending time slots in increasing absolute simulation time. */
extern void schedule_get_time_queue(std::vector<vvp_time64_t>& times);

/*
 * Indicate that the simulator is running the rosync callbacks. This is
 * used to prevent the callbacks from performing any write operations
 * in the current simulation time slot.
 */
extern bool schedule_at_rosync(void);

/*
 * This function is the equivalent of the $finish system task. It
 * tells the simulator that simulation is done, the current thread
 * should be stopped, all remaining events abandoned and the
 * schedule_simulate() function will return.
 *
 * The schedule_finished() function will return true if the
 * schedule_finish() function has been called.
 */
extern void schedule_finish(int rc);
extern void schedule_stop(int rc);
extern void schedule_single_step(int flag);
extern bool schedule_finished(void);
extern bool schedule_stopped(void);

/*
 * The scheduler calls this function to process stop events. When this
 * function returns, the simulation resumes.
 */
extern void stop_handler(int rc);

/*
 * These are event counters for the sake of performance measurements.
 */
extern unsigned long count_assign_events;
extern unsigned long count_gen_events;
extern unsigned long count_prop_events;
extern unsigned long count_thread_events;
extern unsigned long count_event_pool;

// Trigger the simulation callbacks.
extern void vpiEndOfCompile(void);
extern void vpiStartOfSim(void);
extern void vpiPostsim(void);
extern void vpiNextSimTime(void);

#endif /* IVL_schedule_H */
