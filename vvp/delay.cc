/*
 * Copyright (c) 2005-2026 Stephen Williams <steve@icarus.com>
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

#include "delay.h"
#include "class_type.h"
#include "schedule.h"
#include "vpi_priv.h"
#include "vvp_cobject.h"
#include "vvp_net_sig.h"
#include "compile.h"
#include "vthread.h"
#include "config.h"
#ifdef CHECK_WITH_VALGRIND
#include "vvp_cleanup.h"
#endif
#include <iostream>
#include <cstdlib>
#include <algorithm>
#include <list>
#include <cstring>
#include <cassert>
#include <cmath>
#include "ivl_alloc.h"

using namespace std;

void vvp_delay_t::calculate_min_delay_()
{
      min_delay_ = rise_;
      if (fall_ < min_delay_)
	    min_delay_ = fall_;
      if (ignore_decay_) decay_ = min_delay_;
      else if (decay_ < min_delay_)
	    min_delay_ = decay_;
}

vvp_delay_t::vvp_delay_t(vvp_time64_t rise, vvp_time64_t fall)
{
      rise_ = rise;
      fall_ = fall;
      decay_= fall < rise? fall : rise;
      min_delay_ = decay_;
      ignore_decay_ = false;
}

vvp_delay_t::vvp_delay_t(vvp_time64_t rise, vvp_time64_t fall, vvp_time64_t decay)
{
      rise_ = rise;
      fall_ = fall;
      decay_= decay;
      ignore_decay_ = false;

      calculate_min_delay_();
}

void vvp_delay_t::set_ignore_decay()
{
      ignore_decay_ = true;

      calculate_min_delay_();
}

vvp_delay_t::~vvp_delay_t()
{
}

vvp_time64_t vvp_delay_t::get_delay(vvp_bit4_t from, vvp_bit4_t to) const
{
      switch (from) {
	  case BIT4_0:
	    switch (to) {
		case BIT4_0: return 0;
		case BIT4_1: return rise_;
		case BIT4_X: return min_delay_;
		case BIT4_Z: return decay_;
	    }
	    break;
	  case BIT4_1:
	    switch (to) {
		case BIT4_0: return fall_;
		case BIT4_1: return 0;
		case BIT4_X: return min_delay_;
		case BIT4_Z: return decay_;
	    }
	    break;
	  case BIT4_X:
	    switch (to) {
		case BIT4_0: return fall_;
		case BIT4_1: return rise_;
		case BIT4_X: return 0;
		case BIT4_Z: return decay_;
	    }
	    break;
	  case BIT4_Z:
	    switch (to) {
		case BIT4_0: return fall_;
		case BIT4_1: return rise_;
		case BIT4_X: return min_delay_;
		case BIT4_Z: return 0;
	    }
	    break;
      }

      assert(0);
      return 0;
}

vvp_time64_t vvp_delay_t::get_min_delay() const
{
      return min_delay_;
}

void vvp_delay_t::set_rise(vvp_time64_t val)
{
      rise_ = val;
      if (val < min_delay_) {
	    min_delay_ = val;
	    if (ignore_decay_) decay_ = val;
      } else
	    calculate_min_delay_();
}

void vvp_delay_t::set_fall(vvp_time64_t val)
{
      fall_ = val;
      if (val < min_delay_) {
	    min_delay_ = val;
	    if (ignore_decay_) decay_ = val;
      } else
	    calculate_min_delay_();
}

void vvp_delay_t::set_decay(vvp_time64_t val)
{
      assert(!ignore_decay_);

      decay_ = val;
      if (val < min_delay_)
	    min_delay_ = val;
      else
	    calculate_min_delay_();
}

/* The startup evaluation and the delayed output have independent callbacks.
 * A live receive can supersede the startup value without affecting a
 * propagation already scheduled by the ordinary inertial delay path. */
struct vvp_fun_delay::eval_state_ : public vvp_gen_event_s {
      eval_state_(vvp_fun_delay*delay, __vpiScope*expr_scope,
		  const vvp_delay_expr_t*operands, unsigned operand_count)
      : owner(delay), scope(expr_scope), count(operand_count)
      { std::copy(operands, operands + count, exprs); }

      void run_run() override
      {
	    delay_type_t type = startup_type;
	    startup_type = UNKNOWN_DELAY;
	    vvp_net_ptr_t input(owner->net_, 0);
	    switch (type) {
		case VEC4_DELAY: owner->recv_vec4(input, vec4, 0); break;
		case VEC8_DELAY: owner->recv_vec8(input, vec8); break;
		case REAL_DELAY: owner->recv_real(input, real, 0); break;
		case UNKNOWN_DELAY: break;
	    }
	    vec4 = vvp_vector4_t();
	    vec8 = vvp_vector8_t();
      }

      vvp_fun_delay*const owner;
      __vpiScope*const scope;
      const unsigned count;
      vvp_delay_expr_t exprs[3];
      delay_type_t startup_type = UNKNOWN_DELAY;
      enum { DEFERRED_INPUT = 1 };
      unsigned sampling_depth = 0;
      size_t queued = 0;
      vvp_vector4_t vec4;
      vvp_vector8_t vec8;
      double real = 0.0;
};

struct vvp_fun_delay::member_delays {
      struct step {
	    const class_type*owner;
	    size_t index;
      };
      struct operand {
	    const vvp_fun_signal_object_sa*root = nullptr;
	    std::vector<step> path;
	    bool is_real = false;
	    bool is_signed = false;
      };
      operand slots[3];
      std::unique_ptr<event_> startup;
      delay_type_t startup_type = UNKNOWN_DELAY;
};

vvp_fun_delay::vvp_fun_delay(vvp_net_t*n, unsigned width, const vvp_delay_t&d,
			     bool per_bit, bool whole_vector, bool member_delay)
: net_(n), delay_(d), per_bit_(per_bit), whole_vector_(whole_vector),
  member_delays_(member_delay ? new member_delays : nullptr)
{
      assert(!(per_bit_ && whole_vector_));
      cur_real_ = 0.0;
      if (width > 0) {
            cur_vec4_ = vvp_vector4_t(width, BIT4_X);
            cur_vec8_ = vvp_vector8_t(cur_vec4_, 6, 6);
            vpi_input_vec4_ = cur_vec4_;
            vpi_output_vec4_ = cur_vec4_;
            schedule_init_propagate(net_, cur_vec4_);
      } else {
            vpi_input_vec4_ = vvp_vector4_t(64, BIT4_X);
            vpi_output_vec4_ = vpi_input_vec4_;
            schedule_init_propagate(net_, cur_real_);
      }
      list_ = 0;
      type_ = UNKNOWN_DELAY;
      initial_ = true;
      delay_initialized_ = (member_delays_ != nullptr);
      var_delay_known_ = (member_delays_ == nullptr);
      seen_first_recv_ = false;
      pending_data_valid_ = false;
      pending_type_ = 0;
      pending_scheduled_ = false;
	// Calculate the values used when converting variable delays
	// to simulation time units.
      const __vpiScope*scope = vpip_peek_current_scope();

      int powr = scope->time_units - scope->time_precision;
      round_ = 1;
      for (int lp = 0; lp < powr; lp += 1) round_ *= 10;

      powr = scope->time_precision - vpip_get_time_precision();
      scale_ = 1;
      for (int lp = 0; lp < powr; lp += 1) scale_ *= 10;
}

bool vvp_fun_delay::bind_member_delay(unsigned slot,
				     const vvp_fun_signal_object_sa*root,
				     const std::vector<uint64_t>&path,
				     uint64_t type)
{
      if (!root || path.empty() || type > 2)
	    return false;

      const class_type*owner = root->declared_type();
      member_delays::operand operand;
      for (size_t depth = 0; depth < path.size(); depth += 1) {
	    uint64_t index = path[depth];
	    if (!owner || !owner->is_struct_type() || owner->is_union_type()
		|| index >= owner->property_count()
		|| owner->property_is_static(index)
		|| owner->property_array_size(index) != 1
		|| !owner->property_dimensions(index).empty())
		  return false;

	    const std::string&base_type = owner->property_base_type(index);
	    operand.path.push_back({owner, static_cast<size_t>(index)});
	    if (depth + 1 < path.size()) {
		  if (base_type.compare(0, 3, "oc:") != 0)
			return false;
		  owner = owner->property_declared_class_type(index);
	    } else if (type == 2) {
		  if (base_type != "r")
			return false;
	    } else if (!owner->property_vec4_width(index) || base_type == "V"
		       || (base_type[0] == 's') != (type == 1)) {
		  return false;
	    }
      }

      operand.root = root;
      operand.is_real = type == 2;
      operand.is_signed = type == 1;
      member_delays_->slots[slot] = std::move(operand);
      return true;
}

void vvp_fun_delay::set_member_delay_signal_signed(unsigned slot, bool is_signed)
{
      member_delays_->slots[slot].is_signed = is_signed;
}

static vvp_time64_t delay_from_vec4(const vvp_vector4_t&bits, bool is_signed)
{
      // Check all bits for X/Z, including any above the simulator time width.
      vvp_time64_t ticks = 0;
      if (vector4_to_value(bits, ticks) && is_signed
	  && bits.size() > 0 && bits.size() < 64
	  && bits.value(bits.size() - 1) == BIT4_1)
	    ticks |= ~vvp_time64_t(0) << bits.size();
      return ticks;
}

static vvp_time64_t delay_from_scaled_real(double value)
{
      // The real-to-vector conversion rounds at local precision.
      vvp_vector4_t bits(64, value);
      vvp_time64_t ticks = 0;
      vector4_to_value(bits, ticks);
      return ticks;
}

void vvp_fun_delay::sample_member_delays_(vvp_delay_t&delay) const
{
      for (unsigned slot = 0; slot < 3; slot += 1) {
	    const auto&operand = member_delays_->slots[slot];
	    if (!operand.root)
		  continue;

	    vvp_object_t object = operand.root->get_object();
	    vvp_time64_t ticks = 0;
	    for (size_t depth = 0; depth < operand.path.size(); depth += 1) {
		  const auto&step = operand.path[depth];
		  auto*owner = object.peek<vvp_cobject>();
		  if (!owner || owner->get_defn() != step.owner) {
			fprintf(stderr, "vvp: invalid object value for .delay/member\n");
			vpip_set_return_value(1);
			schedule_finish(1);
			return;
		  }
		  if (depth + 1 < operand.path.size()) {
			vvp_object_t next;
			owner->get_object(step.index, next, 0);
			object = std::move(next);
		  } else if (operand.is_real) {
			ticks = delay_from_scaled_real(owner->get_real(step.index)
						       * round_) * scale_;
		  } else {
			vvp_vector4_t bits;
			owner->get_vec4(step.index, bits);
			ticks = delay_from_vec4(bits, operand.is_signed) * round_ * scale_;
		  }
	    }
	    if (slot == 0) delay.set_rise(ticks);
	    else if (slot == 1) delay.set_fall(ticks);
	    else delay.set_decay(ticks);
      }
}

vvp_time64_t vvp_fun_delay::get_delay(vvp_bit4_t from, vvp_bit4_t to) const
{
      if (!member_delays_)
	    return delay_.get_delay(from, to);
      vvp_delay_t sampled(delay_);
      sample_member_delays_(sampled);
      return sampled.get_delay(from, to);
}

template <class T>
bool vvp_fun_delay::defer_member_startup_(delay_type_t type, T event_::*field,
					 const T&value)
{
      if (schedule_simulation_started()) {
	    // An Active delivery supersedes any older buffered RHS value.
	    member_delays_->startup.reset();
	    sample_member_delays_(delay_);
	    return false;
      }

      // §4.9.1, §6.8: evaluate the time-zero continuous assignment
      // after the static initializers have set the member values.
      if (!member_delays_->startup) {
	    member_delays_->startup.reset(new event_(0));
	    schedule_generic(this, 0, false);
      }
      member_delays_->startup_type = type;
      member_delays_->startup.get()->*field = value;
      return true;
}

vvp_fun_delay::~vvp_fun_delay()
{
      delete eval_;
      cancel_all_events_();

      for (bit_event_map_t::iterator bucket = bit_events_.begin();
	   bucket != bit_events_.end(); ++bucket)
	    for (bit_event_list_t::iterator cur = bucket->second.begin();
		 cur != bucket->second.end(); ++cur)
		  delete *cur;
}

void vvp_fun_delay::set_delay_exprs(__vpiScope*scope,
				    const vvp_delay_expr_t*exprs, unsigned count)
{
      assert(!eval_ && !per_bit_ && (count == 2 || count == 3));
      eval_ = new eval_state_(this, scope, exprs, count);
}

bool vvp_fun_delay::preload_(delay_type_t type)
{
      if (!schedule_in_startup()) {
	    eval_->startup_type = UNKNOWN_DELAY;
	    return false;
      }
      if (eval_->startup_type == UNKNOWN_DELAY)
	    schedule_generic(eval_, 0, false);
      eval_->startup_type = type;
      return true;
}

template<class T>
bool vvp_fun_delay::buffer_sampled_input_(vvp_net_ptr_t port, delay_type_t type,
					 const T&value, T eval_state_::*preload_value)
{
      if (port.port() == eval_state_::DEFERRED_INPUT) {
	    assert(eval_->queued);
	    eval_->queued -= 1;
	    return false;
      }

      assert(port.port() == 0);
      if (preload_(type)) {
	    eval_->*preload_value = value;
	    return true;
      }

      /* A delay function can write a signal that feeds back to its own
       * assignment. Finish the current evaluation first and queue those
       * receives (including later receives that would overtake them) in
       * Active. Sampled nodes only connect port 0, so port 1 can deliver
       * the queued data without using the legacy delay-control ports. */
      if (!eval_->sampling_depth && !eval_->queued)
	    return false;
      eval_->queued += 1;
      schedule_set_vector(vvp_net_ptr_t(net_, eval_state_::DEFERRED_INPUT), value);
      return true;
}

