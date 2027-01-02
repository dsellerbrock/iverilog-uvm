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

# include  "event.h"
# include  "array.h"
# include  "scalar_event_history.h"
# include  "compile.h"
# include  "vthread.h"
# include  "vvp_net_sig.h"
# include  "schedule.h"
# include  "vpi_priv.h"
# include  "vvp_cobject.h"
# include  "vvp_cleanup.h"
# include  "vvp_vinterface.h"
# include  "config.h"
# include  <algorithm>
# include  <cstring>
# include  <cassert>
# include  <cstdlib>
# include  <cstdint>
# include  <map>
# include  <set>
# include  <vector>
# include  <functional>
# include  <iterator>

# include <iostream>
# include <memory>

namespace {
typedef std::pair<void*,vvp_context_t> event_work_key_t;
typedef std::pair<event_work_key_t,unsigned> event_sink_key_t;
struct event_source_transaction_s {
      std::map<event_work_key_t,std::function<void()> > comb;
      std::map<event_work_key_t,std::function<void()> > valid;
      std::map<event_sink_key_t,std::function<void()> > edge;
      std::vector<std::vector<std::function<void()> > > replay;
      std::vector<std::function<void()> > ingress;
};
static unsigned event_source_depth_ = 0;
static bool event_source_flushing_ = false;
static bool event_cone_dispatch_ = false;
static bool event_callback_capture_ = false;
static bool event_callback_replay_ = false;
static size_t event_callback_source_replay_start_ = 0;
static event_source_transaction_s event_source_transaction_;
struct event_source_saved_s {
      unsigned depth;
      bool flushing;
      bool cone_dispatch;
      bool callback_capture;
      bool callback_replay;
      size_t callback_source_replay_start;
      event_source_transaction_s transaction;
};
static std::vector<event_source_saved_s> event_source_saved_;
static std::map<event_work_key_t,std::function<void()> > nba_pending_comb_;
static bool nba_comb_flush_scheduled_ = false;

static void flush_event_source_transaction_()
{
      if (event_source_flushing_)
            return;
        // Nothing queued: the loop below would find nothing to run.
      if (event_source_transaction_.comb.empty()
          && event_source_transaction_.valid.empty()
          && event_source_transaction_.edge.empty()
          && event_source_transaction_.replay.empty())
            return;
      event_source_flushing_ = true;
      for (;;) {
            while (!event_source_transaction_.comb.empty()) {
                  std::map<event_work_key_t,std::function<void()> > work;
                  work.swap(event_source_transaction_.comb);
                  event_cone_dispatch_ = true;
                  for (auto&item : work)
                        item.second();
                  event_cone_dispatch_ = false;
            }
            std::map<event_work_key_t,std::function<void()> > valid;
            valid.swap(event_source_transaction_.valid);
            for (auto&item : valid)
                  item.second();
            std::map<event_sink_key_t,std::function<void()> > edge;
            edge.swap(event_source_transaction_.edge);
            for (auto&item : edge)
                  item.second();

            if (event_source_transaction_.replay.empty())
                  break;
            std::vector<std::function<void()> > replay =
                  std::move(event_source_transaction_.replay.front());
            event_source_transaction_.replay.erase(
                  event_source_transaction_.replay.begin());
            event_callback_replay_ = true;
            for (auto&item : replay)
                  item();
            event_callback_replay_ = false;
      }
      event_source_flushing_ = false;
}

struct nba_comb_flush_s : vvp_gen_event_s {
      void run_run() override
      {
            nba_comb_flush_scheduled_ = false;
            assert(event_source_depth_ == 0);
            assert(!event_source_flushing_);
            assert(event_source_transaction_.comb.empty());
            event_source_transaction_.comb.swap(nba_pending_comb_);
            flush_event_source_transaction_();
      }
};
static nba_comb_flush_s nba_comb_flush_;

static void defer_nba_comb_()
{
      for (auto&item : event_source_transaction_.comb)
            nba_pending_comb_[item.first] = std::move(item.second);
      event_source_transaction_.comb.clear();
      if (!nba_comb_flush_scheduled_) {
            nba_comb_flush_scheduled_ = true;
            schedule_at_active_sync(&nba_comb_flush_);
      }
}
}

void vvp_event_source_begin()
{
      if (!event_source_depth_ && event_callback_capture_
          && !event_callback_replay_)
            event_callback_source_replay_start_ =
                  event_source_transaction_.replay.size();
      event_source_depth_ += 1;
}
void vvp_event_source_end()
{
      assert(event_source_depth_);
      if (--event_source_depth_ != 0)
            return;
      if (event_callback_capture_ && !event_callback_replay_) {
            if (!event_source_transaction_.ingress.empty()) {
                  event_source_transaction_.replay.insert(
                        event_source_transaction_.replay.begin()
                              + event_callback_source_replay_start_,
                        std::move(event_source_transaction_.ingress));
                  event_source_transaction_.ingress.clear();
            }
      } else {
            if (schedule_in_nba_update_region()
                && !event_source_transaction_.comb.empty())
                  defer_nba_comb_();
            flush_event_source_transaction_();
      }
}
void vvp_event_callback_begin()
{
      event_source_saved_s saved;
      saved.depth = event_source_depth_;
      saved.flushing = event_source_flushing_;
      saved.cone_dispatch = event_cone_dispatch_;
      saved.callback_capture = event_callback_capture_;
      saved.callback_replay = event_callback_replay_;
      saved.callback_source_replay_start =
            event_callback_source_replay_start_;
      saved.transaction = std::move(event_source_transaction_);
      event_source_saved_.push_back(std::move(saved));
      event_source_depth_ = 0;
      event_source_flushing_ = false;
      event_cone_dispatch_ = false;
      event_callback_capture_ =
            event_source_saved_.back().depth != 0
            || event_source_saved_.back().flushing;
      event_callback_replay_ = false;
      event_callback_source_replay_start_ = 0;
      event_source_transaction_ = event_source_transaction_s();
}
void vvp_event_callback_end()
{
      if (event_source_depth_ || (!event_callback_capture_
                                  && (!event_source_transaction_.comb.empty()
                                      || !event_source_transaction_.valid.empty()
                                      || !event_source_transaction_.edge.empty())))
            flush_event_source_transaction_();
      assert(!event_source_saved_.empty());
      std::vector<std::vector<std::function<void()> > > replay =
            std::move(event_source_transaction_.replay);
      event_source_saved_s saved = std::move(event_source_saved_.back());
      event_source_saved_.pop_back();
      event_source_depth_ = saved.depth;
      event_source_flushing_ = saved.flushing;
      event_cone_dispatch_ = saved.cone_dispatch;
      event_callback_capture_ = saved.callback_capture;
      event_callback_replay_ = saved.callback_replay;
      event_callback_source_replay_start_ =
            saved.callback_source_replay_start;
      event_source_transaction_ = std::move(saved.transaction);
      event_source_transaction_.replay.insert(
            event_source_transaction_.replay.end(),
            std::make_move_iterator(replay.begin()),
            std::make_move_iterator(replay.end()));
}
bool vvp_event_defer_callback_cone(const std::function<void()>&work)
{
      if (!event_callback_capture_ || event_callback_replay_)
            return false;
      event_source_transaction_.ingress.push_back(work);
      return true;
}
void vvp_event_enqueue_comb(void*key, vvp_context_t context,
                            const std::function<void()>&work)
{
      if (!event_source_depth_ && !event_source_flushing_) {
            work();
            return;
      }
      if (context) {
            uint64_t generation = vthread_context_generation(context);
            if (!generation)
                  return;
            event_source_transaction_.comb[event_work_key_t(key, context)] =
                  [context, generation, work]() {
                        if (vthread_context_generation(context) == generation)
                              work();
                  };
      } else {
            event_source_transaction_.comb[event_work_key_t(key, context)] = work;
      }
}
void vvp_event_enqueue_valid(void*key, vvp_context_t context,
                             const std::function<void()>&work)
{
      if (!event_cone_dispatch_) work();
      else event_source_transaction_.valid[event_work_key_t(key, context)] = work;
}
void vvp_event_enqueue_edge(void*key, vvp_context_t context, unsigned port,
                            const std::function<void()>&work)
{
      if (!event_cone_dispatch_) work();
      else event_source_transaction_.edge[
            event_sink_key_t(event_work_key_t(key, context), port)] = work;
}
bool vvp_event_cone_dispatch_active() { return event_cone_dispatch_; }