vvp_time64_t vvp_fun_delay::delay_ticks_(const vvp_vector4_t&value) const
{
      // Preserve the conversion used by the dynamic delay control ports.
      // An X or Z leaves the tick count at zero.
      vvp_time64_t ticks = 0;
      vector4_to_value(value, ticks);
      return ticks * round_ * scale_;
}

vvp_time64_t vvp_fun_delay::delay_ticks_(double value) const
{
      if (value > -0.5)
	    return (vvp_time64_t)(value * round_ + 0.5) * scale_;
      vvp_time64_t ticks = 0;
      if (!std::isnan(value)) {
	    vvp_vector4_t vec(8*sizeof(ticks),
			     floor(-value * round_ + 0.5) * -1 * scale_);
	    vector4_to_value(vec, ticks);
      }
      return ticks;
}

bool vvp_fun_delay::sample_delays_(vvp_delay_t&delays) const
{
      vvp_time64_t ticks[3];
      eval_->sampling_depth += 1;
      for (unsigned idx = 0; idx < eval_->count; idx += 1) {
	    const vvp_delay_expr_t&expr = eval_->exprs[idx];
	    if (!expr.code) {
		  ticks[idx] = expr.ticks;
		  continue;
	    }
	    unsigned prev = 0;
	    while (prev < idx && eval_->exprs[prev].code != expr.code)
		  prev += 1;
	    if (prev < idx) {
		  ticks[idx] = ticks[prev];
		  continue;
	    }
	    vvp_vector4_t vec;
	    double real = 0.0;
	    string str;
	    vvp_object_t obj;
	    if (!vthread_eval_thunk(0, expr.code, eval_->scope,
				   expr.real ? 'r' : 'v', vec, real, str, obj)) {
		  cerr << "vvp: continuous assignment delay expression did not complete."
		       << endl;
		  eval_->sampling_depth -= 1;
		  schedule_finish(1);
		  return false;
	    }
	    ticks[idx] = expr.real ? delay_ticks_(real) : delay_ticks_(vec);
      }
      eval_->sampling_depth -= 1;
      delays = eval_->count == 2 ? vvp_delay_t(ticks[0], ticks[1])
				 : vvp_delay_t(ticks[0], ticks[1], ticks[2]);
      return true;
}

bool vvp_fun_delay::get_delays(vvp_time64_t (&values)[3]) const
{
      vvp_delay_t delays = delay_;
      if (eval_ && schedule_simulation_started() && !sample_delays_(delays))
	    return false;
      if (member_delays_)
	    sample_member_delays_(delays);
      values[0] = delays.get_delay(BIT4_0, BIT4_1);
      values[1] = delays.get_delay(BIT4_1, BIT4_0);
      values[2] = delays.get_delay(BIT4_0, BIT4_Z);
      return true;
}

void vvp_fun_delay::initialize_udp_output(const vvp_vector4_t&bit)
{
      assert(initial_ && list_ == 0 && !per_bit_ && !whole_vector_);
      type_ = VEC4_DELAY;
      cur_vec4_ = bit;
      vpi_output_vec4_ = bit;
      cur_vec8_ = vvp_vector8_t(vvp_vector4_t(0, BIT4_X), 6, 6);
      initial_ = false;
      net_->send_vec4(bit, 0);
}

void vvp_fun_delay::cancel_all_events_(void)
{
      while (struct event_*cur = dequeue_())
	    delete cur;
}

/* A vector net declaration delay can have one independently selected delay
 * per bit. Bucket bit events by due time: insertion is logarithmic in the
 * number of distinct due times (normally at most rise/fall/turn-off), while
 * same-time insertion and indexed cancellation are constant time. */
vvp_fun_delay::bit_event_* vvp_fun_delay::enqueue_bit_(vvp_time64_t time,
						       unsigned index)
{
      std::pair<bit_event_map_t::iterator, bool> ins =
	    bit_events_.insert(std::make_pair(time, bit_event_list_t()));
      struct bit_event_*cur = new struct bit_event_(time, index);
      ins.first->second.push_back(cur);
      cur->bucket = ins.first;
      cur->position = --ins.first->second.end();
      return cur;
}

/* A superseded inertial bit event is removed in constant time through the
 * handle kept in pending_bits_. Live storage is bounded to one event per bit. */
void vvp_fun_delay::cancel_bit_(struct bit_event_*target)
{
      assert(target);
      bit_event_map_t::iterator bucket = target->bucket;
      bucket->second.erase(target->position);
      delete target;
      if (bucket->second.empty())
	    bit_events_.erase(bucket);
}

/* Per-bit transitions share one wakeup for the earliest due bit. Canceled
 * events can leave an obsolete callback because the scheduler has no cancel
 * handle. Keep every outstanding callback time so re-arming never queues a
 * duplicate callback for a later bucket after an earlier callback fires. */
void vvp_fun_delay::arm_wakeup_()
{
      if (bit_events_.empty())
	    return;

      vvp_time64_t next_time = bit_events_.begin()->first;
	/* An already scheduled earlier callback will observe this bucket and
	 * re-arm it. If the new bucket is earlier, it needs its own callback. */
      if (!wake_times_.empty() && *wake_times_.begin() <= next_time)
	    return;

      wake_times_.insert(next_time);
      schedule_generic(this, next_time-schedule_simtime(), false);
}

bool vvp_fun_delay::clean_pulse_events_(vvp_time64_t use_delay,
                                        const vvp_vector4_t&bit)
{
      if (list_ == 0) return false;

	/* If the most recent event and the new event have the same
	 * value then we need to skip the new event. */
      if (list_->next->ptr_vec4.eeq(bit)) return true;

      clean_pulse_events_(use_delay);
      return false;
}

bool vvp_fun_delay::clean_pulse_events_(vvp_time64_t use_delay,
                                        const vvp_vector8_t&bit)
{
      if (list_ == 0) return false;

	/* If the most recent event and the new event have the same
	 * value then we need to skip the new event. */
      if (list_->next->ptr_vec8.eeq(bit)) return true;

      clean_pulse_events_(use_delay);
      return false;
}

bool vvp_fun_delay::clean_pulse_events_(vvp_time64_t use_delay,
                                        double bit)
{
      if (list_ == 0) return false;

	/* If the most recent event and the new event have the same
	 * value then we need to skip the new event. */
      if (list_->next->ptr_real == bit) return true;

      clean_pulse_events_(use_delay);
      return false;
}

void vvp_fun_delay::clean_pulse_events_(vvp_time64_t use_delay)
{
      assert(list_ != 0);

      do {
	    struct event_*cur = list_->next;
	      /* If this event is far enough from the event I'm about
	         to create, then that scheduled event is not a pulse
	         to be eliminated, so we're done. */
	    if (cur->sim_time+use_delay <= use_delay+schedule_simtime())
		  break;

	    if (list_ == cur)
		  list_ = 0;
	    else
		  list_->next = cur->next;
	    delete cur;
      } while (list_);
}

void vvp_fun_delay::recv_vec4_per_bit_(const vvp_vector4_t&bit)
{
      if (type_ == UNKNOWN_DELAY) {
	    type_ = VEC4_DELAY;
	    cur_vec8_ = vvp_vector8_t(vvp_vector4_t(0, BIT4_X), 6, 6);
	    pending_bits_.resize(bit.size(), 0);
      } else {
	    assert(type_ == VEC4_DELAY);
	    assert(bit.size() == cur_vec4_.size());
	    assert(bit.size() == pending_bits_.size());
      }

      bool changed_now = false;
      for (unsigned idx = 0; idx < bit.size(); idx += 1) {
	    struct bit_event_*pending = pending_bits_[idx];
	    if (pending) {
		  if (pending->bit4_value == bit.value(idx))
			continue;
		  pending_bits_[idx] = 0;
		  cancel_bit_(pending);
	    }

	    vvp_bit4_t from = cur_vec4_.value(idx);
	    vvp_bit4_t to = bit.value(idx);
	    if (from == to)
		  continue;

	    vvp_time64_t use_delay = delay_.get_delay(from, to);
	    if (use_delay == 0) {
		  cur_vec4_.set_bit(idx, to);
		  changed_now = true;
		  continue;
	    }

	    struct bit_event_*cur = enqueue_bit_(schedule_simtime()+use_delay,
						   idx);
	    cur->bit4_value = to;
	    pending_bits_[idx] = cur;
      }

      arm_wakeup_();

      if (changed_now) {
	    initial_ = false;
	    vpi_output_vec4_ = cur_vec4_;
	    net_->send_vec4(cur_vec4_, 0);
      }
}

void vvp_fun_delay::recv_vec8_per_bit_(const vvp_vector8_t&bit)
{
      if (type_ == UNKNOWN_DELAY) {
	    type_ = VEC8_DELAY;
	    cur_vec4_ = vvp_vector4_t(0, BIT4_X);
	    pending_bits_.resize(bit.size(), 0);
      } else {
	    assert(type_ == VEC8_DELAY);
	    assert(bit.size() == cur_vec8_.size());
	    assert(bit.size() == pending_bits_.size());
      }

      bool changed_now = false;
      for (unsigned idx = 0; idx < bit.size(); idx += 1) {
	    struct bit_event_*pending = pending_bits_[idx];
	    if (pending) {
		  if (pending->scalar_value.eeq(bit.value(idx)))
			continue;
		  pending_bits_[idx] = 0;
		  cancel_bit_(pending);
	    }

	    vvp_scalar_t from = cur_vec8_.value(idx);
	    vvp_scalar_t to = bit.value(idx);
	    if (from.eeq(to))
		  continue;

	    vvp_time64_t use_delay = delay_.get_delay(from.value(), to.value());
	    if (use_delay == 0) {
		  cur_vec8_.set_bit(idx, to);
		  changed_now = true;
		  continue;
	    }

	    struct bit_event_*cur = enqueue_bit_(schedule_simtime()+use_delay,
						   idx);
	    cur->scalar_value = to;
	    pending_bits_[idx] = cur;
      }

      arm_wakeup_();

      if (changed_now) {
	    initial_ = false;
	    vpi_output_vec4_ = reduce4(cur_vec8_);
	    net_->send_vec8(cur_vec8_);
      }
}

/* IEEE 1800-2023 10.3.3 selects a delayed complete-vector continuous
 * assignment from the new RHS value: all-zero is fall, all-Z is turn-off,
 * and every other value (including any X or a mixed vector) is rise. */
vvp_time64_t vvp_fun_delay::whole_vector_delay_(const vvp_vector4_t&bit) const
{
      assert(bit.size() > 0);
      bool all_zero = true;
      bool all_z = true;
      for (unsigned idx = 0; idx < bit.size(); idx += 1) {
	    all_zero = all_zero && bit.value(idx) == BIT4_0;
	    all_z = all_z && bit.value(idx) == BIT4_Z;
      }
      if (all_zero)
	    return delay_.get_delay(BIT4_1, BIT4_0);
      if (all_z)
	    return delay_.get_delay(BIT4_0, BIT4_Z);
      return delay_.get_delay(BIT4_0, BIT4_1);
}

vvp_time64_t vvp_fun_delay::whole_vector_delay_(const vvp_vector8_t&bit) const
{
      assert(bit.size() > 0);
      bool all_zero = true;
      bool all_z = true;
      for (unsigned idx = 0; idx < bit.size(); idx += 1) {
	    vvp_bit4_t value = bit.value(idx).value();
	    all_zero = all_zero && value == BIT4_0;
	    all_z = all_z && value == BIT4_Z;
      }
      if (all_zero)
	    return delay_.get_delay(BIT4_1, BIT4_0);
      if (all_z)
	    return delay_.get_delay(BIT4_0, BIT4_Z);
      return delay_.get_delay(BIT4_0, BIT4_1);
}

void vvp_fun_delay::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                              vvp_context_t)
{
      if (port.port() == 0)
	    vpi_input_vec4_ = bit;
      if (!eval_ && port.port() > 0) {
	    // Only .delay/member records encode the delay signal's signedness.
	    bool is_signed = member_delays_
		  && member_delays_->slots[port.port() - 1].is_signed;
	    vvp_time64_t val = delay_from_vec4(bit, is_signed) * round_ * scale_;

	    switch (port.port()) {
		case 1:
		  delay_.set_rise(val);
		  break;
		case 2:
		  delay_.set_fall(val);
		  break;
		case 3:
		  delay_.set_decay(val);
		  break;
	    }

      var_delay_known_ = true;
      if (pending_data_valid_) {
	    pending_data_valid_ = false;
	    pending_scheduled_ = false;
	    vvp_net_ptr_t in(net_, 0);
	    if (pending_type_ == 1) recv_vec4(in, pending_vec4_, nullptr);
	    else if (pending_type_ == 2) recv_vec8(in, pending_vec8_);
	    else if (pending_type_ == 3) recv_real(in, pending_real_, nullptr);
      }
      	    return;
      }

      if (eval_) {
	    if (buffer_sampled_input_(port, VEC4_DELAY, bit, &eval_state_::vec4))
		  return;
	    if (!cur_vec4_.eeq(bit)
		&& !(list_ && list_->next->ptr_vec4.eeq(bit))
		&& !sample_delays_(delay_))
		  return;
      }

      if (seen_first_recv_ && !var_delay_known_ && !schedule_simulation_started()) {
	    seen_first_recv_ = true;
	    pending_vec4_ = bit;

	    pending_type_ = 1;
	    pending_data_valid_ = true;
	    if (!pending_scheduled_) {
	      pending_scheduled_ = true;
	      schedule_generic(this, 0, false);
	    }
	    return;
      }

      seen_first_recv_ = true;
      if (member_delays_ && defer_member_startup_(VEC4_DELAY, &event_::ptr_vec4, bit))
	    return;

      if (per_bit_) {
	    recv_vec4_per_bit_(bit);
	    return;
      }

      vvp_time64_t use_delay;
	/* This is an initial value so it needs to be compared to all the
	   bits (the order the bits are changed is not deterministic). */
      if (initial_) {
	    type_ = VEC4_DELAY;
            cur_vec8_ = vvp_vector8_t(vvp_vector4_t(0, BIT4_X), 6, 6);
	    if (whole_vector_) {
		  use_delay = whole_vector_delay_(bit);
	    } else {
		  vvp_bit4_t cur_val = cur_vec4_.value(0);
		  use_delay = delay_.get_delay(cur_val, bit.value(0));
		  for (unsigned idx = 1 ; idx < bit.size(); idx += 1) {
			vvp_time64_t tmp = delay_.get_delay(cur_val,
							 bit.value(idx));
			if (tmp > use_delay) use_delay = tmp;
		  }
	    }
      } else {
	    assert(type_ == VEC4_DELAY);

	      // Use as a reference for calculating the delay the
	      // current value of the output. Detect and handle the
	      // special case that the event list contains the current
	      // value as a zero-delay-remaining event.
	    const vvp_vector4_t&use_vec4 = (list_ && list_->next->sim_time == schedule_simtime())? list_->next->ptr_vec4 : cur_vec4_;

	    if (whole_vector_) {
		  use_delay = whole_vector_delay_(bit);
	    } else {
		  /* Bit-slice devices choose the longest transition delay. */
		  unsigned use_wid = use_vec4.size();
		  if (bit.size() < use_wid) use_wid = bit.size();
		  use_delay = delay_.get_delay(use_vec4.value(0), bit.value(0));
		  for (unsigned idx = 1; idx < use_wid; idx += 1) {
			vvp_time64_t tmp = delay_.get_delay(use_vec4.value(idx),
							 bit.value(idx));
			if (tmp > use_delay) use_delay = tmp;
		  }
	    }
      }

      /* A return to the value currently on the net cancels a pending pulse
       * but does not itself schedule a redundant update. This test must run
       * before the ordinary pulse filter: a same-time pending event has not
       * propagated yet and still needs to be canceled when the input returns
       * to the currently visible value. The scheduler callback is harmless;
       * it will observe the now-empty event list. */
      if (cur_vec4_.eeq(bit)) {
	    cancel_all_events_();
	    return;
      }

      /* what *should* happen here is we check to see if there is a
         transaction in the queue. This would be a pulse that needs to be
         eliminated. */
      if (clean_pulse_events_(use_delay, bit)) return;

      vvp_time64_t use_simtime = schedule_simtime() + use_delay;

	/* And propagate it. */
      if (use_delay == 0 && list_ == 0) {
	    cur_vec4_ = bit;
	    vpi_output_vec4_ = bit;
	    initial_ = false;
	    net_->send_vec4(cur_vec4_, 0);
      } else {
	    struct event_*cur = new struct event_(use_simtime);
	    cur->run_run_ptr = &vvp_fun_delay::run_run_vec4_;
	    cur->ptr_vec4 = bit;
	    enqueue_(cur);
	    schedule_generic(this, use_delay, false);
      }
}

void vvp_fun_delay::recv_vec4_pv(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
			         unsigned base, unsigned vwid, vvp_context_t ctx)
{
      recv_vec4_pv_(ptr, bit, base, vwid, ctx);
}

/* See the recv_vec4 comment above. */
void vvp_fun_delay::recv_vec8(vvp_net_ptr_t port, const vvp_vector8_t&bit)
{
      if (port.port() == 0)
	    vpi_input_vec4_ = reduce4(bit);
      if (eval_) {
	    if (buffer_sampled_input_(port, VEC8_DELAY, bit, &eval_state_::vec8))
		  return;
	    if (!cur_vec8_.eeq(bit)
		&& !(list_ && list_->next->ptr_vec8.eeq(bit))
		&& !sample_delays_(delay_))
		  return;
      } else {
	    if (port.port() > 0 && member_delays_) {
		  recv_vec4(port, reduce4(bit), nullptr);
		  return;
	    }
	    assert(port.port() == 0);
      }

      if (seen_first_recv_ && !var_delay_known_ && !schedule_simulation_started()) {
	    pending_vec8_ = bit;
	    pending_type_ = 2;
	    pending_data_valid_ = true;
	    if (!pending_scheduled_) {
	      pending_scheduled_ = true;
	      schedule_generic(this, 0, false);
	    }
	    return;
      }

      seen_first_recv_ = true;
      if (member_delays_ && defer_member_startup_(VEC8_DELAY, &event_::ptr_vec8, bit))
	    return;

      if (per_bit_) {
	    recv_vec8_per_bit_(bit);
	    return;
      }

      vvp_time64_t use_delay;
	/* This is an initial value so it needs to be compared to all the
	   bits (the order the bits are changed is not deterministic). */
      if (initial_) {
	    type_ = VEC8_DELAY;
            cur_vec4_ = vvp_vector4_t(0, BIT4_X);
	    if (whole_vector_) {
		  use_delay = whole_vector_delay_(bit);
	    } else {
		  vvp_bit4_t cur_val = cur_vec8_.value(0).value();
		  use_delay = delay_.get_delay(cur_val, bit.value(0).value());
		  for (unsigned idx = 1; idx < bit.size(); idx += 1) {
			vvp_time64_t tmp = delay_.get_delay(
			      cur_val, bit.value(idx).value());
			if (tmp > use_delay) use_delay = tmp;
		  }
	    }
      } else {
	    assert(type_ == VEC8_DELAY);

	      // Use as a reference for calculating the delay the
	      // current value of the output. Detect and handle the
	      // special case that the event list contains the current
	      // value as a zero-delay-remaining event.
	    const vvp_vector8_t&use_vec8 = (list_ && list_->next->sim_time == schedule_simtime())? list_->next->ptr_vec8 : cur_vec8_;

	    if (whole_vector_) {
		  use_delay = whole_vector_delay_(bit);
	    } else {
		  unsigned use_wid = use_vec8.size();
		  if (bit.size() < use_wid) use_wid = bit.size();
		  use_delay = delay_.get_delay(use_vec8.value(0).value(),
					       bit.value(0).value());
		  for (unsigned idx = 1; idx < use_wid; idx += 1) {
			vvp_time64_t tmp = delay_.get_delay(
			      use_vec8.value(idx).value(), bit.value(idx).value());
			if (tmp > use_delay) use_delay = tmp;
		  }
	    }
      }

      if (cur_vec8_.eeq(bit)) {
	    cancel_all_events_();
	    return;
      }

      /* what *should* happen here is we check to see if there is a
         transaction in the queue. This would be a pulse that needs to be
         eliminated. */
      if (clean_pulse_events_(use_delay, bit)) return;

      vvp_time64_t use_simtime = schedule_simtime() + use_delay;

	/* And propagate it. */
      if (use_delay == 0 && list_ == 0) {
	    cur_vec8_ = bit;
	    vpi_output_vec4_ = reduce4(bit);
	    initial_ = false;
	    net_->send_vec8(cur_vec8_);
      } else {
	    struct event_*cur = new struct event_(use_simtime);
	    cur->ptr_vec8 = bit;
	    cur->run_run_ptr = &vvp_fun_delay::run_run_vec8_;
	    enqueue_(cur);
	    schedule_generic(this, use_delay, false);
      }
}

void vvp_fun_delay::recv_vec8_pv(vvp_net_ptr_t ptr, const vvp_vector8_t&bit,
			         unsigned base, unsigned vwid)
{
      recv_vec8_pv_(ptr, bit, base, vwid);
}

void vvp_fun_delay::recv_real(vvp_net_ptr_t port, double bit,
                              vvp_context_t)
{
      if (port.port() == 0)
	    vpi_input_vec4_ = vvp_vector4_t(64, bit);
      if (!eval_ && port.port() > 0) {
	    /* If the port is not 0, then this is a delay value that
	    should be rounded and converted to an integer delay. */
	    vvp_time64_t val = 0;
	    if (member_delays_) {
		  val = delay_from_scaled_real(bit * round_) * scale_;
	    } else if (bit > -0.5) {
		  val = (vvp_time64_t) (bit * round_ + 0.5) * scale_;
	    } else if (bit != bit) {
		    // For a NaN we use the default (0).
	    } else {
		  vvp_vector4_t vec4(8*sizeof(vvp_time64_t),
		                     floor(-bit * round_ + 0.5) * -1 * scale_);
		  vector4_to_value(vec4, val);
	    }

	    switch (port.port()) {
		case 1:
		  delay_.set_rise(val);
		  break;
		case 2:
		  delay_.set_fall(val);
		  break;
		case 3:
		  delay_.set_decay(val);
		  break;
	    }

      var_delay_known_ = true;
      if (pending_data_valid_) {
	    pending_data_valid_ = false;
	    pending_scheduled_ = false;
	    vvp_net_ptr_t in(net_, 0);
	    if (pending_type_ == 1) recv_vec4(in, pending_vec4_, nullptr);
	    else if (pending_type_ == 2) recv_vec8(in, pending_vec8_);
	    else if (pending_type_ == 3) recv_real(in, pending_real_, nullptr);
      }
      	    return;
      }

      if (eval_) {
	    if (buffer_sampled_input_(port, REAL_DELAY, bit, &eval_state_::real))
		  return;
	    if (cur_real_ != bit
		&& !(list_ && list_->next->ptr_real == bit)
		&& !sample_delays_(delay_))
		  return;
      }

      if (seen_first_recv_ && !var_delay_known_ && !schedule_simulation_started()) {
	    pending_real_ = bit;

	    pending_type_ = 3;
	    pending_data_valid_ = true;
	    if (!pending_scheduled_) {
	      pending_scheduled_ = true;
	      schedule_generic(this, 0, false);
	    }
	    return;
      }

      seen_first_recv_ = true;
      if (member_delays_ && defer_member_startup_(REAL_DELAY, &event_::ptr_real, bit))
	    return;

      if (initial_) {
	    type_ = REAL_DELAY;
            cur_vec4_ = vvp_vector4_t(0, BIT4_X);
            cur_vec8_ = vvp_vector8_t(cur_vec4_, 6, 6);
      } else assert(type_ == REAL_DELAY);

      vvp_time64_t use_delay;
      use_delay = delay_.get_min_delay();

      if (cur_real_ == bit) {
	    cancel_all_events_();
	    return;
      }

      /* Eliminate glitches. */
      if (clean_pulse_events_(use_delay, bit)) return;

      vvp_time64_t use_simtime = schedule_simtime() + use_delay;

      if (use_delay == 0 && list_ == 0) {
	    cur_real_ = bit;
	    vpi_output_vec4_ = vvp_vector4_t(64, bit);
	    initial_ = false;
	    net_->send_real(cur_real_, 0);
      } else {
	    struct event_*cur = new struct event_(use_simtime);
	    cur->run_run_ptr = &vvp_fun_delay::run_run_real_;
	    cur->ptr_real = bit;
	    enqueue_(cur);

	    schedule_generic(this, use_delay, false);
      }
}

void vvp_fun_delay::run_run()
{
      if (pending_data_valid_) {
	    pending_data_valid_ = false;
	    pending_scheduled_ = false;
	    var_delay_known_ = true;
	    vvp_net_ptr_t in(net_, 0);
	    if (pending_type_ == 1) recv_vec4(in, pending_vec4_, nullptr);
	    else if (pending_type_ == 2) recv_vec8(in, pending_vec8_);
	    else if (pending_type_ == 3) recv_real(in, pending_real_, nullptr);
	    return;
      }

      if (member_delays_ && member_delays_->startup) {
	    auto startup = std::move(member_delays_->startup);
	    vvp_net_ptr_t input(net_, 0);
	    switch (member_delays_->startup_type) {
		case VEC4_DELAY: recv_vec4(input, startup->ptr_vec4, nullptr); break;
		case VEC8_DELAY: recv_vec8(input, startup->ptr_vec8); break;
		case REAL_DELAY: recv_real(input, startup->ptr_real, nullptr); break;
		default: assert(0);
	    }
	    return;
      }

      vvp_time64_t sim_time = schedule_simtime();

      /* Per-bit events with the same wake time are one vector update. This
       * prevents transient mixed values in callbacks merely because several
       * independently delayed bits happened to select the same delay. */
      if (per_bit_) {
	    /* Consume this exact callback token before inspecting the buckets.
	     * The associated event may have been canceled, leaving this callback
	     * as the only opportunity to arm a later replacement. */
	    set<vvp_time64_t>::iterator wake = wake_times_.find(sim_time);
	    if (wake == wake_times_.end())
		  return;
	    wake_times_.erase(wake);

	    bool changed = false;
	    while (!bit_events_.empty()
		   && bit_events_.begin()->first <= sim_time) {
		  bit_event_map_t::iterator bucket = bit_events_.begin();
		  for (bit_event_list_t::iterator pos = bucket->second.begin();
		       pos != bucket->second.end(); ++pos) {
			struct bit_event_*cur = *pos;
			assert(cur->bit_index < pending_bits_.size());
			if (pending_bits_[cur->bit_index] == cur)
			      pending_bits_[cur->bit_index] = 0;

			if (type_ == VEC4_DELAY)
			      cur_vec4_.set_bit(cur->bit_index,
						cur->bit4_value);
			else {
			      assert(type_ == VEC8_DELAY);
			      cur_vec8_.set_bit(cur->bit_index,
						cur->scalar_value);
			}
			delete cur;
			changed = true;
		  }
		  bit_events_.erase(bucket);
	    }

	    if (changed) {
		  if (type_ == VEC4_DELAY) {
			vpi_output_vec4_ = cur_vec4_;
			net_->send_vec4(cur_vec4_, 0);
		  } else {
			vpi_output_vec4_ = reduce4(cur_vec8_);
			net_->send_vec8(cur_vec8_);
		  }
		  initial_ = false;
	    }
	    arm_wakeup_();
	    return;
      }

      if (list_ == 0 || list_->next->sim_time > sim_time)
	    return;

      struct event_*cur = dequeue_();
      if (cur == 0)
	    return;

      (this->*(cur->run_run_ptr))(cur);
      initial_ = false;
      delete cur;
}