static bool event_trace_enabled_()
{
      static int enabled = -1;
      if (enabled < 0) {
            const char*env = getenv("IVL_EVENT_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      return enabled != 0;
}

/* Commercial event simulators commonly optimize side-effect-free
   combinational procedures as a fixed-point network, while still preserving
   ordinary procedural event/VPI semantics. Model that distinction narrowly:
   during one statically proven pure always_comb evaluation, keep other pure
   combinational waiters armed until every changed sensitivity leaf has its
   final value. Ordinary waiters, event-controlled assignments, signal
   storage, and VPI callbacks are untouched.

   Event-or cascades carry no value of their own. A synchronous token around
   the originating anyedge delivery therefore follows the cascade and records
   which leaf caused each retained waiter head to trigger. */
struct pure_comb_change_s {
      vvp_vector4_t initial;
      vvp_vector4_t final;
};

static vthread_t pure_comb_source_ = 0;
static const void*pure_comb_origin_ = 0;
static std::map<const void*, pure_comb_change_s> pure_comb_changes_;
static std::map<vthread_t*, std::set<const void*> > pure_comb_wait_heads_;
static std::vector<vthread_t*> pure_comb_wait_order_;

static void pure_comb_clear_(bool wake_waiters)
{
      /* Clear the source before scheduling: a woken process must begin a new
	 transaction, never inherit the interrupted source's journal. */
      pure_comb_source_ = 0;
      pure_comb_origin_ = 0;
      if (wake_waiters && !schedule_finished())
	    for (std::vector<vthread_t*>::const_iterator head =
		       pure_comb_wait_order_.begin();
		 head != pure_comb_wait_order_.end(); ++head)
		  if (*head && **head)
			vthread_schedule_pure_comb_waiters(**head);
      pure_comb_wait_order_.clear();
      pure_comb_wait_heads_.clear();
      pure_comb_changes_.clear();
}

void vvp_pure_comb_evaluation_begin(vthread_t source)
{
      assert(source);
      assert(pure_comb_source_ == 0);
      assert(pure_comb_origin_ == 0);
      assert(pure_comb_changes_.empty());
      assert(pure_comb_wait_heads_.empty());
      assert(pure_comb_wait_order_.empty());
      pure_comb_source_ = source;
}

static void pure_comb_commit_()
{
      /* Scheduling does not execute a waiter synchronously. Clear the active
	 source first so the next process starts a distinct transaction. */
      pure_comb_source_ = 0;
      pure_comb_origin_ = 0;

      for (std::vector<vthread_t*>::const_iterator ordered_head =
		 pure_comb_wait_order_.begin();
	   ordered_head != pure_comb_wait_order_.end(); ++ordered_head) {
	    std::map<vthread_t*, std::set<const void*> >::const_iterator head =
		  pure_comb_wait_heads_.find(*ordered_head);
	    assert(head != pure_comb_wait_heads_.end());
	    bool final_change = false;
	    for (std::set<const void*>::const_iterator origin = head->second.begin();
		 origin != head->second.end(); ++origin) {
		  std::map<const void*, pure_comb_change_s>::const_iterator change =
			pure_comb_changes_.find(*origin);
		  assert(change != pure_comb_changes_.end());
		  if (!change->second.initial.eeq(change->second.final)) {
			final_change = true;
			break;
		  }
	    }
	    if (final_change && head->first)
		  vthread_schedule_pure_comb_waiters(*head->first);
      }

      pure_comb_wait_order_.clear();
      pure_comb_wait_heads_.clear();
      pure_comb_changes_.clear();
}

void vvp_pure_comb_evaluation_end(vthread_t source)
{
      /* A synchronous VPI finish/disable can close the transaction before
	 control reaches the compiler-emitted end marker. */
      if (!pure_comb_source_) {
	    assert(pure_comb_origin_ == 0);
	    assert(pure_comb_changes_.empty());
	    assert(pure_comb_wait_heads_.empty());
	    assert(pure_comb_wait_order_.empty());
	    return;
      }
      assert(source && pure_comb_source_ == source);
      assert(pure_comb_origin_ == 0);
      pure_comb_commit_();
}

void vvp_pure_comb_evaluation_abort(vthread_t source)
{
      if (pure_comb_source_ != source)
	    return;
      pure_comb_clear_(true);
}

void vvp_pure_comb_evaluation_finish(void)
{
      if (!pure_comb_source_)
	    return;

      /* vpiFinish may be called synchronously from a value-change callback,
	 while pure_comb_origin_ still names the transition whose delivery is on
	 the C++ stack. The values already recorded in the journal are the final
	 observable values at the finish boundary. Commit their net changes and
	 release the corresponding pre-finish waiters before the scheduler closes;
	 the transition guard restores a null origin when that callback unwinds. */
      pure_comb_commit_();
}

bool vvp_pure_comb_evaluation_active(vthread_t source)
{
      return source && pure_comb_source_ == source;
}

void vvp_pure_comb_evaluation_discard(void)
{
      if (!pure_comb_source_)
	    return;
      pure_comb_clear_(false);
}

class pure_comb_transition_guard_s {
    public:
      pure_comb_transition_guard_s(const void*origin,
				   const vvp_vector4_t&before,
				   const vvp_vector4_t&after)
	    : active_(pure_comb_source_ != 0), saved_(pure_comb_origin_)
      {
	    if (!active_)
		  return;
	    assert(origin);
	    std::map<const void*, pure_comb_change_s>::iterator found =
		  pure_comb_changes_.find(origin);
	    if (found == pure_comb_changes_.end()) {
		  pure_comb_change_s change;
		  change.initial = before;
		  change.final = after;
		  pure_comb_changes_[origin] = change;
	    } else {
		  found->second.final = after;
	    }
	    pure_comb_origin_ = origin;
      }

      ~pure_comb_transition_guard_s()
      {
	    if (active_)
		  pure_comb_origin_ = pure_comb_source_ ? saved_ : 0;
      }

    private:
      bool active_;
      const void*saved_;
};

static vvp_context_t recover_automatic_event_context_(vvp_context_t context,
                                                      __vpiScope*scope,
                                                      const char*where)
{
      static bool warned_missing = false;
      static bool warned_scoped = false;

      if (!scope)
            return context;

      vvp_context_t resolved = vthread_recover_context_for_scope(context, scope);
      if (!context && resolved)
            ctx_stats_bump("recv-ev.missing-recovered");
      else if (context && resolved && context != resolved)
            ctx_stats_bump("recv-ev.mismatch-repaired");
      if (auto_ctx_warn_enabled()) {
            if (!warned_missing && !context && resolved) {
                  fprintf(stderr,
                          "Warning: recovered missing automatic event context during %s"
                          " (further similar warnings suppressed)\n",
                          where ? where : "<unknown>");
                  warned_missing = true;
            }
            if (!warned_scoped && context && resolved && context != resolved) {
                  fprintf(stderr,
                          "Warning: repaired automatic event context scope mismatch during %s"
                          " (further similar warnings suppressed)\n",
                          where ? where : "<unknown>");
                  warned_scoped = true;
            }
      }
      return resolved;
}

void waitable_hooks_s::add_event_bridge(vvp_net_t*target,
					vvp_code_t recipe,
					__vpiScope*scope)
{
      for (event_bridge_s*cur : event_bridges_)
            if (cur->target == target && cur->recipe == recipe
		&& cur->scope == scope)
                  return;
      event_bridges_.push_back(new event_bridge_s(target, recipe, scope));
}

void waitable_hooks_s::run_waiting_threads_(vthread_t&threads)
{
      vvp_run_event_bridges(this);

	// Run the non-blocking event controls.
      last = &event_ctls;
      for (evctl*cur = event_ctls; cur != 0;) {
            cur->link = last;
            bool fired = true;
            if (cur->recipe_state)
                  fired = vvp_evctl_recipe_fire(cur->recipe_state);
	    if (fired && cur->dec_and_run()) {
		  evctl*nxt = cur->next;
		  *last = nxt;
		  if (this->last == &cur->next)
			this->last = last;
		  delete cur;
		  cur = nxt;
		  if (cur)
			cur->link = last;
	    } else {
		  last = &(cur->next);
		  cur = cur->next;
	    }
	      }

	/* A transition token exists only while a proven-pure combinational
	   source is synchronously propagating one sensitivity-leaf change.
	   Wake ordinary observers now, retain pure combinational consumers,
	   and let the source evaluation's end decide whether their inputs have
	   a net final change. */
      if (pure_comb_source_ && pure_comb_origin_) {
	    if (vthread_schedule_non_pure_comb_waiters(threads)) {
		  std::map<vthread_t*, std::set<const void*> >::iterator found =
			pure_comb_wait_heads_.find(&threads);
		  if (found == pure_comb_wait_heads_.end()) {
			pure_comb_wait_order_.push_back(&threads);
			found = pure_comb_wait_heads_
			      .insert(std::make_pair(
				    &threads, std::set<const void*>())).first;
		  }
		  found->second.insert(pure_comb_origin_);
	    }
	    return;
      }

	/* Before $finish, wake the whole list. During the finishing slot,
	   wake only processes whose event control was armed before $finish;
	   a process that completes and re-arms after $finish remains parked.
	   This drains already-scheduled work without allowing it to respawn. */
      vthread_schedule_event_waiters(threads);
}

static void vif_null_event_error_()
{
      fprintf(stderr, "runtime error: event expression attempted to use a null virtual interface\n");
      vpip_set_return_value(1);
      if (!schedule_finished())
            schedule_finish(0);
}

void waitable_hooks_s::attach_vif_validity()
{
      has_vif_validity_ = true;
}

void waitable_hooks_s::recv_vif_validity(const vvp_vector4_t&value,
                                         vvp_context_t context)
{
      if (context && !vif_context_live_(context))
            return;
      bool valid = value.size() && value.value(0) == BIT4_1;
      vvp_context_t raw_context = context;
      context = vif_context_(context);
      if (!raw_context && !context) {
            has_default_vif_validity_ = true;
            default_vif_validity_ = valid;
            bool cancelled = false;
            vif_each_context_([this, valid, &cancelled](vvp_context_t item) {
                  vif_validity_[item] = valid;
                  if (!valid && vif_has_waiters_(item)) {
                        vif_cancel_waiters_(item);
                        cancelled = true;
                  }
            });
            if (cancelled)
                  vif_null_event_error_();
            return;
      }
      vif_validity_[context] = valid;
      if (!valid && vif_has_waiters_(context)) {
            vif_cancel_waiters_(context);
            vif_null_event_error_();
      }
}

bool waitable_hooks_s::validate_vif_arm_(vvp_context_t context)
{
      if (!has_vif_validity_)
            return true;
      context = vif_context_(context);
      std::map<vvp_context_t,bool>::const_iterator found =
            vif_validity_.find(context);
      if (found != vif_validity_.end() && found->second)
            return true;
      if (found == vif_validity_.end()
          && has_default_vif_validity_ && default_vif_validity_)
            return true;
      vif_null_event_error_();
      return false;
}

void waitable_hooks_s::clear_vif_validity_(vvp_context_t context)
{
      vif_validity_.erase(vif_context_(context));
}

evctl_recipe_state_s::~evctl_recipe_state_s()
{
      vvp_evctl_recipe_cleanup(this);
}

evctl::evctl(unsigned long ecount, bool reactive)
: next(0), link(0), hooks(0), recipe_state(0), reactive_(reactive),
  order_(schedule_nba_order()), ecount_(ecount)
{ }

evctl::~evctl()
{
      delete recipe_state;
      recipe_state = 0;
}

void evctl::unlink_from_hooks()
{
      if (!link)
            return;
      evctl**slot = link;
      *slot = next;
      if (next)
            next->link = slot;
      if (hooks && hooks->last == &next)
            hooks->last = slot;
      link = 0;
      hooks = 0;
}

bool evctl::dec_and_run()
{
      assert(ecount_ != 0);

      ecount_ -= 1;
      if (ecount_ == 0) run_run();

      return ecount_ == 0;
}

evctl_real::evctl_real(__vpiHandle*handle, double value,
                       unsigned long ecount, bool reactive)
:evctl(ecount, reactive)
{
      handle_ = handle;
      value_ = value;
}

void evctl_real::run_run()
{
      schedule_assign_real_handle(handle_, value_, 0, reactive_, order_);
}

void schedule_evctl(__vpiHandle*handle, double value,
                    vvp_net_t*event, unsigned long ecount, bool reactive)
{
	// Get the functor we are going to wait on.
      waitable_hooks_s*ep = (event->fun ? event->fun->as_waitable() : 0);
      assert(ep);
	// Now add this call to the end of the event list.
      evctl*cur = new evctl_real(handle, value, ecount, reactive);
      vvp_evctl_prepare(cur);
      cur->link = ep->last;
      cur->hooks = ep;
      *(ep->last) = cur;
      ep->last = &(cur->next);
}

evctl_vector::evctl_vector(vvp_net_ptr_t ptr, const vvp_vector4_t&value,
                           unsigned off, unsigned wid, unsigned long ecount,
                           bool reactive)
:evctl(ecount, reactive), ptr_(ptr), value_(value)
{
      off_ = off;
      wid_ = wid;
}

void evctl_vector::run_run()
{
      schedule_assign_vector(ptr_, off_, wid_, value_, 0, reactive_, order_);
}

void schedule_evctl(vvp_net_ptr_t ptr, const vvp_vector4_t&value,
                    unsigned offset, unsigned wid,
                    vvp_net_t*event, unsigned long ecount, bool reactive)
{
	// Get the functor we are going to wait on.
      waitable_hooks_s*ep = (event->fun ? event->fun->as_waitable() : 0);
      assert(ep);
	// Now add this call to the end of the event list.
      evctl*cur = new evctl_vector(ptr, value, offset, wid, ecount, reactive);
      vvp_evctl_prepare(cur);
      cur->link = ep->last;
      cur->hooks = ep;
      *(ep->last) = cur;
      ep->last = &(cur->next);
}

evctl_array::evctl_array(vvp_array_t memory, unsigned index,
                         const vvp_vector4_t&value, unsigned off,
                         unsigned long ecount, bool reactive)
:evctl(ecount, reactive), value_(value)
{
      mem_ = memory;
      idx_ = index;
      off_ = off;
}

void evctl_array::run_run()
{
      schedule_assign_array_word(mem_, idx_, off_, value_, 0, reactive_, order_);
}

void schedule_evctl(vvp_array_t memory, unsigned index,
                    const vvp_vector4_t&value, unsigned offset,
                    vvp_net_t*event, unsigned long ecount, bool reactive)
{
	// Get the functor we are going to wait on.
      waitable_hooks_s*ep = (event->fun ? event->fun->as_waitable() : 0);
      assert(ep);
	// Now add this call to the end of the event list.
      evctl*cur = new evctl_array(memory, index, value, offset, ecount, reactive);
      vvp_evctl_prepare(cur);
      cur->link = ep->last;
      cur->hooks = ep;
      *(ep->last) = cur;
      ep->last = &(cur->next);
}

evctl_array_r::evctl_array_r(vvp_array_t memory, unsigned index,
                             double value, unsigned long ecount, bool reactive)
:evctl(ecount, reactive)
{
      mem_ = memory;
      idx_ = index;
      value_ = value;
}

void evctl_array_r::run_run()
{
      schedule_assign_array_word(mem_, idx_, value_, 0, reactive_, order_);
}

void schedule_evctl(vvp_array_t memory, unsigned index,
                    double value,
                    vvp_net_t*event, unsigned long ecount, bool reactive)
{
	// Get the functor we are going to wait on.
      waitable_hooks_s*ep = (event->fun ? event->fun->as_waitable() : 0);
      assert(ep);
	// Now add this call to the end of the event list.
      evctl*cur = new evctl_array_r(memory, index, value, ecount, reactive);
      vvp_evctl_prepare(cur);
      cur->link = ep->last;
      cur->hooks = ep;
      *(ep->last) = cur;
      ep->last = &(cur->next);
}

class evctl_prop_vec4 : public evctl {
    public:
      evctl_prop_vec4(const vvp_object_t&obj, unsigned pid,
                      const vvp_vector4_t&value, const vvp_object_t&root_obj,
                      unsigned long ecount, bool reactive)
      : evctl(ecount, reactive), obj_(obj), pid_(pid), bitoff_(0), value_(value),
        root_obj_(root_obj), bits_(false), signed_offset_(false), elem_(0)
      { }

      evctl_prop_vec4(const vvp_object_t&obj, unsigned pid, uint64_t bitoff,
                      const vvp_vector4_t&value, const vvp_object_t&root_obj,
                      unsigned long ecount, bool reactive, bool signed_offset,
                      size_t elem = 0)
      : evctl(ecount, reactive), obj_(obj), pid_(pid), bitoff_(bitoff),
        value_(value), root_obj_(root_obj), bits_(true),
        signed_offset_(signed_offset), elem_(elem)
      { }

      void run_run() override
      {
            if (bits_)
                  schedule_assign_prop_vec4_bits(obj_, pid_, bitoff_, value_,
                                                 root_obj_, 0, reactive_,
                                                 signed_offset_, elem_, order_);
            else
                  schedule_assign_prop_vec4(obj_, pid_, value_, root_obj_,
                                            0, reactive_, order_);
      }

    private:
      vvp_object_t obj_;
      unsigned pid_;
      uint64_t bitoff_;
      vvp_vector4_t value_;
      vvp_object_t root_obj_;
      bool bits_;
      bool signed_offset_;
      size_t elem_;
};

static void schedule_evctl_prop_vec4_(const vvp_object_t&obj, unsigned pid,
                                     const vvp_vector4_t&value,
                                     const vvp_object_t&root_obj,
                                     waitable_hooks_s*ep,
                                     unsigned long ecount, bool reactive)
{
      assert(ep);
      evctl*cur = new evctl_prop_vec4(obj, pid, value, root_obj,
                                      ecount, reactive);
      vvp_evctl_prepare(cur);
      cur->link = ep->last;
      cur->hooks = ep;
      *(ep->last) = cur;
      ep->last = &(cur->next);
}

void schedule_evctl_prop_vec4(const vvp_object_t&obj, unsigned pid,
                              const vvp_vector4_t&value,
                              const vvp_object_t&root_obj,
                              vvp_net_t*event, unsigned long ecount,
                              bool reactive)
{
      waitable_hooks_s*ep = (event->fun ? event->fun->as_waitable() : 0);
      schedule_evctl_prop_vec4_(obj, pid, value, root_obj, ep, ecount, reactive);
}

void schedule_evctl_prop_vec4(const vvp_object_t&obj, unsigned pid,
                              const vvp_vector4_t&value,
                              const vvp_object_t&root_obj,
                              waitable_hooks_s*ep,
                              unsigned long ecount,
                              bool reactive)
{
      schedule_evctl_prop_vec4_(obj, pid, value, root_obj, ep, ecount, reactive);
}

static void schedule_evctl_prop_vec4_bits_(const vvp_object_t&obj,
                                           unsigned pid, uint64_t bitoff,
                                           const vvp_vector4_t&value,
                                           const vvp_object_t&root_obj,
                                           waitable_hooks_s*ep,
                                           unsigned long ecount,
                                           bool reactive,
                                           bool signed_offset,
                                           size_t elem = 0)
{
      assert(ep);
      evctl*cur = new evctl_prop_vec4(obj, pid, bitoff, value, root_obj,
                                      ecount, reactive, signed_offset, elem);
      vvp_evctl_prepare(cur);
      cur->link = ep->last;
      cur->hooks = ep;
      *(ep->last) = cur;
      ep->last = &(cur->next);
}

void schedule_evctl_prop_vec4_bits(const vvp_object_t&obj, unsigned pid,
                                   uint64_t bitoff,
                                   const vvp_vector4_t&value,
                                   const vvp_object_t&root_obj,
                                   vvp_net_t*event, unsigned long ecount,
                                   bool reactive, bool signed_offset,
                                   size_t elem)
{
      waitable_hooks_s*ep = (event->fun ? event->fun->as_waitable() : 0);
      schedule_evctl_prop_vec4_bits_(obj, pid, bitoff, value, root_obj, ep,
                                     ecount, reactive, signed_offset, elem);
}

void schedule_evctl_prop_vec4_bits(const vvp_object_t&obj, unsigned pid,
                                   uint64_t bitoff,
                                   const vvp_vector4_t&value,
                                   const vvp_object_t&root_obj,
                                   waitable_hooks_s*ep,
                                   unsigned long ecount,
                                   bool reactive, bool signed_offset,
                                   size_t elem)
{
      schedule_evctl_prop_vec4_bits_(obj, pid, bitoff, value, root_obj, ep,
                                     ecount, reactive, signed_offset, elem);
}

const vvp_fun_edge::edge_t vvp_edge_posedge
      = VVP_EDGE(BIT4_0,BIT4_1)
      | VVP_EDGE(BIT4_0,BIT4_X)
      | VVP_EDGE(BIT4_0,BIT4_Z)
      | VVP_EDGE(BIT4_X,BIT4_1)
      | VVP_EDGE(BIT4_Z,BIT4_1)
      ;

const vvp_fun_edge::edge_t vvp_edge_negedge
      = VVP_EDGE(BIT4_1,BIT4_0)
      | VVP_EDGE(BIT4_1,BIT4_X)
      | VVP_EDGE(BIT4_1,BIT4_Z)
      | VVP_EDGE(BIT4_X,BIT4_0)
      | VVP_EDGE(BIT4_Z,BIT4_0)
      ;

const vvp_fun_edge::edge_t vvp_edge_edge
      = VVP_EDGE(BIT4_0,BIT4_1)
      | VVP_EDGE(BIT4_1,BIT4_0)
      | VVP_EDGE(BIT4_0,BIT4_X)
      | VVP_EDGE(BIT4_X,BIT4_0)
      | VVP_EDGE(BIT4_0,BIT4_Z)
      | VVP_EDGE(BIT4_Z,BIT4_0)
      | VVP_EDGE(BIT4_X,BIT4_1)
      | VVP_EDGE(BIT4_1,BIT4_X)
      | VVP_EDGE(BIT4_Z,BIT4_1)
      | VVP_EDGE(BIT4_1,BIT4_Z)
      ;

const vvp_fun_edge::edge_t vvp_edge_none    = 0;

struct vvp_fun_edge_state_s : public waitable_state_s {
      vvp_fun_edge_state_s()
      {
            for (unsigned idx = 0 ;  idx < 4 ;  idx += 1)
                  bits[idx] = BIT4_X;
      }

      vvp_bit4_t bits[4];
      uint64_t stamp[4] = {};
};

vvp_fun_edge::vvp_fun_edge(edge_t e)
: edge_(e)
{
      for (unsigned idx = 0 ;  idx < 4 ;  idx += 1)
            bits_[idx] = BIT4_X;
}

vvp_fun_edge::~vvp_fun_edge()
{
}

bool vvp_fun_edge::recv_vec4_(const vvp_vector4_t&bit,
                              vvp_bit4_t&old_bit, vthread_t&threads)
{
	/* See what kind of edge this represents. */
      edge_t mask = VVP_EDGE(old_bit, bit.value(0));

	/* Save the current input for the next time around. */
      old_bit = bit.value(0);

      if ((edge_ == vvp_edge_none) || (edge_ & mask)) {
	    run_waiting_threads_(threads);
            return true;
      }
      return false;
}

static std::map<vthread_t, std::set<vvp_fun_edge_sa*> >
      vif_multi_wait_edges_;

vvp_fun_edge_sa::vvp_fun_edge_sa(edge_t e)
: vvp_fun_edge(e), threads_(0)
{
}

vvp_fun_edge_sa::~vvp_fun_edge_sa()
{
      for (std::set<vthread_t>::const_iterator cur = multi_threads_.begin();
           cur != multi_threads_.end(); ++cur) {
            std::map<vthread_t, std::set<vvp_fun_edge_sa*> >::iterator found =
                  vif_multi_wait_edges_.find(*cur);
            if (found == vif_multi_wait_edges_.end())
                  continue;
            found->second.erase(this);
            if (found->second.empty())
                  vif_multi_wait_edges_.erase(found);
      }
}

vthread_t vvp_fun_edge_sa::add_waiting_thread(vthread_t thread)
{
      if (!validate_vif_arm_(0))
            return 0;
      return vthread_add_event_wait(thread, &threads_);
}

void vvp_fun_edge_sa::vif_cancel_waiters_(vvp_context_t)
{
      while (threads_)
            vthread_cancel_event_wait(threads_);
}

void vvp_fun_edge_sa::add_multi_waiting_thread(vthread_t thread)
{
      if (!thread)
            return;
      multi_threads_.insert(thread);
      vthread_note_wait_start(thread);
      vif_multi_wait_edges_[thread].insert(this);
}

void vvp_fun_edge_sa::run_multi_waiting_threads_()
{
      std::set<vthread_t>waiting;
      waiting.swap(multi_threads_);
      std::vector<vthread_t>waiters = vthread_in_wait_order(waiting);
      for (std::vector<vthread_t>::const_iterator cur = waiters.begin();
           cur != waiters.end(); ++cur) {
            vthread_t thread = *cur;
            vvp_cancel_multi_waiting_thread(thread);
            vthread_schedule_mutation_waiter(thread);
      }
}

void vvp_fun_edge_sa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                vvp_context_t)
{
      if (vvp_event_cone_dispatch_active()) {
            vvp_event_enqueue_edge(this, 0, port.port(), [this, port, bit]() {
                  recv_vec4(port, bit, 0);
            });
            return;
      }
      if (recv_vec4_(bit, bits_[port.port()], threads_)) {
	    run_multi_waiting_threads_();
	    vvp_net_t*net = port.ptr();
	    net->send_vec4(bit, 0);
      }
}

void vvp_fun_edge_sa::recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
				   unsigned base, unsigned vwid, vvp_context_t)
{
      if (vvp_event_cone_dispatch_active()) {
            vvp_event_enqueue_edge(this, 0, port.port(),
                  [this, port, bit, base, vwid]() {
                  recv_vec4_pv(port, bit, base, vwid, 0);
            });
            return;
      }
      assert(base == 0);
      if (recv_vec4_(bit, bits_[port.port()], threads_)) {
	    run_multi_waiting_threads_();
	    vvp_net_t*net = port.ptr();
	    net->send_vec4_pv(bit, base, vwid, 0);
      }
}