void vvp_fun_delay::run_run_vec4_(const struct event_*cur)
{
      cur_vec4_ = cur->ptr_vec4;
      vpi_output_vec4_ = cur_vec4_;
      net_->send_vec4(cur_vec4_, 0);
}

void vvp_fun_delay::run_run_vec8_(const struct vvp_fun_delay::event_*cur)
{
      cur_vec8_ = cur->ptr_vec8;
      vpi_output_vec4_ = reduce4(cur_vec8_);
      net_->send_vec8(cur_vec8_);
}

void vvp_fun_delay::run_run_real_(const struct vvp_fun_delay::event_*cur)
{
      cur_real_ = cur->ptr_real;
      vpi_output_vec4_ = vvp_vector4_t(64, cur_real_);
      net_->send_real(cur_real_, 0);
}

vvp_fun_modpath::vvp_fun_modpath(vvp_net_t*net, unsigned width,
				 bool showcancelled, bool ondetect)
: net_(net), input_vec4_(width, BIT4_X), cur_vec4_(input_vec4_),
  out_vec4_(input_vec4_), last_sent_(&out_vec4_),
  src_list_(0), ifnone_list_(0), pending_pulse_(0),
  has_conditional_paths_(false), has_dst_parts_(false),
  seen_change_(false), last_change_time_(0),
  showcancelled_(showcancelled), ondetect_(ondetect)
{
      schedule_init_propagate(net_, cur_vec4_);
}

vvp_fun_modpath::~vvp_fun_modpath()
{
	// Canceled events leave a harmless scheduled wakeup; the scheduler has no cancellation handle.
      for (pulse_event_map_t::iterator bucket = pulse_events_.begin();
	   bucket != pulse_events_.end(); ++bucket)
	    for (pulse_event_list_t::iterator pos = bucket->second.begin();
		 pos != bucket->second.end(); ++pos)
		  delete *pos;

	// Delete the source probes.
      while (src_list_) {
	    vvp_fun_modpath_src*tmp = src_list_;
	    src_list_ = tmp->next_;
	    delete tmp;
      }
      while (ifnone_list_) {
	    vvp_fun_modpath_src*tmp = ifnone_list_;
	    ifnone_list_ = tmp->next_;
	    delete tmp;
      }
}

void vvp_fun_modpath::add_modpath_src(vvp_fun_modpath_src*that, bool ifnone)
{
      assert(that->next_ == 0);
      if (ifnone) {
	    that->next_ = ifnone_list_;
	    ifnone_list_ = that;
      } else {
	    that->next_ = src_list_;
	    src_list_ = that;
      }
}

vvp_fun_modpath::pulse_event_* vvp_fun_modpath::enqueue_pulse_event_(
      vvp_time64_t time, const vvp_vector4_t& from, const vvp_vector4_t& to)
{
      std::pair<pulse_event_map_t::iterator, bool> ins =
	    pulse_events_.insert(std::make_pair(time, pulse_event_list_t()));
      pulse_event_*event = new pulse_event_(time, from, to);
      ins.first->second.push_back(event);
      event->bucket = ins.first;
      event->position = --ins.first->second.end();
      return event;
}

void vvp_fun_modpath::cancel_pulse_event_(pulse_event_*event)
{
      pulse_event_map_t::iterator bucket = event->bucket;
      bucket->second.erase(event->position);
      if (pending_pulse_ == event)
	    pending_pulse_ = 0;
      delete event;
      if (bucket->second.empty())
	    pulse_events_.erase(bucket);
}

void vvp_fun_modpath::reschedule_pulse_event_(pulse_event_*event,
					       vvp_time64_t time,
					       const vvp_vector4_t&from,
					       const vvp_vector4_t&to)
{
      pulse_event_map_t::iterator old_bucket = event->bucket;
      old_bucket->second.erase(event->position);
      if (old_bucket->second.empty())
	    pulse_events_.erase(old_bucket);

      std::pair<pulse_event_map_t::iterator, bool> ins =
	    pulse_events_.insert(std::make_pair(time, pulse_event_list_t()));
      event->sim_time = time;
      event->from = from;
      event->to = to;
      ins.first->second.push_back(event);
      event->bucket = ins.first;
      event->position = --ins.first->second.end();
}

void vvp_fun_modpath::schedule_pulse_transition_(vvp_time64_t delay,
						 vvp_time64_t reject,
						 vvp_time64_t error,
						 const vvp_vector4_t&bit)
{
      vvp_vector4_t from = cur_vec4_;
      cur_vec4_ = bit;
      vvp_time64_t due = schedule_simtime() + delay;

	/* IEEE 1800-2017/2023 30.7.4.1: with the on-detect pulse style, the
	   transition to X of a pulse that is filtered to X is made
	   "immediately upon detection of the pulse", that is now, instead of
	   at the time already scheduled for it (on-event). The transition
	   from X keeps its time. */
      if (pending_pulse_) {
	    if (showcancelled_ && due < pending_pulse_->sim_time) {
		  vvp_time64_t leading_time = pending_pulse_->sim_time;
		  vvp_vector4_t pulse_from = pending_pulse_->from;
		  vvp_vector4_t unknown(bit.size(), BIT4_X);
		  reschedule_pulse_event_(pending_pulse_,
					  ondetect_ ? schedule_simtime() : due,
					  pulse_from, unknown);
		  pending_pulse_ = enqueue_pulse_event_(leading_time, unknown, bit);
		  schedule_generic(new pulse_wakeup_(this),
				   ondetect_ ? 0 : delay, false, true, true);
		  return;
	    }
	    if (due < pending_pulse_->sim_time) {
		  cancel_pulse_event_(pending_pulse_);
		  return;
	    }
	    vvp_time64_t width = due > pending_pulse_->sim_time ?
		  due - pending_pulse_->sim_time : 0;
	    reject = std::min(reject, delay);
	    error = std::max(reject, std::min(error, delay));

	    if (width < reject) {
		  cancel_pulse_event_(pending_pulse_);
		  if (bit.eeq(from))
			return;
	    } else if (width < error) {
		  vvp_vector4_t unknown(bit.size(), BIT4_X);
		  if (ondetect_) {
			reschedule_pulse_event_(pending_pulse_,
						schedule_simtime(),
						pending_pulse_->from, unknown);
			schedule_generic(new pulse_wakeup_(this), 0,
					 false, true, true);
		  } else {
			pending_pulse_->to = unknown;
		  }
	    }
      }

      pending_pulse_ = enqueue_pulse_event_(due, from, bit);
      schedule_generic(new pulse_wakeup_(this), delay, false, true, true);
}

void vvp_fun_modpath::pulse_wakeup_::run_run()
{
      owner_->run_pulse_events_();
}

void vvp_fun_modpath::resolve_wakeup_::run_run()
{
      owner_->resolve_pending_();
}

void vvp_fun_modpath::bit_wakeup_::run_run()
{
      owner_->run_bit_event_(index_, value_);
}

void vvp_fun_modpath::run_bit_event_(unsigned index, vvp_bit4_t value)
{
      out_vec4_.set_bit(index, value);
      last_sent_ = &out_vec4_;
      net_->send_vec4(out_vec4_, 0);
}

void vvp_fun_modpath::send_full_(const vvp_vector4_t&bit)
{
      full_vec4_ = bit;
      last_sent_ = &full_vec4_;
      net_->send_vec4(full_vec4_, 0);
}

void vvp_fun_modpath::run_pulse_events_()
{
      vvp_time64_t now = schedule_simtime();
      while (!pulse_events_.empty() && pulse_events_.begin()->first <= now) {
	    pulse_event_map_t::iterator bucket = pulse_events_.begin();
	    for (pulse_event_list_t::iterator pos = bucket->second.begin();
		 pos != bucket->second.end(); ++pos) {
		  pulse_event_*event = *pos;
		  if (pending_pulse_ == event)
			pending_pulse_ = 0;
		  send_full_(event->to);
		  delete event;
	    }
	    pulse_events_.erase(bucket);
      }
}

static delay_edge_t delay_edge_from(vvp_bit4_t a, vvp_bit4_t b)
{
      typedef delay_edge_t bit4_table4[4];
      static const bit4_table4 edge_table[4] = {
	    { DELAY_EDGE_01, DELAY_EDGE_01, DELAY_EDGE_0z, DELAY_EDGE_0x },
	    { DELAY_EDGE_10, DELAY_EDGE_10, DELAY_EDGE_1z, DELAY_EDGE_1x },
	    { DELAY_EDGE_z0, DELAY_EDGE_z1, DELAY_EDGE_z0, DELAY_EDGE_zx },
	    { DELAY_EDGE_x0, DELAY_EDGE_x1, DELAY_EDGE_xz, DELAY_EDGE_x0 }
      };

      return edge_table[a][b];
}

static vvp_time64_t delay_from_edge(vvp_bit4_t a, vvp_bit4_t b,
                                    vvp_time64_t const array[12])
{
      return array[delay_edge_from(a, b)];
}

void vvp_fun_modpath::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                vvp_context_t)
{
	/* Only the first port is used. */
      if (port.port() > 0)
	    return;

      input_vec4_ = bit;
      if (!has_conditional_paths_) {
	    schedule_transition_(bit);
	    return;
      }

	/* Conditions are separate nets from the path input. Resolve the path
	 * after the current Active updates have propagated so same-time blocking
	 * assignments to a condition are visible when the delay is selected. */
      const vvp_vector4_t&last = pending_bits_.empty() ? cur_vec4_ : pending_bits_.back();
      if (last.eeq(bit))
	    return;
      pending_bits_.push_back(bit);
      schedule_generic(new resolve_wakeup_(this), 0, false, false, true);
}

void vvp_fun_modpath::resolve_pending_()
{
      while (!pending_bits_.empty()) {
	    vvp_vector4_t bit = pending_bits_.front();
	    pending_bits_.pop_front();
	    schedule_transition_(bit);
      }
}

/*
 * Select the delays for a transition of output bit index (-1 for the
 * whole output) from the active paths to it (IEEE 1800 30.5.3). Return
 * false if no path applies.
 */
/*
 * Was this output change caused through a module path? It was if a path
 * input changed since the previous output change arrived (with a
 * distributed delay, that input changed in an earlier time step, 30.6).
 * If not, the change came from an input with no path to the output.
 */
bool vvp_fun_modpath::path_input_changed_() const
{
      if (!seen_change_)
	    return true;
      for (vvp_fun_modpath_src*cur = src_list_ ; cur ; cur = cur->next_)
	    if (cur->edge_active_ && cur->wake_time_ > last_change_time_) return true;
      for (vvp_fun_modpath_src*cur = ifnone_list_ ; cur ; cur = cur->next_)
	    if (cur->edge_active_ && cur->wake_time_ > last_change_time_) return true;
      return false;
}

/*
 * from_now measures the delay from now instead of from the path input's
 * transition, for a change that no path input caused.
 */
bool vvp_fun_modpath::select_delays_(int index, bool from_now,
				     vvp_time64_t out_at[12],
				     vvp_time64_t reject_at[12],
				     vvp_time64_t error_at[12])
{
	/* Select a time delay source that applies. Notice that there
	   may be multiple delay sources that apply, so collect all
	   the candidates into a list first. */
      list<vvp_fun_modpath_src*>candidate_list;
      vvp_time64_t candidate_wake_time = 0;
      for (vvp_fun_modpath_src*cur = src_list_ ;  cur ;  cur=cur->next_) {
	      /* Skip paths that are disabled by conditions. */
	    if (cur->condition_flag_ == false)
		  continue;
	    if (!cur->edge_active_)
		  continue;
	    if (!cur->covers_(index))
		  continue;

	    if (candidate_list.empty()) {
		  candidate_list.push_back(cur);
		  candidate_wake_time = cur->wake_time_;
	    } else if (cur->wake_time_ == candidate_wake_time) {
		  candidate_list.push_back(cur);
	    } else if (cur->wake_time_ > candidate_wake_time) {
		  candidate_list.assign(1, cur);
		  candidate_wake_time = cur->wake_time_;
	    } else {
		  continue; /* Skip this entry. */
	    }
      }

	/* Only add the ifnone delay if it has a later wake_time_ or
	 * if there are no normal delays. */
      vvp_time64_t ifnone_wake_time = candidate_wake_time;
      for (vvp_fun_modpath_src*cur = ifnone_list_ ;  cur ;  cur=cur->next_) {
	    if (!cur->edge_active_)
		  continue;
	    if (!cur->covers_(index))
		  continue;
	    if (candidate_list.empty()) {
		  candidate_list.push_back(cur);
		  ifnone_wake_time = cur->wake_time_;
	    } else if (cur->wake_time_ == ifnone_wake_time &&
	               ifnone_wake_time > candidate_wake_time) {
		  candidate_list.push_back(cur);
	    } else if (cur->wake_time_ > ifnone_wake_time) {
		  candidate_list.assign(1, cur);
		  ifnone_wake_time = cur->wake_time_;
	    } else {
		  continue; /* Skip this entry. */
	    }
      }

      if (candidate_list.empty())
	    return false;

	/* Now given that we have a list of candidate delays, find for
	   each if the 12 numbers the minimum from all the
	   candidates. This minimum set becomes the chosen delay to
	   use. */
      bool pulse_at[12];
      vvp_time64_t now = schedule_simtime();

      typedef list<vvp_fun_modpath_src*>::const_iterator iter_t;

      iter_t cur = candidate_list.begin();
      vvp_fun_modpath_src*src = *cur;
      vvp_time64_t src_reject[12], src_error[12];
      src->get_pulse_limits12(src_reject, src_error);

      for (unsigned idx = 0 ;  idx < 12 ;  idx += 1) {
	    out_at[idx] = (from_now ? now : src->wake_time_) + src->delay_[idx];
	    if (out_at[idx] <= now)
		  out_at[idx] = 0;
	    else
		  out_at[idx] -= now;
	    reject_at[idx] = src_reject[idx];
	    error_at[idx] = src_error[idx];
	    pulse_at[idx] = src->has_pulse_limits();
      }

      for (++ cur ; cur != candidate_list.end() ; ++ cur ) {
	    src = *cur;
	    src->get_pulse_limits12(src_reject, src_error);
	    for (unsigned idx = 0 ;  idx < 12 ;  idx += 1) {
		  vvp_time64_t tmp = (from_now ? now : src->wake_time_)
			+ src->delay_[idx];
		  if (tmp <= now)
			tmp = 0;
		  else
			tmp -= now;
		  // For equal delays, explicit limits win; otherwise keep the first path.
		  if (tmp < out_at[idx] ||
		      (tmp == out_at[idx] && src->has_pulse_limits() &&
		       !pulse_at[idx])) {
			out_at[idx] = tmp;
			reject_at[idx] = src_reject[idx];
			error_at[idx] = src_error[idx];
			pulse_at[idx] = src->has_pulse_limits();
	    }
      }
      }

      return true;
}

void vvp_fun_modpath::schedule_transition_(const vvp_vector4_t&bit)
{
      if (cur_vec4_.eeq(bit))
	    return;

	/* 30.5.3 selects the delay from the active paths "when a specify
	   path output is to be scheduled to transition". A change no path
	   input caused is scheduled that delay from now (user ruling
	   2026-11-10 on #2740); a path-caused one keeps the 30.6 rule of
	   the larger of the path and distributed delays. */
      bool from_now = !path_input_changed_();
      seen_change_ = true;
      last_change_time_ = schedule_simtime();

	/* Paths to a bit/part select of the output (30.4.2) apply only
	   to their bits; a bit with no path changes without delay. */
      if (has_dst_parts_ && bit.size() > 1) {
	    for (unsigned idx = 0 ; idx < bit.size() ; idx += 1) {
		  if (cur_vec4_.value(idx) == bit.value(idx))
			continue;
		  vvp_time64_t out_at[12], reject_at[12], error_at[12];
		  vvp_time64_t delay = 0;
		  if (select_delays_(idx, from_now, out_at, reject_at, error_at))
			delay = delay_from_edge(cur_vec4_.value(idx),
						bit.value(idx), out_at);
		  schedule_generic(new bit_wakeup_(this, idx, bit.value(idx)),
				   delay, false, true, true);
	    }
	    cur_vec4_ = bit;
	    return;
      }

      vvp_time64_t out_at[12], reject_at[12], error_at[12];
      if (!select_delays_(-1, from_now, out_at, reject_at, error_at)) {
	    cur_vec4_ = bit;
	    schedule_generic(this, 0, false);
	    return;
      }

	/* Given the scheduled output time, create an output event. */
      delay_edge_t use_edge = delay_edge_from(cur_vec4_.value(0),
						      bit.value(0));
      vvp_time64_t use_delay = out_at[use_edge];

      // Pulse filtering is implemented for scalar paths; vectors are scheduled per bit.
      if (bit.size() == 1) {
	    schedule_pulse_transition_(use_delay, reject_at[use_edge],
				       error_at[use_edge], bit);
	    return;
      }

	for (unsigned idx = 0 ; idx < bit.size() ; idx += 1) {
	      if (cur_vec4_.value(idx) == bit.value(idx))
		    continue;
	      vvp_time64_t delay = delay_from_edge(cur_vec4_.value(idx),
						   bit.value(idx), out_at);
	      schedule_generic(new bit_wakeup_(this, idx, bit.value(idx)),
			       delay, false, true, true);
	}
	cur_vec4_ = bit;
}

void vvp_fun_modpath::run_run()
{
      send_full_(cur_vec4_);
}

vvp_fun_modpath_src::vvp_fun_modpath_src(vvp_time64_t const del[12], bool active)
{
      for (unsigned idx = 0 ;  idx < 12 ;  idx += 1)
	    delay_[idx] = del[idx];

      pulse_limits_set_ = false;
      next_ = 0;
      wake_time_ = 0;
      condition_flag_ = true;
      edge_active_ = active;
}

vvp_fun_modpath_src::~vvp_fun_modpath_src()
{
}

void vvp_fun_modpath_src::get_delay12(vvp_time64_t val[12]) const
{
      for (unsigned idx = 0 ;  idx < 12 ;  idx += 1)
	    val[idx] = delay_[idx];
}

void vvp_fun_modpath_src::put_delay12(const vvp_time64_t val[12])
{
      for (unsigned idx = 0 ;  idx < 12 ;  idx += 1)
	    delay_[idx] = val[idx];
}

void vvp_fun_modpath_src::get_pulse_limits12(vvp_time64_t reject[12],
                                             vvp_time64_t error[12]) const
{
      for (unsigned idx = 0 ; idx < 12 ; idx += 1) {
	    reject[idx] = pulse_limits_set_ ? pulse_reject_[idx] : delay_[idx];
	    error[idx] = pulse_limits_set_ ? pulse_error_[idx] : delay_[idx];
      }
}

void vvp_fun_modpath_src::put_pulse_limits12(const vvp_time64_t reject[12],
                                             const vvp_time64_t error[12])
{
      for (unsigned idx = 0 ; idx < 12 ; idx += 1) {
	    pulse_reject_[idx] = reject[idx];
	    pulse_error_[idx] = error[idx];
      }
      pulse_limits_set_ = true;
}

void vvp_fun_modpath_src::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                    vvp_context_t)
{
      if (port.port() == 0) {
	      // The modpath input. A source select (30.4.2) wakes the
	      // path only when its bits change.
	    if (src_width_ != 0) {
		  vvp_vector4_t sel(bit, src_base_, src_width_);
		  if (src_sel_.size() == sel.size() && src_sel_.eeq(sel))
			return;
		  src_sel_ = sel;
		  edge_active_ = test_vec4(sel);
		  if (edge_active_)
			wake_time_ = schedule_simtime();
		  return;
	    }
	    edge_active_ = test_vec4(bit);
	    if (edge_active_)
		  wake_time_ = schedule_simtime();

      } else if (port.port() == 1) {
	      // The modpath condition input...
	    condition_flag_ = bit.value(0) != BIT4_0;
      }
}

bool vvp_fun_modpath_src::test_vec4(const vvp_vector4_t&)
{
      return true;
}

vvp_fun_modpath_edge::vvp_fun_modpath_edge(vvp_time64_t del[12],
					   bool pos, bool neg)
: vvp_fun_modpath_src(del, false)
{
      old_value_ = BIT4_X;
      posedge_ = pos;
      negedge_ = neg;
}

bool vvp_fun_modpath_edge::test_vec4(const vvp_vector4_t&bit)
{
      vvp_bit4_t tmp = old_value_;
      old_value_ = bit.value(0);

      int edge_flag = edge(tmp, old_value_);
      if (edge_flag > 0) return posedge_;
      if (edge_flag < 0) return negedge_;
      return false;
}


/*
 * All the below routines that begin with
 * modpath_src_* belong the internal function
 * of an vpiModPathIn object. This is used to
 * make some specific delays path operations
 *
 */
static int modpath_src_get(int code, vpiHandle ref)
{
      struct __vpiModPathSrc*obj =dynamic_cast<__vpiModPathSrc*>(ref);
      assert(obj);
      if (code == _vpiModPathIfNone)
	    return obj->ifnone ? 1 : 0;
      return 0;
}

static char* modpath_src_get_str(int code, vpiHandle ref)
{
      struct __vpiModPathSrc*obj =dynamic_cast<__vpiModPathSrc*>(ref);
      assert(obj);
      if (code == _vpiModPathConditionText && !obj->condition_text.empty())
	    return const_cast<char*>(obj->condition_text.c_str());
      return 0;
}

static void modpath_src_get_value(vpiHandle ref, p_vpi_value)
{
      struct __vpiModPathSrc* modpathsrc = dynamic_cast<__vpiModPathSrc*>(ref);
      assert(modpathsrc);
      return;
}

static vpiHandle modpath_src_put_value(vpiHandle ref, s_vpi_value *, int )
{
      struct __vpiModPathSrc* modpathsrc = dynamic_cast<__vpiModPathSrc*>(ref);
      assert(modpathsrc);
      return 0;
}

static vpiHandle modpath_src_get_handle(int code, vpiHandle ref)
{
      struct __vpiModPathSrc*rfp = dynamic_cast<__vpiModPathSrc*>(ref);
      assert(rfp);

      switch (code) {

	case vpiScope:
	  return rfp->dest->scope;

	case vpiInstance:
	  return rfp->dest->scope;

	  case vpiModule:
	    return rfp->dest->vpi_handle(code);

	    // Handles to path term objects should really be obtained via
	    // the vpi_iterate and vpi_scan functions. Continue to allow
	    // them to be obtained here for backwards compatibility with
	    // older versions of Icarus Verilog.

	  case vpiModPathIn:
	    return &rfp->path_term_in;

	  case vpiModPathOut:
	    return &rfp->dest->path_term_out;
      }
      return 0;
}

static vpiHandle modpath_src_iterate(int code, vpiHandle ref)
{
      struct __vpiModPathSrc*rfp = dynamic_cast<__vpiModPathSrc*>(ref);
      assert(rfp);

	// Module paths with multiple sources or destinations are
	// currently represented by a separate modpath object for
	// each source/destination combination, so there is only
	// ever one input path term and one output path term.
      switch (code) {
	  case vpiModPathIn: {
	    vpiHandle*args = static_cast<vpiHandle*>(calloc(1, sizeof(vpiHandle*)));
	    args[0] = &rfp->path_term_in;
	    return vpip_make_iterator(1, args, true);
	  }
	  case vpiModPathOut: {
	    vpiHandle*args = static_cast<vpiHandle*>(calloc(1, sizeof(vpiHandle*)));
	    args[0] = &rfp->dest->path_term_out;
	    return vpip_make_iterator(1, args, true);
	  }
      }
      return 0;
}

static vpiHandle modpath_src_index ( vpiHandle ref, int)
{
      assert(ref->get_type_code() == vpiModPathIn);
      return 0;
}

static void derive_modpath_x_delays(vvp_time64_t val[12], int count)
{
      if (count > 6) return;

      val[DELAY_EDGE_0x] = std::min(val[DELAY_EDGE_0z], val[DELAY_EDGE_01]);
      val[DELAY_EDGE_x1] = std::max(val[DELAY_EDGE_z1], val[DELAY_EDGE_01]);
      val[DELAY_EDGE_1x] = std::min(val[DELAY_EDGE_1z], val[DELAY_EDGE_10]);
      val[DELAY_EDGE_x0] = std::max(val[DELAY_EDGE_z0], val[DELAY_EDGE_10]);
      val[DELAY_EDGE_xz] = std::max(val[DELAY_EDGE_1z], val[DELAY_EDGE_0z]);
      val[DELAY_EDGE_zx] = std::min(val[DELAY_EDGE_z1], val[DELAY_EDGE_z0]);
}

static void convert_modpath_delays(struct t_vpi_time*data, int count,
                                   int time_type, const unsigned char map[12],
                                   __vpiScope*scope, vvp_time64_t val[12])
{
      if (time_type == vpiSimTime) {
	    for (int idx = 0 ; idx < 12 ; idx += 1)
		  val[idx] = vpip_timestruct_to_time(data+map[idx]);
      } else {
	      // Negative module-path delays and pulse limits are treated as zero.
	    for (int idx = 0 ; idx < count ; idx += 1)
		  if (data[idx].real < 0.0) data[idx].real = 0.0;
	    for (int idx = 0 ; idx < 12 ; idx += 1)
		  val[idx] = vpip_scaled_real_to_time64(data[map[idx]].real, scope);
      }

      derive_modpath_x_delays(val, count);
}