vvp_fun_edge_aa::vvp_fun_edge_aa(edge_t e)
: vvp_fun_edge(e)
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
      history_ = new scalar_event_history(context_scope_);
}

vvp_fun_edge_aa::~vvp_fun_edge_aa()
{
}

void vvp_fun_edge_aa::alloc_instance(vvp_context_t context)
{
      vvp_set_context_item(context, context_idx_, new vvp_fun_edge_state_s);
      reset_instance(context);
}

void vvp_fun_edge_aa::reset_instance(vvp_context_t context)
{
      clear_vif_validity_(context);
      vvp_fun_edge_state_s*state = static_cast<vvp_fun_edge_state_s*>
            (vvp_get_context_item(context, context_idx_));

      assert(state->threads == 0);
      state->threads = 0;
      for (unsigned idx = 0 ;  idx < 4 ;  idx += 1) {
            state->bits[idx] = bits_[idx];
            state->stamp[idx] = history_->static_stamp(idx);
      }
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_edge_aa::free_instance(vvp_context_t context)
{
      vvp_fun_edge_state_s*state = static_cast<vvp_fun_edge_state_s*>
            (vvp_get_context_item(context, context_idx_));
      delete state;
}
#endif

vthread_t vvp_fun_edge_aa::add_waiting_thread(vthread_t thread)
{
      vvp_fun_edge_state_s*state = static_cast<vvp_fun_edge_state_s*>
            (vthread_get_wt_context_item_scoped(context_idx_,
                                                context_scope_));

      if (!validate_vif_arm_(vthread_get_wt_context()))
            return 0;
      return vthread_add_event_wait(thread, &state->threads);
}

vvp_context_t vvp_fun_edge_aa::vif_context_(vvp_context_t context) const
{
      return vthread_recover_context_for_scope(context, context_scope_);
}

bool vvp_fun_edge_aa::vif_context_live_(vvp_context_t context) const
{
      return !context
            || vthread_context_live_matches_scope(context, context_scope_);
}

void vvp_fun_edge_aa::vif_each_context_(
      const std::function<void(vvp_context_t)>&visit) const
{
      for (vvp_context_t context = context_scope_->live_contexts; context;
           context = vvp_get_next_context(context))
            visit(context);
}

bool vvp_fun_edge_aa::vif_has_waiters_(vvp_context_t context) const
{
      context = vif_context_(context);
      vvp_fun_edge_state_s*state = static_cast<vvp_fun_edge_state_s*>(
            vvp_get_context_item(context, context_idx_));
      return state && state->threads;
}

void vvp_fun_edge_aa::vif_cancel_waiters_(vvp_context_t context)
{
      context = vif_context_(context);
      vvp_fun_edge_state_s*state = static_cast<vvp_fun_edge_state_s*>(
            vvp_get_context_item(context, context_idx_));
      while (state && state->threads)
            vthread_cancel_event_wait(state->threads);
}

void vvp_fun_edge_aa::recv_object(vvp_net_ptr_t, vvp_object_t, vvp_context_t)
{
      // Silently ignore object values on automatic edge events.
}

void vvp_fun_edge_aa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                vvp_context_t context)
{
      if (vvp_event_cone_dispatch_active()) {
            __vpiScope*source_scope =
                  automatic_event_source_scope_(context, context_scope_);
            vvp_context_t owner = scalar_event_native_context_(
                  context, source_scope, context_scope_);
            if (context && !source_scope && !owner)
                  return;
            vvp_context_t live_context = source_scope ? context : owner;
            __vpiScope*live_scope = source_scope ? source_scope
                                                 : (owner ? context_scope_ : 0);
            vvp_event_enqueue_edge(this, context, port.port(),
                  [this, port, bit, context, live_context, live_scope]() {
                  if (live_scope
                      && !vthread_context_live_matches_scope(
                              live_context, live_scope))
                        return;
                  recv_vec4(port, bit, context);
            });
            return;
      }
      uint64_t stamp = history_->next();
      vvp_context_t source = context;
      __vpiScope*source_scope = automatic_event_source_scope_(source, context_scope_);
      context = scalar_event_native_context_(source, source_scope, context_scope_);
      if (context) {
            vvp_fun_edge_state_s*state = static_cast<vvp_fun_edge_state_s*>
                  (vvp_get_context_item(context, context_idx_));
            if (const scalar_event_sample*old = history_->previous(context, port.port(),
                                                                     state->stamp[port.port()])) {
                  state->bits[port.port()] = old->vector.value(0);
            }
            state->stamp[port.port()] = stamp;


            if (recv_vec4_(bit, state->bits[port.port()], state->threads)) {
                  vvp_net_t*net = port.ptr();
                  net->send_vec4(bit, context);
            }
      } else {
            context = context_scope_->live_contexts;
            while (context) {
                  if (!source_scope ||
                      vthread_recover_stacked_context_for_scope(context, source_scope) == source)
                        recv_vec4(port, bit, context);
                  context = vvp_get_next_context(context);
            }
            if (!source_scope && stamp >= history_->static_stamp(port.port())) bits_[port.port()] = bit.value(0);
      }
      history_->remember(source, port.port(), stamp, bit);
}

class anyedge_value {

    public:
      anyedge_value() {};
      virtual ~anyedge_value() {};

      virtual void reset() = 0;

      virtual void duplicate(anyedge_value*&dup) = 0;
};

class anyedge_vec4_value : public anyedge_value {

    public:
      anyedge_vec4_value() {};
      virtual ~anyedge_vec4_value() override {};

      void reset() override { old_bits.set_to_x(); }

      void set(const vvp_vector4_t&bit) { old_bits = bit; };

      void duplicate(anyedge_value*&dup) override;

      bool recv_vec4(const vvp_vector4_t&bit,
		     vvp_vector4_t*previous = 0);

      bool recv_vec4_pv(const vvp_vector4_t&bit, unsigned base,
			unsigned vwid, vvp_vector4_t*previous = 0);

      const vvp_vector4_t&current() const { return old_bits; }

    private:
      vvp_vector4_t old_bits;
};

static anyedge_vec4_value*get_vec4_value(anyedge_value*&value)
{
      anyedge_vec4_value*vec4_value = dynamic_cast<anyedge_vec4_value*>(value);
      if (!value) {
	    vec4_value = new anyedge_vec4_value();
	    delete value;
	    value = vec4_value;
      }
      return vec4_value;
}

class anyedge_real_value : public anyedge_value {

    public:
      anyedge_real_value() : old_bits(0.0) {};
      virtual ~anyedge_real_value() override {};

      void reset() override { old_bits = 0.0; }

      void set(double bit) { old_bits = bit; };

      void duplicate(anyedge_value*&dup) override;

      bool recv_real(double bit);

    private:
      double old_bits;
};

static anyedge_real_value*get_real_value(anyedge_value*&value)
{
      anyedge_real_value*real_value = dynamic_cast<anyedge_real_value*>(value);
      if (!value) {
	    real_value = new anyedge_real_value();
	    delete value;
	    value = real_value;
      }
      return real_value;
}

class anyedge_string_value : public anyedge_value {

    public:
      anyedge_string_value() {};
      virtual ~anyedge_string_value() override {};

      void reset() override { old_bits.clear(); }

      void set(const std::string&bit) { old_bits = bit; };

      void duplicate(anyedge_value*&dup) override;

      bool recv_string(const std::string&bit);

    private:
      std::string old_bits;
};

static anyedge_string_value*get_string_value(anyedge_value*&value)
{
      anyedge_string_value*string_value = dynamic_cast<anyedge_string_value*>(value);
      if (!value) {
	    string_value = new anyedge_string_value();
	    delete value;
	    value = string_value;
      }
      return string_value;
}

class anyedge_object_value : public anyedge_value {

    public:
      anyedge_object_value() {}
      virtual ~anyedge_object_value() override {}

      void reset() override { old_bits_ = vvp_object_t(); }
      void set(const vvp_object_t&bit) { old_bits_ = bit; }
      void duplicate(anyedge_value*&dup) override;
      bool recv_object(const vvp_object_t&bit);

    private:
      vvp_object_t old_bits_;
};

static anyedge_object_value*get_object_value(anyedge_value*&value)
{
      anyedge_object_value*object_value =
            dynamic_cast<anyedge_object_value*>(value);
      if (!value) {
            object_value = new anyedge_object_value();
            value = object_value;
      }
      return object_value;
}

struct vvp_fun_anyedge_state_s : public waitable_state_s {
      vvp_fun_anyedge_state_s()
      {
            for (unsigned idx = 0 ;  idx < 4 ;  idx += 1)
                  last_value_[idx] = 0;
      }

      ~vvp_fun_anyedge_state_s()
      {
            for (unsigned idx = 0 ;  idx < 4 ;  idx += 1)
                  delete last_value_[idx];
      }

      anyedge_value *last_value_[4];
      uint64_t stamp[4] = {};
};

vvp_fun_anyedge::vvp_fun_anyedge(bool object_handle_change)
: object_handle_change_(object_handle_change)
{
      for (unsigned idx = 0 ;  idx < 4 ;  idx += 1)
	    last_value_[idx] = 0;
}

vvp_fun_anyedge::~vvp_fun_anyedge()
{
      for (unsigned idx = 0 ;  idx < 4 ;  idx += 1)
	    delete last_value_[idx];
}

void anyedge_vec4_value::duplicate(anyedge_value*&dup)
{
      anyedge_vec4_value*dup_vec4 = get_vec4_value(dup);
      assert(dup_vec4);
      dup_vec4->set(old_bits);
}

bool anyedge_vec4_value::recv_vec4(const vvp_vector4_t&bit,
				   vvp_vector4_t*previous)
{
      bool flag = false;

      if (old_bits.size() != bit.size()) {
	    if (old_bits.size() == 0) {
		    // Special case: If we've not seen any input yet
		    // (old_bits.size()==0) then replace it will a reference
		    // vector that is 'bx. Then compare that with the input
		    // to see if we are processing a change from 'bx.
		  old_bits = vvp_vector4_t(bit.size(), BIT4_X);
		  if (old_bits.eeq(bit))
			flag = false;
		  else
			flag = true;

	    } else {
		  flag = true;
	    }

      } else {
	    flag = !old_bits.eeq(bit);
      }

      if (flag) {
	    if (previous)
		  *previous = old_bits;
	    old_bits = bit;
      }

      return flag;
}

bool anyedge_vec4_value::recv_vec4_pv(const vvp_vector4_t&bit, unsigned base,
				      unsigned vwid,
				      vvp_vector4_t*previous)
{
      vvp_vector4_t tmp = old_bits;
      if (tmp.size() == 0)
	    tmp = vvp_vector4_t(vwid, BIT4_Z);
      assert(base + bit.size()<= vwid);
      assert(tmp.size() == vwid);
      tmp.set_vec(base, bit);

      return recv_vec4(tmp, previous);
}

void anyedge_real_value::duplicate(anyedge_value*&dup)
{
      anyedge_real_value*dup_real = get_real_value(dup);
      assert(dup_real);
      dup_real->set(old_bits);
}

bool anyedge_real_value::recv_real(double bit)
{
      if (old_bits != bit) {
	    old_bits = bit;
            return true;
      }
      return false;
}

void anyedge_string_value::duplicate(anyedge_value*&dup)
{
      anyedge_string_value*dup_string = get_string_value(dup);
      assert(dup_string);
      dup_string->set(old_bits);
}

bool anyedge_string_value::recv_string(const std::string&bit)
{
      if (old_bits != bit) {
	    old_bits = bit;
            return true;
      }
      return false;
}

void anyedge_object_value::duplicate(anyedge_value*&dup)
{
      anyedge_object_value*dup_object = get_object_value(dup);
      assert(dup_object);
      dup_object->set(old_bits_);
}

bool anyedge_object_value::recv_object(const vvp_object_t&bit)
{
      if (old_bits_ != bit) {
            old_bits_ = bit;
            return true;
      }
      return false;
}

vvp_fun_anyedge_sa::vvp_fun_anyedge_sa(bool object_handle_change)
: vvp_fun_anyedge(object_handle_change), threads_(0)
{
}

static std::map<vthread_t, std::set<vvp_fun_anyedge_sa*> >
      vif_multi_wait_anyedges_;

vvp_fun_anyedge_sa::~vvp_fun_anyedge_sa()
{
      for (std::set<vthread_t>::const_iterator cur = multi_threads_.begin();
           cur != multi_threads_.end(); ++cur) {
            std::map<vthread_t, std::set<vvp_fun_anyedge_sa*> >::iterator found =
                  vif_multi_wait_anyedges_.find(*cur);
            if (found == vif_multi_wait_anyedges_.end())
                  continue;
            found->second.erase(this);
            if (found->second.empty())
                  vif_multi_wait_anyedges_.erase(found);
      }
}