static void return_modpath_delays(struct t_vpi_time*data, int count,
                                  int time_type, __vpiScope*scope,
                                  const vvp_time64_t val[12])
{
      for (int idx = 0 ; idx < count ; idx += 1) {
	    if (time_type == vpiSimTime)
		  vpip_time_to_timestruct(data+idx, val[idx]);
	    else
		  data[idx].real = vpip_time_to_scaled_real(val[idx], scope);
      }
}


/*
 * This routine will put specific dimension of delay[] values
 * into a vpiHandle. In this case, we will put
 * specific delays values in a vpiModPathIn object
 *
 */
static void modpath_src_put_delays (vpiHandle ref, p_vpi_delay delays)
{
      vvp_time64_t tmp[12];
      vvp_time64_t reject[12], error[12];
      struct __vpiModPathSrc * src = dynamic_cast<__vpiModPathSrc*>(ref) ;
      assert(src) ;

      vvp_fun_modpath_src *fun = dynamic_cast<vvp_fun_modpath_src*>(src->net->fun);
      assert( fun );

      typedef unsigned char map_array_t[12];
	// Only the first six entries are used for the less than twelve maps.
      static const map_array_t map_1 = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
      static const map_array_t map_2 = {0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0};
      static const map_array_t map_3 = {0, 1, 2, 0, 2, 1, 0, 0, 0, 0, 0, 0};
      static const map_array_t map_6 = {0, 1, 2, 3, 4, 5, 0, 0, 0, 0, 0, 0};
      static const map_array_t map12 = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

      const map_array_t*use_map = 0;
      switch (delays->no_of_delays) {
	  case 1:
	    use_map = &map_1;
	    break;
	  case 2:
	    use_map = &map_2;
	    break;
	  case 3:
	    use_map = &map_3;
	    break;
	  case 6:
	    use_map = &map_6;
	    break;
	  case 12:
	    use_map = &map12;
	    break;
	  default:
	    assert(0);
	    break;
      }

      convert_modpath_delays(delays->da, delays->no_of_delays,
			     delays->time_type, use_map[0],
			     src->dest->scope, tmp);
      fun->put_delay12(tmp);

      if (delays->pulsere_flag) {
	    convert_modpath_delays(delays->da+delays->no_of_delays,
				   delays->no_of_delays, delays->time_type,
				   use_map[0], src->dest->scope, reject);
	    convert_modpath_delays(delays->da+2*delays->no_of_delays,
				   delays->no_of_delays, delays->time_type,
				   use_map[0], src->dest->scope, error);
	    fun->put_pulse_limits12(reject, error);
      }
}

/*
 * This routine will retrieve the delay[12] values
 * of a vpiHandle. In this case, he will get an
 * specific delays values from a vpiModPathIn
 * object
 *
 */

static void modpath_src_get_delays ( vpiHandle ref, p_vpi_delay delays )
{
      struct __vpiModPathSrc*src = dynamic_cast<__vpiModPathSrc*>(ref) ;
      assert(src);

      vvp_fun_modpath_src *fun = dynamic_cast<vvp_fun_modpath_src*>(src->net->fun);
      assert(fun);

      vvp_time64_t tmp[12], reject[12], error[12];
      fun->get_delay12(tmp);
      fun->get_pulse_limits12(reject, error);

      switch (delays->no_of_delays) {
	  case 1:
	  case 2:
	  case 3:
	  case 6:
	  case 12:
	    break;

	  default:
	    assert(0);
	    break;
      }

      return_modpath_delays(delays->da, delays->no_of_delays,
			    delays->time_type, src->dest->scope, tmp);
      if (delays->pulsere_flag) {
	    return_modpath_delays(delays->da+delays->no_of_delays,
				  delays->no_of_delays, delays->time_type,
				  src->dest->scope, reject);
	    return_modpath_delays(delays->da+2*delays->no_of_delays,
				  delays->no_of_delays, delays->time_type,
				  src->dest->scope, error);
      }
}

static int pathterm_get(int code, vpiHandle ref)
{
      struct __vpiModPathTerm*obj = dynamic_cast<__vpiModPathTerm*>(ref);
      assert(obj);

      switch (code) {
	  case vpiEdge:
	    return obj->edge;
	  default:
	    return 0;
      }
}

static vpiHandle pathterm_get_handle(int code, vpiHandle ref)
{
      struct __vpiModPathTerm*obj = dynamic_cast<__vpiModPathTerm*>(ref);
      assert(obj);

      switch (code) {
	  case vpiExpr:
	    return obj->expr;
	  default:
	    return 0;
      }
}

/*
* The __vpiModPathSrc class is what the VPI client sees as a
* vpiModPath object. The __vpiModPath structure contains items that
* are common to a bunch of modpaths, including the destination term.
*/
inline __vpiModPathSrc::__vpiModPathSrc()
{ }

int __vpiModPathSrc::get_type_code(void) const
{ return vpiModPath; }

int __vpiModPathSrc::vpi_get(int code)
{ return modpath_src_get(code, this); }

char* __vpiModPathSrc::vpi_get_str(int code)
{ return modpath_src_get_str(code, this); }

void __vpiModPathSrc::vpi_get_value(p_vpi_value val)
{ modpath_src_get_value(this, val); }

vpiHandle __vpiModPathSrc::vpi_put_value(p_vpi_value val, int flags)
{ return modpath_src_put_value(this, val, flags); }

vpiHandle __vpiModPathSrc::vpi_handle(int code)
{ return modpath_src_get_handle(code, this); }

vpiHandle __vpiModPathSrc::vpi_iterate(int code)
{ return modpath_src_iterate(code, this); }

vpiHandle __vpiModPathSrc:: vpi_index(int idx)
{ return modpath_src_index(this, idx); }

void __vpiModPathSrc::vpi_get_delays(p_vpi_delay del)
{ modpath_src_get_delays(this, del); }

void __vpiModPathSrc::vpi_put_delays(p_vpi_delay del)
{ modpath_src_put_delays(this, del); }

static int modpath_src_free_object( vpiHandle ref )
{
      delete ref;
      return 1 ;
}

__vpiHandle::free_object_fun_t __vpiModPathSrc::free_object_fun(void)
{ return &modpath_src_free_object; }


inline __vpiModPathTerm::__vpiModPathTerm()
{ }

int __vpiModPathTerm::get_type_code(void) const
{ return vpiPathTerm; }

int __vpiModPathTerm::vpi_get(int code)
{ return pathterm_get(code, this); }

vpiHandle __vpiModPathTerm::vpi_handle(int code)
{ return pathterm_get_handle(code, this); }

static void initialize_path_term(struct __vpiModPathTerm&obj)
{
      obj.expr = 0;
      obj.edge = vpiNoEdge;
}

__vpiDelayTerm::__vpiDelayTerm(__vpiDelayDevice*device, bool input)
: device_(device), input_(input)
{
}

int __vpiDelayTerm::vpi_get(int code)
{
      return device_->vpi_get(code);
}

vpiHandle __vpiDelayTerm::vpi_handle(int code)
{
      return code == vpiDelayDevice ? device_ : 0;
}

vpiHandle __vpiDelayTerm::vpi_iterate(int code)
{
      return device_->term_iterate(input_, code);
}

void __vpiDelayTerm::vpi_get_value(p_vpi_value val)
{
      const vvp_vector4_t&bits = device_->term_value(input_);
      vpip_vec4_get_value(bits, bits.size(), false, val);
}

__vpiDelayDevice::__vpiDelayDevice(__vpiScope*scope, int delay_type)
: scope(scope), delay_term_in(this, true), delay_term_out(this, false),
  delay_type_(delay_type)
{
}

int __vpiDelayDevice::vpi_get(int code)
{
      return code == vpiDelayType ? delay_type_ : vpiUndefined;
}

vpiHandle __vpiDelayDevice::vpi_handle(int code)
{
      switch (code) {
	  case vpiInTerm:
	    return &delay_term_in;
	  case vpiOutTerm:
	    return &delay_term_out;
	  case vpiModule:
	    for (__vpiScope*cur = scope; cur; cur = cur->scope) {
		  if (cur->get_type_code() == vpiModule) return cur;
		  if (cur->get_type_code() == vpiInterface) break;
	    }
	    break;
      }
      return 0;
}

struct __vpiContAssignDelay : public __vpiDelayDevice {
      __vpiContAssignDelay(__vpiScope*scope, vvp_fun_delay*fun)
      : __vpiDelayDevice(scope, vpiUndefined), fun_(fun) { }
      const vvp_vector4_t& term_value(bool input) const override
      { return input ? fun_->vpi_input_value() : fun_->vpi_output_value(); }
      vpiHandle term_iterate(bool, int) override { return 0; }
    private:
      vvp_fun_delay*fun_;
};

void vpip_attach_contassign_delay(vvp_fun_delay*fun)
{
      __vpiScope*scope = vpip_peek_current_scope();
      if (!scope || !fun) return;
      vpip_attach_to_current_scope(new __vpiContAssignDelay(scope, fun));
}

__vpiModPath::__vpiModPath(__vpiScope*scope, vvp_fun_modpath*modpath)
: __vpiDelayDevice(scope, vpiModPathDelay), modpath(modpath)
{
      initialize_path_term(path_term_out);
}

const vvp_vector4_t& __vpiModPath::term_value(bool input) const
{
      return input ? modpath->delay_input() : modpath->delay_output();
}

/*
 * This function will construct a vpiModPathIn
 * ( struct __vpiModPathSrc ) Object. will give
 * a delays[12] values, and point to the specified functor
 *
 */

struct __vpiModPathSrc* vpip_make_modpath_src(struct __vpiModPath*path,
                                              vvp_net_t *net)
{
      struct __vpiModPathSrc *obj = new __vpiModPathSrc;

      obj->dest = path;
      obj->type = 0;
      obj->net = net;
      initialize_path_term(obj->path_term_in);

      return obj;
}

vvp_fun_intermodpath::vvp_fun_intermodpath(vvp_net_t*net, unsigned width,
					  const vvp_fun_intermodpath*timing)
: net_(net), timing_(timing), input_(width, BIT4_X), output_(input_),
  delay_{}, pending_pulse_(nullptr)
{
      schedule_init_propagate(net_, output_);
}

/* Both sides of a newly inserted stage already carry the last value
   delivered over the old edge. There is no new event to propagate. */
vvp_fun_intermodpath::vvp_fun_intermodpath(vvp_net_t*net, const vvp_vector4_t&live)
: net_(net), timing_(nullptr), input_(live), output_(live),
  delay_{}, pending_pulse_(nullptr)
{
}

vvp_fun_intermodpath::~vvp_fun_intermodpath()
{
      for (pulse_event_map_t::iterator bucket = pulse_events_.begin();
	   bucket != pulse_events_.end(); ++bucket) {
	    for (pulse_event_list_t::iterator pos = bucket->second.begin();
		 pos != bucket->second.end(); ++pos)
		  delete *pos;
      }
}

vvp_fun_intermodpath::pulse_event_*
vvp_fun_intermodpath::enqueue_pulse_event_(vvp_time64_t time,
						  const vvp_vector4_t& from,
						  const vvp_vector4_t& to)
{
      std::pair<pulse_event_map_t::iterator, bool> ins =
	    pulse_events_.insert(std::make_pair(time, pulse_event_list_t()));
      pulse_event_*event = new pulse_event_(time, from, to);
      ins.first->second.push_back(event);
      event->bucket = ins.first;
      event->position = --ins.first->second.end();
      return event;
}

void vvp_fun_intermodpath::cancel_pulse_event_(pulse_event_*event)
{
      pulse_event_map_t::iterator bucket = event->bucket;
      bucket->second.erase(event->position);
      if (pending_pulse_ == event)
	    pending_pulse_ = 0;
      delete event;
      if (bucket->second.empty())
	    pulse_events_.erase(bucket);
}

void vvp_fun_intermodpath::schedule_pulse_transition_(vvp_time64_t delay,
						      vvp_vector4_t from)
{
      vvp_time64_t due = schedule_simtime() + delay;

      if (pending_pulse_) {
	    vvp_time64_t width = due > pending_pulse_->sim_time ?
		  due - pending_pulse_->sim_time : 0;
	    vvp_time64_t reject = delay;
	    vvp_time64_t error = delay;
	    if (width < reject) {
		  // An X-to-known leading edge can be followed by the other
		  // known value. Reject the edge, but retain that final value.
		  from = pending_pulse_->from;
		  cancel_pulse_event_(pending_pulse_);
		  if (input_.eeq(from))
			return;
	    }
	    else if (width < error)
		  pending_pulse_->to = vvp_vector4_t(input_.size(), BIT4_X);
      }

      pending_pulse_ = enqueue_pulse_event_(due, from, input_);
      schedule_generic(new pulse_wakeup_(this), delay, false, true, true);
}

void vvp_fun_intermodpath::pulse_wakeup_::run_run()
{
      owner_->run_pulse_events_();
}

void vvp_fun_intermodpath::run_pulse_events_()
{
      vvp_time64_t now = schedule_simtime();
      while (!pulse_events_.empty() && pulse_events_.begin()->first <= now) {
	    pulse_event_map_t::iterator bucket = pulse_events_.begin();
	    for (pulse_event_list_t::iterator pos = bucket->second.begin();
		 pos != bucket->second.end(); ++pos) {
		  pulse_event_*event = *pos;
		  if (pending_pulse_ == event)
			pending_pulse_ = 0;
		  output_ = event->to;
		  net_->send_vec4(output_, 0);
		  delete event;
	    }
	    pulse_events_.erase(bucket);
      }
}