vthread_t vvp_fun_anyedge_sa::add_waiting_thread(vthread_t thread)
{
      if (!validate_vif_arm_(0))
            return 0;
      return vthread_add_event_wait(thread, &threads_);
}

void vvp_fun_anyedge_sa::vif_cancel_waiters_(vvp_context_t)
{
      while (threads_)
            vthread_cancel_event_wait(threads_);
}

void vvp_fun_anyedge_sa::add_multi_waiting_thread(vthread_t thread)
{
      if (!thread)
            return;
      multi_threads_.insert(thread);
      vthread_note_wait_start(thread);
      vif_multi_wait_anyedges_[thread].insert(this);
}

bool vvp_cancel_multi_waiting_thread(vthread_t thread)
{
      if (!thread)
            return false;

      bool removed = false;
      std::map<vthread_t, std::set<vvp_fun_edge_sa*> >::iterator edge_it =
            vif_multi_wait_edges_.find(thread);
      if (edge_it != vif_multi_wait_edges_.end()) {
            std::set<vvp_fun_edge_sa*> edges = edge_it->second;
            vif_multi_wait_edges_.erase(edge_it);
            for (std::set<vvp_fun_edge_sa*>::const_iterator edge = edges.begin();
                 edge != edges.end(); ++edge)
                  (*edge)->multi_threads_.erase(thread);
            removed = true;
      }

      std::map<vthread_t, std::set<vvp_fun_anyedge_sa*> >::iterator any_it =
            vif_multi_wait_anyedges_.find(thread);
      if (any_it != vif_multi_wait_anyedges_.end()) {
            std::set<vvp_fun_anyedge_sa*> edges = any_it->second;
            vif_multi_wait_anyedges_.erase(any_it);
            for (std::set<vvp_fun_anyedge_sa*>::const_iterator edge =
                       edges.begin(); edge != edges.end(); ++edge)
                  (*edge)->multi_threads_.erase(thread);
            removed = true;
      }

      return removed;
}

void vvp_fun_anyedge_sa::run_multi_waiting_threads_()
{
      std::set<vthread_t>waiting;
      waiting.swap(multi_threads_);
      std::vector<vthread_t>waiters = vthread_in_wait_order(waiting);
      for (std::vector<vthread_t>::const_iterator cur = waiters.begin();
           cur != waiters.end(); ++cur) {
            vthread_t thread = *cur;
            vvp_cancel_multi_waiting_thread(thread);
            vthread_schedule_mutation_waiter(thread);
      }
}

void vvp_fun_anyedge_sa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                   vvp_context_t)
{
      if (vvp_event_cone_dispatch_active()) {
            vvp_event_enqueue_edge(this, 0, port.port(), [this, port, bit]() {
                  recv_vec4(port, bit, 0);
            });
            return;
      }
      anyedge_vec4_value*value = get_vec4_value(last_value_[port.port()]);
      assert(value);
	  vvp_vector4_t previous;
      if (value->recv_vec4(bit, &previous)) {
	    pure_comb_transition_guard_s transition(value, previous,
						 value->current());
	    run_waiting_threads_(threads_);
	    run_multi_waiting_threads_();
	    vvp_net_t*net = port.ptr();
	    net->send_vec4(bit, 0);
      }
}

void vvp_fun_anyedge_sa::recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
				      unsigned base, unsigned vwid, vvp_context_t)
{
      if (vvp_event_cone_dispatch_active()) {
            vvp_event_enqueue_edge(this, 0, port.port(),
                  [this, port, bit, base, vwid]() {
                  recv_vec4_pv(port, bit, base, vwid, 0);
            });
            return;
      }
      anyedge_vec4_value*value = get_vec4_value(last_value_[port.port()]);
      assert(value);
	  vvp_vector4_t previous;
      if (value->recv_vec4_pv(bit, base, vwid, &previous)) {
	    pure_comb_transition_guard_s transition(value, previous,
						 value->current());
	    run_waiting_threads_(threads_);
	    run_multi_waiting_threads_();
	    vvp_net_t*net = port.ptr();
	    net->send_vec4(bit, 0);
      }
}

void vvp_fun_anyedge_sa::recv_real(vvp_net_ptr_t port, double bit,
                                   vvp_context_t)
{
      anyedge_real_value*value = get_real_value(last_value_[port.port()]);
      assert(value);
      if (value->recv_real(bit)) {
	    run_waiting_threads_(threads_);
	    run_multi_waiting_threads_();
	    vvp_net_t*net = port.ptr();
	    net->send_vec4(vvp_vector4_t(), 0);
      }
}

void vvp_fun_anyedge_sa::recv_string(vvp_net_ptr_t port, const std::string&bit,
				     vvp_context_t)
{
      anyedge_string_value*value = get_string_value(last_value_[port.port()]);
      assert(value);
      if (value->recv_string(bit)) {
	    run_waiting_threads_(threads_);
	    run_multi_waiting_threads_();
	    vvp_net_t*net = port.ptr();
	    net->send_vec4(vvp_vector4_t(), 0);
      }
}

/*
 * An anyedge receiving an object should do nothing with it, but should
 * trigger waiting threads.
 */
void vvp_fun_anyedge_sa::recv_object(vvp_net_ptr_t port, vvp_object_t bit,
				     vvp_context_t)
{
      if (event_trace_enabled_()) {
            fprintf(stderr, "trace anyedge-sa recv_object net=%p\n", (void*)port.ptr());
      }
      bool trigger = true;
      if (object_handle_change_) {
            anyedge_object_value*value =
                  get_object_value(last_value_[port.port()]);
            assert(value);
            trigger = value->recv_object(bit);
      }
      if (trigger) {
            run_waiting_threads_(threads_);
            run_multi_waiting_threads_();
            vvp_net_t*net = port.ptr();
            net->send_vec4(vvp_vector4_t(), 0);
      }
}

vvp_fun_anyedge_aa::vvp_fun_anyedge_aa(bool object_handle_change)
: vvp_fun_anyedge(object_handle_change)
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
      history_ = new scalar_event_history(context_scope_);
}

vvp_fun_anyedge_aa::~vvp_fun_anyedge_aa()
{
}

void vvp_fun_anyedge_aa::alloc_instance(vvp_context_t context)
{
      vvp_set_context_item(context, context_idx_, new vvp_fun_anyedge_state_s);
      reset_instance(context);
}

void vvp_fun_anyedge_aa::reset_instance(vvp_context_t context)
{
      clear_vif_validity_(context);
      vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>
            (vvp_get_context_item(context, context_idx_));

      assert(state->threads == 0);
      state->threads = 0;
      for (unsigned idx = 0 ;  idx < 4 ;  idx += 1) {
            state->stamp[idx] = history_->static_stamp(idx);
	    if (last_value_[idx])
	          last_value_[idx]->duplicate(state->last_value_[idx]);
	    else if (state->last_value_[idx])
		  state->last_value_[idx]->reset();
      }
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_anyedge_aa::free_instance(vvp_context_t context)
{
      vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>
            (vvp_get_context_item(context, context_idx_));
      delete state;
}
#endif

vthread_t vvp_fun_anyedge_aa::add_waiting_thread(vthread_t thread)
{
      vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>
            (vthread_get_wt_context_item_scoped(context_idx_,
                                                context_scope_));

      if (!validate_vif_arm_(vthread_get_wt_context()))
            return 0;
      return vthread_add_event_wait(thread, &state->threads);
}

vvp_context_t vvp_fun_anyedge_aa::vif_context_(vvp_context_t context) const
{
      return vthread_recover_context_for_scope(context, context_scope_);
}

bool vvp_fun_anyedge_aa::vif_context_live_(vvp_context_t context) const
{
      return !context
            || vthread_context_live_matches_scope(context, context_scope_);
}

void vvp_fun_anyedge_aa::vif_each_context_(
      const std::function<void(vvp_context_t)>&visit) const
{
      for (vvp_context_t context = context_scope_->live_contexts; context;
           context = vvp_get_next_context(context))
            visit(context);
}

bool vvp_fun_anyedge_aa::vif_has_waiters_(vvp_context_t context) const
{
      context = vif_context_(context);
      vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>(
            vvp_get_context_item(context, context_idx_));
      return state && state->threads;
}

void vvp_fun_anyedge_aa::vif_cancel_waiters_(vvp_context_t context)
{
      context = vif_context_(context);
      vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>(
            vvp_get_context_item(context, context_idx_));
      while (state && state->threads)
            vthread_cancel_event_wait(state->threads);
}

void vvp_fun_anyedge_aa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                   vvp_context_t context)
{
      if (vvp_event_cone_dispatch_active()) {
            __vpiScope*source_scope =
                  automatic_event_source_scope_(context, context_scope_);
            vvp_context_t owner = scalar_event_native_context_(
                  context, source_scope, context_scope_);
            if (context && !source_scope && !owner)
                  return;
            vvp_context_t live_context = source_scope ? context : owner;
            __vpiScope*live_scope = source_scope ? source_scope
                                                 : (owner ? context_scope_ : 0);
            vvp_event_enqueue_edge(this, context, port.port(),
                  [this, port, bit, context, live_context, live_scope]() {
                  if (live_scope
                      && !vthread_context_live_matches_scope(
                              live_context, live_scope))
                        return;
                  recv_vec4(port, bit, context);
            });
            return;
      }
      if (event_trace_enabled_()) {
            fprintf(stderr, "trace anyedge-aa recv_vec4 net=%p ctx=%p wid=%u\n",
                    (void*)port.ptr(), context, bit.size());
      }
      uint64_t stamp = history_->next();
      vvp_context_t source = context;
      __vpiScope*source_scope = automatic_event_source_scope_(source, context_scope_);
      context = scalar_event_native_context_(source, source_scope, context_scope_);
      if (context) {
            vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>
                  (vvp_get_context_item(context, context_idx_));
            if (const scalar_event_sample*old = history_->previous(context, port.port(),
                                                                     state->stamp[port.port()])) {
                  get_vec4_value(state->last_value_[port.port()])->set(old->vector);
            }
            state->stamp[port.port()] = stamp;


            anyedge_vec4_value*value = get_vec4_value(state->last_value_[port.port()]);
            assert(value);
            if (value->recv_vec4(bit)) {
                  run_waiting_threads_(state->threads);
                  vvp_net_t*net = port.ptr();
                  net->send_vec4(bit, context);
            }
      } else {
            context = context_scope_->live_contexts;
            while (context) {
                  if (!source_scope ||
                      vthread_recover_stacked_context_for_scope(context, source_scope) == source)
                        recv_vec4(port, bit, context);
                  context = vvp_get_next_context(context);
            }
            anyedge_vec4_value*value = get_vec4_value(last_value_[port.port()]);
            assert(value);
            if (!source_scope && stamp >= history_->static_stamp(port.port())) value->set(bit);
      }
      history_->remember(source, port.port(), stamp, bit);
}

void vvp_fun_anyedge_aa::recv_real(vvp_net_ptr_t port, double bit,
                                   vvp_context_t context)
{
      if (event_trace_enabled_()) {
            fprintf(stderr, "trace anyedge-aa recv_real net=%p ctx=%p val=%g\n",
                    (void*)port.ptr(), context, bit);
      }
      uint64_t stamp = history_->next();
      vvp_context_t source = context;
      __vpiScope*source_scope = automatic_event_source_scope_(source, context_scope_);
      context = scalar_event_native_context_(source, source_scope, context_scope_);
      if (context) {
            vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>
                  (vvp_get_context_item(context, context_idx_));
            if (const scalar_event_sample*old = history_->previous(context, port.port(),
                                                                     state->stamp[port.port()])) {
                  get_real_value(state->last_value_[port.port()])->set(old->real);
            }
            state->stamp[port.port()] = stamp;


            anyedge_real_value*value = get_real_value(state->last_value_[port.port()]);
            assert(value);
            if (value->recv_real(bit)) {
                  run_waiting_threads_(state->threads);
                  vvp_net_t*net = port.ptr();
                  net->send_vec4(vvp_vector4_t(), context);
            }
      } else {
            context = context_scope_->live_contexts;
            while (context) {
                  if (!source_scope ||
                      vthread_recover_stacked_context_for_scope(context, source_scope) == source)
                        recv_real(port, bit, context);
                  context = vvp_get_next_context(context);
            }
            anyedge_real_value*value = get_real_value(last_value_[port.port()]);
            assert(value);
            if (!source_scope && stamp >= history_->static_stamp(port.port())) value->set(bit);
      }
      history_->remember(source, port.port(), stamp, bit);
}

void vvp_fun_anyedge_aa::recv_string(vvp_net_ptr_t port, const std::string&bit,
				     vvp_context_t context)
{
      if (event_trace_enabled_()) {
            fprintf(stderr, "trace anyedge-aa recv_string net=%p ctx=%p val=%s\n",
                    (void*)port.ptr(), context, bit.c_str());
      }
      uint64_t stamp = history_->next();
      vvp_context_t source = context;
      __vpiScope*source_scope = automatic_event_source_scope_(source, context_scope_);
      context = scalar_event_native_context_(source, source_scope, context_scope_);
      if (context) {
            vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>
                  (vvp_get_context_item(context, context_idx_));
            if (const scalar_event_sample*old = history_->previous(context, port.port(),
                                                                     state->stamp[port.port()])) {
                  get_string_value(state->last_value_[port.port()])->set(old->string);
            }
            state->stamp[port.port()] = stamp;


            anyedge_string_value*value = get_string_value(state->last_value_[port.port()]);
            assert(value);
            if (value->recv_string(bit)) {
                  run_waiting_threads_(state->threads);
                  vvp_net_t*net = port.ptr();
                  net->send_vec4(vvp_vector4_t(), context);
            }
      } else {
            context = context_scope_->live_contexts;
            while (context) {
                  if (!source_scope ||
                      vthread_recover_stacked_context_for_scope(context, source_scope) == source)
                        recv_string(port, bit, context);
                  context = vvp_get_next_context(context);
            }
            anyedge_string_value*value = get_string_value(last_value_[port.port()]);
            assert(value);
	    if (!source_scope && stamp >= history_->static_stamp(port.port())) value->set(bit);
      }
      history_->remember(source, port.port(), stamp, bit);
}

void vvp_fun_anyedge_aa::recv_object(vvp_net_ptr_t port, vvp_object_t bit,
                                     vvp_context_t context)
{
      static bool seq_trace = (getenv("IVL_SEQ_TRACE") && *getenv("IVL_SEQ_TRACE"));
      if (event_trace_enabled_()) {
            fprintf(stderr, "trace anyedge-aa recv_object net=%p ctx=%p\n",
                    (void*)port.ptr(), context);
      }
      vvp_context_t input_context = context;
	/* Only accept the supplied context when it is a live frame of
	   THIS probe's scope (a native delivery). A foreign context is an
	   object-mutation notification relayed from another scope's
	   thread; recovering it to the first live frame of this scope
	   (the old behavior) woke only that one frame and silently missed
	   waiters in every other frame. Foreign deliveries take the
	   per-context fanout below, which wakes every frame that has
	   waiting threads. */
      if (!(context && vthread_context_live_matches_scope(context, context_scope_))) {
            if (context)
                  ctx_stats_bump("recv-anyedge-obj.foreign-fanout");
            context = 0;
      }
      if (seq_trace) {
            const char*sn = context_scope_ ? vpi_get_str(vpiFullName, context_scope_) : 0;
            fprintf(stderr,
                    "[SEQ_TRACE anyedge recv_object] net=%p scope=%s"
                    " in_ctx=%p native_ctx=%p\n",
                    (void*)port.ptr(), sn ? sn : "<null>",
                    input_context, context);
      }
      if (context) {
            vvp_fun_anyedge_state_s*state = static_cast<vvp_fun_anyedge_state_s*>
                  (vvp_get_context_item(context, context_idx_));
            if (seq_trace) {
                  fprintf(stderr,
                          "[SEQ_TRACE anyedge recv_object] ctx=%p state=%p threads=%p\n",
                          context, (void*)state, state ? (void*)state->threads : 0);
            }
            bool trigger = true;
            if (object_handle_change_) {
                  anyedge_object_value*value =
                        get_object_value(state->last_value_[port.port()]);
                  assert(value);
                  trigger = value->recv_object(bit);
            }
            if (trigger) {
                  run_waiting_threads_(state->threads);
                  vvp_net_t*net = port.ptr();
                  net->send_vec4(vvp_vector4_t(), context);
            }
      } else {
            if (seq_trace && context_scope_) {
                  int n = 0;
                  for (vvp_context_t c = context_scope_->live_contexts; c;
                       c = vvp_get_next_context(c)) n++;
                  fprintf(stderr,
                          "[SEQ_TRACE anyedge recv_object] recovery failed,"
                          " iterating %d live_contexts of scope=%s\n",
                          n, vpi_get_str(vpiFullName, context_scope_));
            }
            // Phase 61: skip per-context recursive delivery when that
            // context has no waiting threads.  vvp_fun_anyedge_aa::recv_object
            // only wakes threads; the upstream vvp_fun_signal_object_aa
            // already did the storage and downstream propagation.  Without
            // this gate, OT-class testbenches with many automatic contexts
            // per scope (deep fork chains) burned CPU walking
            // vthread_recover_context_for_scope chains for contexts with
            // no waiters, hanging smoke vseq at sim ~30us.
            //
            // Phase 61b: hoist the bounds check out of the loop.  All live
            // contexts of the same scope have the same allocation size, so
            // one malloc_usable_size check suffices for the head; subsequent
            // iterations can read context[context_idx_] directly.  This
            // eliminates K calls to malloc_usable_size per delivery.
            context = context_scope_->live_contexts;
            if (context) {
                  size_t need = ((size_t)context_idx_ + 1) * sizeof(void*);
                  if (need > vvp_malloc_usable_size(context)) {
                        // bounds-check fail (uninitialized scope); abandon
                        return;
                  }
            }
            while (context) {
                  vvp_fun_anyedge_state_s*state =
                        static_cast<vvp_fun_anyedge_state_s*>(context[context_idx_]);
                  if (object_handle_change_ && state) {
                        anyedge_object_value*value =
                              get_object_value(
                                    state->last_value_[port.port()]);
                        assert(value);
                        bool changed = value->recv_object(bit);
                        if (changed) {
                              run_waiting_threads_(state->threads);
                              vvp_net_t*net = port.ptr();
                              net->send_vec4(vvp_vector4_t(), context);
                        }
                  } else if (state && state->threads) {
                        recv_object(port, vvp_object_t(), context);
                  }
                  context = vvp_get_next_context(context);
            }
            if (object_handle_change_) {
                  anyedge_object_value*value =
                        get_object_value(last_value_[port.port()]);
                  assert(value);
                  value->set(bit);
            }
      }
}

vvp_fun_event_or::vvp_fun_event_or(vvp_net_t*base_net)
: base_net_(base_net)
{
}

vvp_fun_event_or::~vvp_fun_event_or()
{
}

vvp_fun_event_or_sa::vvp_fun_event_or_sa(vvp_net_t*base_net)
: vvp_fun_event_or(base_net), threads_(0)
{
}

vvp_fun_event_or_sa::~vvp_fun_event_or_sa()
{
}

vthread_t vvp_fun_event_or_sa::add_waiting_thread(vthread_t thread)
{
      if (!validate_vif_arm_(0))
            return 0;
      return vthread_add_event_wait(thread, &threads_);
}

void vvp_fun_event_or_sa::vif_cancel_waiters_(vvp_context_t)
{
      while (threads_)
            vthread_cancel_event_wait(threads_);
}

void vvp_fun_event_or_sa::recv_vec4(vvp_net_ptr_t, const vvp_vector4_t&bit,
                                    vvp_context_t)
{
      run_waiting_threads_(threads_);
      base_net_->send_vec4(bit, 0);
}

vvp_fun_event_or_aa::vvp_fun_event_or_aa(vvp_net_t*base_net)
: vvp_fun_event_or(base_net)
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
}

vvp_fun_event_or_aa::~vvp_fun_event_or_aa()
{
}

void vvp_fun_event_or_aa::alloc_instance(vvp_context_t context)
{
      vvp_set_context_item(context, context_idx_, new waitable_state_s);
}

void vvp_fun_event_or_aa::reset_instance(vvp_context_t context)
{
      clear_vif_validity_(context);
      waitable_state_s*state = static_cast<waitable_state_s*>
            (vvp_get_context_item(context, context_idx_));

      assert(state->threads == 0);
      state->threads = 0;
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_event_or_aa::free_instance(vvp_context_t context)
{
      waitable_state_s*state = static_cast<waitable_state_s*>
            (vvp_get_context_item(context, context_idx_));
      delete state;
}
#endif

vthread_t vvp_fun_event_or_aa::add_waiting_thread(vthread_t thread)
{
      waitable_state_s*state = static_cast<waitable_state_s*>
            (vthread_get_wt_context_item_scoped(context_idx_,
                                                context_scope_));

      if (!validate_vif_arm_(vthread_get_wt_context()))
            return 0;
      return vthread_add_event_wait(thread, &state->threads);
}

vvp_context_t vvp_fun_event_or_aa::vif_context_(vvp_context_t context) const
{
      return vthread_recover_context_for_scope(context, context_scope_);
}

bool vvp_fun_event_or_aa::vif_context_live_(vvp_context_t context) const
{
      return !context
            || vthread_context_live_matches_scope(context, context_scope_);
}

void vvp_fun_event_or_aa::vif_each_context_(
      const std::function<void(vvp_context_t)>&visit) const
{
      for (vvp_context_t context = context_scope_->live_contexts; context;
           context = vvp_get_next_context(context))
            visit(context);
}

bool vvp_fun_event_or_aa::vif_has_waiters_(vvp_context_t context) const
{
      context = vif_context_(context);
      waitable_state_s*state = static_cast<waitable_state_s*>(
            vvp_get_context_item(context, context_idx_));
      return state && state->threads;
}

void vvp_fun_event_or_aa::vif_cancel_waiters_(vvp_context_t context)
{
      context = vif_context_(context);
      waitable_state_s*state = static_cast<waitable_state_s*>(
            vvp_get_context_item(context, context_idx_));
      while (state && state->threads)
            vthread_cancel_event_wait(state->threads);
}

void vvp_fun_event_or_aa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                    vvp_context_t context)
{
      vvp_context_t source = context;
      __vpiScope*source_scope = automatic_event_source_scope_(source, context_scope_);
      context = scalar_event_native_context_(source, source_scope, context_scope_);
      if (context) {
            waitable_state_s*state = static_cast<waitable_state_s*>
                  (vvp_get_context_item(context, context_idx_));

            run_waiting_threads_(state->threads);
            base_net_->send_vec4(bit, context);
      } else {
            context = context_scope_->live_contexts;
            while (context) {
                  if (!source_scope ||
                      vthread_recover_stacked_context_for_scope(context, source_scope) == source)
                        recv_vec4(port, bit, context);
                  context = vvp_get_next_context(context);
            }
      }
}

vvp_fun_wait_order::vvp_fun_wait_order(unsigned nevents)
: events_(nevents, 0)
{
}

vvp_fun_wait_order::~vvp_fun_wait_order()
{
      unregister_observers_();
}

bool vvp_fun_wait_order::bind_sources_()
{
      if (sources_bound_)
	    return true;

      for (vvp_net_t*net : events_) {
	    vvp_named_event*event = net && net->fun
		  ? dynamic_cast<vvp_named_event*>(net->fun) : 0;
	    if (!event)
		  return false;
	    sources_.insert(event);
      }
      sources_bound_ = true;
      return true;
}

void vvp_fun_wait_order::register_observers_()
{
      if (registered_)
	    return;
      for (vvp_named_event*event : sources_)
	    event->add_wait_order_observer(this);
      registered_ = true;
}

void vvp_fun_wait_order::unregister_observers_()
{
      if (!registered_)
	    return;
      for (vvp_named_event*event : sources_)
	    event->remove_wait_order_observer(this);
      sources_.clear();
      if (sources_bound_) {
	    for (vvp_net_t*net : events_) {
		  vvp_named_event*event = net && net->fun
			? dynamic_cast<vvp_named_event*>(net->fun) : 0;
		  if (event)
			sources_.insert(event);
	    }
      }
      registered_ = false;
}

bool vvp_fun_wait_order::arm(vthread_t thread, vvp_code_t success,
			     vvp_code_t failure, vvp_code_t&immediate)
{
	  assert(!events_.empty());
	  if (!bind_sources_()) {
	    fprintf(stderr,
		    "runtime error: wait_order operand is not a named event\n");
	    immediate = failure;
	    return true;
	  }
      std::vector<dynamic_event_s> dynamic_events;
      for (vvp_net_t*net : events_) {
	    vvp_named_event*event = net && net->fun
		  ? dynamic_cast<vvp_named_event*>(net->fun) : nullptr;
	    assert(event);
	    dynamic_events.push_back({event, nullptr});
      }
      return arm_dynamic(thread, success, failure, dynamic_events, immediate);
}

bool vvp_fun_wait_order::arm_dynamic(vthread_t thread, vvp_code_t success,
				     vvp_code_t failure,
				     const std::vector<dynamic_event_s>&events,
				     vvp_code_t&immediate)
{
	  if (events.empty()) {
	    fprintf(stderr,
		    "runtime error: wait_order operand is not a named event\n");
	    immediate = failure;
	    return true;
      }
      for (const dynamic_event_s&item : events) {
	    if (!item.event) {
		  fprintf(stderr,
			  "runtime error: wait_order operand is not a named event\n");
		  immediate = failure;
		  return true;
	    }
      }
      auto event_triggered_now = [](vvp_named_event*event, vvp_context_t ctx) {
	    if (ctx) {
		  if (vvp_named_event_aa*automatic_event =
			  dynamic_cast<vvp_named_event_aa*>(event))
			return automatic_event->triggered_now_at_context(ctx);
	    }
	    return event->triggered_now();
      };

      vvp_context_t context = vthread_get_wt_context();
      uint64_t context_generation = vthread_context_generation(context);
      bool first_seen = event_triggered_now(events[0].event, events[0].context);
      if (first_seen && events.size() == 1) {
	    immediate = success;
	    return true;
      }

	  /* Only the first listed event may use its persistent trigger state. */
      for (size_t idx = 1; idx < events.size(); idx += 1) {
	    if (event_triggered_now(events[idx].event, events[idx].context)) {
		  immediate = failure;
		  return true;
	    }
      }

      waiter_s waiter;
      waiter.thread = thread;
      waiter.next = first_seen ? 1 : 0;
      waiter.context = context;
      waiter.context_generation = context_generation;
      waiter.success = success;
      waiter.failure = failure;
      for (const dynamic_event_s&item : events) {
	    waiter.events.push_back(item.event);
	    waiter.event_contexts.push_back(item.context);
	    waiter.event_generations.push_back(item.context
		  ? vthread_context_generation(item.context) : 0);
	    if (sources_.insert(item.event).second && registered_)
		  item.event->add_wait_order_observer(this);
      }
      waiters_.push_back(waiter);
      if (!registered_)
	    register_observers_();
      vthread_mark_resource_wait(thread, this, vvp_object_t(),
				 &vvp_fun_wait_order::cancel_waiter_);
      return false;
}

void vvp_fun_wait_order::cancel_waiter_(void*owner, vthread_t thread)
{
      vvp_fun_wait_order*self = static_cast<vvp_fun_wait_order*>(owner);
      for (std::vector<waiter_s>::iterator cur = self->waiters_.begin();
	   cur != self->waiters_.end(); ++cur) {
	    if (cur->thread == thread) {
		  self->waiters_.erase(cur);
		  if (self->waiters_.empty())
			self->unregister_observers_();
		  return;
	    }
      }
}

void vvp_fun_wait_order::cancel_context(vvp_context_t context)
{
	  std::vector<vthread_t>threads;
	  for (const waiter_s&waiter : waiters_)
	    if (waiter.context == context)
		  threads.push_back(waiter.thread);
	  for (vthread_t thread : threads)
	    vthread_cancel_resource_wait(thread);
}

void vvp_fun_wait_order::trigger(vvp_named_event*source,
				 vvp_context_t context)
{
	  uint64_t generation = vthread_context_generation(context);
      struct ready_s { vthread_t thread; vvp_code_t pc; };
      std::vector<ready_s>ready;
      for (std::vector<waiter_s>::iterator cur = waiters_.begin();
	   cur != waiters_.end();) {
	    auto matches_at = [&](size_t idx) {
		  if (cur->events[idx] != source)
			return false;
		  if (cur->event_contexts[idx]) {
			return cur->event_contexts[idx] == context
			      && cur->event_generations[idx] == generation;
		  }
		  /* Per-object and per-activation element nets are unique, so
		     their identity already separates contexts. */
		  if (dynamic_cast<vvp_named_event_dyn*>(source))
			return true;
		  if (context) {
			return cur->context == context
			      && cur->context_generation == generation;
		  }
		  return true;
	    };

	    bool complete = false;
	    vvp_code_t pc = 0;
	    if (matches_at(cur->next)) {
		  cur->next += 1;
		  if (cur->next == cur->events.size()) {
			pc = cur->success;
			complete = true;
		  }
	    } else {
		  bool repeated = false;
		  for (size_t idx = 0; idx < cur->next; idx += 1) {
			if (matches_at(idx)) {
			      repeated = true;
			      break;
			}
		  }
		  for (size_t idx = cur->next + 1;
		       !repeated && idx < cur->events.size(); idx += 1) {
			if (matches_at(idx)) {
			      pc = cur->failure;
			      complete = true;
			      break;
			}
		  }
	    }
	    if (complete) {
		  ready.push_back({cur->thread, pc});
		  cur = waiters_.erase(cur);
	    } else {
		  ++cur;
	    }
      }

	  if (waiters_.empty())
	    unregister_observers_();

	  /* Record every waiter's result before scheduling any continuation. */
      for (const ready_s&item : ready)
	    vthread_resume_resource_wait(item.thread, this, item.pc);
}

/* Only events that fired in the current slot need an expiration
 * notification. Automatic events keep their per-activation set. */
static std::set<vvp_named_event*> triggered_in_slot;

vvp_named_event::vvp_named_event(__vpiHandle*h)
{
      handle_ = h;
}

vvp_named_event::~vvp_named_event()
{
      if (triggered_observer_source_)
	    triggered_in_slot.erase(this);
}

static vvp_net_t* new_triggered_observer_source_()
{
      vvp_net_t*source = new vvp_net_t;
#ifdef CHECK_WITH_VALGRIND
      pool_local_net(source);
#endif
      return source;
}

vvp_net_t* vvp_named_event::triggered_observer_source()
{
      if (!triggered_observer_source_) {
	    triggered_observer_source_ = new_triggered_observer_source_();
	    // An alias can start observing an already triggered array element.
	    if (vvp_named_event::triggered_now())
		  triggered_in_slot.insert(this);
      }
      return triggered_observer_source_;
}

void vvp_named_event::notify_triggered_observers()
{
      if (triggered_observer_source_)
	    triggered_observer_source_->send_vec4(vvp_vector4_t(), nullptr);
}

void vvp_named_event::triggered_time_advance()
{
      notify_triggered_observers();
}

static void collect_event_wait_list_(vthread_t head,
                                     std::vector<vthread_t>&threads)
{
      for (vthread_t cur = head; cur; cur = vthread_event_wait_next(cur))
            threads.push_back(cur);
}