void vvp_fun_intermodpath::get_delay12(vvp_time64_t val[12]) const
{
      for (unsigned idx = 0 ;  idx < 12 ;  idx += 1)
	    val[idx] = delay_[idx];
}

void vvp_fun_intermodpath::put_delay12(const vvp_time64_t val[12])
{
      for (unsigned idx = 0 ;  idx < 12 ;  idx += 1)
	    delay_[idx] = val[idx];
}

/*
 * FIXME: this implementation currently only uses the maximum delay
 * from all the bit changes in the vectors. If there are multiple
 * changes with different delays, then the results would be
 * wrong. What should happen is that if there are multiple changes,
 * multiple vectors approaching the result should be scheduled.
 */
void vvp_fun_intermodpath::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                              vvp_context_t)
{
	/* Only the first port is used. */
      if (port.port() > 0)
	    return;

      if (input_.eeq(bit))
	    return;

      const vvp_time64_t*edge_delays = timing_ ? timing_->delay_ : delay_;

	/* Given the scheduled output time, create an output event. */
      vvp_time64_t use_delay = delay_from_edge(input_.value(0),
					       bit.value(0),
					       edge_delays);

	/* FIXME: This bases the edge delay on only the least
	   bit. This is WRONG! I need to find all the possible delays,
	   and schedule an event for each partial change. Hard! */
      for (unsigned idx = 1 ;  idx < bit.size() ;  idx += 1) {
	    vvp_time64_t tmp = delay_from_edge(input_.value(idx),
					       bit.value(idx),
					       edge_delays);
	      /* If the current and new bit values match then no delay
	       * is needed for this bit. */
	    if (input_.value(idx) == bit.value(idx)) continue;
	    assert(tmp == use_delay);
      }

      if (bit.size() == 1) {
	    vvp_vector4_t previous = input_;
	    input_ = bit;
	    schedule_pulse_transition_(use_delay, std::move(previous));
	    return;
      }

      input_ = bit;
      schedule_generic(this, use_delay, false);
}

void vvp_fun_intermodpath::recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
				      unsigned base, unsigned vwid, vvp_context_t context)
{
      vvp_vector4_t full = input_.size() == vwid ? input_ : vvp_vector4_t(vwid);
      full.set_vec(base, bit);
      recv_vec4(port, full, context);
}

void vvp_fun_intermodpath::run_run()
{
      output_ = input_;
      net_->send_vec4(output_, 0);
}

/*
 * All the below routines that begin with
 * intermodpath_* belong the internal function
 * of an vpiInterModPath object. This is used to
 * make some specific delays path operations
 *
 */
static int intermodpath_get(int, vpiHandle ref)
{
      struct __vpiInterModPath*obj =dynamic_cast<__vpiInterModPath*>(ref);
      assert(obj);
      return 0;
}

static void intermodpath_get_value(vpiHandle ref, p_vpi_value)
{
      struct __vpiInterModPath* intermodpath = dynamic_cast<__vpiInterModPath*>(ref);
      assert(intermodpath);
      return;
}

static vpiHandle intermodpath_put_value(vpiHandle ref, s_vpi_value *, int )
{
      struct __vpiInterModPath* intermodpath = dynamic_cast<__vpiInterModPath*>(ref);
      assert(intermodpath);
      return 0;
}

static vpiHandle intermodpath_get_handle(int code, vpiHandle ref)
{
      struct __vpiInterModPath*rfp = dynamic_cast<__vpiInterModPath*>(ref);
      assert(rfp);

      switch (code) {

	case vpiScope:
	  return rfp->scope;

	  case vpiModule:
	      { __vpiScope*scope = rfp->scope;
		while (scope && scope->get_type_code() != vpiModule)
		      scope = scope->scope;
		assert(scope);
		return scope;
	      }
      }
      return 0;
}

static vpiHandle intermodpath_iterate(int code, vpiHandle ref)
{
      struct __vpiInterModPath*rfp = dynamic_cast<__vpiInterModPath*>(ref);
      assert(rfp);

	// For now intermodpaths only support exactly two ports
      switch (code) {
	  case vpiPort: {
	    vpiHandle*args = static_cast<vpiHandle*>(calloc(2, sizeof(vpiHandle*)));
	    args[0] = rfp->port1;
	    args[1] = rfp->port2;
	    return vpip_make_iterator(2, args, true);
	  }
      }
      return 0;
}

/*
 * This routine will put specific dimension of delay[] values
 * into a vpiHandle. In this case, we will put
 * specific delays values in a vpiInterModPath object
 *
 */
static void intermodpath_put_delays (vpiHandle ref, p_vpi_delay delays)
{
      vvp_time64_t tmp[12];
      int idx;
      struct __vpiInterModPath * src = dynamic_cast<__vpiInterModPath*>(ref) ;
      assert(src) ;

      vvp_fun_intermodpath *fun = dynamic_cast<vvp_fun_intermodpath*>(src->net->fun);
      assert( fun );

      typedef unsigned char map_array_t[12];
	// Only the first six entries are used for the less than twelve maps.
      static const map_array_t map_1 = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
      static const map_array_t map_2 = {0, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0};
      static const map_array_t map_3 = {0, 1, 2, 0, 2, 1, 0, 0, 0, 0, 0, 0};
      static const map_array_t map_6 = {0, 1, 2, 3, 4, 5, 0, 0, 0, 0, 0, 0};
      static const map_array_t map12 = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

      const map_array_t*use_map = 0;
      switch (delays->no_of_delays) {
	  case 1:
	    use_map = &map_1;
	    break;
	  case 2:
	    use_map = &map_2;
	    break;
	  case 3:
	    use_map = &map_3;
	    break;
	  case 6:
	    use_map = &map_6;
	    break;
	  case 12:
	    use_map = &map12;
	    break;
	  default:
	    assert(0);
	    break;
      }

      if (delays->time_type == vpiSimTime) {
	    for (idx = 0 ; idx < 12 ; idx += 1) {
		  tmp[idx] = vpip_timestruct_to_time(delays->da+use_map[0][idx]);
	    }
      } else {
	      // You cannot create a modpath with a negative delay so set it
	      // to zero per 1364-2005 section 14.3.1.
	    for (idx = 0 ; idx < delays->no_of_delays ; idx += 1) {
		  if (delays->da[idx].real < 0.0) delays->da[idx].real = 0.0;
	    }
	    for (idx = 0 ; idx < 12 ; idx += 1) {
		  tmp[idx] = vpip_scaled_real_to_time64(delays->da[use_map[0][idx]].real,
							src->scope);
	    }
      }

      /* Now define the to-from-x delays if needed. */
      if (delays->no_of_delays <= 6) {
	      /* 0->x is the minimum of 0->z and 0->1. */
	    tmp[DELAY_EDGE_0x] = tmp[DELAY_EDGE_0z] < tmp[DELAY_EDGE_01] ?
	                           tmp[DELAY_EDGE_0z] : tmp[DELAY_EDGE_01];
	      /* x->1 is the maximum of z->1 and 0->1. */
	    tmp[DELAY_EDGE_x1] = tmp[DELAY_EDGE_z1] > tmp[DELAY_EDGE_01] ?
	                           tmp[DELAY_EDGE_z1] : tmp[DELAY_EDGE_01];
	      /* 1->x is the minimum of 1->z and 1->0. */
	    tmp[DELAY_EDGE_1x] = tmp[DELAY_EDGE_1z] < tmp[DELAY_EDGE_10] ?
	                           tmp[DELAY_EDGE_1z] : tmp[DELAY_EDGE_10];
	      /* x->0 is the maximum of z->0 and 1->0. */
	    tmp[DELAY_EDGE_x0] = tmp[DELAY_EDGE_z0] > tmp[DELAY_EDGE_10] ?
	                           tmp[DELAY_EDGE_z0] : tmp[DELAY_EDGE_10];
	      /* x->z is the maximum of 1->z and 0->z. */
	    tmp[DELAY_EDGE_xz] = tmp[DELAY_EDGE_1z] > tmp[DELAY_EDGE_0z] ?
	                           tmp[DELAY_EDGE_1z] : tmp[DELAY_EDGE_0z];
	      /* z->x is the minimum of z->1 and z->0. */
	    tmp[DELAY_EDGE_zx] = tmp[DELAY_EDGE_z1] < tmp[DELAY_EDGE_z0] ?
	                           tmp[DELAY_EDGE_z1] : tmp[DELAY_EDGE_z0];
      }

      fun->put_delay12(tmp);
}

/*
 * This routine will retrieve the delay[12] values
 * of a vpiHandle. In this case, he will get an
 * specific delays values from a vpiInterModPath
 * object
 *
 */

static void intermodpath_get_delays ( vpiHandle ref, p_vpi_delay delays )
{
      struct __vpiInterModPath*src = dynamic_cast<__vpiInterModPath*>(ref) ;
      assert(src);

      vvp_fun_intermodpath *fun = dynamic_cast<vvp_fun_intermodpath*>(src->net->fun);
      assert(fun);

      int idx;
      vvp_time64_t tmp[12];
      fun->get_delay12(tmp);

      switch (delays->no_of_delays) {
	  case 1:
	  case 2:
	  case 3:
	  case 6:
	  case 12:
	    break;

	  default:
	    assert(0);
	    break;
      }

      if (delays->time_type == vpiSimTime) {
	    for (idx = 0; idx < delays->no_of_delays; idx += 1) {
		  vpip_time_to_timestruct(delays->da+idx, tmp[idx]);
	    }
      } else {
	    for (idx = 0; idx < delays->no_of_delays; idx += 1) {
		  delays->da[idx].real = vpip_time_to_scaled_real(tmp[idx], src->scope);
	    }
      }
}

/*
* The __vpiInterModPath class is what the VPI client sees as a
* vpiInterModPath object.
*/
inline __vpiInterModPath::__vpiInterModPath(bool stage_owned)
: stage_owned_(stage_owned)
{ }

int __vpiInterModPath::get_type_code(void) const
{ return vpiInterModPath; }

int __vpiInterModPath::vpi_get(int code)
{ return intermodpath_get(code, this); }

void __vpiInterModPath::vpi_get_value(p_vpi_value val)
{ intermodpath_get_value(this, val); }

vpiHandle __vpiInterModPath::vpi_put_value(p_vpi_value val, int flags)
{ return intermodpath_put_value(this, val, flags); }

vpiHandle __vpiInterModPath::vpi_handle(int code)
{ return intermodpath_get_handle(code, this); }

vpiHandle __vpiInterModPath::vpi_iterate(int code)
{ return intermodpath_iterate(code, this); }

void __vpiInterModPath::vpi_get_delays(p_vpi_delay del)
{ intermodpath_get_delays(this, del); }

void __vpiInterModPath::vpi_put_delays(p_vpi_delay del)
{ intermodpath_put_delays(this, del); }

static int intermodpath_free_object( vpiHandle ref )
{
      delete ref;
      return 1 ;
}

__vpiHandle::free_object_fun_t __vpiInterModPath::free_object_fun(void)
{
      return stage_owned_ ? __vpiHandle::free_object_fun() : &intermodpath_free_object;
}

__vpiInterModPathDelay::__vpiInterModPathDelay(vvp_net_t*net, vvp_fun_intermodpath*fun,
					     vpiPortInfo*source, vpiPortInfo*load)
: __vpiDelayDevice(load->parent_scope(), vpiInterModPathDelay), path(true),
  actual(load->vpi_handle(vpiHighConn)), formal(load->vpi_handle(vpiLowConn))
{
      /* Keep the timing scale of the existing vpiInterModPath API. */
      path.scope = vpip_peek_current_scope();
      path.net = net;
      path.intermodpath = fun;
      path.port1 = source;
      path.port2 = load;
}

const vvp_vector4_t& __vpiInterModPathDelay::term_value(bool input) const
{
      return input ? path.intermodpath->delay_input() : path.intermodpath->delay_output();
}

/*
 * This function will construct a vpiInterModPath Object.
 * give a respective "net", and will point to his
 * respective functor
 */

#ifdef CHECK_WITH_VALGRIND
static struct __vpiInterModPath**imp_list = 0;
static unsigned imp_count = 0;
#endif

struct __vpiInterModPath* vpip_make_intermodpath(vvp_net_t *net, vpiPortInfo* port1, vpiPortInfo* port2)
{
      struct __vpiInterModPath*obj = new __vpiInterModPath;
      obj->scope = vpip_peek_current_scope ( );

      obj->net = net;
      obj->port1 = port1;
      obj->port2 = port2;

#ifdef CHECK_WITH_VALGRIND
      imp_count += 1;
      imp_list = static_cast<struct __vpiInterModPath **>
                 (realloc(imp_list,
                  imp_count*sizeof(struct __vpiInterModPath **)));
      imp_list[imp_count-1] = obj;
#endif
      return obj;
}

#ifdef CHECK_WITH_VALGRIND
void intermodpath_delete()
{
      for (unsigned idx = 0; idx < mp_count; idx += 1) {
	    delete imp_list[idx];
      }
      free(imp_list);
      imp_list = 0;
      imp_count = 0;
}
#endif

vvp_fun_sample::vvp_fun_sample(vvp_net_t*net, bool reactive)
: net_(net), scheduled_(false), sent_valid_(false), reactive_(reactive)
{
}