void vvp_named_event_triggered_time_advance()
{
      // The scheduler has already advanced time, so every timestamp read
      // sees the new slot even during the first expiration notification.
      std::set<vvp_named_event*> expired;
      expired.swap(triggered_in_slot);
      for (vvp_named_event*event : expired)
            event->triggered_time_advance();
}

vvp_named_event_sa::vvp_named_event_sa(__vpiHandle*h)
: vvp_named_event(h), threads_(0), triggered_change_threads_(0)
{
}

vvp_named_event_sa::~vvp_named_event_sa()
{
      if (vvp_named_event_sa*owner = queue_owner_(alias_))
            owner->alias_watchers_.erase(this);
      for (vvp_named_event_sa*watcher : alias_watchers_)
            if (watcher->alias_ == nullptr || queue_owner_(watcher->alias_) != this)
                  watcher->alias_watchers_.erase(this);
      triggered_in_slot.erase(this);
      while (triggered_change_threads_)
            vthread_cancel_event_wait(triggered_change_threads_);
      while (triggered_parked_threads_)
            vthread_cancel_event_wait(triggered_parked_threads_);
}

vvp_named_event_sa* vvp_named_event_sa::queue_owner_(vvp_net_t*net)
{
      return net ? dynamic_cast<vvp_named_event_sa*>(net->fun) : nullptr;
}

/* A later wait or trigger follows the assignment; a process already
 * waiting stays on the queue it waited on (15.5.5.1). */
void vvp_named_event_sa::assign(vvp_net_t*dst, vvp_net_t*src)
{
      vvp_named_event_sa*dfun = queue_owner_(dst);
      if (!dfun)
            return;
      vvp_named_event_sa*sfun = queue_owner_(src);
      vvp_net_t*queue = sfun ? sfun->queue(src) : nullptr;
	// An element of an event array owns its queue and is never an alias.
      if (!sfun && element_owner_(src))
	    queue = src;
      if (dfun->queue(dst) == queue)
	    return;
      if (vvp_named_event_sa*old_owner = queue_owner_(dfun->alias_))
            old_owner->alias_watchers_.erase(dfun);
      dfun->detached_ = queue == nullptr;
      dfun->alias_ = queue == dst ? nullptr : queue;
      if (vvp_named_event_sa*new_owner = queue_owner_(dfun->alias_))
            new_owner->alias_watchers_.insert(dfun);
      if (dfun->triggered_binding_source_)
	    dfun->triggered_binding_source_->send_vec4(vvp_vector4_t(), nullptr);
}

vvp_net_t* vvp_named_event_sa::triggered_binding_source()
{
      if (!triggered_binding_source_)
	    triggered_binding_source_ = new_triggered_observer_source_();
      return triggered_binding_source_;
}

/* The array-element event whose queue NET is, if it is one. */
vvp_named_event_dyn* vvp_named_event_sa::element_owner_(vvp_net_t*net)
{
      return net ? dynamic_cast<vvp_named_event_dyn*>(net->fun) : nullptr;
}

vthread_t vvp_named_event_sa::add_local_waiter_(vthread_t thread)
{
      return vthread_add_event_wait(thread, &threads_);
}

/* Waiting on a null event is undefined (15.5.5.2): it blocks forever. */
vthread_t vvp_named_event_sa::add_waiting_thread(vthread_t thread)
{
      if (vvp_named_event_sa*owner = queue_owner_(alias_))
            return owner->add_local_waiter_(thread);
      if (vvp_named_event_dyn*element = element_owner_(alias_))
            return element->add_waiting_thread(thread);
      return add_local_waiter_(thread);
}

bool vvp_named_event_sa::triggered_now(void) const
{
      if (detached_)
            return false;
      if (vvp_named_event_sa*owner = queue_owner_(alias_))
            return owner->vvp_named_event::triggered_now();
      if (vvp_named_event_dyn*element = element_owner_(alias_))
            return element->triggered_now();
      return vvp_named_event::triggered_now();
}

void vvp_named_event_sa::collect_waiting_threads(
      std::vector<vthread_t>&threads) const
{
      collect_event_wait_list_(threads_, threads);
}

/* Resolve a static alias once, then sample and register on that owner. A
 * waiter armed while the property is already true is parked: end-of-slot
 * expiration is not a reevaluation point (IEEE 1800-2017/2023 15.5.3), so
 * only a later 0->1 trigger can release a parked waiter. */
vthread_t vvp_named_event_sa::add_triggered_change_waiter(vthread_t thread)
{
      vvp_named_event_sa*owner = queue_owner_(alias_);
      if (!owner)
            owner = this;
      if (owner->vvp_named_event::triggered_now())
            return vthread_add_event_wait(thread,
                                          &owner->triggered_parked_threads_);
      return vthread_add_event_wait(thread,
                                    &owner->triggered_change_threads_);
}

/* Expiration notifies assertion observers only; it must not wake a
 * procedural @(e.triggered) waiter. */
void vvp_named_event_sa::triggered_time_advance()
{
      vvp_named_event::triggered_time_advance();
}

void vvp_named_event::note_triggered(void)
{
      last_trigger_time_ = schedule_simtime();
      ever_triggered_ = true;
}

void vvp_named_event::add_wait_order_observer(vvp_fun_wait_order*observer)
{
      wait_order_observers_.insert(observer);
}

void vvp_named_event::remove_wait_order_observer(vvp_fun_wait_order*observer)
{
      wait_order_observers_.erase(observer);
}

void vvp_named_event::notify_wait_order_observers(vvp_context_t context)
{
      std::vector<vvp_fun_wait_order*>observers(wait_order_observers_.begin(),
						 wait_order_observers_.end());
      for (vvp_fun_wait_order*observer : observers)
	    observer->trigger(this, context);
}

void vvp_named_event::cancel_wait_order_context(vvp_context_t context)
{
      std::vector<vvp_fun_wait_order*>observers(wait_order_observers_.begin(),
						 wait_order_observers_.end());
      for (vvp_fun_wait_order*observer : observers)
	    observer->cancel_context(context);
}

bool vvp_named_event::triggered_now(void) const
{
      return ever_triggered_ && last_trigger_time_ == schedule_simtime();
}

/* Triggering a null event has no effect (15.5.5.2). */
void vvp_named_event_sa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                   vvp_context_t)
{
      if (detached_)
            return;
      if (vvp_named_event_sa*owner = queue_owner_(alias_)) {
            owner->deliver_(vvp_net_ptr_t(alias_, 0), bit);
            return;
      }
      if (vvp_named_event_dyn*element = element_owner_(alias_)) {
            element->recv_vec4(vvp_net_ptr_t(alias_, 0), bit, 0);
            return;
      }
      deliver_(port, bit);
}

void vvp_named_event_sa::deliver_(vvp_net_ptr_t port, const vvp_vector4_t&bit)
{
      bool first_trigger = !vvp_named_event::triggered_now();
      note_triggered();
      notify_wait_order_observers(0);
      if (first_trigger) {
            triggered_in_slot.insert(this);
            vthread_schedule_event_waiters(triggered_change_threads_);
            notify_triggered_observers();
      }
      std::vector<vvp_named_event_sa*> watchers(alias_watchers_.begin(),
						 alias_watchers_.end());
      for (vvp_named_event_sa*watcher : watchers)
	    vvp_run_event_bridges(watcher);
      run_waiting_threads_(threads_);
      vvp_net_t*net = port.ptr();
      net->send_vec4(bit, 0);

      __vpiNamedEvent*obj = dynamic_cast<__vpiNamedEvent*>(handle_);
      assert(obj);
      obj->run_vpi_callbacks();
}

vvp_named_event_aa::vvp_named_event_aa(__vpiHandle*h)
: vvp_named_event(h)
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
}

vvp_named_event_aa::~vvp_named_event_aa()
{
      for (named_event_aa_state_s*state : active_states_) {
	    cancel_wait_order_context(state->context);
            while (state->triggered_change_threads)
                  vthread_cancel_event_wait(state->triggered_change_threads);
            while (state->triggered_parked_threads)
                  vthread_cancel_event_wait(state->triggered_parked_threads);
      }
}

void vvp_named_event_aa::alloc_instance(vvp_context_t context)
{
      named_event_aa_state_s*state = new named_event_aa_state_s;
      state->context = context;
      active_states_.insert(state);
      vvp_set_context_item(context, context_idx_, state);
}

void vvp_named_event_aa::reset_instance(vvp_context_t context)
{
      cancel_wait_order_context(context);
      named_event_aa_state_s*state = static_cast<named_event_aa_state_s*>
            (vvp_get_context_item(context, context_idx_));

      while (state->triggered_change_threads)
            vthread_cancel_event_wait(state->triggered_change_threads);
      while (state->triggered_parked_threads)
            vthread_cancel_event_wait(state->triggered_parked_threads);
      assert(state->threads == 0);
      state->threads = 0;
      state->last_trigger_time = 0;
      state->ever_triggered = false;
}

#ifdef CHECK_WITH_VALGRIND
void vvp_named_event_aa::free_instance(vvp_context_t context)
{
      cancel_wait_order_context(context);
      named_event_aa_state_s*state = static_cast<named_event_aa_state_s*>
            (vvp_get_context_item(context, context_idx_));
      while (state->triggered_parked_threads)
            vthread_cancel_event_wait(state->triggered_parked_threads);
      active_states_.erase(state);
      delete state;
}
#endif

vthread_t vvp_named_event_aa::add_waiting_thread(vthread_t thread)
{
      waitable_state_s*state = static_cast<waitable_state_s*>
            (vthread_get_wt_context_item_scoped(context_idx_,
                                                context_scope_));

      return vthread_add_event_wait(thread, &state->threads);
}

vthread_t vvp_named_event_aa::add_triggered_change_waiter(vthread_t thread)
{
      named_event_aa_state_s*state = static_cast<named_event_aa_state_s*>
            (vthread_get_wt_context_item_scoped(context_idx_, context_scope_));
      assert(state);
      if (triggered_now())
            return vthread_add_event_wait(thread,
                                          &state->triggered_parked_threads);
      return vthread_add_event_wait(thread, &state->triggered_change_threads);
}

bool vvp_named_event_aa::triggered_now(void) const
{
      const named_event_aa_state_s*state = static_cast<const named_event_aa_state_s*>
            (vthread_get_rd_context_item_scoped(context_idx_, context_scope_));
      return state && state->ever_triggered
            && state->last_trigger_time == schedule_simtime();
}

bool vvp_named_event_aa::triggered_now_at_context(vvp_context_t context) const
{
      const named_event_aa_state_s*state = static_cast<const named_event_aa_state_s*>
            (vvp_get_context_item(context, context_idx_));
      return state && state->ever_triggered
            && state->last_trigger_time == schedule_simtime();
}

vvp_context_t vvp_named_event_aa::capture_context(
      vvp_context_t candidate) const
{
      return recover_automatic_event_context_(candidate, context_scope_,
					       "event-handle argument");
}

bool vvp_named_event_aa::add_waiting_thread_at_context(
      vthread_t thread, vvp_context_t context, vthread_t&next)
{
      named_event_aa_state_s*state = static_cast<named_event_aa_state_s*>(
	    vvp_get_context_item(context, context_idx_));
      if (!state) return false;
      next = vthread_add_event_wait(thread, &state->threads);
      return true;
}

void vvp_named_event_aa::collect_waiting_threads(
      std::vector<vthread_t>&threads) const
{
      for (const named_event_aa_state_s*state : active_states_)
            collect_event_wait_list_(state->threads, threads);
}

vvp_named_event_dyn::vvp_named_event_dyn()
: vvp_named_event(0), threads_(0)
{
}

vvp_named_event_dyn::~vvp_named_event_dyn()
{
}

vthread_t vvp_named_event_dyn::add_waiting_thread(vthread_t thread)
{
      return vthread_add_event_wait(thread, &threads_);
}

vvp_event_handle::vvp_event_handle(vvp_net_t*net, vvp_context_t context)
: net_(net), context_(context)
{
}

vvp_event_handle::~vvp_event_handle()
{
}

vvp_object*vvp_event_handle::duplicate() const
{
      return new vvp_event_handle(net_, context_);
}

void vvp_event_handle::shallow_copy(const vvp_object*that)
{
      const vvp_event_handle*src = dynamic_cast<const vvp_event_handle*>(that);
      assert(src);
      net_ = src->net_;
      context_ = src->context_;
}

void vvp_named_event_dyn::collect_waiting_threads(
      std::vector<vthread_t>&threads) const
{
      collect_event_wait_list_(threads_, threads);
}

void vvp_named_event_dyn::recv_vec4(vvp_net_ptr_t, const vvp_vector4_t&,
                                    vvp_context_t context)
{
      const bool first_observed_trigger =
	    has_triggered_observer_source() && !triggered_now();
      note_triggered();
      if (first_observed_trigger) {
	    triggered_in_slot.insert(this);
	    notify_triggered_observers();
      }
      notify_wait_order_observers(context);
      run_waiting_threads_(threads_);
	/* Class events have no VPI handle. Named-event array slots attach
	   their member handle when VPI first resolves that element. */
      if (handle_) {
	    __vpiNamedEvent*obj = dynamic_cast<__vpiNamedEvent*>(handle_);
	    assert(obj);
	    obj->run_vpi_callbacks();
      }
}

/*
 * Named-event array element storage (IEEE 1800-2017 6.20): each element
 * of an unpacked array of events (`event arr[3];`) is its own
 * independent named event. The compiler assigns each element a
 * contiguous design-global slot (NetEvent::set_event_array()); this flat
 * table maps that slot to a lazily-allocated vvp_net_t/vvp_named_event_dyn,
 * exactly like vvp_cobject::get_inst_event() does for per-instance class
 * events, but keyed globally rather than per-object (there is only ever
 * one instance of a module-level event array, so no per-object map is
 * needed). Like every other vvp_net_t, these are never individually
 * freed -- they persist for the life of the simulation.
 */
static std::vector<vvp_net_t*> event_array_slots_;

vvp_net_t* event_array_slot_net(uint32_t slot)
{
      if (slot >= event_array_slots_.size())
	    event_array_slots_.resize(slot+1, 0);

      vvp_net_t*net = event_array_slots_[slot];
      if (!net) {
	    net = new vvp_net_t;
	    net->fun = new vvp_named_event_dyn;
	    event_array_slots_[slot] = net;
      }
      return net;
}

/*
 * Per-activation element storage for an AUTOMATIC named-event array
 * (IEEE 1800-2017 6.21, 1800-2023 6.20; vpiAutomatic 37.41/37.43). The
 * slot run assigned to the declaration stays the declaration key, but each
 * activation of the owning scope gets its own element nets through the
 * standard automatic context hooks: alloc_instance builds fresh state for a
 * new context, reset_instance detaches the previous activation's elements
 * when a recycled context is reused. Element nets are vvp_net_t nodes, like
 * every other one, and are never individually freed: a pending nonblocking
 * trigger captured an element net at enqueue time must keep delivering to
 * that exact queue even after the activation exits or its storage is reused.
 */
struct event_array_aa_state_s {
      std::vector<vvp_net_t*> nets;
};

class named_event_array_aa : public automatic_hooks_s {

    public:
      named_event_array_aa(unsigned count);
      ~named_event_array_aa() override;

      void alloc_instance(vvp_context_t context) override;
      void reset_instance(vvp_context_t context) override;
#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override;
#endif

      unsigned count() const { return count_; }
      __vpiScope*context_scope() const { return context_scope_; }

	// The element net of one activation, created on first use.
      vvp_net_t*element_net(vvp_context_t context, unsigned offset);

    private:
      unsigned count_;
      __vpiScope*context_scope_;
      unsigned context_idx_;
};

/* Declaration-keyed registry of automatic arrays (base slot -> item).
   Static arrays are absent and resolve through the flat slot table. */
static std::map<uint32_t, named_event_array_aa*> event_array_aa_items_;

named_event_array_aa::named_event_array_aa(unsigned count)
: count_(count)
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
}

named_event_array_aa::~named_event_array_aa()
{
}

void named_event_array_aa::alloc_instance(vvp_context_t context)
{
      event_array_aa_state_s*state = new event_array_aa_state_s;
      state->nets.assign(count_, 0);
      vvp_set_context_item(context, context_idx_, state);
}

void named_event_array_aa::reset_instance(vvp_context_t context)
{
      event_array_aa_state_s*state = static_cast<event_array_aa_state_s*>
	    (vvp_get_context_item(context, context_idx_));
      if (!state)
	    return;
	/* Detach the ending activation's elements. The element nets
	   themselves persist (they may still be the captured target of a
	   pending delayed trigger); the next activation gets fresh nets. */
      state->nets.assign(count_, 0);
}

#ifdef CHECK_WITH_VALGRIND
void named_event_array_aa::free_instance(vvp_context_t context)
{
      event_array_aa_state_s*state = static_cast<event_array_aa_state_s*>
	    (vvp_get_context_item(context, context_idx_));
      delete state;
      vvp_set_context_item(context, context_idx_, 0);
}
#endif

vvp_net_t* named_event_array_aa::element_net(vvp_context_t context,
					     unsigned offset)
{
      assert(offset < count_);
      event_array_aa_state_s*state = static_cast<event_array_aa_state_s*>
	    (vvp_get_context_item(context, context_idx_));
      if (!state) {
	    state = new event_array_aa_state_s;
	    state->nets.assign(count_, 0);
	    vvp_set_context_item(context, context_idx_, state);
      }
      vvp_net_t*net = state->nets[offset];
      if (!net) {
	    net = new vvp_net_t;
	    net->fun = new vvp_named_event_dyn;
	    state->nets[offset] = net;
      }
      return net;
}

vvp_net_t* event_array_element_net(vvp_context_t candidate,
				   uint32_t base, unsigned index)
{
      std::map<uint32_t, named_event_array_aa*>::const_iterator it
	    = event_array_aa_items_.find(base);
      if (it == event_array_aa_items_.end())
	    return event_array_slot_net(base + index);

      named_event_array_aa*aa = it->second;
      if (index >= aa->count())
	    return event_array_null_net();

	/* Automatic array: resolve the element in the exact owner context
	   of the declaring scope (6.21 lifetime). */
      vvp_context_t context = vthread_recover_context_for_scope(candidate,
								aa->context_scope());
      if (!context)
	    return 0;
      return aa->element_net(context, index);
}

vvp_net_t* event_array_null_net()
{
      static vvp_net_t*net = 0;
      if (!net) {
	    net = new vvp_net_t;
	    net->fun = new vvp_named_event_dyn;
      }
      return net;
}

void vvp_named_event_aa::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                   vvp_context_t context)
{
      context = recover_automatic_event_context_(context, context_scope_,
                                                 "recv-named-event-aa");
      assert(context);

      named_event_aa_state_s*state = static_cast<named_event_aa_state_s*>
            (vvp_get_context_item(context, context_idx_));

      bool first_trigger = !state->ever_triggered
            || state->last_trigger_time != schedule_simtime();
      state->last_trigger_time = schedule_simtime();
      state->ever_triggered = true;
      notify_wait_order_observers(context);
      if (first_trigger) {
            vthread_schedule_event_waiters(state->triggered_change_threads);
      }
      run_waiting_threads_(state->threads);
      vvp_net_t*net = port.ptr();
      net->send_vec4(bit, context);
}

/*
**  Create an event functor
**  edge:  compile_event(label, type, argc, argv, debug_flag)
**  or:    compile_event(label, NULL, argc, argv, debug_flag)
**
**  Named events are handled elsewhere.
*/

static void compile_event_or(char*label, unsigned argc, struct symb_s*argv);

namespace {

struct vif_proxy_state_s {
      explicit vif_proxy_state_s(unsigned width)
      : source(0), relay(0), value(width, BIT4_X) { }

      vvp_net_t*source;
      vvp_net_t*relay;
      vvp_object_t root;
      vvp_vector4_t value;
};

class vvp_fun_vif_proxy;

class vvp_fun_vif_proxy_source : public vvp_net_fun_t {
    public:
      vvp_fun_vif_proxy_source(vvp_fun_vif_proxy*owner,
                               vif_proxy_state_s*state,
                               vvp_context_t context, __vpiScope*scope)
      : owner_(owner), state_(state), context_(context), scope_(scope) { }

      void recv_vec4(vvp_net_ptr_t, const vvp_vector4_t&,
                     vvp_context_t) override;
      void recv_vec4_pv(vvp_net_ptr_t, const vvp_vector4_t&, unsigned,
                        unsigned, vvp_context_t) override;

    private:
      vvp_fun_vif_proxy*owner_;
      vif_proxy_state_s*state_;
      vvp_context_t context_;
      __vpiScope*scope_;
};

class vvp_fun_vif_proxy : public vvp_net_fun_t {
    public:
      vvp_fun_vif_proxy(vvp_net_t*net, vvp_net_t*valid_net, unsigned width,
                        const std::vector<unsigned>&path,
                        unsigned member, unsigned word)
      : net_(net), valid_net_(valid_net), width_(width), path_(path),
        member_(member), word_(word) { }

      void source_vec4(vif_proxy_state_s*state, vvp_net_t*relay,
                       const vvp_vector4_t&value, vvp_context_t context)
      {
            if (!state || state->relay != relay || !state->source)
                  return;
            state->value = value;
            net_->send_vec4(value, context);
      }

      void source_vec4_pv(vif_proxy_state_s*state, vvp_net_t*relay,
                          const vvp_vector4_t&value, unsigned base,
                          vvp_context_t context)
      {
            if (!state || state->relay != relay || !state->source)
                  return;
            state->value.set_vec(base, value);
            net_->send_vec4(state->value, context);
      }

    protected:
      void initialize_state(vif_proxy_state_s*state, vvp_context_t context,
                            __vpiScope*scope)
      {
            assert(state && !state->relay);
            state->relay = new vvp_net_t;
            state->relay->fun =
                  new vvp_fun_vif_proxy_source(this, state, context, scope);
      }

      void unbind(vif_proxy_state_s*state)
      {
            if (state->source && state->relay)
                  state->source->unlink(vvp_net_ptr_t(state->relay, 0));
            state->source = 0;
            state->root.reset();
      }

      void dispose_state(vif_proxy_state_s*state)
      {
            unbind(state);
            if (state->relay) {
                  delete state->relay->fun;
                  delete state->relay;
                  state->relay = 0;
            }
      }

      void bind(vif_proxy_state_s*state, const vvp_object_t&root,
                vvp_context_t context)
      {
            if (!state)
                  return;
            unbind(state);
            state->root = root;

            vvp_object_t object = root;
            for (unsigned idx = 0; idx < path_.size(); ++idx) {
                  vvp_cobject*cobj = object.peek<vvp_cobject>();
                  if (!cobj) {
                        publish_x_(state, context);
                        return;
                  }
                  vvp_object_t next;
                  cobj->get_object(path_[idx], next, 0);
                  object = next;
            }

            vvp_vinterface*vif = object.peek<vvp_vinterface>();
            vvp_net_t*source = 0;
            vvp_vector4_t seed;
            if (!vif || !vif->get_vec4_source(member_, word_, source, seed)) {
                  publish_x_(state, context);
                  return;
            }

            state->source = source;
            state->value = seed;
            source->link(vvp_net_ptr_t(state->relay, 0));
            net_->send_vec4(seed, context);
            valid_net_->send_vec4(vvp_vector4_t(1, BIT4_1), context);
      }

    private:
      void publish_x_(vif_proxy_state_s*state, vvp_context_t context)
      {
            state->value = vvp_vector4_t(width_, BIT4_X);
            valid_net_->send_vec4(vvp_vector4_t(1, BIT4_0), context);
            net_->send_vec4(state->value, context);
      }

    protected:
      vvp_net_t*net_;
      vvp_net_t*valid_net_;
      unsigned width_;
      std::vector<unsigned> path_;
      unsigned member_;
      unsigned word_;
};

void vvp_fun_vif_proxy_source::recv_vec4(vvp_net_ptr_t port,
                                         const vvp_vector4_t&value,
                                         vvp_context_t)
{
      if (context_
          && vthread_recover_context_for_scope(context_, scope_) != context_)
            return;
      owner_->source_vec4(state_, port.ptr(), value, context_);
}

void vvp_fun_vif_proxy_source::recv_vec4_pv(vvp_net_ptr_t port,
                                            const vvp_vector4_t&value,
                                            unsigned base, unsigned,
                                            vvp_context_t)
{
      if (context_
          && vthread_recover_context_for_scope(context_, scope_) != context_)
            return;
      owner_->source_vec4_pv(state_, port.ptr(), value, base, context_);
}

class vvp_fun_vif_proxy_sa : public vvp_fun_vif_proxy {
    public:
      vvp_fun_vif_proxy_sa(vvp_net_t*net, vvp_net_t*valid_net, unsigned width,
                           const std::vector<unsigned>&path,
                           unsigned member, unsigned word)
      : vvp_fun_vif_proxy(net, valid_net, width, path, member, word), state_(width)
      {
            initialize_state(&state_, 0, 0);
      }

      ~vvp_fun_vif_proxy_sa() override { dispose_state(&state_); }

      void recv_object(vvp_net_ptr_t, vvp_object_t value,
                       vvp_context_t) override
      {
            bind(&state_, value, 0);
      }

    private:
      vif_proxy_state_s state_;
};

class vvp_fun_vif_proxy_aa : public vvp_fun_vif_proxy,
                             public automatic_hooks_s {
    public:
      vvp_fun_vif_proxy_aa(vvp_net_t*net, vvp_net_t*valid_net, unsigned width,
                           const std::vector<unsigned>&path,
                           unsigned member, unsigned word)
      : vvp_fun_vif_proxy(net, valid_net, width, path, member, word),
        root_net_(0)
      {
            context_scope_ = vpip_peek_context_scope();
            context_idx_ = vpip_add_item_to_context(this, context_scope_);
      }

      vvp_net_t**root_ref() { return &root_net_; }

      void alloc_instance(vvp_context_t context) override
      {
            vif_proxy_state_s*state = new vif_proxy_state_s(width_);
            initialize_state(state, context, context_scope_);
            vvp_set_context_item(context, context_idx_, state);
      }

      void initialize_instance(vvp_context_t context) override
      {
            vvp_object_t root = default_root_;
            if (root_net_) {
                  vvp_fun_signal_object_aa*automatic_root =
                        dynamic_cast<vvp_fun_signal_object_aa*>(root_net_->fun);
                  if (automatic_root)
                        root = automatic_root->peek_object(context);
            }
            bind(get_state_(context), root, context);
      }

      void reset_instance(vvp_context_t context) override
      {
            vif_proxy_state_s*state = get_state_(context);
            if (state) {
                  unbind(state);
                  state->value = vvp_vector4_t(width_, BIT4_X);
            }
      }

#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override
      {
            vif_proxy_state_s*state = get_state_(context);
            if (state)
                  dispose_state(state);
            delete state;
      }
#endif

      void recv_object(vvp_net_ptr_t, vvp_object_t value,
                       vvp_context_t context) override
      {
            bool automatic_source = root_net_
                  && dynamic_cast<vvp_fun_signal_object_aa*>(
                        root_net_->fun) != 0;
            __vpiScope*source_scope = automatic_source
                  ? automatic_event_source_scope_(context, context_scope_) : 0;
            /* A static source is shared by all activations and is the only
               valid seed for activations created after this publication.
               Never seed one automatic activation from another's root. */
            if (!source_scope)
                  default_root_ = value;
            vvp_context_t resolved = scalar_event_native_context_(
                  context, source_scope, context_scope_);
            if (resolved) {
                  bind(get_state_(resolved), value, resolved);
                  return;
            }

            /* A static root changes every activation and seeds future ones.
               An ancestor-automatic root changes only descendants of that
               source activation. */
            for (vvp_context_t scan = context_scope_->live_contexts; scan;
                 scan = vvp_get_next_context(scan)) {
                  if (source_scope
                      && vthread_recover_stacked_context_for_scope(
                              scan, source_scope) != context)
                        continue;
                  vif_proxy_state_s*state = get_state_(scan);
                  if (state)
                        bind(state, value, scan);
            }
      }

    private:
      vif_proxy_state_s*get_state_(vvp_context_t context) const
      {
            return static_cast<vif_proxy_state_s*>(
                  vvp_get_context_item(context, context_idx_));
      }

      __vpiScope*context_scope_;
      unsigned context_idx_;
      vvp_object_t default_root_;
      vvp_net_t*root_net_;
};

} // namespace

namespace {

class vvp_fun_event_valid : public vvp_net_fun_t {
    public:
      vvp_fun_event_valid() : target_(0), attached_(false) { }

      vvp_net_t**target_ref() { return &target_; }
      void set_target(vvp_net_t*target) { target_ = target; }
      void mark_attached() { attached_ = true; }

      void recv_vec4(vvp_net_ptr_t, const vvp_vector4_t&value,
                     vvp_context_t context) override
      {
            if (vvp_event_cone_dispatch_active()) {
                  vvp_event_enqueue_valid(this, context,
                        [this, value, context]() {
                        recv_valid_(value, context);
                  });
                  return;
            }
            recv_valid_(value, context);
      }

    private:
      void recv_valid_(const vvp_vector4_t&value, vvp_context_t context)
      {
            waitable_hooks_s*waitable = target_
                  ? (target_->fun ? target_->fun->as_waitable() : 0) : 0;
            if (!waitable) {
                  fprintf(stderr, "runtime error: .eventvalid target is not waitable\n");
                  if (!schedule_finished())
                        schedule_finish(1);
                  return;
            }
            if (!attached_) {
                  waitable->attach_vif_validity();
                  attached_ = true;
            }
            waitable->recv_vif_validity(value, context);
      }

      vvp_net_t*target_;
      bool attached_;
};

} // namespace

void compile_event_valid(char*event_label, char*valid_label)
{
      vvp_net_t*monitor = new vvp_net_t;
      vvp_fun_event_valid*fun = new vvp_fun_event_valid;
      monitor->fun = fun;
      vvp_net_t*target = vvp_net_lookup(event_label);
      if (target) {
            fun->set_target(target);
            waitable_hooks_s*waitable =
                  (target->fun ? target->fun->as_waitable() : 0);
            if (waitable) {
                  waitable->attach_vif_validity();
                  fun->mark_attached();
            }
            free(event_label);
      } else {
            functor_ref_lookup(fun->target_ref(), event_label);
      }
      input_connect(monitor, 0, valid_label);
}

void compile_vif_proxy(char*label, char*valid_label, unsigned width, char*root,
                       unsigned root_word, unsigned member, unsigned word,
                       unsigned path_count, long*raw_path)
{
      std::vector<unsigned> path;
      path.reserve(path_count);
      for (unsigned idx = 0; idx < path_count; ++idx) {
            if (raw_path[idx] < 0
                || static_cast<unsigned long>(raw_path[idx]) > UINT_MAX) {
                  fprintf(stderr, ".vifproxy path component out of range\n");
                  compile_errors += 1;
                  free(raw_path);
                  free(root);
                  free(valid_label);
                  free(label);
                  return;
            }
            path.push_back(static_cast<unsigned>(raw_path[idx]));
      }
      free(raw_path);
      /* The target has already selected ROOT_WORD in the root input nexus.
         Keep it in the textual descriptor for diagnostics/compatibility; the
         runtime must bind the connected root rather than index it again. */
      (void)root_word;

      vvp_net_t*net = new vvp_net_t;
      vvp_net_t*valid_net = new vvp_net_t;
      __vpiScope*scope = vpip_peek_context_scope();
      vvp_net_t*root_net = vvp_net_lookup(root);
      bool automatic_root = root_net
            ? dynamic_cast<vvp_fun_signal_object_aa*>(root_net->fun) != 0
            : scope && scope->has_automatic_context();
      if (automatic_root) {
            vvp_fun_vif_proxy_aa*fun = new vvp_fun_vif_proxy_aa(
                  net, valid_net, width, path, member, word);
            net->fun = fun;
            functor_ref_lookup(fun->root_ref(), strdup(root));
      } else
            net->fun = new vvp_fun_vif_proxy_sa(
                  net, valid_net, width, path, member, word);

      define_functor_symbol(label, net);
      define_functor_symbol(valid_label, valid_net);
      free(label);
      free(valid_label);
      input_connect(net, 0, root);
}