vvp_fun_sample::~vvp_fun_sample()
{
}

void vvp_fun_sample::recv_vec4(vvp_net_ptr_t, const vvp_vector4_t&bit,
                               vvp_context_t)
{
      value_ = bit;
        // Initialization values propagate as they always have; only
        // procedural writes during simulation are settled.
      if (!schedule_simulation_started() && !reactive_) {
            sent_ = value_;
            sent_valid_ = true;
            net_->send_vec4(sent_, 0);
            return;
      }
      if (!scheduled_) {
            scheduled_ = true;
            if (reactive_)
                  schedule_at_reactive(this, 0);
            else
                  schedule_functor(this);
      }
}

void vvp_fun_sample::recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&bit,
                                  unsigned base, unsigned vwid, vvp_context_t)
{
      if (value_.size() != vwid) {
            vvp_vector4_t full (vwid, BIT4_X);
            if (sent_valid_ && sent_.size() == vwid)
                  full = sent_;
            value_ = full;
      }
      value_.set_vec(base, bit);
      recv_vec4(port, value_, 0);
}

void vvp_fun_sample::run_run()
{
      scheduled_ = false;
      if (sent_valid_ && value_.eeq(sent_))
            return;
      sent_ = value_;
      sent_valid_ = true;
      net_->send_vec4(sent_, 0);
}

/*
 * Timing checks (IEEE 1800-2017 37.38, 1800-2023 37.40). The checker is
 * a set of compiled processes; a __vpiTchk names its terms and the real
 * variables those processes read the limits from, so vpi_get_delays and
 * vpi_put_delays reach the live limits (SDF TIMINGCHECK, 32.4.2).
 */
struct __vpiTchkTerm : public __vpiHandle {
      int get_type_code(void) const override { return vpiTchkTerm; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;

      vpiHandle sig = 0;
      bool has_bit = false;
      int bit = 0;
      int edge = vpiNoEdge;
      vpiHandle condition = 0;
      std::string condition_text;
};

/* A limit argument, as vpiExpr iteration returns it: a real constant
   whose value is the live limit. With -gneg-tchk (IEEE 1800 31.9) the
   checker's variable holds the limit adjusted by shift, clamped at 0,
   while VPI keeps reading and writing the declared limit. */
struct __vpiTchkLimit : public __vpiHandle {
      int get_type_code(void) const override { return vpiConstant; }
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value val) override;

      vpiHandle var = 0;
      double declared = 0.0;
      double shift = 0.0;
	// The value the checker uses for a declared limit.
      double effective(double value) const
	    { return shift != 0.0 && value + shift < 0.0 ? 0.0 : value + shift; }
};

struct __vpiTchk : public __vpiHandle {
      int get_type_code(void) const override { return vpiTchk; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;
      void vpi_get_delays(p_vpi_delay del) override;
      void vpi_put_delays(p_vpi_delay del) override;

      int type = 0;
      long file_idx = 0;
      long lineno = 0;
      __vpiScope*scope = 0;
      __vpiTchkTerm term[2];
      unsigned nterm = 0;
      bool has_data = false;
      std::vector<__vpiTchkLimit> limits;
      vpiHandle notifier = 0;
};

int __vpiTchkTerm::vpi_get(int code)
{
      return code == vpiEdge ? edge : vpiUndefined;
}

char* __vpiTchkTerm::vpi_get_str(int code)
{
      if (code == _vpiTchkConditionText && !condition_text.empty())
	    return simple_set_rbuf_str(condition_text.c_str());
      return 0;
}

vpiHandle __vpiTchkTerm::vpi_handle(int code)
{
      switch (code) {
	  case vpiExpr:
	    return has_bit && sig ? ::vpi_handle_by_index(sig, bit) : sig;
	  case vpiCondition:
	    return condition;
	  default:
	    return 0;
      }
}

int __vpiTchkLimit::vpi_get(int code)
{
      switch (code) {
	  case vpiConstType:
	    return vpiRealConst;
	  case vpiSize:
	    return 1;
	  default:
	    return vpiUndefined;
      }
}

void __vpiTchkLimit::vpi_get_value(p_vpi_value val)
{
      vpip_real_get_value(declared, val);
}

int __vpiTchk::vpi_get(int code)
{
      switch (code) {
	  case vpiTchkType:
	    return type;
	  case vpiLineNo:
	    return lineno;
	  default:
	    return vpiUndefined;
      }
}

char* __vpiTchk::vpi_get_str(int code)
{
      if (code == vpiFile && (size_t)file_idx < file_names.size())
	    return simple_set_rbuf_str(file_names[file_idx]);
      return 0;
}

vpiHandle __vpiTchk::vpi_handle(int code)
{
      switch (code) {
	  case vpiTchkRefTerm:
	    return &term[0];
	  case vpiTchkDataTerm:
	    return has_data ? &term[1] : 0;
	  case vpiTchkNotifier:
	    return notifier;
	  case vpiModule:
	  case vpiScope:
	    return scope;
	  default:
	    return 0;
      }
}

/* 37.40 detail 2: the event terms come first as vpiTchkTerm handles, then
   the remaining arguments in order. */
vpiHandle __vpiTchk::vpi_iterate(int code)
{
      if (code != vpiExpr) return 0;
      std::vector<vpiHandle> items;
      items.push_back(&term[0]);
      if (has_data) items.push_back(&term[1]);
      for (__vpiTchkLimit&limit : limits) items.push_back(&limit);
      if (notifier) items.push_back(notifier);
      vpiHandle*args = static_cast<vpiHandle*>(calloc(items.size(), sizeof(vpiHandle)));
      std::copy(items.begin(), items.end(), args);
      return vpip_make_iterator(items.size(), args, true);
}

void __vpiTchk::vpi_get_delays(p_vpi_delay del)
{
      unsigned per = del->mtm_flag ? 3 : 1;
      for (unsigned idx = 0; idx < (unsigned)del->no_of_delays; idx += 1) {
	    double value = 0.0;
	    if (idx < limits.size()) value = limits[idx].declared;
	    for (unsigned sub = 0; sub < per; sub += 1) {
		  p_vpi_time time = del->da + idx*per + sub;
		  time->type = del->time_type;
		  if (del->time_type == vpiScaledRealTime) {
			time->real = value;
		  } else if (del->time_type == vpiSimTime) {
			vpip_time_to_timestruct(time,
			      vpip_scaled_real_to_time64(value, scope));
		  }
	    }
      }
}

void __vpiTchk::vpi_put_delays(p_vpi_delay del)
{
      unsigned per = del->mtm_flag ? 3 : 1;
      for (unsigned idx = 0; idx < (unsigned)del->no_of_delays
		 && idx < limits.size(); idx += 1) {
	      // With min:typ:max triples the typical value is annotated.
	    const s_vpi_time&time = del->da[idx*per + (per == 3 ? 1 : 0)];
	    s_vpi_value val;
	    val.format = vpiRealVal;
	    if (del->time_type == vpiScaledRealTime)
		  val.value.real = time.real;
	    else if (del->time_type == vpiSimTime)
		  val.value.real = vpip_time_to_scaled_real(
			vpip_timestruct_to_time(&time), scope);
	    else
		  continue;
	    __vpiTchkLimit&limit = limits[idx];
	    limit.declared = val.value.real;
	    double effective = limit.effective(limit.declared);
	    if (limit.shift != 0.0 && limit.declared + limit.shift < 0.0)
		  vpi_printf("Warning: %s:%ld: the adjusted timing check limit "
			     "%g is set to 0 (IEEE 1800-2023 31.9).\n",
			     file_names[file_idx], lineno,
			     limit.declared + limit.shift);
	    val.value.real = effective;
	    limit.var->vpi_put_value(&val, vpiNoDelay);
      }
}

__vpiTchk* compile_tchk(char*label, int type, long file_idx, long lineno)
{
      __vpiTchk*tchk = new __vpiTchk;
      tchk->type = type;
      tchk->file_idx = file_idx;
      tchk->lineno = lineno;
      tchk->scope = vpip_peek_current_scope();
      vpip_attach_to_current_scope(tchk);
	/* %tchk/violation names the record by its label. */
      compile_vpi_symbol(label, tchk);
      free(label);
      return tchk;
}

void compile_tchk_term(__vpiTchk*tchk, char*sig, bool has_bit, long bit,
		       unsigned edge, char*condit, char*text)
{
      assert(tchk->nterm < 2);
      __vpiTchkTerm&term = tchk->term[tchk->nterm];
      if (tchk->nterm == 1) tchk->has_data = sig != 0;
      tchk->nterm += 1;
      term.has_bit = has_bit;
      term.bit = bit;
      term.edge = edge;
      if (text) {
	    term.condition_text = text;
	    free(text);
      }
      if (sig) compile_vpi_lookup(&term.sig, sig);
      if (condit) {
	      /* A synthesized condition net is local and has no VPI
		 handle of its own, so give it one here. */
	    term.condition = vvp_lookup_handle(condit);
	    if (!term.condition) {
		  vvp_net_t*net = vvp_net_lookup(condit);
		  if (net) term.condition = vpip_make_net4(tchk->scope,
			      vpip_name_string("condition"), 0, 0, false, net);
	    }
	    free(condit);
      }
}

void compile_tchk_limit(__vpiTchk*tchk, char*var, char*value, char*shift)
{
      __vpiTchkLimit limit;
      limit.var = vvp_lookup_handle(var);
      assert(limit.var);
      limit.declared = crstring_to_double(value);
      if (shift) limit.shift = crstring_to_double(shift);
	/* Seed the limit when the design loads; initialization events run
	   in order before cbStartOfSimulation, after the variable's own. */
      vvp_net_t*net = vvp_net_lookup(var);
      schedule_init_vector(vvp_net_ptr_t(net, 0),
			   limit.effective(limit.declared));
      tchk->limits.push_back(limit);
      free(var);
      free(value);
      free(shift);
}

void compile_tchk_notifier(__vpiTchk*tchk, char*notifier)
{
      compile_vpi_lookup(&tchk->notifier, notifier);
}

/*
 * Path delays that use specparams (IEEE 1800-2017/2023 32.4.3): "Any
 * expression containing one or more specparams is reevaluated when
 * annotated to from an SDF file." Each expression is a reverse Polish
 * token list over constants and the specparams' run-time variables.
 */
struct path_token_s {
      char kind;		// 'c', 's', '+', '-', '*', '/', 'n'
      double value;
      vpiHandle var;
};

struct path_expr_s {
      __vpiModPathSrc*src;
      std::vector<std::vector<path_token_s>> exprs;
};

static std::map<__vpiScope*, std::vector<path_expr_s>> path_exprs_by_scope;

__vpiModPath* compile_find_modpath(const char*label);

void compile_pathexpr(char*label, unsigned idx, std::vector<char*>&exprs)
{
      __vpiModPath*path = compile_find_modpath(label);
      assert(path && idx < path->srcs.size());
      path_expr_s entry;
      entry.src = path->srcs[idx];
      for (char*text : exprs) {
	    std::vector<path_token_s> tokens;
	    for (char*tok = strtok(text, " "); tok; tok = strtok(0, " ")) {
		  path_token_s cur = { 'c', 0.0, 0 };
		  if (tok[0] == 'v') {
			cur.kind = 's';
			cur.var = vvp_lookup_handle(tok);
			assert(cur.var);
		  } else if (strchr("+*/n", tok[0]) || (tok[0] == '-' && tok[1] == 0)) {
			cur.kind = tok[0];
		  } else {
			cur.value = strtod(tok, 0);
		  }
		  tokens.push_back(cur);
	    }
	    entry.exprs.push_back(tokens);
	    free(text);
      }
      path_exprs_by_scope[path->scope].push_back(entry);
      free(label);
}

static double eval_path_expr(const std::vector<path_token_s>&tokens)
{
      std::vector<double> stack;
      for (const path_token_s&tok : tokens) {
	    if (tok.kind == 'c') {
		  stack.push_back(tok.value);
	    } else if (tok.kind == 's') {
		  s_vpi_value val;
		  val.format = vpiRealVal;
		  tok.var->vpi_get_value(&val);
		  stack.push_back(val.value.real);
	    } else if (tok.kind == 'n') {
		  stack.back() = -stack.back();
	    } else {
		  double right = stack.back();
		  stack.pop_back();
		  double&left = stack.back();
		  switch (tok.kind) {
		      case '+': left += right; break;
		      case '-': left -= right; break;
		      case '*': left *= right; break;
		      case '/': left = right != 0.0 ? left / right : 0.0; break;
		  }
	    }
      }
      return stack.empty() ? 0.0 : stack.back();
}

void vpip_specparam_changed(__vpiScope*scope)
{
      auto found = path_exprs_by_scope.find(scope);
      if (found == path_exprs_by_scope.end()) return;
      for (path_expr_s&entry : found->second) {
	    s_vpi_delay delays;
	    t_vpi_time times[12];
	    delays.da = times;
	    delays.no_of_delays = entry.exprs.size();
	    delays.time_type = vpiScaledRealTime;
	    delays.mtm_flag = 0;
	    delays.append_flag = 0;
	    delays.pulsere_flag = 0;
	    for (size_t idx = 0; idx < entry.exprs.size(); idx += 1) {
		  times[idx].type = vpiScaledRealTime;
		  double value = eval_path_expr(entry.exprs[idx]);
		  times[idx].real = value < 0.0 ? 0.0 : value;
	    }
	    entry.src->vpi_put_delays(&delays);
      }
}