namespace {

class vvp_fun_struct_leaf : public vvp_net_fun_t, public automatic_hooks_s,
                            public vvp_gen_event_s {
    public:
      vvp_fun_struct_leaf(vvp_net_t*net, char kind, unsigned width,
                          std::vector<unsigned> path, bool array_word)
      : net_(net), kind_(kind), width_(width), path_(std::move(path)),
        array_word_(array_word), static_sample_(this, nullptr)
      {
            __vpiScope*scope = vpip_peek_context_scope();
            if (scope->has_automatic_context()) {
                  scope_ = scope;
                  context_idx_ = vpip_add_item_to_context(this, scope_);
            }
      }

      vvp_net_t** root_ref() { return &root_; }

      void run_run() override
      {
            if (array_word_) {
                  array_object_port_seed(root_, nullptr);
                  return;
            }
            if (!root_ || !vvp_fun_as_signal_object(root_->fun)) {
                  fprintf(stderr, "runtime error: .struct/leaf requires an object signal root\n");
                  vpip_set_return_value(1);
                  schedule_finish(0);
                  return;
            }
            // Static structs can be lazily constructed, so establish the
            // default member value before a procedural wait can arm.
            if (auto*root = dynamic_cast<vvp_fun_signal_object_sa*>(root_->fun))
                  publish(root->get_object(), nullptr);
      }

      void alloc_instance(vvp_context_t context) override
      {
            if (array_word_ || kind_ == 'r')
                  vvp_set_context_item(context, context_idx_,
                                       new leaf_sample(this, context));
      }

      void reset_instance(vvp_context_t context) override
      {
            if (array_word_ || kind_ == 'r')
                  sample(context).real_initialized = false;
      }

      void release_instance(vvp_context_t context) override
      {
            if (array_word_)
                  sample(context).detach();
      }

      void initialize_instance(vvp_context_t context) override
      {
            if (array_word_) {
                  array_object_port_seed(root_, context);
            } else if (auto*root = dynamic_cast<vvp_fun_signal_object_aa*>(root_->fun)) {
                  publish(root->peek_object(context), context);
            } else if (auto*ref = dynamic_cast<vvp_ref_signal_aa*>(root_->fun)) {
                  // A bound ref in an enclosing activation already has a
                  // value. A ref in this new frame will publish on binding.
                  vthread_ref_ctx_save save;
                  vthread_push_ref_context(context, &save);
                  vvp_object_t value = ref->get_object();
                  vthread_pop_ref_context(&save);
                  publish(value, context);
            }
      }

#ifdef CHECK_WITH_VALGRIND
      void free_instance(vvp_context_t context) override
      {
            if (array_word_ || kind_ == 'r')
                  delete &sample(context);
      }
#endif

      void recv_object(vvp_net_ptr_t, vvp_object_t value,
                       vvp_context_t context) override
      {
            // Static sources use the probe's shared history, including its
            // initial value for future automatic activations.
            if (!context || !scope_) {
                  publish(value, nullptr);
                  return;
            }
            __vpiScope*source = automatic_event_source_scope_(context, scope_);
            if (source == scope_) {
                  publish(value, context);
                  return;
            }
            if (!source)
                  return;
            for (vvp_context_t child = scope_->live_contexts; child;
                 child = vvp_get_next_context(child)) {
                  if (vthread_recover_stacked_context_for_scope(child, source)
                      == context)
                        publish(value, child);
            }
      }

    private:
      // Keep the relay net for the lifetime of the sample slot. touch()
      // snapshots its relay list, so a detached relay can still be called
      // until the current fanout returns.
      struct leaf_sample : vvp_net_fun_t {
            leaf_sample(vvp_fun_struct_leaf*leaf, vvp_context_t context)
            : leaf_(leaf), context_(context)
            { relay_.fun = this; }

            ~leaf_sample() override { detach(); }
            static void operator delete(void*ptr) { ::operator delete(ptr); }

            void watch(unsigned idx, const vvp_object_t&receiver)
            {
                  if (idx == receivers_.size()) {
                        if (idx == 0)
                              generation_ = vthread_context_generation(context_);
                        receivers_.push_back(receiver);
                  } else {
                        if (receivers_[idx] == receiver)
                              return;
                        receivers_[idx].peek<vvp_object>()->remove_touch_relay(&relay_);
                        receivers_[idx] = receiver;
                  }
                  receiver.peek<vvp_object>()->add_touch_relay(&relay_);
            }

            void detach()
            {
                  for (const vvp_object_t&receiver : receivers_)
                        receiver.peek<vvp_object>()->remove_touch_relay(&relay_);
                  receivers_.clear();
                  generation_ = 0;
            }

            void recv_object(vvp_net_ptr_t, vvp_object_t touched, vvp_context_t) override
            {
                  if (context_ && (!generation_
                        || vthread_context_generation(context_) != generation_))
                        return;
                  if (std::find(receivers_.begin(), receivers_.end(), touched)
                      != receivers_.end())
                        leaf_->publish(receivers_.front(), context_);
            }

            bool real_initialized = false;
            double real_value = 0;

          private:
            vvp_fun_struct_leaf*leaf_;
            vvp_context_t context_;
            uint64_t generation_ = 0;
            vvp_net_t relay_;
            std::vector<vvp_object_t> receivers_;
      };

      leaf_sample& sample(vvp_context_t context)
      {
            if (!context)
                  return static_sample_;
            return *static_cast<leaf_sample*>(
                  vvp_get_context_item(context, context_idx_));
      }

      void publish(vvp_object_t value, vvp_context_t context)
      {
            if (value.test_nil() && !array_word_)
                  return; // An automatic ref can be unbound at allocation.

            // Rebind the root and every nested receiver before publishing,
            // even when the new leaf compares equal to the old one.
            leaf_sample*subscription = array_word_ ? &sample(context) : nullptr;
            for (unsigned idx = 0; idx < path_.size(); ++idx) {
                  vvp_cobject*owner = value.peek<vvp_cobject>();
                  const class_type*type = owner ? owner->get_defn() : nullptr;
                  unsigned member = path_[idx];
                  if (!type || !type->is_struct_type() || type->is_union_type()
                      || member >= type->property_count()
                      || type->property_array_size(member) != 1)
                        break;

                  if (subscription)
                        subscription->watch(idx, value);
                  const std::string&storage = type->property_base_type(member);
                  if (idx + 1 != path_.size()) {
                        if (storage.compare(0, 3, "oc:") != 0)
                              break;
                        vvp_object_t next;
                        owner->get_object(member, next, 0);
                        value = std::move(next);
                        continue;
                  }

                  if (kind_ == 'v' && type->property_vec4_width(member) == width_) {
                        vvp_vector4_t bits;
                        owner->get_vec4(member, bits);
                        net_->send_vec4(bits, context);
                        return;
                  }
                  if (kind_ == 'r' && storage == "r") {
                        double real = owner->get_real(member);
                        leaf_sample&old = sample(context);
                        // Keep equal stored representations (including a
                        // held NaN) out of the native real comparator.
                        if (!old.real_initialized
                            || memcmp(&old.real_value, &real, sizeof real) != 0) {
                              old.real_initialized = true;
                              memcpy(&old.real_value, &real, sizeof real);
                              net_->send_real(real, context);
                        }
                        return;
                  }
                  if (kind_ == 's' && storage == "S") {
                        net_->send_string(owner->get_string(member), context);
                        return;
                  }
                  if (kind_ == 'o' && storage == "o") {
                        vvp_object_t handle;
                        owner->get_object(member, handle, 0);
                        net_->send_object(handle, context);
                        return;
                  }
                  break;
            }
            fprintf(stderr, "runtime error: invalid .struct/leaf member path or type\n");
            vpip_set_return_value(1);
            schedule_finish(0);
      }

      vvp_net_t*net_;
      vvp_net_t*root_ = nullptr;
      __vpiScope*scope_ = nullptr;
      unsigned context_idx_ = 0;
      char kind_;
      unsigned width_;
      std::vector<unsigned> path_;
      bool array_word_;
      leaf_sample static_sample_;
};

} // namespace

void compile_struct_leaf(char*label, char*root, char*kind, uint64_t width,
                         unsigned path_count, long*raw_path,
                         bool array_word, uint64_t word)
{
      const char leaf_kind = kind[0];
      bool valid = leaf_kind && kind[1] == '\0' && strchr("vrso", leaf_kind)
            && width > 0 && width <= UINT_MAX
            && (leaf_kind == 'v' || width == 1) && path_count != 0
            && (!array_word || word <= UINT_MAX)
            && !c4string_test(root) && !c8string_test(root) && !crstring_test(root);
      std::vector<unsigned> path;
      for (unsigned idx = 0; valid && idx < path_count; ++idx) {
            if (raw_path[idx] < 0
                || static_cast<unsigned long>(raw_path[idx]) > UINT_MAX)
                  valid = false;
            else
                  path.push_back(static_cast<unsigned>(raw_path[idx]));
      }
      free(raw_path);
      free(kind);
      if (valid) {
            vvp_net_t*net = new vvp_net_t;
            auto*fun = new vvp_fun_struct_leaf(net, leaf_kind, width,
                                               std::move(path), array_word);
            net->fun = fun;
            define_functor_symbol(label, net);
            if (array_word) {
                  vvp_net_t*port = compile_array_object_port(root, word);
                  *fun->root_ref() = port;
                  port->link(vvp_net_ptr_t(net, 0));
            } else {
                  functor_ref_lookup(fun->root_ref(), strdup(root));
                  input_connect(net, 0, root);
            }
            schedule_functor(fun);
      } else {
            fprintf(stderr, "invalid .struct/leaf root, kind, width or member path\n");
            compile_errors += 1;
            free(root);
      }
      free(label);
}

void compile_event(char*label, char*type, unsigned argc, struct symb_s*argv)
{
      vvp_net_fun_t*fun = 0;

      if (type == 0) {
	    compile_event_or(label, argc, argv);
	    return;
      }

      if (strcmp(type,"anyedge") == 0 || strcmp(type,"handleedge") == 0) {

            bool object_handle_change = strcmp(type,"handleedge") == 0;

	    free(type);

            __vpiScope*owner = vpip_peek_context_scope();
            if (owner && owner->has_automatic_context()) {
                  fun = new vvp_fun_anyedge_aa(object_handle_change);
            } else {
                  fun = new vvp_fun_anyedge_sa(object_handle_change);
            }

      } else {

	    vvp_fun_edge::edge_t edge_type = vvp_edge_none;

	    if (strcmp(type,"posedge") == 0)
		  edge_type = vvp_edge_posedge;
	    else if (strcmp(type,"negedge") == 0)
		  edge_type = vvp_edge_negedge;
	    else if (strcmp(type,"edge") == 0)
		  edge_type = vvp_edge_edge;

	    assert(argc <= 4);
	    free(type);

            __vpiScope*owner = vpip_peek_context_scope();
            if (owner && owner->has_automatic_context()) {
                  fun = new vvp_fun_edge_aa(edge_type);
            } else {
                  fun = new vvp_fun_edge_sa(edge_type);
            }

      }

      vvp_net_t* ptr = new vvp_net_t;
      ptr->fun = fun;

      define_functor_symbol(label, ptr);
      free(label);

      inputs_connect(ptr, argc, argv);
      free(argv);
}

static void compile_event_or(char*label, unsigned argc, struct symb_s*argv)
{
      vvp_net_t*base_net = new vvp_net_t;
      __vpiScope*owner = vpip_peek_context_scope();
      if (owner && owner->has_automatic_context()) {
            base_net->fun = new vvp_fun_event_or_aa(base_net);
      } else {
            base_net->fun = new vvp_fun_event_or_sa(base_net);
      }
      define_functor_symbol(label, base_net);
      free(label);

	/* This is a simplified version of a wide functor. We don't
	   care about the data values or what port they arrived on,
	   so we can use a single shared functor. */
      vvp_net_t*curr_net = base_net;
      for (unsigned idx = 0 ;  idx < argc ;  idx += 1) {
	    if (idx > 0 && (idx % 4) == 0) {
		  curr_net = new vvp_net_t;
		  curr_net->fun = base_net->fun;
	    }
	    input_connect(curr_net, idx % 4, argv[idx].text);
      }
      free(argv);
}

void compile_event_order(char*label, unsigned argc, struct symb_s*argv)
{
      assert(argc > 0);
      vvp_net_t*net = new vvp_net_t;
      vvp_fun_wait_order*fun = new vvp_fun_wait_order(argc);
      net->fun = fun;
      define_functor_symbol(label, net);
      free(label);

      for (unsigned idx = 0; idx < argc; idx += 1)
	    functor_ref_lookup(&fun->event_ref(idx), argv[idx].text);
      free(argv);
}

void compile_event_order_dynamic(char*label, unsigned nevents)
{
      assert(nevents > 0);
      vvp_net_t*net = new vvp_net_t;
      vvp_fun_wait_order*fun = new vvp_fun_wait_order(0);
      fun->set_dynamic_count(nevents);
      net->fun = fun;
      define_functor_symbol(label, net);
      free(label);
}

/*
 * This handles the compile of named events. This functor has no
 * inputs, it is only accessed by behavioral trigger statements, which
 * in vvp are %set instructions.
 */
void compile_named_event(char*label, char*name, int lifetime_flag,
			 bool local_flag)
{
      vvp_net_t*ptr = new vvp_net_t;

      bool use_auto = lifetime_flag > 0
		   || (lifetime_flag == 0
		       && vpip_peek_current_scope()->is_automatic());
      vpiHandle obj = vpip_make_named_event(name, ptr, use_auto);

      if (use_auto) {
            ptr->fun = new vvp_named_event_aa(obj);
      } else {
            ptr->fun = new vvp_named_event_sa(obj);
      }
      define_functor_symbol(label, ptr);
      compile_vpi_symbol(label, obj);
      if (! local_flag) vpip_attach_to_current_scope(obj);

      free(label);
      delete[] name;
}

void compile_named_event_array(char*label, char*name, int lifetime_flag,
                               unsigned base, long msb, long lsb,
                               unsigned count)
{
      bool use_auto = lifetime_flag > 0
		   || (lifetime_flag == 0
		       && vpip_peek_current_scope()->is_automatic());
      if (use_auto) {
	    /* Per-activation element state, registered through the
	       automatic context hooks (IEEE 1800-2017 6.21). The slot
	       run stays the declaration key. */
	    event_array_aa_items_[base] = new named_event_array_aa(count);
      }
      vpiHandle obj = vpip_make_named_event_array(name, base,
						   static_cast<int>(msb),
						   static_cast<int>(lsb),
						   count, use_auto);
      compile_vpi_symbol(label, obj);
      vpip_attach_to_current_scope(obj);
      free(label);
      delete[] name;
}

#ifdef CHECK_WITH_VALGRIND
void named_event_delete(__vpiHandle*handle)
{
      delete dynamic_cast<__vpiNamedEvent *>(handle);
}
#endif
