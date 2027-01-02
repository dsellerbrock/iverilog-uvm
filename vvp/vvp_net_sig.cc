/*
 * Copyright (c) 2004-2020 Stephen Williams (steve@icarus.com)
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
# include  "vvp_net.h"
# include  "vvp_net_sig.h"
# include  "event.h"
# include  "statistics.h"
# include  "schedule.h"
# include  "vthread.h"
# include  "vpi_priv.h"
# include  "vvp_assoc.h"
# include  "vvp_cobject.h"
# include  "vvp_darray.h"
# include  "vvp_island.h"
# include  <vector>
# include  <set>
# include  <cassert>
#ifdef CHECK_WITH_VALGRIND
# include  <valgrind/memcheck.h>
# include  <map>
#endif

# include  <iostream>

using namespace std;

namespace {
class event_callback_boundary_s {
    public:
      event_callback_boundary_s() { vvp_event_callback_begin(); }
      ~event_callback_boundary_s() { vvp_event_callback_end(); }
};
}

void vvp_fun_signal_object::attach_toggle_point(vvp_toggle_point*point)
{
      toggle_point_ = point;
      if (toggle_point_)
	    toggle_attach_(get_object());
}

void vvp_fun_signal_object::toggle_attach_(const vvp_object_t&obj) const
{
      if (!toggle_point_) return;
      if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
	    cobj->attach_toggle_point(toggle_point_);
}

void vvp_fun_signal_object::toggle_detach_(const vvp_object_t&obj) const
{
      if (!toggle_point_) return;
      if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
	    cobj->detach_toggle_point(toggle_point_);
}

vvp_object_t vvp_fun_signal_object::make_default_object() const
{
      vvp_object_t value;
      switch (default_object_kind()) {
          case INIT_OBJ_QUEUE_REAL:
            value = vvp_object_t(new vvp_queue_real);
            break;
          case INIT_OBJ_QUEUE_SHORTREAL:
            value = vvp_object_t(new vvp_queue_real(true));
            break;
          case INIT_OBJ_QUEUE_STRING:
            value = vvp_object_t(new vvp_queue_string);
            break;
          case INIT_OBJ_QUEUE_VEC4:
            value = vvp_object_t(new vvp_queue_vec4);
            break;
          case INIT_OBJ_QUEUE_OBJECT:
            value = vvp_object_t(new vvp_queue_object);
            break;
          case INIT_OBJ_ASSOC_REAL:
            value = vvp_object_t(new vvp_assoc_real);
            break;
          case INIT_OBJ_ASSOC_SHORTREAL:
            value = vvp_object_t(new vvp_assoc_real(true));
            break;
          case INIT_OBJ_ASSOC_STRING:
            value = vvp_object_t(new vvp_assoc_string);
            break;
          case INIT_OBJ_ASSOC_VEC4:
            value = vvp_object_t(new vvp_assoc_vec4);
            break;
          case INIT_OBJ_ASSOC_OBJECT:
            value = vvp_object_t(new vvp_assoc_object);
            break;
          case INIT_OBJ_NONE:
          default:
	    break;
      }
      if (vvp_object*object = value.peek<vvp_object>())
	    object->set_declared_container_layout(default_container_layout());
      return value;
}

vvp_object_t vvp_fun_signal_object::prepare_received_container_object(
      const vvp_object_t&incoming, const vvp_object_t&current) const
{
      if (incoming.test_nil())
	    return incoming;

      const bool declares_runtime_container =
	    default_object_kind() != INIT_OBJ_NONE
	    || static_cast<bool>(default_container_layout());
      if (!declares_runtime_container)
	    return incoming;

      vvp_object_t value = incoming;
      if (incoming != current
	  && (incoming.peek<vvp_darray>() || incoming.peek<vvp_assoc_base>()))
	    value = incoming.duplicate();

      if (vvp_object*object = value.peek<vvp_object>())
	    object->set_declared_container_layout(default_container_layout());
      return value;
}

vvp_object_t vvp_fun_signal_object::get_object_preponed() const
{
      if (hist_enabled_ && hist_valid_ && hist_time_ == schedule_simtime())
	    return hist_prev_;
      return get_object();
}

void vvp_fun_signal_object::snapshot_object_preponed(const vvp_object_t&value)
{
      if (hist_enabled_ && (!hist_valid_ || hist_time_ != schedule_simtime())) {
	    hist_prev_ = value.test_nil() ? value : value.duplicate();
	    hist_time_ = schedule_simtime();
	    hist_valid_ = true;
      }
}

static vvp_context_t recover_automatic_recv_context_(vvp_context_t context,
                                                     __vpiScope*scope,
                                                     const char*where)
{
      static bool warned_missing = false;
      static bool warned_scoped = false;

      vvp_context_t resolved = vthread_recover_context_for_scope(context, scope);
      if (!context && resolved)
            ctx_stats_bump("recv-sig.missing-recovered");
      else if (context && resolved && context != resolved)
            ctx_stats_bump("recv-sig.mismatch-repaired");
      if (auto_ctx_warn_enabled()) {
            if (!warned_missing && !context && resolved) {
                  fprintf(stderr,
                          "Warning: recovered missing automatic signal context during %s"
                          " (further similar warnings suppressed)\n",
                          where ? where : "<unknown>");
                  warned_missing = true;
            }
            if (!warned_scoped && context && resolved && context != resolved) {
                  fprintf(stderr,
                          "Warning: repaired automatic signal context scope mismatch during %s"
                          " (further similar warnings suppressed)\n",
                          where ? where : "<unknown>");
                  warned_scoped = true;
            }
      }
      return resolved;
}

static bool recv_object_trace_scope_match_(const char*scope_name)
{
      static int enabled = -1;
      static string match_text;

      if (enabled < 0) {
            const char*env = getenv("IVL_RECV_OBJ_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
            if (enabled && env
                && strcmp(env, "1") != 0 && strcmp(env, "ALL") != 0
                && strcmp(env, "*") != 0)
                  match_text = env;
      }

      if (!enabled)
            return false;
      if (match_text.empty())
            return true;
      return scope_name && strstr(scope_name, match_text.c_str());
}

static bool recv_object_trace_configured_()
{
      static int enabled = -1;
      if (enabled < 0) {
            const char*env = getenv("IVL_RECV_OBJ_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      return enabled != 0;
}

static bool load_str_trace_scope_match_(const char*scope_name)
{
      static int enabled = -1;
      static string match_text;

      if (enabled < 0) {
            const char*env = getenv("IVL_LOAD_STR_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
            if (enabled && env
                && strcmp(env, "1") != 0 && strcmp(env, "ALL") != 0
                && strcmp(env, "*") != 0)
                  match_text = env;
      }

      if (!enabled)
            return false;
      if (match_text.empty())
            return true;
      return scope_name && strstr(scope_name, match_text.c_str());
}

static bool load_str_trace_configured_()
{
      static int enabled = -1;
      if (enabled < 0) {
            const char*env = getenv("IVL_LOAD_STR_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
      }
      return enabled != 0;
}

static bool recv_vec_trace_scope_match_(__vpiScope*scope)
{
      static int enabled = -1;
      static string match_text;

      if (enabled < 0) {
            const char*env = getenv("IVL_RECV_VEC_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
            if (enabled && env
                && strcmp(env, "1") != 0 && strcmp(env, "ALL") != 0
                && strcmp(env, "*") != 0)
                  match_text = env;
      }

      if (!enabled)
            return false;
      if (match_text.empty())
            return true;

      const char*scope_name = scope ? vpi_get_str(vpiFullName, scope) : 0;
      return scope_name && strstr(scope_name, match_text.c_str());
}

static bool load_vec_trace_scope_match_(__vpiScope*scope)
{
      static int enabled = -1;
      static string match_text;

      if (enabled < 0) {
            const char*env = getenv("IVL_LOAD_VEC_TRACE");
            enabled = (env && *env && strcmp(env, "0") != 0) ? 1 : 0;
            if (enabled && env
                && strcmp(env, "1") != 0 && strcmp(env, "ALL") != 0
                && strcmp(env, "*") != 0)
                  match_text = env;
      }

      if (!enabled)
            return false;
      if (match_text.empty())
            return true;

      const char*scope_name = scope ? vpi_get_str(vpiFullName, scope) : 0;
      return scope_name && strstr(scope_name, match_text.c_str());
}

/*
 * The filter_mask_ method takes as an input the value to propagate,
 * the mask of what is being forced, and returns a propagation
 * mode. In the process, it may update the filtered output value.
 *
 * The input value is the subvector "val" that is placed as "base" in
 * the output. The val may be shorter then the target vector.
 *
 * The "force" vector in the value being force, with the force_mask_
 * member a bit mask of which parts of the force vector really apply.
 */
template <class T> vvp_net_fil_t::prop_t vvp_net_fil_t::filter_mask_(const T&val, const T&force, T&filter, unsigned base)
{
      if (!test_force_mask_is_zero()) {
	      // Some bits are being forced. Go through the
	      // force_mask_ and force value to see which bits are
	      // propagated and which are kept from the forced
	      // value. Update the filter with the filtered result and
	      // return REPL to indicate that some bits have changed,
	      // or STOP if no bits change.
	    bool propagate_flag = force_propagate_;
	    force_propagate_ = false;
	    assert(force_mask_.size() == force.size());
	    assert((base+val.size()) <= force_mask_.size());

	    filter = val;
	    for (unsigned idx = 0 ; idx < val.size() ; idx += 1) {
		  if (force_mask_.value(base+idx))
			filter.set_bit(idx, force.value(base+idx));
		  else
			propagate_flag = true;
	    }

	    if (propagate_flag) {
		  run_vector_callbacks(base, val.size());
		  return REPL;
	    } else {
		  return STOP;
	    }

      } else {
	    run_vector_callbacks(base, val.size());
	    return PROP;
      }
}

template <class T> vvp_net_fil_t::prop_t vvp_net_fil_t::filter_mask_(T&val, T force)
{

      if (test_force_mask(0)) {
	    val = force;
	    run_vpi_callbacks_in_boundary();
	    return REPL;
      }
      run_vpi_callbacks_in_boundary();
      return PROP;
}

template <class T> vvp_net_fil_t::prop_t vvp_net_fil_t::filter_input_mask_(const T&val, const T&force, T&rep) const
{
      if (test_force_mask_is_zero())
	    return PROP;

      assert(force_mask_.size() == force.size());

      rep = val;
      for (unsigned idx = 0 ; idx < val.size() ; idx += 1) {
	    if (force_mask_.value(idx))
		  rep.set_bit(idx, force.value(idx));
      }

      return REPL;
}

vvp_signal_value::~vvp_signal_value()
{
}

void vvp_signal_value::vec4_part_value(vvp_vector4_t&val, unsigned base,
                                       unsigned wid) const
{
      vvp_vector4_t tmp;
      vec4_value(tmp);
      val = tmp.subvalue(base, wid);
}

double vvp_signal_value::real_value() const
{
      assert(0);
      return 0;
}

void vvp_net_t::force_vec4(const vvp_vector4_t&val, const vvp_vector2_t&mask)
{
      assert(fil);
      fil->force_fil_vec4(val, mask);
      fun->force_flag(false);
	// M12B-fr: report the force to any cbForce callbacks.
      fil->run_force_callbacks(cbForce, mask);
      vvp_send_vec4(out_, val, 0);
}

void vvp_net_t::force_vec8(const vvp_vector8_t&val, const vvp_vector2_t&mask)
{
      assert(fil);
      fil->force_fil_vec8(val, mask);
      fun->force_flag(false);
	// M12B-fr: report the force to any cbForce callbacks.
      fil->run_force_callbacks(cbForce, mask);
      vvp_send_vec8(out_, val);
}

void vvp_net_t::force_real(double val, const vvp_vector2_t&mask)
{
      assert(fil);
	/* IEEE 1800 §6.12: force publishes its argument directly,
	   bypassing the receive functor, so apply the destination's
	   precision conversion here for binary32 (shortreal) signals
	   before both force storage and fanout. */
      if (fun) {
	    if (vvp_fun_signal_real*srf = fun->as_signal_real()) {
		  if (srf->real_binary32())
			val = vvp_round_real_binary32(val);
	    }
      }
      fil->force_fil_real(val, mask);
      fun->force_flag(false);
	// M12B-fr: report the force to any cbForce callbacks.
      fil->run_force_callbacks(cbForce, mask);
      vvp_send_real(out_, val, 0);
}

/* **** vvp_fun_signal methods **** */

vvp_fun_signal_base::vvp_fun_signal_base()
{
      continuous_assign_active_ = false;
      needs_init_ = true;
      cassign_link = 0;
      count_functors_sig += 1;
}

vvp_fun_signal4_sa::vvp_fun_signal4_sa(unsigned wid, vvp_bit4_t init)
: bits4_(wid, init)
{
}

/*
 * Nets simply reflect their input to their output.
 *
 * NOTE: It is a quirk of vvp_fun_signal that it has an initial value
 * that needs to be propagated, but after that it only needs to
 * propagate if the value changes. Eliminating duplicate propagations
 * should improve performance, but has the quirk that an input that
 * matches the initial value might not be propagated. The hack used
 * herein is to keep a "needs_init_" flag that is turned false after
 * the first propagation, and forces the first propagation to happen
 * even if it matches the initial value.
 */
void vvp_fun_signal4_sa::recv_vec4(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
                                   vvp_context_t)
{
      switch (ptr.port()) {
	  case 0: // Normal input (feed from net, or set from process)
	      /* If we don't have a continuous assign mask then just
		 copy the bits, otherwise we need to see if there are
		 any holes in the mask so we can set those bits. */
	    if (assign_mask_.size() == 0) {
                  if (needs_init_ || !bits4_.eeq(bit)) {
			assert(bit.size() == bits4_.size());
			bits4_ = bit;
			needs_init_ = false;
			ptr.ptr()->send_vec4(bits4_, 0);
		  }
	    } else {
		  bool changed = false;
		  assert(bits4_.size() == assign_mask_.size());
		  for (unsigned idx = 0 ;  idx < bit.size() ;  idx += 1) {
			if (idx >= bits4_.size()) break;
			if (assign_mask_.value(idx)) continue;
			bits4_.set_bit(idx, bit.value(idx));
			changed = true;
		  }
		  if (changed) {
			needs_init_ = false;
			ptr.ptr()->send_vec4(bits4_, 0);
		  }
	    }
	    break;

	  case 1: // Continuous assign value
	      // Handle the simple case of the linked source being wider
	      // than this signal. Note we don't yet support the case of
	      // the linked source being narrower than this signal, or
	      // the case of an expression being assigned.
	    bits4_ = coerce_to_width(bit, bits4_.size());
	    assign_mask_ = vvp_vector2_t(vvp_vector2_t::FILL1, bits4_.size());
	    ptr.ptr()->send_vec4(bits4_, 0);
	    break;

	  default:
	    fprintf(stderr, "Unsupported port type %u.\n", ptr.port());
	    assert(0);
	    break;
      }
}

void vvp_fun_signal4_sa::recv_vec8(vvp_net_ptr_t ptr, const vvp_vector8_t&bit)
{
      recv_vec4(ptr, reduce4(bit), 0);
}

void vvp_fun_signal4_sa::recv_vec4_pv(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
				      unsigned base, unsigned vwid, vvp_context_t)
{
      assert(bits4_.size() == vwid);
      unsigned wid = bit.size();

      switch (ptr.port()) {
	  case 0: // Normal input
	    if (assign_mask_.size() == 0) {
                  for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
			if (base+idx >= bits4_.size()) break;
			bits4_.set_bit(base+idx, bit.value(idx));
		  }
		  needs_init_ = false;
		  ptr.ptr()->send_vec4(bits4_,0);
	    } else {
		  bool changed = false;
		  assert(bits4_.size() == assign_mask_.size());
		  for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
			if (base+idx >= bits4_.size()) break;
			if (assign_mask_.value(base+idx)) continue;
			bits4_.set_bit(base+idx, bit.value(idx));
			changed = true;
		  }
		  if (changed) {
			needs_init_ = false;
			ptr.ptr()->send_vec4(bits4_,0);
		  }
	    }
	    break;

	  case 1: // Continuous assign value
	    if (assign_mask_.size() == 0)
		  assign_mask_ = vvp_vector2_t(vvp_vector2_t::FILL0, bits4_.size());
	    for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
		  if (base+idx >= bits4_.size())
			break;
		  bits4_.set_bit(base+idx, bit.value(idx));
		  assign_mask_.set_bit(base+idx, 1);
	    }
	    ptr.ptr()->send_vec4(bits4_,0);
	    break;

	  default:
	    fprintf(stderr, "Unsupported port type %u.\n", ptr.port());
	    assert(0);
	    break;
      }
}

void vvp_fun_signal4_sa::recv_vec8_pv(vvp_net_ptr_t ptr, const vvp_vector8_t&bit,
				      unsigned base, unsigned vwid)
{
      recv_vec4_pv(ptr, reduce4(bit), base, vwid, 0);
}

void vvp_fun_signal_base::deassign()
{
      continuous_assign_active_ = false;
      assign_mask_ = vvp_vector2_t();
}

void vvp_fun_signal_base::deassign_pv(unsigned base, unsigned wid)
{
      for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
	    assign_mask_.set_bit(base+idx, 0);
      }

      if (assign_mask_.is_zero()) {
	    assign_mask_ = vvp_vector2_t();
      }
}

void automatic_signal_base::release(vvp_net_ptr_t,bool)
{
      assert(0);
}

void automatic_signal_base::release_pv(vvp_net_ptr_t,unsigned,unsigned,bool)
{
      assert(0);
}

unsigned automatic_signal_base::filter_size() const
{
      assert(0);
      return(0);
}
void automatic_signal_base::force_fil_vec4(const vvp_vector4_t&, const vvp_vector2_t&)
{
      assert(0);
}
void automatic_signal_base::force_fil_vec8(const vvp_vector8_t&, const vvp_vector2_t&)
{
      assert(0);
}
void automatic_signal_base::force_fil_real(double, const vvp_vector2_t&)
{
      assert(0);
}
void automatic_signal_base::get_value(struct t_vpi_value*)
{
      assert(0);
}

const vvp_vector4_t& vvp_fun_signal4_sa::vec4_unfiltered_value() const
{
      return bits4_;
}

namespace {
struct signal4_aa_slot {
      static const unsigned MAGIC = 0x53494734u; // "SIG4"
      unsigned magic;
      vvp_vector4_t bits;

      signal4_aa_slot(unsigned wid, vvp_bit4_t init)
      : magic(MAGIC), bits(wid, init)
      {
      }
};

static signal4_aa_slot* signal4_aa_slot_from_raw(void*raw)
{
      signal4_aa_slot*slot = static_cast<signal4_aa_slot*>(raw);
      if (!(slot && slot->magic == signal4_aa_slot::MAGIC))
            return 0;
      return slot;
}

static const signal4_aa_slot* signal4_aa_slot_from_raw(const void*raw)
{
      const signal4_aa_slot*slot = static_cast<const signal4_aa_slot*>(raw);
      if (!(slot && slot->magic == signal4_aa_slot::MAGIC))
            return 0;
      return slot;
}

static signal4_aa_slot* signal4_aa_get_or_make_slot(vvp_context_t context,
                                                     unsigned context_idx,
                                                     unsigned wid,
                                                     vvp_bit4_t init)
{
      signal4_aa_slot*slot =
            signal4_aa_slot_from_raw(vvp_get_context_item(context, context_idx));
      if (!slot) {
            slot = new signal4_aa_slot(wid, init);
            vvp_set_context_item(context, context_idx, slot);
      }
      return slot;
}
}

vvp_fun_signal4_aa::vvp_fun_signal4_aa(vvp_net_t*net, unsigned wid, vvp_bit4_t init)
: net_(net)
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
      size_ = wid;
      init_ = init;
}

vvp_fun_signal4_aa::~vvp_fun_signal4_aa()
{
      assert(0);
}

void vvp_fun_signal4_aa::alloc_instance(vvp_context_t context)
{
      vvp_set_context_item(context, context_idx_, new signal4_aa_slot(size_, init_));
}

void vvp_fun_signal4_aa::reset_instance(vvp_context_t context)
{
      signal4_aa_slot*slot = signal4_aa_get_or_make_slot(context, context_idx_, size_, init_);
      slot->bits.fill_bits(init_);
}

void vvp_fun_signal4_aa::initialize_instance(vvp_context_t context)
{
      signal4_aa_slot*slot = signal4_aa_get_or_make_slot(context, context_idx_, size_, init_);
      sample_toggle_value(0, size_, slot->bits);
      net_->send_vec4(slot->bits, context);
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_signal4_aa::free_instance(vvp_context_t context)
{
      signal4_aa_slot*slot =
            signal4_aa_slot_from_raw(vvp_get_context_item(context, context_idx_));
      delete slot;
}
#endif

/*
 * Continuous and forced assignments are not permitted on automatic
 * variables. So we only expect to receive on port 0.
 */
void vvp_fun_signal4_aa::recv_vec4(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
                                   vvp_context_t context)
{
      assert(ptr.port() == 0);
      vvp_context_t supplied_context = context;
      context = recover_automatic_recv_context_(context, context_scope_, "recv-vec4-aa");
      /* A detached automatic worker can outlive the lexical chain that
         originally reached its owning task frame. Scoped reads already
         recover that frame when the target scope has exactly one live
         activation. Apply the same unambiguous rule to scalar copy-out so
         a blocking task output (for example UVM FIFO get(dir)) is not
         silently dropped after a nested task call. Never guess when two
         recursive/sibling activations are live. */
      if (!context && supplied_context) {
            context = vthread_recover_unique_context_for_scope(context_scope_);
            if (context)
                  ctx_stats_bump("recv-vec4-aa.unique-repair");
      }
      if (!context)
            return;

      signal4_aa_slot*slot = signal4_aa_get_or_make_slot(context, context_idx_, size_, init_);
      if (recv_vec_trace_scope_match_(context_scope_)) {
            const char*scope_name = context_scope_
                                   ? vpi_get_str(vpiFullName, context_scope_) : 0;
            cerr << "trace recv-vec4-aa scope="
                 << (scope_name ? scope_name : "<unknown>")
                 << " idx=" << context_idx_ << " supplied=" << supplied_context
                 << " resolved=" << context << " old=" << slot->bits
                 << " new=" << bit << endl;
      }
      if (!slot->bits.eeq(bit)) {
            slot->bits = bit;
            sample_toggle_value(0, size_, slot->bits);
            ptr.ptr()->send_vec4(slot->bits, context);
      }
}

void vvp_fun_signal4_aa::recv_vec4_pv(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
				      unsigned base, unsigned vwid, vvp_context_t context)
{
      assert(ptr.port() == 0);
      assert(size_ == vwid);
      context = recover_automatic_recv_context_(context, context_scope_, "recv-vec4-pv-aa");
      if (!context)
            return;

      signal4_aa_slot*slot = signal4_aa_get_or_make_slot(context, context_idx_, size_, init_);

      unsigned wid = bit.size();
      for (unsigned idx = 0 ;  idx < wid ;  idx += 1) {
            if (base+idx >= slot->bits.size()) break;
            slot->bits.set_bit(base+idx, bit.value(idx));
      }
      sample_toggle_value(base, wid, slot->bits);
      ptr.ptr()->send_vec4(slot->bits, context);
}

unsigned vvp_fun_signal4_aa::value_size() const
{
      return size_;
}

vvp_bit4_t vvp_fun_signal4_aa::value(unsigned idx) const
{
      const signal4_aa_slot*slot =
            signal4_aa_slot_from_raw(vthread_get_rd_context_item_scoped(context_idx_, context_scope_));
      if (!slot) return BIT4_X;
      return slot->bits.value(idx);
}

vvp_scalar_t vvp_fun_signal4_aa::scalar_value(unsigned idx) const
{
      const signal4_aa_slot*slot =
            signal4_aa_slot_from_raw(vthread_get_rd_context_item_scoped(context_idx_, context_scope_));
      if (!slot) return vvp_scalar_t(BIT4_X, 0, 0);
      return vvp_scalar_t(slot->bits.value(idx), 6, 6);
}

void vvp_fun_signal4_aa::vec4_value(vvp_vector4_t&val) const
{
      const void*raw = vthread_get_rd_context_item_scoped(context_idx_, context_scope_);
      const signal4_aa_slot*slot = signal4_aa_slot_from_raw(raw);
      if (!slot) {
            val = vvp_vector4_t(size_, BIT4_X);
            return;
      }

      val = slot->bits;
      if (load_vec_trace_scope_match_(context_scope_)) {
            const char*scope_name = context_scope_
                                   ? vpi_get_str(vpiFullName, context_scope_) : 0;
            cerr << "trace load-vec4-aa scope="
                 << (scope_name ? scope_name : "<unknown>")
                 << " idx=" << context_idx_ << " rd=" << vthread_get_rd_context()
                 << " raw=" << raw << " value=" << val << endl;
      }
}

const vvp_vector4_t&vvp_fun_signal4_aa::vec4_unfiltered_value() const
{
      const signal4_aa_slot*slot =
            signal4_aa_slot_from_raw(vthread_get_rd_context_item_scoped(context_idx_, context_scope_));
      if (!slot) {
            static vvp_vector4_t fallback(1, BIT4_X);
            return fallback;
      }

      return slot->bits;
}

void vvp_fun_signal4_aa::operator delete(void*)
{
      assert(0);
}

/*
 * A `ref' formal (IEEE 1800-2017 13.5.2). See vvp_net_sig.h.
 */
namespace {
/* A ref formal has no storage to notify its event probes. Subscribe once
 * per activation to the bound variable or fixed-array word and deliver
 * its changes to the formal's existing automatic event probes. */
class ref_event_relay_s : public vvp_net_fun_t {
    public:
      ref_event_relay_s(vvp_net_t*formal, vvp_context_t frame,
                        vvp_context_t caller, bool automatic_source,
                        const vvp_vector4_t&initial)
      : formal_(formal), frame_(frame), generation_(vthread_context_generation(frame)),
        automatic_source_(automatic_source), value_(initial)
      {
            std::set<vvp_context_t> seen;
            for (vvp_context_t cur = caller; cur && seen.insert(cur).second;
                 cur = vvp_get_stacked_context(cur))
                  source_frames_.push_back(std::make_pair(
                        cur, vthread_context_generation(cur)));
      }

      static void* operator new(std::size_t size) { return ::operator new(size); }
      static void operator delete(void*ptr) { ::operator delete(ptr); }

      void recv_vec4(vvp_net_ptr_t, const vvp_vector4_t&bit,
                     vvp_context_t context) override
      {
            if (!accept_(context)) return;
            value_ = bit;
            formal_->send_vec4(bit, frame_);
      }

      void recv_object(vvp_net_ptr_t, vvp_object_t bit,
                       vvp_context_t context) override
      {
            if (!accept_(context)) return;
            formal_->send_object(bit, frame_);
      }

      void recv_real(vvp_net_ptr_t, double bit,
                     vvp_context_t context) override
      {
            if (!accept_(context)) return;
            formal_->send_real(bit, frame_);
      }

      void recv_string(vvp_net_ptr_t, const std::string&bit,
                       vvp_context_t context) override
      {
            if (!accept_(context)) return;
            formal_->send_string(bit, frame_);
      }

      void recv_vec4_pv(vvp_net_ptr_t, const vvp_vector4_t&bit,
                        unsigned base, unsigned vwid,
                        vvp_context_t context) override
      {
            if (!accept_(context)) return;
            if (value_.size() != vwid)
                  value_.resize(vwid, BIT4_X);
            for (unsigned idx = 0; idx < bit.size()
                 && base + idx < value_.size(); ++idx)
                  value_.set_bit(base + idx, bit.value(idx));
            formal_->send_vec4(value_, frame_);
      }

    private:
      bool accept_(vvp_context_t source) const
      {
            if (frame_ && (!generation_
                || vthread_context_generation(frame_) != generation_))
                  return false;
            if (!automatic_source_) return true;
            if (!source) return false;
            for (const auto&candidate : source_frames_)
                  if (candidate.first == source && candidate.second
                      && vthread_context_generation(source) == candidate.second)
                        return true;
            return false;
      }

      vvp_net_t*formal_;
      vvp_context_t frame_;
      uint64_t generation_;
      bool automatic_source_;
      vvp_vector4_t value_;
      std::vector<std::pair<vvp_context_t,uint64_t> > source_frames_;
};

class ref_event_relay_reap_s : public vvp_gen_event_s {
    public:
      ref_event_relay_reap_s(vvp_net_t*relay, vvp_net_fun_t*fun)
      : relay_(relay), fun_(fun) { }
      void run_run() override
      {
            delete fun_;
            relay_->~vvp_net_t();
            ::operator delete(relay_);
      }
      void single_step_display() override { }
    private:
      vvp_net_t*relay_;
      vvp_net_fun_t*fun_;
};

static void detach_ref_event_relay_(vvp_net_t*&source, vvp_net_t*&relay)
{
      if (!relay) return;
      vvp_net_ptr_t successor = relay->port[0];
      if (source) source->unlink(vvp_net_ptr_t(relay, 0));
      /* An in-flight fanout may have cached this link. Keep it inert and
         preserve its successor until the current scheduler slot drains. */
      relay->port[0] = successor;
      vvp_net_fun_t*fun = relay->fun;
      relay->fun = 0;
      schedule_generic(new ref_event_relay_reap_s(relay, fun),
                       0, false, false, true);
      source = 0;
      relay = 0;
}

struct ref_aa_slot {
      static const unsigned MAGIC = 0x52454621u; // "REF!"
	/* What this frame's formal is bound to. REF_NET is the ordinary
	   whole-variable binding; the others are storage INSIDE a
	   variable (R25): a class property, a dynamic-array/queue
	   element, or a fixed-array word. */
      enum kind_t { REF_NET = 0, REF_PROP, REF_ELEM, REF_WORD };
      unsigned magic;
      kind_t kind;
      vvp_net_t*target;        // REF_NET: the net
      vvp_context_t caller_ctx;
      uint64_t caller_generation; // REF_WORD with automatic storage
      vvp_object_t obj;        // REF_PROP receiver / REF_ELEM stable cell
      unsigned prop_id;        // REF_PROP
      int64_t index;           // REF_ELEM / REF_WORD
      bool two_state;
      struct __vpiArray*arr;   // REF_WORD
	/* REF_PROP of an unpacked struct held by a variable: the variable's
	   net. The member's storage belongs to the variable, and a whole
	   struct assignment installs a new object, so the receiver is
	   re-read from this net (in caller_ctx) on every access. */
      vvp_net_t*prop_root;
      vvp_net_t*relay_source;
      vvp_net_t*relay;

      ref_aa_slot() : magic(MAGIC), kind(REF_NET), target(0), caller_ctx(0),
                      caller_generation(0), prop_id(0), index(0), two_state(false),
                      arr(0), prop_root(0),
                      relay_source(0), relay(0) { }
      ~ref_aa_slot() { clear(); }
      void clear()
      {
            if (relay && !relay_source) {
                  if (kind == REF_WORD)
                        arr->detach_word_ref_relay(static_cast<unsigned>(index), relay);
                  else if (vvp_object*watched = obj.peek<vvp_object>())
                        watched->remove_touch_relay(relay);
            }
            detach_ref_event_relay_(relay_source, relay);
            kind = REF_NET;
            target = 0;
            caller_ctx = 0;
            caller_generation = 0;
            obj = vvp_object_t();
            prop_id = 0;
            index = 0;
            two_state = false;
            arr = 0;
            prop_root = 0;
      }
};

static ref_aa_slot* ref_aa_slot_from_raw(void*raw)
{
      ref_aa_slot*slot = static_cast<ref_aa_slot*>(raw);
      if (!(slot && slot->magic == ref_aa_slot::MAGIC))
            return 0;
      return slot;
}

  /* Use the caller's frame for one delegated access to automatic storage. */
class ref_delegate_ {
    public:
      explicit ref_delegate_(const ref_aa_slot*slot)
      {
            vthread_push_ref_context(slot ? slot->caller_ctx : 0, &save_);
      }
      ~ref_delegate_() { vthread_pop_ref_context(&save_); }
    private:
      struct vthread_ref_ctx_save save_;
};

static __vpiArray*ref_word_array_(const ref_aa_slot*slot)
{
      if (slot->caller_generation
          && vthread_context_generation(slot->caller_ctx) != slot->caller_generation)
            return nullptr;
      return slot->arr;
}
}

  /* Resolve this formal's binding. Subroutine refs use the READ context:
     %ref/bind runs between the callee's %alloc and its %fork. Static
     module refs instead keep their binding in static_slot_. */
static ref_aa_slot* ref_slot_(unsigned context_idx, __vpiScope*scope,
                              void*static_slot = 0)
{
      if (static_slot)
	    return ref_aa_slot_from_raw(static_slot);
      return ref_aa_slot_from_raw(
            vthread_get_rd_context_item_scoped(context_idx, scope));
}

static void unsupported_ref_event_binding_(vvp_net_t*formal,
                                           const char*actual_kind)
{
      if (!formal || formal->out_.nil()) return;
      fprintf(stderr, "runtime error: event-sensitive ref binding to %s"
              " is not supported.\n", actual_kind);
      vpip_set_return_value(1);
      schedule_finish(0);
}

static void attach_ref_event_relay_(ref_aa_slot*slot, vvp_net_t*formal,
                                    vvp_context_t frame)
{
      if (!slot || slot->kind != ref_aa_slot::REF_NET || !slot->target
          || !formal || formal->out_.nil())
            return;

      vvp_fun_signal_object*object_source =
            dynamic_cast<vvp_fun_signal_object*>(slot->target->fun);
      vvp_fun_signal_real*real_source =
            dynamic_cast<vvp_fun_signal_real*>(slot->target->fun);
      vvp_fun_signal_string*string_source =
            dynamic_cast<vvp_fun_signal_string*>(slot->target->fun);
      bool scalar_source = object_source || real_source || string_source;
      vvp_signal_value*source_value = scalar_source ? 0 : (slot->target->fil
            ? slot->target->fil->as_signal_value() : 0);
      if (!scalar_source
          && (!source_value
              || !(dynamic_cast<vvp_fun_signal_vec*>(slot->target->fun)
                   || dynamic_cast<vvp_wire_vec4*>(slot->target->fil)))) {
            fprintf(stderr, "runtime error: event-sensitive ref binding"
                    " has an unsupported non-integral whole-variable actual.\n");
            vpip_set_return_value(1);
            schedule_finish(0);
            return;
      }

      vvp_vector4_t initial;
      vvp_object_t initial_object;
      double initial_real = 0.0;
      std::string initial_string;
      vthread_ref_ctx_save save;
      vthread_push_ref_context(slot->caller_ctx, &save);
      if (object_source)
            initial_object = object_source->get_object();
      else if (real_source)
            initial_real = real_source->real_unfiltered_value();
      else if (string_source)
            initial_string = string_source->get_string();
      else
            source_value->vec4_value(initial);
      vthread_pop_ref_context(&save);

      void*storage = ::operator new(sizeof(vvp_net_t));
      vvp_net_t*relay = ::new (storage) vvp_net_t;
      bool automatic_source =
            dynamic_cast<automatic_signal_base*>(slot->target->fil) != 0;
      relay->fun = new ref_event_relay_s(formal, frame, slot->caller_ctx,
                                         automatic_source, initial);
      slot->target->link(vvp_net_ptr_t(relay, 0));
      slot->relay_source = slot->target;
      slot->relay = relay;
      if (object_source)
            formal->send_object(initial_object, frame);
      else if (real_source)
            formal->send_real(initial_real, frame);
      else if (string_source)
            formal->send_string(initial_string, frame);
      else
            formal->send_vec4(initial, frame);
}

namespace {
void attach_ref_prop_event_relay_(ref_aa_slot*slot, vvp_net_t*formal,
                                  vvp_context_t frame);
}

static void attach_ref_word_event_relay_(ref_aa_slot*slot, vvp_net_t*formal,
                                         vvp_context_t frame)
{
      __vpiArray*arr = ref_word_array_(slot);
      if (!arr || !formal || formal->out_.nil()) return;

      void*storage = ::operator new(sizeof(vvp_net_t));
      vvp_net_t*relay = ::new (storage) vvp_net_t;
      relay->fun = new ref_event_relay_s(formal, frame, 0, false, vvp_vector4_t());
      slot->relay = relay;
      ref_delegate_ hold(slot);
      arr->attach_word_ref_relay(static_cast<unsigned>(slot->index), relay,
                                 slot->caller_ctx, slot->caller_generation);
}

vvp_ref_signal_aa::vvp_ref_signal_aa(unsigned wid, bool two_state)
: vvp_fun_signal_object(wid), static_slot_(0), two_state_(two_state)
{
      context_scope_ = vpip_peek_context_scope();
      if (context_scope_ && context_scope_->get_type_code() == vpiModule) {
	    static_slot_ = new ref_aa_slot;
	    context_idx_ = 0;
      } else {
	    context_idx_ = vpip_add_item_to_context(this, context_scope_);
      }
      size_ = wid;
}

vvp_ref_signal_aa::~vvp_ref_signal_aa()
{
      assert(0);
}

void vvp_ref_signal_aa::operator delete(void*)
{
      assert(0);
}

void vvp_ref_signal_aa::alloc_instance(vvp_context_t context)
{
      vvp_set_context_item(context, context_idx_, new ref_aa_slot);
}

void vvp_ref_signal_aa::reset_instance(vvp_context_t context)
{
      ref_aa_slot*slot =
            ref_aa_slot_from_raw(vvp_get_context_item(context, context_idx_));
      if (!slot) {
            slot = new ref_aa_slot;
            vvp_set_context_item(context, context_idx_, slot);
            return;
      }
      slot->clear();
}

#ifdef CHECK_WITH_VALGRIND
void vvp_ref_signal_aa::free_instance(vvp_context_t context)
{
      ref_aa_slot*slot =
            ref_aa_slot_from_raw(vvp_get_context_item(context, context_idx_));
      delete slot;
}
#endif

void vvp_ref_signal_aa::bind(vvp_net_t*formal, vvp_net_t*net, bool in_frame)
{
      vvp_context_t frame = vthread_get_wt_context();
      if (!frame && !static_slot_) return;

      ref_aa_slot*slot = static_slot_
	    ? ref_aa_slot_from_raw(static_slot_)
	    : ref_aa_slot_from_raw(vvp_get_context_item(frame, context_idx_));
      if (!slot) {
	    slot = new ref_aa_slot;
	    if (static_slot_)
		  static_slot_ = slot;
	    else
		  vvp_set_context_item(frame, context_idx_, slot);
      }

	/* A ref actual that is itself a ref formal binds through to what
	   THAT frame names, so a chain of ref arguments still ends at the
	   one real variable. Resolving here rather than at every access
	   also keeps the caller's frame out of the recorded binding. */
      vvp_ref_signal_aa*chain = net ? dynamic_cast<vvp_ref_signal_aa*>(net->fil) : 0;
      if (chain) {
            ref_aa_slot*outer = ref_slot_(chain->context_idx_,
					  chain->context_scope_,
					  chain->static_slot());
            if (outer) {
                  binding_t source;
                  source.kind = outer->kind;
                  source.target = outer->target;
                  source.caller_ctx = outer->caller_ctx;
                  source.caller_generation = outer->caller_generation;
                  source.obj = outer->obj;
                  source.prop_id = outer->prop_id;
                  source.index = outer->index;
                  source.two_state = outer->two_state;
                  source.arr = outer->arr;
                  source.prop_root = outer->prop_root;
                  write_binding(formal, frame, source);
                  return;
            }
      }

      slot->clear();
      slot->target = net;
      slot->caller_ctx = in_frame ? frame : vthread_get_rd_context();
      attach_ref_event_relay_(slot, formal, frame);
}

void vvp_ref_signal_aa::bind_prop(vvp_net_t*formal,
                                  const vvp_object_t&obj, unsigned pid,
                                  int64_t index, vvp_net_t*root)
{
      vvp_context_t frame = vthread_get_wt_context();
      if (!frame) return;

      ref_aa_slot*slot =
            ref_aa_slot_from_raw(vvp_get_context_item(frame, context_idx_));
      if (!slot) {
            slot = new ref_aa_slot;
            vvp_set_context_item(frame, context_idx_, slot);
      }
      slot->clear();
      slot->kind = ref_aa_slot::REF_PROP;
      slot->obj = obj;
      slot->prop_id = pid;
      slot->index = index;
      if (root) {
            slot->prop_root = root;
            slot->caller_ctx = vthread_get_rd_context();
      }
      attach_ref_prop_event_relay_(slot, formal, frame);
}

void vvp_ref_signal_aa::bind_elem(vvp_net_t*formal,
                                  const vvp_object_t&container, int64_t index)
{
      vvp_context_t frame = vthread_get_wt_context();
      if (!frame) return;

      ref_aa_slot*slot =
            ref_aa_slot_from_raw(vvp_get_context_item(frame, context_idx_));
      if (!slot) {
            slot = new ref_aa_slot;
            vvp_set_context_item(frame, context_idx_, slot);
      }
      slot->clear();
      slot->kind = ref_aa_slot::REF_ELEM;
      slot->index = index;
      slot->two_state = two_state_;
      if (index >= 0) {
            if (vvp_darray*darray = container.peek<vvp_darray>())
                  slot->obj = darray->capture_element_ref((size_t)index, size_);
      }
      unsupported_ref_event_binding_(formal, "an array or queue element");
}

static vvp_assoc_element_ref::kind_t assoc_ref_value_kind_(unsigned value_kind)
{
      switch (value_kind) {
          case vvp_lvalue_ref::VALUE_REAL:
            return vvp_assoc_element_ref::ELEM_REAL;
          case vvp_lvalue_ref::VALUE_STRING:
            return vvp_assoc_element_ref::ELEM_STRING;
          case vvp_lvalue_ref::VALUE_OBJECT:
            return vvp_assoc_element_ref::ELEM_OBJECT;
          case vvp_lvalue_ref::VALUE_VEC4:
          default:
            return vvp_assoc_element_ref::ELEM_VEC4;
      }
}

void vvp_ref_signal_aa::bind_assoc_element_ref_(vvp_net_t*formal,
                                                const vvp_object_t&element)
{
      vvp_context_t frame = vthread_get_wt_context();
      if (!frame) return;
      ref_aa_slot*slot = ref_aa_slot_from_raw(
            vvp_get_context_item(frame, context_idx_));
      if (!slot) {
            slot = new ref_aa_slot;
            vvp_set_context_item(frame, context_idx_, slot);
      }
      slot->clear();
      slot->kind = ref_aa_slot::REF_ELEM;
      slot->obj = element;
      unsupported_ref_event_binding_(formal,
                                     "an associative-array element");
}

void vvp_ref_signal_aa::bind_assoc_elem(vvp_net_t*formal,
                                        vvp_assoc_base*container,
                                        const std::string&key,
                                        unsigned kind)
{
      if (container)
            bind_assoc_element_ref_(formal, container->capture_element_ref(
		  key, assoc_ref_value_kind_(kind), size_));
}

void vvp_ref_signal_aa::bind_assoc_elem(vvp_net_t*formal,
                                        vvp_assoc_base*container,
                                        const vvp_object_t&key,
                                        unsigned kind)
{
      if (container)
            bind_assoc_element_ref_(formal, container->capture_element_ref(
		  key, assoc_ref_value_kind_(kind), size_));
}

void vvp_ref_signal_aa::bind_assoc_elem(vvp_net_t*formal,
                                        vvp_assoc_base*container,
                                        const vvp_vector4_t&key,
                                        unsigned kind)
{
      if (container)
            bind_assoc_element_ref_(formal, container->capture_element_ref(
		  key, assoc_ref_value_kind_(kind), size_));
}

void vvp_ref_signal_aa::bind_word(vvp_net_t*formal,
                                  struct __vpiArray*arr, unsigned index)
{
      vvp_context_t frame = vthread_get_wt_context();
      if (!frame) return;

      ref_aa_slot*slot =
            ref_aa_slot_from_raw(vvp_get_context_item(frame, context_idx_));
      if (!slot) {
            slot = new ref_aa_slot;
            vvp_set_context_item(frame, context_idx_, slot);
      }
      slot->clear();
      slot->kind = ref_aa_slot::REF_WORD;
      if (arr) {
            arr = arr->canonical_value_owner_();
            if (arr->automatic_storage) {
                  slot->caller_ctx =
                        vthread_get_ref_actual_context(arr->word_context_scope(), frame);
                  slot->caller_generation = vthread_context_generation(slot->caller_ctx);
                  if (!slot->caller_generation) {
                        fprintf(stderr, "runtime error: cannot bind fixed-array word ref:"
                                " no live caller activation.\n");
                        vpip_set_return_value(1);
                        schedule_finish(0);
                        return;
                  }
            }
            slot->arr = arr;
      }
      slot->index = index;
      slot->two_state = two_state_;
      attach_ref_word_event_relay_(slot, formal, frame);
}

  /* Inside-storage accessors (REF_PROP / REF_ELEM / REF_WORD). Queue
     element refs follow their element through structural index changes;
     removal or whole-container replacement detaches a private last-value
     cell. An initially out-of-range element reads the type default and
     drops writes. */
namespace {

static vvp_fun_signal_object* ref_prop_root_fun_(const ref_aa_slot*slot)
{
      if (!slot->prop_root) return 0;
      vvp_fun_signal_object*fun = vvp_fun_as_signal_object(slot->prop_root->fun);
      return fun ? fun : vvp_fil_as_signal_object(slot->prop_root->fil);
}

static vvp_cobject* ref_prop_receiver_(const ref_aa_slot*slot)
{
      if (vvp_fun_signal_object*fun = ref_prop_root_fun_(slot)) {
            ref_delegate_ hold(slot);
            return fun->get_object().peek<vvp_cobject>();
      }
      return slot->obj.peek<vvp_cobject>();
}

/* A bound fixed property slot is valid only when its canonical word is
   within the property's declared storage. Whole-property binds use word 0;
   an undefined or out-of-range selector is held as -1 and must not alias
   slot zero or reach the property storage assertions. */
static vvp_cobject* ref_prop_slot_receiver_(const ref_aa_slot*slot)
{
      vvp_cobject*c = ref_prop_receiver_(slot);
      if (!c || slot->index < 0)
            return 0;
      const class_type*defn = c->get_defn();
      if (!defn || slot->prop_id >= defn->property_count()
          || (uint64_t)slot->index
                 >= defn->property_array_size(slot->prop_id))
            return 0;
      return c;
}

  /* A write through the ref changed a member of the struct variable:
     deliver that variable's (same) object through its net so ordinary
     waiters on the variable see the mutation, as a direct member store
     does. */
static void ref_prop_notify_root_(const ref_aa_slot*slot)
{
      vvp_fun_signal_object*fun = ref_prop_root_fun_(slot);
      if (!fun) return;
      ref_delegate_ hold(slot);
      vvp_send_object(vvp_net_ptr_t(slot->prop_root, 0), fun->get_object(),
                      vthread_get_wt_context());
}

  /* The current container held by the bound variable, fetched per
     access through the container variable's own object functor. */
static void ref_elem_write_(const ref_aa_slot*slot,
                            const vvp_vector4_t&value, bool notify = true)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>())
            darray_cell->set_value(value, notify);
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->set_value(value, notify);
}

static void ref_elem_write_(const ref_aa_slot*slot, double value,
                            bool notify = true)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>())
            darray_cell->set_value(value, notify);
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->set_value(value, notify);
}

static void ref_elem_write_(const ref_aa_slot*slot,
                            const std::string&value, bool notify = true)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>())
            darray_cell->set_value(value, notify);
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->set_value(value, notify);
}

static void ref_elem_write_(const ref_aa_slot*slot,
                            const vvp_object_t&value, bool notify = true)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>())
            darray_cell->set_value(value, notify);
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->set_value(value, notify);
}

static void ref_elem_read_(const ref_aa_slot*slot, vvp_vector4_t&value)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>()) {
            if (darray_cell->is_valid())
                  darray_cell->get_value(value);
            else
                  value = vvp_vector4_t(value.size(),
                        slot->two_state ? BIT4_0 : BIT4_X);
      }
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->get_value(value);
      else
            value = vvp_vector4_t(value.size(),
                  slot->two_state ? BIT4_0 : BIT4_X);
}

static void ref_elem_read_(const ref_aa_slot*slot, double&value)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>())
            darray_cell->get_value(value);
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->get_value(value);
      else
            value = 0.0;
}

static void ref_elem_read_(const ref_aa_slot*slot, std::string&value)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>())
            darray_cell->get_value(value);
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->get_value(value);
      else
            value.clear();
}

static void ref_elem_read_(const ref_aa_slot*slot, vvp_object_t&value)
{
      if (vvp_darray_element_ref*darray_cell =
                slot->obj.peek<vvp_darray_element_ref>())
            darray_cell->get_value(value);
      else if (vvp_assoc_element_ref*assoc_cell =
                     slot->obj.peek<vvp_assoc_element_ref>())
            assoc_cell->get_value(value);
      else
            value = vvp_object_t();
}

static bool ref_inside_write_vec4_(ref_aa_slot*slot,
                                   const vvp_vector4_t&bit,
                                   bool notify_element = true)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  c->set_vec4(slot->prop_id, bit, (size_t)slot->index);
            ref_prop_notify_root_(slot);
            return true;
          case ref_aa_slot::REF_ELEM: {
            ref_elem_write_(slot, bit, notify_element);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  arr->set_word(slot->index, 0, bit);
            }
            return true;
          default:
            return false;
      }
}

static bool ref_inside_write_real_(ref_aa_slot*slot, double bit,
                                   bool notify_element = true)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  c->set_real(slot->prop_id, bit, (size_t)slot->index);
            ref_prop_notify_root_(slot);
            return true;
          case ref_aa_slot::REF_ELEM: {
            ref_elem_write_(slot, bit, notify_element);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  arr->set_word(slot->index, bit);
            }
            return true;
          default:
            return false;
      }
}

static bool ref_inside_write_string_(ref_aa_slot*slot,
                                     const std::string&bit,
                                     bool notify_element = true)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  c->set_string(slot->prop_id, bit, (size_t)slot->index);
            ref_prop_notify_root_(slot);
            return true;
          case ref_aa_slot::REF_ELEM: {
            ref_elem_write_(slot, bit, notify_element);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  arr->set_word(slot->index, bit);
            }
            return true;
          default:
            return false;
      }
}

static bool ref_inside_write_object_(ref_aa_slot*slot,
                                     const vvp_object_t&bit,
                                     bool notify_element = true)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  c->set_object(slot->prop_id, bit, (size_t)slot->index);
            ref_prop_notify_root_(slot);
            return true;
          case ref_aa_slot::REF_ELEM: {
            ref_elem_write_(slot, bit, notify_element);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  arr->set_word(slot->index, bit);
            }
            return true;
          default:
            return false;
      }
}

static bool ref_inside_read_vec4_(const ref_aa_slot*slot, unsigned wid,
                                  vvp_vector4_t&val)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  c->get_vec4(slot->prop_id, val, (size_t)slot->index);
            else
                  val = vvp_vector4_t(wid, BIT4_X);
            return true;
          case ref_aa_slot::REF_ELEM: {
            val = vvp_vector4_t(wid, slot->two_state ? BIT4_0 : BIT4_X);
            ref_elem_read_(slot, val);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  val = arr->get_word(slot->index);
            } else
                  val = vvp_vector4_t(wid, slot->two_state ? BIT4_0 : BIT4_X);
            return true;
          default:
            return false;
      }
}

static bool ref_inside_read_real_(const ref_aa_slot*slot, double&val)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  val = c->get_real(slot->prop_id, (size_t)slot->index);
            else
                  val = 0.0;
            return true;
          case ref_aa_slot::REF_ELEM: {
            val = 0.0;
            ref_elem_read_(slot, val);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  val = arr->get_word_r(slot->index);
            } else
                  val = 0.0;
            return true;
          default:
            return false;
      }
}

static bool ref_inside_read_string_(const ref_aa_slot*slot, std::string&val)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  val = c->get_string(slot->prop_id, (size_t)slot->index);
            else
                  val = "";
            return true;
          case ref_aa_slot::REF_ELEM: {
            val = "";
            ref_elem_read_(slot, val);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  val = arr->get_word_str(slot->index);
            } else
                  val.clear();
            return true;
          default:
            return false;
      }
}

static bool ref_inside_read_object_(const ref_aa_slot*slot, vvp_object_t&val)
{
      switch (slot->kind) {
          case ref_aa_slot::REF_PROP:
            if (vvp_cobject*c = ref_prop_slot_receiver_(slot))
                  c->get_object(slot->prop_id, val, (size_t)slot->index);
            else
                  val = vvp_object_t();
            return true;
          case ref_aa_slot::REF_ELEM: {
            val = vvp_object_t();
            ref_elem_read_(slot, val);
            return true;
          }
          case ref_aa_slot::REF_WORD:
            val = vvp_object_t();
            if (__vpiArray*arr = ref_word_array_(slot)) {
                  ref_delegate_ hold(slot);
                  arr->get_word_obj(slot->index, val);
            }
            return true;
          default:
            return false;
      }
}

/* A ref formal bound to a class property or unpacked-struct member
   (IEEE 1800-2023 13.5.2: an event control on the formal waits on that
   member). The member has no net, so the relay subscribes to touch() of
   the bound object, re-reads the member, and forwards only a change. */
class ref_prop_event_relay_s : public vvp_net_fun_t {
    public:
      enum kind_t { VEC4, REAL, STRING, OBJECT };

      ref_prop_event_relay_s(vvp_net_t*formal, vvp_context_t frame,
                             const ref_aa_slot*slot, kind_t kind,
                             unsigned wid)
      : formal_(formal), frame_(frame),
        generation_(vthread_context_generation(frame)), slot_(slot),
        kind_(kind), wid_(wid), real_(0.0)
      {
            read_(vec4_, real_, string_, object_);
      }

      static void* operator new(std::size_t size) { return ::operator new(size); }
      static void operator delete(void*ptr) { ::operator delete(ptr); }

      void send_current()
      {
            switch (kind_) {
                case VEC4:   formal_->send_vec4(vec4_, frame_); break;
                case REAL:   formal_->send_real(real_, frame_); break;
                case STRING: formal_->send_string(string_, frame_); break;
                case OBJECT: formal_->send_object(object_, frame_); break;
            }
      }

      void recv_object(vvp_net_ptr_t, vvp_object_t, vvp_context_t) override
      {
            if (!generation_
                || vthread_context_generation(frame_) != generation_)
                  return;
            vvp_vector4_t vec4;
            double real = 0.0;
            std::string str;
            vvp_object_t obj;
            read_(vec4, real, str, obj);
            switch (kind_) {
                case VEC4:   if (vec4.eeq(vec4_)) return; vec4_ = vec4; break;
                case REAL:   if (real == real_) return; real_ = real; break;
                case STRING: if (str == string_) return; string_ = str; break;
                case OBJECT: if (obj == object_) return; object_ = obj; break;
            }
            send_current();
      }

    private:
      void read_(vvp_vector4_t&vec4, double&real, std::string&str,
                 vvp_object_t&obj) const
      {
            switch (kind_) {
                case VEC4:   ref_inside_read_vec4_(slot_, wid_, vec4); break;
                case REAL:   ref_inside_read_real_(slot_, real); break;
                case STRING: ref_inside_read_string_(slot_, str); break;
                case OBJECT: ref_inside_read_object_(slot_, obj); break;
            }
      }

      vvp_net_t*formal_;
      vvp_context_t frame_;
      uint64_t generation_;
      const ref_aa_slot*slot_;
      kind_t kind_;
      unsigned wid_;
      vvp_vector4_t vec4_;
      double real_;
      std::string string_;
      vvp_object_t object_;
};

void attach_ref_prop_event_relay_(ref_aa_slot*slot, vvp_net_t*formal,
                                  vvp_context_t frame)
{
      if (!slot || slot->kind != ref_aa_slot::REF_PROP
          || !formal || formal->out_.nil())
            return;
      vvp_cobject*cobj = ref_prop_receiver_(slot);
      if (!cobj)
            return;

      const class_type*defn = cobj->get_defn();
      if (defn->is_struct_type() && !slot->prop_root) {
	    /* e.g. h.s.b: a whole assignment to h.s installs a new object
	       that this binding cannot follow. */
            unsupported_ref_event_binding_(formal,
                  "a member of a struct that is not a whole variable");
            return;
      }
      const std::string&type = defn->property_base_type(slot->prop_id);
      unsigned wid = defn->property_vec4_width(slot->prop_id);
      ref_prop_event_relay_s::kind_t kind = wid
            ? ref_prop_event_relay_s::VEC4
            : type == "r" ? ref_prop_event_relay_s::REAL
            : type == "S" ? ref_prop_event_relay_s::STRING
            : ref_prop_event_relay_s::OBJECT;

      void*storage = ::operator new(sizeof(vvp_net_t));
      vvp_net_t*relay = ::new (storage) vvp_net_t;
      ref_prop_event_relay_s*fun =
            new ref_prop_event_relay_s(formal, frame, slot, kind, wid);
      relay->fun = fun;
      if (slot->prop_root) {
	    /* Member stores, whole struct assignments and writes through
	       this ref all deliver the variable's object on its net. */
            slot->prop_root->link(vvp_net_ptr_t(relay, 0));
            slot->relay_source = slot->prop_root;
      } else {
            cobj->add_touch_relay(relay);
      }
      slot->relay = relay;
      fun->send_current();
}

}

const std::string&vvp_ref_signal_aa::get_string() const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (!slot) {
            string_cache_.clear();
            return string_cache_;
      }
      if (slot->kind != ref_aa_slot::REF_NET) {
            ref_inside_read_string_(slot, string_cache_);
            return string_cache_;
      }

      vvp_fun_signal_string*fun = 0;
      if (slot->target) {
            fun = vvp_fun_as_signal_string(slot->target->fun);
            if (!fun)
                  fun = vvp_fil_as_signal_string(slot->target->fil);
      }
      if (!fun) {
            string_cache_.clear();
            return string_cache_;
      }

      ref_delegate_ hold(slot);
      string_cache_ = fun->get_string();
      return string_cache_;
}

bool vvp_ref_signal_aa::read_binding(binding_t&out) const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (!slot) return false;
      if (slot->kind == ref_aa_slot::REF_NET && !slot->target) return false;

      out.kind = slot->kind;
      out.target = slot->target;
      out.caller_ctx = slot->caller_ctx;
      out.caller_generation = slot->caller_generation;
      out.obj = slot->obj;
      out.prop_id = slot->prop_id;
      out.index = slot->index;
      out.two_state = slot->two_state;
      out.arr = slot->arr;
      out.prop_root = slot->prop_root;
      return true;
}

vvp_object_t vvp_ref_signal_aa::capture_binding() const
{
	  binding_t binding;
	  if (!read_binding(binding) || binding.kind != ref_aa_slot::REF_NET)
	    return vvp_object_t();
	  return vvp_lvalue_ref::capture_net(binding.target, binding.caller_ctx,
					     vvp_lvalue_ref::VALUE_VEC4, size_);
}

void vvp_ref_signal_aa::write_binding(vvp_net_t*formal, vvp_context_t frame,
                                      const binding_t&in)
{
      if (!frame && !static_slot_) return;

	  ref_aa_slot*slot = static_slot_
		? ref_aa_slot_from_raw(static_slot_)
		: ref_aa_slot_from_raw(vvp_get_context_item(frame, context_idx_));
      if (!slot) {
            slot = new ref_aa_slot;
		if (static_slot_)
		      static_slot_ = slot;
		else
		      vvp_set_context_item(frame, context_idx_, slot);
      }
      slot->clear();
      slot->kind = static_cast<ref_aa_slot::kind_t>(in.kind);
      slot->target = in.target;
      slot->caller_ctx = in.caller_ctx;
      slot->caller_generation = in.caller_generation;
      slot->obj = in.obj;
      slot->prop_id = in.prop_id;
      slot->index = in.index;
      slot->two_state = in.two_state;
      slot->arr = in.arr;
      slot->prop_root = in.prop_root;
      if (slot->kind == ref_aa_slot::REF_NET)
            attach_ref_event_relay_(slot, formal, frame);
      else if (slot->kind == ref_aa_slot::REF_PROP)
            attach_ref_prop_event_relay_(slot, formal, frame);
      else if (slot->kind == ref_aa_slot::REF_WORD)
            attach_ref_word_event_relay_(slot, formal, frame);
      else
            unsupported_ref_event_binding_(formal, "an indirect actual");
}

void vvp_ref_signal_aa::release_binding(vvp_context_t frame)
{
      ref_aa_slot*slot =
            ref_aa_slot_from_raw(vvp_get_context_item(frame, context_idx_));
      if (slot) slot->clear();
}

vvp_net_t*vvp_ref_signal_aa::target() const
{
      ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      return slot ? slot->target : 0;
}


void vvp_ref_signal_aa::recv_vec4(vvp_net_ptr_t, const vvp_vector4_t&bit,
                                  vvp_context_t)
{
      ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (!slot) return;
      if (ref_inside_write_vec4_(slot, bit)) return;
      if (!slot->target) return;

      ref_delegate_ hold (slot);
      vvp_send_vec4(vvp_net_ptr_t(slot->target, 0), bit,
                    vthread_get_wt_context());
}

void vvp_ref_signal_aa::recv_vec4_pv(vvp_net_ptr_t, const vvp_vector4_t&bit,
                                     unsigned base, unsigned vwid, vvp_context_t)
{
      ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (!slot) return;
      if (slot->kind != ref_aa_slot::REF_NET) {
	      /* Part-write into inside-storage: read-modify-write. */
            vvp_vector4_t full;
            ref_inside_read_vec4_(slot, vwid, full);
            if (full.size() < vwid)
                  full.resize(vwid, BIT4_X);
            for (unsigned idx = 0; idx < bit.size()
                       && base + idx < full.size(); idx += 1)
                  full.set_bit(base + idx, bit.value(idx));
            ref_inside_write_vec4_(slot, full);
            return;
      }
      if (!slot->target) return;

      ref_delegate_ hold (slot);
      vvp_send_vec4_pv(vvp_net_ptr_t(slot->target, 0), bit, base, vwid,
                       vthread_get_wt_context());
}

void vvp_ref_signal_aa::recv_real(vvp_net_ptr_t, double bit, vvp_context_t)
{
      ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (!slot) return;
      if (ref_inside_write_real_(slot, bit)) return;
      if (!slot->target) return;

      ref_delegate_ hold (slot);
      vvp_send_real(vvp_net_ptr_t(slot->target, 0), bit,
                    vthread_get_wt_context());
}

void vvp_ref_signal_aa::recv_string(vvp_net_ptr_t, const std::string&bit,
                                    vvp_context_t)
{
      ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (!slot) return;
      if (ref_inside_write_string_(slot, bit)) return;
      if (!slot->target) return;

      ref_delegate_ hold (slot);
      vvp_send_string(vvp_net_ptr_t(slot->target, 0), bit,
                      vthread_get_wt_context());
}

void vvp_ref_signal_aa::recv_object(vvp_net_ptr_t, vvp_object_t bit,
                                    vvp_context_t)
{
      ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (!slot) return;
      if (ref_inside_write_object_(slot, bit)) return;
      if (!slot->target) return;

      ref_delegate_ hold (slot);
      vvp_send_object(vvp_net_ptr_t(slot->target, 0), bit,
                      vthread_get_wt_context());
}

  /* Reads. An unbound formal cannot answer, so it reports the width it
     was declared with and an all-x value -- the same thing an
     unallocated automatic reports. */
static vvp_signal_value* ref_read_target_(const ref_aa_slot*slot)
{
      if (!slot || !slot->target) return 0;
      return vvp_fil_signal_value(slot->target->fil);
}

unsigned vvp_ref_signal_aa::value_size() const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET)
            return size_;
      vvp_signal_value*sig = ref_read_target_(slot);
      if (!sig) return size_;

      ref_delegate_ hold (slot);
      return sig->value_size();
}

vvp_bit4_t vvp_ref_signal_aa::value(unsigned idx) const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET) {
            vvp_vector4_t tmp;
            ref_inside_read_vec4_(slot, size_, tmp);
            return idx < tmp.size() ? tmp.value(idx) : BIT4_X;
      }
      vvp_signal_value*sig = ref_read_target_(slot);
      if (!sig) return BIT4_X;

      ref_delegate_ hold (slot);
      return sig->value(idx);
}

vvp_scalar_t vvp_ref_signal_aa::scalar_value(unsigned idx) const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET) {
            vvp_vector4_t tmp;
            ref_inside_read_vec4_(slot, size_, tmp);
            return vvp_scalar_t(idx < tmp.size() ? tmp.value(idx) : BIT4_X,
                                6, 6);
      }
      vvp_signal_value*sig = ref_read_target_(slot);
      if (!sig) return vvp_scalar_t();

      ref_delegate_ hold (slot);
      return sig->scalar_value(idx);
}

void vvp_ref_signal_aa::vec4_value(vvp_vector4_t&val) const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET) {
            ref_inside_read_vec4_(slot, size_, val);
            return;
      }
      vvp_signal_value*sig = ref_read_target_(slot);
      if (!sig) {
            val = vvp_vector4_t(size_, BIT4_X);
            return;
      }

      ref_delegate_ hold (slot);
      sig->vec4_value(val);
}

double vvp_ref_signal_aa::real_value() const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET) {
            double val = 0.0;
            ref_inside_read_real_(slot, val);
            return val;
      }
      vvp_signal_value*sig = ref_read_target_(slot);
      if (!sig) return 0.0;

      ref_delegate_ hold (slot);
      return sig->real_value();
}

void vvp_ref_signal_aa::get_signal_value(struct t_vpi_value*vp)
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET) {
	      /* Serve the common query formats from the current value.
	         (%load/str and %vpi string reads use vpiStringVal /
	         vpiObjTypeVal on string formals.) */
            vvp_vector4_t tmp;
            switch (vp->format) {
                case vpiRealVal: {
                  double rval = 0.0;
                  ref_inside_read_real_(slot, rval);
                  vp->value.real = rval;
                  return;
                }
                case vpiStringVal:
                case vpiObjTypeVal: {
                  static std::string buf;
                  ref_inside_read_string_(slot, buf);
                  vp->format = vpiStringVal;
                  vp->value.str = const_cast<char*>(buf.c_str());
                  return;
                }
                default:
                  ref_inside_read_vec4_(slot, size_, tmp);
                  vpip_vec4_get_value(tmp, size_, false, vp);
                  return;
            }
      }
      vvp_signal_value*sig = ref_read_target_(slot);
      if (!sig) return;

      ref_delegate_ hold (slot);
      sig->get_signal_value(vp);
}

  /* Object reads/writes, for a class-handle formal. Unlike the
     vvp_signal_value case above, the bound target's object functor is
     not reliably reachable through fil alone: a static (non-automatic)
     class-handle variable's fun and fil are NOT the same object (fil is
     nil there -- see compile_var_cobject in words.cc), so check fun
     first and fall back to fil, matching every other object opcode in
     vthread.cc (e.g. signal_object_fun_). */
static vvp_fun_signal_object* ref_read_target_object_(const ref_aa_slot*slot)
{
      if (!slot || !slot->target) return 0;
      vvp_fun_signal_object*fun =
            vvp_fun_as_signal_object(slot->target->fun);
      if (!fun)
            fun = vvp_fil_as_signal_object(slot->target->fil);
      return fun;
}

vvp_object_t vvp_ref_signal_aa::get_object() const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET) {
            vvp_object_t val;
            ref_inside_read_object_(slot, val);
            return val;
      }
      vvp_fun_signal_object*obj = ref_read_target_object_(slot);
      if (!obj) return vvp_object_t();

      ref_delegate_ hold (slot);
      return obj->get_object();
}

vvp_object_t vvp_ref_signal_aa::peek_object() const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      if (slot && slot->kind != ref_aa_slot::REF_NET) {
            vvp_object_t val;
            ref_inside_read_object_(slot, val);
            return val;
      }
      vvp_fun_signal_object*obj = ref_read_target_object_(slot);
      if (!obj) return vvp_object_t();

      ref_delegate_ hold (slot);
      return obj->peek_object();
}

vvp_net_t* vvp_ref_signal_aa::get_root_net() const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      vvp_fun_signal_object*obj = ref_read_target_object_(slot);
      if (!obj) return 0;

      ref_delegate_ hold (slot);
      return obj->get_root_net();
}

vvp_object_t vvp_ref_signal_aa::get_root_object() const
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      vvp_fun_signal_object*obj = ref_read_target_object_(slot);
      if (!obj) return vvp_object_t();

      ref_delegate_ hold (slot);
      return obj->get_root_object();
}

void vvp_ref_signal_aa::set_root_provenance(vvp_net_t*root_net,
                                            const vvp_object_t&root_obj,
                                            vvp_context_t)
{
      const ref_aa_slot*slot = ref_slot_(context_idx_, context_scope_, static_slot_);
      vvp_fun_signal_object*obj = ref_read_target_object_(slot);
      if (!obj) return;

      ref_delegate_ hold (slot);
      obj->set_root_provenance(root_net, root_obj, vthread_get_wt_context());
}

/*
 * Captured mailbox ref-output targets. See vvp_net_sig.h. The inside-storage
 * cases deliberately reuse the ref-formal accessors above: both mechanisms
 * name the same four physical storage forms and therefore must agree on
 * default values, stable queue-element cells, and fixed-array addressing.
 */
vvp_lvalue_ref::vvp_lvalue_ref(storage_kind_t storage, value_kind_t value,
                               unsigned width)
: storage_kind_(storage), value_kind_(value), width_(width),
  part_select_(false), part_valid_(true), part_base_(0), part_width_(0), net_(0),
  context_(0), property_(0), index_(0), array_(0)
{
}

vvp_lvalue_ref::~vvp_lvalue_ref()
{
}

vvp_object_t vvp_lvalue_ref::capture_net(vvp_net_t*net,
                                          vvp_context_t context,
                                          value_kind_t kind, unsigned width)
{
      vvp_lvalue_ref*ref = new vvp_lvalue_ref(STORAGE_NET, kind, width);
      ref->net_ = net;
      ref->context_ = context;
      return vvp_object_t(ref);
}

vvp_object_t vvp_lvalue_ref::capture_property(
      const vvp_object_t&receiver, unsigned property, int64_t index,
      value_kind_t kind, unsigned width)
{
      vvp_lvalue_ref*ref = new vvp_lvalue_ref(STORAGE_PROPERTY, kind, width);
      ref->object_ = receiver;
      ref->property_ = property;
      ref->index_ = index;
      return vvp_object_t(ref);
}

vvp_object_t vvp_lvalue_ref::capture_element(
      const vvp_object_t&container, int64_t index, value_kind_t kind,
      unsigned width)
{
      vvp_lvalue_ref*ref = new vvp_lvalue_ref(STORAGE_ELEMENT, kind, width);
      ref->index_ = index;
      if (index >= 0) {
            if (vvp_darray*array = container.peek<vvp_darray>()) {
                  ref->object_ = array->capture_element_ref((size_t)index,
                                                            width);
                  const vvp_container_layout_t&layout =
                        array->declared_container_layout();
                  if (layout)
                        ref->object_layout_ = layout->element;
            }
      }
      return vvp_object_t(ref);
}

static vvp_assoc_element_ref::kind_t captured_assoc_kind_(
      vvp_lvalue_ref::value_kind_t kind)
{
      switch (kind) {
          case vvp_lvalue_ref::VALUE_REAL:
            return vvp_assoc_element_ref::ELEM_REAL;
          case vvp_lvalue_ref::VALUE_STRING:
            return vvp_assoc_element_ref::ELEM_STRING;
          case vvp_lvalue_ref::VALUE_OBJECT:
            return vvp_assoc_element_ref::ELEM_OBJECT;
          case vvp_lvalue_ref::VALUE_VEC4:
          default:
            return vvp_assoc_element_ref::ELEM_VEC4;
      }
}

vvp_object_t vvp_lvalue_ref::capture_assoc_element(
      const vvp_object_t&container, const std::string&key,
      value_kind_t kind, unsigned width)
{
      vvp_lvalue_ref*ref = new vvp_lvalue_ref(STORAGE_ELEMENT, kind, width);
      if (vvp_assoc_base*assoc = container.peek<vvp_assoc_base>()) {
            ref->object_ = assoc->capture_element_ref(
                  key, captured_assoc_kind_(kind), width);
            const vvp_container_layout_t&layout =
                  assoc->declared_container_layout();
            if (layout) ref->object_layout_ = layout->element;
      }
      return vvp_object_t(ref);
}

vvp_object_t vvp_lvalue_ref::capture_assoc_element(
      const vvp_object_t&container, const vvp_object_t&key,
      value_kind_t kind, unsigned width)
{
      vvp_lvalue_ref*ref = new vvp_lvalue_ref(STORAGE_ELEMENT, kind, width);
      if (vvp_assoc_base*assoc = container.peek<vvp_assoc_base>()) {
            ref->object_ = assoc->capture_element_ref(
                  key, captured_assoc_kind_(kind), width);
            const vvp_container_layout_t&layout =
                  assoc->declared_container_layout();
            if (layout) ref->object_layout_ = layout->element;
      }
      return vvp_object_t(ref);
}

vvp_object_t vvp_lvalue_ref::capture_assoc_element(
      const vvp_object_t&container, const vvp_vector4_t&key,
      value_kind_t kind, unsigned width)
{
      vvp_lvalue_ref*ref = new vvp_lvalue_ref(STORAGE_ELEMENT, kind, width);
      if (vvp_assoc_base*assoc = container.peek<vvp_assoc_base>()) {
            ref->object_ = assoc->capture_element_ref(
                  key, captured_assoc_kind_(kind), width);
            const vvp_container_layout_t&layout =
                  assoc->declared_container_layout();
            if (layout) ref->object_layout_ = layout->element;
      }
      return vvp_object_t(ref);
}

vvp_object_t vvp_lvalue_ref::capture_word(struct __vpiArray*array,
                                           int64_t index,
                                           value_kind_t kind,
                                           unsigned width)
{
      vvp_lvalue_ref*ref = new vvp_lvalue_ref(STORAGE_WORD, kind, width);
      ref->array_ = array;
      ref->index_ = index;
      return vvp_object_t(ref);
}

void vvp_lvalue_ref::shallow_copy(const vvp_object*that)
{
      const vvp_lvalue_ref*src = dynamic_cast<const vvp_lvalue_ref*>(that);
      if (!src) return;
      storage_kind_ = src->storage_kind_;
      value_kind_ = src->value_kind_;
      width_ = src->width_;
      part_select_ = src->part_select_;
      part_valid_ = src->part_valid_;
      part_base_ = src->part_base_;
      part_width_ = src->part_width_;
      net_ = src->net_;
      context_ = src->context_;
      object_ = src->object_;
      object_layout_ = src->object_layout_;
      property_ = src->property_;
      index_ = src->index_;
      array_ = src->array_;
}

vvp_object*vvp_lvalue_ref::duplicate(void) const
{
      vvp_lvalue_ref*copy = new vvp_lvalue_ref(storage_kind_, value_kind_,
                                               width_);
      copy->shallow_copy(this);
      return copy;
}

void vvp_lvalue_ref::set_part(int64_t base, bool valid, unsigned width)
{
      part_select_ = true;
      part_valid_ = valid;
      part_base_ = base;
      part_width_ = width;
}

vvp_object_t vvp_lvalue_ref::mutation_receiver() const
{
      if (storage_kind_ != STORAGE_ELEMENT) return vvp_object_t();
      if (vvp_darray_element_ref*cell =
                object_.peek<vvp_darray_element_ref>())
            return cell->attached_owner();
      if (vvp_assoc_element_ref*cell =
                object_.peek<vvp_assoc_element_ref>())
            return cell->attached_owner();
      return vvp_object_t();
}

static void captured_ref_slot_(ref_aa_slot&slot,
                               const vvp_lvalue_ref*ref,
                               const vvp_object_t&object,
                               unsigned property, int64_t index,
                               struct __vpiArray*array)
{
      (void)ref;
      slot.clear();
      slot.obj = object;
      slot.prop_id = property;
      slot.index = index;
      slot.arr = array;
}

bool vvp_lvalue_ref::read_vec4_(vvp_vector4_t&value) const
{
      if (storage_kind_ == STORAGE_NET) {
            ref_aa_slot slot;
            slot.target = net_;
            slot.caller_ctx = context_;
            vvp_signal_value*sig = ref_read_target_(&slot);
            if (!sig) return false;
            ref_delegate_ hold(&slot);
            sig->vec4_value(value);
            return true;
      }

      ref_aa_slot slot;
      captured_ref_slot_(slot, this, object_, property_, index_, array_);
      switch (storage_kind_) {
          case STORAGE_PROPERTY: slot.kind = ref_aa_slot::REF_PROP; break;
          case STORAGE_ELEMENT:  slot.kind = ref_aa_slot::REF_ELEM; break;
          case STORAGE_WORD:     slot.kind = ref_aa_slot::REF_WORD; break;
          default: return false;
      }
      return ref_inside_read_vec4_(&slot, width_, value);
}

void vvp_lvalue_ref::write_vec4_(const vvp_vector4_t&value)
{
      if (storage_kind_ == STORAGE_NET) {
            if (!net_) return;
            ref_aa_slot slot;
            slot.target = net_;
            slot.caller_ctx = context_;
            ref_delegate_ hold(&slot);
            vvp_send_vec4(vvp_net_ptr_t(net_, 0), value,
                          vthread_get_wt_context());
            return;
      }

      ref_aa_slot slot;
      captured_ref_slot_(slot, this, object_, property_, index_, array_);
      switch (storage_kind_) {
          case STORAGE_PROPERTY: slot.kind = ref_aa_slot::REF_PROP; break;
          case STORAGE_ELEMENT:  slot.kind = ref_aa_slot::REF_ELEM; break;
          case STORAGE_WORD:     slot.kind = ref_aa_slot::REF_WORD; break;
          default: return;
      }
      ref_inside_write_vec4_(&slot, value, false);
}

void vvp_lvalue_ref::store_vec4(const vvp_vector4_t&value)
{
      if (value_kind_ != VALUE_VEC4) return;

      if (part_select_) {
            if (!part_valid_) return;
            vvp_vector4_t whole;
            if (!read_vec4_(whole)) return;
            if (whole.size() != width_) {
                  vvp_vector4_t resized(width_, BIT4_X);
                  unsigned copy = whole.size() < width_ ? whole.size() : width_;
                  for (unsigned idx = 0; idx < copy; idx += 1)
                        resized.set_bit(idx, whole.value(idx));
                  whole = resized;
            }
            for (unsigned idx = 0; idx < value.size(); idx += 1) {
                  int64_t dst = part_base_ + (int64_t)idx;
                  if (dst >= 0 && (uint64_t)dst < width_)
                        whole.set_bit((unsigned)dst, value.value(idx));
            }
            write_vec4_(whole);
            return;
      }

      vvp_vector4_t whole(width_, BIT4_0);
      unsigned copy = value.size() < width_ ? value.size() : width_;
      for (unsigned idx = 0; idx < copy; idx += 1)
            whole.set_bit(idx, value.value(idx));
      write_vec4_(whole);
}

void vvp_lvalue_ref::store_real(double value)
{
      if (value_kind_ != VALUE_REAL || part_select_) return;
      if (storage_kind_ == STORAGE_NET) {
            if (!net_) return;
            ref_aa_slot slot;
            slot.target = net_;
            slot.caller_ctx = context_;
            ref_delegate_ hold(&slot);
            vvp_send_real(vvp_net_ptr_t(net_, 0), value,
                          vthread_get_wt_context());
            return;
      }
      ref_aa_slot slot;
      captured_ref_slot_(slot, this, object_, property_, index_, array_);
      slot.kind = storage_kind_ == STORAGE_PROPERTY ? ref_aa_slot::REF_PROP
                : storage_kind_ == STORAGE_ELEMENT ? ref_aa_slot::REF_ELEM
                                                   : ref_aa_slot::REF_WORD;
      ref_inside_write_real_(&slot, value, false);
}

void vvp_lvalue_ref::store_string(const std::string&value)
{
      if (value_kind_ != VALUE_STRING || part_select_) return;
      if (storage_kind_ == STORAGE_NET) {
            if (!net_) return;
            ref_aa_slot slot;
            slot.target = net_;
            slot.caller_ctx = context_;
            ref_delegate_ hold(&slot);
            vvp_send_string(vvp_net_ptr_t(net_, 0), value,
                            vthread_get_wt_context());
            return;
      }
      ref_aa_slot slot;
      captured_ref_slot_(slot, this, object_, property_, index_, array_);
      slot.kind = storage_kind_ == STORAGE_PROPERTY ? ref_aa_slot::REF_PROP
                : storage_kind_ == STORAGE_ELEMENT ? ref_aa_slot::REF_ELEM
                                                   : ref_aa_slot::REF_WORD;
      ref_inside_write_string_(&slot, value, false);
}

void vvp_lvalue_ref::store_object(const vvp_object_t&value)
{
      if (value_kind_ != VALUE_OBJECT || part_select_) return;
      vvp_object_t stored = value.value_copy_element();
      if (vvp_object*object = stored.peek<vvp_object>())
            if (object_layout_)
                  object->set_declared_container_layout(object_layout_);

      if (storage_kind_ == STORAGE_NET) {
            if (!net_) return;
            ref_aa_slot slot;
            slot.target = net_;
            slot.caller_ctx = context_;
            ref_delegate_ hold(&slot);
            vvp_send_object(vvp_net_ptr_t(net_, 0), stored,
                            vthread_get_wt_context());
            return;
      }
      ref_aa_slot slot;
      captured_ref_slot_(slot, this, object_, property_, index_, array_);
      slot.kind = storage_kind_ == STORAGE_PROPERTY ? ref_aa_slot::REF_PROP
                : storage_kind_ == STORAGE_ELEMENT ? ref_aa_slot::REF_ELEM
                                                   : ref_aa_slot::REF_WORD;
      ref_inside_write_object_(&slot, stored, false);
}

/*
 * Testing for equality, we want a bitwise test instead of an
 * arithmetic test because we want to treat for example -0 different
 * from +0.
 */
bool bits_equal(double a, double b)
{
      return memcmp(&a, &b, sizeof a) == 0;
}

vvp_fun_signal_real_sa::vvp_fun_signal_real_sa(bool binary32)
{
      bits_ = 0.0;
      f32_ = binary32;
}

double vvp_fun_signal_real_sa::real_unfiltered_value() const
{
      return bits_;
}

void vvp_fun_signal_real_sa::recv_real(vvp_net_ptr_t ptr, double bit,
                                       vvp_context_t)
{
	/* IEEE 1800 §6.12: a shortreal variable receives binary32
	   values. Round before the compare/store/notify so two writes
	   that round to the same float are one value change. */
      if (f32_)
	    bit = vvp_round_real_binary32(bit);

      switch (ptr.port()) {
	  case 0:
	    if (!continuous_assign_active_) {
                  if (needs_init_ || !bits_equal(bits_, bit)) {
			bits_ = bit;
			needs_init_ = false;
			ptr.ptr()->send_real(bit, 0);
		  }
	    }
	    break;

	  case 1: // Continuous assign value
	    continuous_assign_active_ = true;
	    bits_ = bit;
	    ptr.ptr()->send_real(bit, 0);
	    break;

	  default:
	    fprintf(stderr, "Unsupported port type %u.\n", ptr.port());
	    assert(0);
	    break;
      }
}

vvp_fun_signal_real_aa::vvp_fun_signal_real_aa(bool binary32)
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
      f32_ = binary32;
}

vvp_fun_signal_real_aa::~vvp_fun_signal_real_aa()
{
      assert(0);
}

void vvp_fun_signal_real_aa::alloc_instance(vvp_context_t context)
{
      double*bits = new double;
      vvp_set_context_item(context, context_idx_, bits);

      *bits = 0.0;
}

void vvp_fun_signal_real_aa::reset_instance(vvp_context_t context)
{
      double*bits = static_cast<double*>
            (vvp_get_context_item(context, context_idx_));
      if (!bits) {
            bits = new double;
            vvp_set_context_item(context, context_idx_, bits);
      }

      *bits = 0.0;
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_signal_real_aa::free_instance(vvp_context_t context)
{
      double*bits = static_cast<double*>
            (vvp_get_context_item(context, context_idx_));
      delete bits;
}
#endif

double vvp_fun_signal_real_aa::real_unfiltered_value() const
{
      const double*bits = static_cast<double*>
            (vthread_get_rd_context_item_scoped(context_idx_, context_scope_));
      if (!bits) return 0.0;

      return *bits;
}

double vvp_fun_signal_real_aa::real_value() const
{
      return real_unfiltered_value();
}

void vvp_fun_signal_real_aa::recv_real(vvp_net_ptr_t ptr, double bit,
                                       vvp_context_t context)
{
      assert(ptr.port() == 0);
      context = recover_automatic_recv_context_(context, context_scope_, "recv-real-aa");
      if (!context)
            return;

	/* IEEE 1800 §6.12: an automatic shortreal formal receives
	   binary32 values; round before the compare/store/notify. */
      if (f32_)
	    bit = vvp_round_real_binary32(bit);

      double*bits = static_cast<double*>
            (vvp_get_context_item(context, context_idx_));
      if (!bits) {
            bits = new double;
            *bits = 0.0;
            vvp_set_context_item(context, context_idx_, bits);
      }

      if (!bits_equal(*bits,bit)) {
            *bits = bit;
            ptr.ptr()->send_real(bit, context);
      }
}

unsigned vvp_fun_signal_real_aa::value_size() const
{
      assert(0);
      return 1;
}

vvp_bit4_t vvp_fun_signal_real_aa::value(unsigned) const
{
      assert(0);
      return BIT4_X;
}

vvp_scalar_t vvp_fun_signal_real_aa::scalar_value(unsigned) const
{
      assert(0);
      return vvp_scalar_t();
}

void vvp_fun_signal_real_aa::vec4_value(vvp_vector4_t&) const
{
      assert(0);
}

void* vvp_fun_signal_real_aa::operator new(std::size_t size)
{
      return vvp_net_fun_t::heap_.alloc(size);
}

void vvp_fun_signal_real_aa::operator delete(void*)
{
      assert(0);
}


vvp_fun_signal_string_sa::vvp_fun_signal_string_sa()
{
}

void vvp_fun_signal_string_sa::recv_string(vvp_net_ptr_t ptr, const std::string&bit,
					   vvp_context_t)
{
      assert(ptr.port() == 0);

      if (needs_init_ || value_ != bit) {
	    value_ = bit;
	    needs_init_ = false;

	    ptr.ptr()->send_string(bit, 0);
	    { event_callback_boundary_s callback_boundary; run_sv_vpi_callbacks(); }
      }
}

const string& vvp_fun_signal_string_sa::get_string() const
{
      return value_;
}

vvp_fun_signal_string_aa::vvp_fun_signal_string_aa()
{
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
}

vvp_fun_signal_string_aa::~vvp_fun_signal_string_aa()
{
      assert(0);
}

namespace {
struct vvp_string_slot_s {
      static const uint64_t kMagic = UINT64_C(0x5656505354524e47); // "VVPSTRNG"
      uint64_t magic;
      std::string value;
      vvp_string_slot_s() : magic(kMagic), value() { }
};

static inline bool slot_ptr_poisoned_(const void*ptr)
{
      uintptr_t u = reinterpret_cast<uintptr_t>(ptr);
      if (u == 0 || u < 4096)
            return u != 0;
      if (u == UINT64_C(0xbebebebebebebebe)
          || u == UINT64_C(0xcdcdcdcdcdcdcdcd)
          || u == UINT64_C(0xfefefefefefefefe)
          || u == UINT64_C(0xdddddddddddddddd))
            return true;
      return false;
}
}

void vvp_fun_signal_string_aa::alloc_instance(vvp_context_t context)
{
      vvp_string_slot_s*slot = new vvp_string_slot_s;
      vvp_set_context_item(context, context_idx_, slot);
      slot->value = "";
}

void vvp_fun_signal_string_aa::reset_instance(vvp_context_t context)
{
      void*raw = vvp_get_context_item(context, context_idx_);
      vvp_string_slot_s*slot = static_cast<vvp_string_slot_s*>(raw);
      if (!slot || slot_ptr_poisoned_(slot) || slot->magic != vvp_string_slot_s::kMagic) {
            slot = new vvp_string_slot_s;
            vvp_set_context_item(context, context_idx_, slot);
      }
      slot->value = "";
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_signal_string_aa::free_instance(vvp_context_t context)
{
      vvp_string_slot_s*slot = static_cast<vvp_string_slot_s*>
            (vvp_get_context_item(context, context_idx_));
      if (slot && !slot_ptr_poisoned_(slot) && slot->magic == vvp_string_slot_s::kMagic)
            delete slot;
}
#endif

void vvp_fun_signal_string_aa::recv_string(vvp_net_ptr_t ptr, const std::string&bit, vvp_context_t context)
{
      assert(ptr.port() == 0);
      context = recover_automatic_recv_context_(context, context_scope_, "recv-string-aa");
      if (!context)
            return;

      void*raw = vvp_get_context_item(context, context_idx_);
      vvp_string_slot_s*slot = static_cast<vvp_string_slot_s*>(raw);
      if (!slot || slot_ptr_poisoned_(slot) || slot->magic != vvp_string_slot_s::kMagic) {
            slot = new vvp_string_slot_s;
            slot->value = "";
            vvp_set_context_item(context, context_idx_, slot);
      }

      if (slot->value != bit) {
	    slot->value = bit;
	    ptr.ptr()->send_string(bit, context);
      }
}

unsigned vvp_fun_signal_string_aa::value_size() const
{
      return 1;
}

vvp_bit4_t vvp_fun_signal_string_aa::value(unsigned) const
{
      return BIT4_X;
}

vvp_scalar_t vvp_fun_signal_string_aa::scalar_value(unsigned) const
{
      return vvp_scalar_t();
}

void vvp_fun_signal_string_aa::vec4_value(vvp_vector4_t&val) const
{
      val = vvp_vector4_t(1, BIT4_X);
}

double vvp_fun_signal_string_aa::real_value() const
{
      return 0.0;
}

const std::string& vvp_fun_signal_string_aa::get_string() const
{
      const char*scope_name = 0;
      bool trace_this = false;
      if (load_str_trace_configured_()) {
            scope_name = context_scope_
                  ? vpi_get_str(vpiFullName, context_scope_) : 0;
            trace_this = load_str_trace_scope_match_(scope_name);
      }
      const void*raw = vthread_get_rd_context_item_scoped(context_idx_, context_scope_);
      const vvp_string_slot_s*slot = static_cast<const vvp_string_slot_s*>(raw);
      if (!slot || slot_ptr_poisoned_(slot) || slot->magic != vvp_string_slot_s::kMagic) {
            if (trace_this) {
                  __vpiScope*cur_scope = vpip_peek_current_scope();
                  const char*cur_name = cur_scope ? vpi_get_str(vpiFullName, cur_scope) : 0;
                  fprintf(stderr,
                          "trace load_str-invalid target=%s current=%s rd=%p wt=%p raw=%p\n",
                          scope_name ? scope_name : "<unknown>",
                          cur_name ? cur_name : "<unknown>",
                          vthread_get_rd_context(), vthread_get_wt_context(), raw);
            }
            static const std::string empty;
            return empty;
      }

      if (trace_this) {
            __vpiScope*cur_scope = vpip_peek_current_scope();
            const char*cur_name = cur_scope ? vpi_get_str(vpiFullName, cur_scope) : 0;
            fprintf(stderr,
                    "trace load_str-ok target=%s current=%s rd=%p wt=%p raw=%p len=%zu text=\"%.*s\"\n",
                    scope_name ? scope_name : "<unknown>",
                    cur_name ? cur_name : "<unknown>",
                    vthread_get_rd_context(), vthread_get_wt_context(), raw,
                    slot->value.size(),
                    (int)(slot->value.size() < 80 ? slot->value.size() : 80),
                    slot->value.c_str());
      }
      return slot->value;
}

void* vvp_fun_signal_string_aa::operator new(std::size_t size)
{
      return vvp_net_fun_t::heap_.alloc(size);
}

void vvp_fun_signal_string_aa::operator delete(void*)
{
      assert(0);
}

  /* OBJECT signals */

namespace {
struct signal_object_aa_slot {
      static const unsigned MAGIC = 0x5349474fu; // "SIGO"
      unsigned magic;
      vvp_object_t value;
      uint64_t epoch;
      vvp_net_t* root_net;
      vvp_object_t root_obj;

      signal_object_aa_slot() : magic(MAGIC), value(), epoch(0), root_net(0), root_obj()
      {
      }
};

static signal_object_aa_slot* signal_object_aa_slot_from_raw(void*raw)
{
      signal_object_aa_slot*slot = static_cast<signal_object_aa_slot*>(raw);
      if (!slot || slot_ptr_poisoned_(slot) || slot->magic != signal_object_aa_slot::MAGIC)
            return 0;
      return slot;
}

static signal_object_aa_slot* signal_object_aa_get_or_make_slot(vvp_context_t context,
                                                                 unsigned context_idx)
{
      // Phase 61d: bypass the malloc_usable_size bounds check.  This is
      // called per recv_object (per signal-alias notification); under heavy
      // alias activity the bounds check shows up as malloc_usable_size in
      // SIGUSR1 sample backtraces.  context_idx_ is set at compile time by
      // the elaboration pass and is guaranteed to fit any allocated context
      // for the matching scope; the bounds check is purely defensive.
      if (!context)
            return 0;
      signal_object_aa_slot*slot =
            signal_object_aa_slot_from_raw((vvp_context_item_t)context[context_idx]);
      if (!slot) {
            slot = new signal_object_aa_slot;
            context[context_idx] = slot;
      }
      return slot;
}
}

vvp_fun_signal_object_sa::vvp_fun_signal_object_sa(unsigned size)
: vvp_fun_signal_object(size)
{
      init_defn_ = 0;
      value_epoch_ = 0;
      root_net_ = 0;
      attached_net_ = 0;
}

#ifdef CHECK_WITH_VALGRIND
void vvp_fun_signal_object_aa::free_instance(vvp_context_t context)
{
      signal_object_aa_slot*slot =
            signal_object_aa_slot_from_raw(vvp_get_context_item(context, context_idx_));
      if (slot && attached_net_ && !slot->value.test_nil())
            slot->value.unregister_signal_alias(attached_net_, context);
      delete slot;
}
#endif

extern void vvp_prop_force_reapply(vvp_net_t*net);

bool vvp_fun_signal_object_sa::is_class_handle() const
{
      return declared_type() && !declared_type()->is_struct_type();
}

void vvp_fun_signal_object_sa::force_object(vvp_net_t*net,
					    const vvp_object_t&val)
{
      if (is_class_handle()) {
	    root_net_ = net;
	    root_obj_ = val;
      } else if (!forced_) {
	    driven_ = value_;
      }
      forced_ = true;
      store_object(net, val);
}

void vvp_fun_signal_object_sa::release_object(vvp_net_t*net)
{
      if (!forced_) return;
      forced_ = false;
      if (is_class_handle()) return;
      vvp_object_t driven = driven_;
      driven_ = vvp_object_t();
      store_object(net, driven);
}

void vvp_fun_signal_object_sa::recv_object(vvp_net_ptr_t ptr, vvp_object_t bit,
					   vvp_context_t)
{
      assert(ptr.port() == 0);
      if (forced_) {
	    if (!is_class_handle()) {
		  driven_ = bit;
		  return;
	    }
	      // Allow mutation notifications for the object the variable holds.
	    if (bit != value_) return;
      }
      store_object(ptr.ptr(), bit);
}

void vvp_fun_signal_object_sa::store_object(vvp_net_t*net, vvp_object_t bit)
{
      attached_net_ = net;
      vvp_object_t no_root;
      if (vthread_vif_overlay_put_object(
            attached_net_, bit, attached_net_, no_root))
            return;
      if (needs_init_ || value_ != bit)
	    bit = prepare_received_container_object(bit, value_);
      uint64_t bit_epoch = bit.mutation_epoch();
      bool handle_changed = needs_init_ || value_ != bit;

      if (handle_changed || value_epoch_ != bit_epoch) {
	    snapshot_object_preponed(value_);
            if (handle_changed && attached_net_ && !value_.test_nil())
                  value_.unregister_signal_alias(attached_net_, 0);
            if (handle_changed)
                  toggle_detach_(value_);
	    value_ = bit;
	    value_epoch_ = bit_epoch;
            if (handle_changed && attached_net_ && !value_.test_nil())
                  value_.register_signal_alias(attached_net_, 0);
	    needs_init_ = false;
	      // A forced member of an unpacked struct variable belongs to
	      // the variable: carry it onto the newly stored object.
	    if (handle_changed && attached_net_)
		  vvp_prop_force_reapply(attached_net_);
            if (handle_changed)
                  toggle_attach_(value_);

	    net->send_object(bit, 0);
	    { event_callback_boundary_s callback_boundary; run_sv_vpi_callbacks(); }
      }
}

vvp_object_t vvp_fun_signal_object_sa::get_object() const
{
      vvp_object_t staged;
      vvp_object_t staged_root;
      vvp_net_t*staged_root_net = 0;
      if (attached_net_ && vthread_vif_overlay_get_object(
            attached_net_, staged, staged_root_net, staged_root)) {
	    if (staged.test_nil()
	        && (init_defn_ || default_object_kind() != INIT_OBJ_NONE)) {
	          staged = init_defn_
	                 ? vvp_object_t(new vvp_cobject(init_defn_))
	                 : make_default_object();
	          if (staged_root.test_nil())
	                staged_root = staged;
	          if (!staged_root_net)
	                staged_root_net = attached_net_;
	          vthread_vif_overlay_put_object(
	                attached_net_, staged, staged_root_net, staged_root);
	    }
	    return staged;
      }
      if (value_.test_nil() && (init_defn_ || default_object_kind() != INIT_OBJ_NONE)) {
	    value_ = init_defn_
	           ? vvp_object_t(new vvp_cobject(init_defn_))
	           : make_default_object();
            value_epoch_ = value_.mutation_epoch();
      }
      return value_;
}

vvp_object_t vvp_fun_signal_object_sa::peek_object() const
{
      vvp_object_t staged;
      vvp_object_t staged_root;
      vvp_net_t*staged_root_net = 0;
      if (attached_net_ && vthread_vif_overlay_get_object(
            attached_net_, staged, staged_root_net, staged_root))
	    return staged;
      return value_;
}

vvp_net_t* vvp_fun_signal_object_sa::get_root_net() const
{
      vvp_object_t staged;
      vvp_object_t staged_root;
      vvp_net_t*staged_root_net = 0;
      if (attached_net_ && vthread_vif_overlay_get_object(
            attached_net_, staged, staged_root_net, staged_root))
	    return staged_root_net;
      return root_net_;
}

vvp_object_t vvp_fun_signal_object_sa::get_root_object() const
{
      vvp_object_t staged;
      vvp_object_t staged_root;
      vvp_net_t*staged_root_net = 0;
      if (attached_net_ && vthread_vif_overlay_get_object(
            attached_net_, staged, staged_root_net, staged_root))
	    return staged_root;
      return root_obj_;
}

void vvp_fun_signal_object_sa::set_root_provenance(vvp_net_t*root_net,
                                                   const vvp_object_t&root_obj,
                                                   vvp_context_t)
{
      if (forced_ && is_class_handle()) return;
      if (attached_net_ && vthread_vif_overlay_put_object_root(
            attached_net_, root_net, root_obj))
	    return;
      root_net_ = root_net;
      root_obj_ = root_obj;
}

vvp_fun_signal_object_aa::vvp_fun_signal_object_aa(unsigned size)
: vvp_fun_signal_object(size)
{
      init_defn_ = 0;
      context_scope_ = vpip_peek_context_scope();
      context_idx_ = vpip_add_item_to_context(this, context_scope_);
      attached_net_ = 0;
}

vvp_fun_signal_object_aa::~vvp_fun_signal_object_aa()
{
      assert(0);
}

void vvp_fun_signal_object_aa::alloc_instance(vvp_context_t context)
{
      signal_object_aa_slot*slot = new signal_object_aa_slot;
      if (init_defn_)
	    slot->value = vvp_object_t(new vvp_cobject(init_defn_));
      else
	    slot->value = make_default_object();
      slot->epoch = slot->value.mutation_epoch();
      vvp_set_context_item(context, context_idx_, slot);
      toggle_attach_(slot->value);
}

void vvp_fun_signal_object_aa::reset_instance(vvp_context_t context)
{
      signal_object_aa_slot*slot = signal_object_aa_get_or_make_slot(context, context_idx_);
      if (attached_net_ && !slot->value.test_nil())
            slot->value.unregister_signal_alias(attached_net_, context);
      toggle_detach_(slot->value);
      if (init_defn_)
	    slot->value = vvp_object_t(new vvp_cobject(init_defn_));
      else
	    slot->value = make_default_object();
      slot->epoch = slot->value.mutation_epoch();
      slot->root_net = 0;
      slot->root_obj.reset();
      toggle_attach_(slot->value);
}

vvp_object_t vvp_fun_signal_object_aa::get_object() const
{
      void*raw_item = vthread_get_rd_context_item_scoped(context_idx_, context_scope_);
      signal_object_aa_slot*slot = signal_object_aa_slot_from_raw(raw_item);
      if (!slot) {
            vvp_object_t empty;
            return empty;
      }
      if (slot->value.test_nil() && (init_defn_ || default_object_kind() != INIT_OBJ_NONE)) {
	    slot->value = init_defn_
	                ? vvp_object_t(new vvp_cobject(init_defn_))
	                : make_default_object();
            slot->epoch = slot->value.mutation_epoch();
      }
      return slot->value;
}

vvp_object_t vvp_fun_signal_object_aa::peek_object() const
{
      signal_object_aa_slot*slot =
            signal_object_aa_slot_from_raw(vthread_get_rd_context_item_scoped(context_idx_,
                                                                               context_scope_));
      if (!slot) {
            vvp_object_t empty;
            return empty;
      }
      return slot->value;
}

vvp_object_t vvp_fun_signal_object_aa::peek_object(vvp_context_t context) const
{
      context = vthread_recover_stacked_context_for_scope(context, context_scope_);
      const signal_object_aa_slot*slot = context
            ? signal_object_aa_slot_from_raw(
                  vvp_get_context_item(context, context_idx_)) : 0;
      return slot ? slot->value : vvp_object_t();
}

vvp_net_t* vvp_fun_signal_object_aa::get_root_net() const
{
      const signal_object_aa_slot*slot =
            signal_object_aa_slot_from_raw(vthread_get_rd_context_item_scoped(context_idx_,
                                                                               context_scope_));
      if (!slot)
            return 0;
      return slot->root_net;
}

vvp_object_t vvp_fun_signal_object_aa::get_root_object() const
{
      const signal_object_aa_slot*slot =
            signal_object_aa_slot_from_raw(vthread_get_rd_context_item_scoped(context_idx_,
                                                                               context_scope_));
      if (!slot) {
            vvp_object_t empty;
            return empty;
      }
      return slot->root_obj;
}

void vvp_fun_signal_object_aa::set_root_provenance(vvp_net_t*root_net,
                                                   const vvp_object_t&root_obj,
                                                   vvp_context_t context)
{
      context = recover_automatic_recv_context_(context, context_scope_,
                                                "set-root-provenance-aa");
      if (!context) {
            return;
      }

      signal_object_aa_slot*slot = signal_object_aa_get_or_make_slot(context, context_idx_);
      slot->root_net = root_net;
      slot->root_obj = root_obj;
}

void vvp_fun_signal_object_aa::recv_object(vvp_net_ptr_t ptr, vvp_object_t bit,
					   vvp_context_t context)
{
      assert(ptr.port() == 0);
      attached_net_ = ptr.ptr();

	/* An assignment executed in a nested automatic function/block carries
	   that nested frame, while its destination can be a local in an
	   enclosing automatic task. Vector, string and real automatic signals
	   already repair this through recover_automatic_recv_context_. Object
	   signals also receive mutation notifications, so do the narrower safe
	   version here. Prefer a matching frame on the supplied lexical stack.
	   A detached nested block can outlive the link to its enclosing task;
	   in that case recover the task only when (a) the supplied context is
	   lexically inside the target scope and (b) the target has exactly one
	   live activation. This never guesses between recursive/sibling frames
	   and does not redirect unrelated object-mutation notifications. This is
	   the UVM FIFO `try_get(item)' copy-back shape from a detached scoreboard
	   worker. */
      if (context
	  && !vthread_context_live_matches_scope(context, context_scope_)) {
	    vvp_context_t stacked =
		  vthread_recover_stacked_context_for_scope(context,
						     context_scope_);
	    if (stacked) {
		  context = stacked;
		  ctx_stats_bump("recv-obj-aa.stacked-repair");
	    } else if (vthread_context_owner_is_within(context, context_scope_)) {
		  vvp_context_t unique =
			vthread_recover_unique_context_for_scope(context_scope_);
		  if (unique) {
			context = unique;
			ctx_stats_bump("recv-obj-aa.unique-nested-repair");
		  }
	    }
      }
      if (recv_object_trace_configured_()) {
            const char*scope_name = context_scope_
                  ? vpi_get_str(vpiFullName, context_scope_) : 0;
            if (recv_object_trace_scope_match_(scope_name)) {
            fprintf(stderr,
                    "trace recv-object-aa scope=%s net=%p ctx=%p native=%d val_nil=%d val=%p\n",
                    scope_name ? scope_name : "<unknown>",
                    (void*)ptr.ptr(), context,
                    context && vthread_context_live_matches_scope(context, context_scope_) ? 1 : 0,
                    bit.test_nil() ? 1 : 0,
                    bit.peek<vvp_object>());
            }
      }

	/* A store executed by a thread in this functor's scope carries a
	   context that is a live frame of this scope: update that frame's
	   slot and propagate in that context. */
      if (context && vthread_context_live_matches_scope(context, context_scope_)) {
	    signal_object_aa_slot*slot =
		  signal_object_aa_get_or_make_slot(context, context_idx_);
	    if (slot->value != bit)
		  bit = prepare_received_container_object(bit, slot->value);
	    uint64_t bit_epoch = bit.mutation_epoch();
	    bool handle_changed = slot->value != bit;

	    if (handle_changed || slot->epoch != bit_epoch) {
		  if (handle_changed && attached_net_ && !slot->value.test_nil())
			slot->value.unregister_signal_alias(attached_net_, context);
		  if (handle_changed)
			toggle_detach_(slot->value);
		  slot->value = bit;
		  slot->epoch = bit_epoch;
		  if (handle_changed && attached_net_ && !slot->value.test_nil())
			slot->value.register_signal_alias(attached_net_, context);
		  if (handle_changed)
			toggle_attach_(slot->value);
		  ptr.ptr()->send_object(bit, context);
	    }
	    return;
      }

	/* Any other delivery is an object-mutation notification re-sent
	   through the recorded root net (notify_mutated_object_root_): the
	   sender's context belongs to the MUTATING thread's scope, not to
	   this one. Deliver the wake to every live frame of this scope
	   whose slot currently holds the same object. Frames whose slot
	   holds a different object are sibling invocations with unrelated
	   locals and must not be touched; if no live frame holds the
	   object there is nothing to wake. (This replaces the former
	   recover-to-first-live-frame repair, which delivered to one
	   arbitrary frame of the scope and could overwrite a sibling
	   invocation's local with the notifying object.) */
      if (bit.test_nil() || !context_scope_)
	    return;
      uint64_t bit_epoch = bit.mutation_epoch();
      unsigned delivered = 0;
      for (vvp_context_t scan = context_scope_->live_contexts ; scan ;
	   scan = vvp_get_next_context(scan)) {
	    signal_object_aa_slot*slot =
		  signal_object_aa_slot_from_raw(vvp_get_context_item(scan, context_idx_));
	    if (!slot)
		  continue;
	    if (slot->value != bit)
		  continue;
	    if (slot->epoch == bit_epoch)
		  continue;
	    slot->epoch = bit_epoch;
	    ptr.ptr()->send_object(bit, scan);
	    delivered += 1;
      }
      ctx_stats_bump(delivered ? "recv-obj-aa.notify-fanout"
			       : "recv-obj-aa.notify-unheld");
}

/*
 * The activation goes back to the free list of its scope. Its object
 * handle would stay in the dead frame until the scope reuses the frame,
 * keeping the object alive for no reason. A weak reference can observe
 * that (IEEE 1800-2023 8.29, 8.30.1), so drop the handle now.
 * ponytail: only when the program has weak references, to leave every
 * other design's call path as it was; make it unconditional once that is
 * shown to be safe and free.
 */
void vvp_fun_signal_object_aa::release_instance(vvp_context_t context)
{
      clear_current_alias(context);
      signal_object_aa_slot*slot =
            signal_object_aa_slot_from_raw(vvp_get_context_item(context, context_idx_));
      if (slot)
            toggle_detach_(slot->value);
      if (!vvp_object::weak_in_use())
	    return;
      if (!slot)
	    return;
      slot->value.reset();
      slot->root_net = 0;
      slot->root_obj.reset();
}

void vvp_fun_signal_object_aa::clear_current_alias(vvp_context_t context)
{
      signal_object_aa_slot*slot =
            signal_object_aa_slot_from_raw(vvp_get_context_item(context, context_idx_));
      if (!slot || !attached_net_ || slot->value.test_nil())
            return;
      slot->value.unregister_signal_alias(attached_net_, context);
}

unsigned vvp_fun_signal_object_aa::value_size() const
{
      return 1;
}

vvp_bit4_t vvp_fun_signal_object_aa::value(unsigned) const
{
      return BIT4_X;
}

vvp_scalar_t vvp_fun_signal_object_aa::scalar_value(unsigned) const
{
      return vvp_scalar_t();
}

void vvp_fun_signal_object_aa::vec4_value(vvp_vector4_t&val) const
{
      val = vvp_vector4_t(1, BIT4_X);
}

void* vvp_fun_signal_object_aa::operator new(std::size_t size)
{
      return vvp_net_fun_t::heap_.alloc(size);
}

void vvp_fun_signal_object_aa::operator delete(void*)
{
      assert(0);
}

  /* **** */

vvp_fun_force::vvp_fun_force()
{
}

vvp_fun_force::~vvp_fun_force()
{
}

void vvp_fun_force::activate(unsigned base, unsigned wid, unsigned full_wid,
			     unsigned source_base)
{
      base_ = base;
      width_ = wid;
      source_base_ = source_base;
      mask_ = vvp_vector2_t(vvp_vector2_t::FILL0, full_wid);
      for (unsigned idx = 0 ; idx < wid ; idx += 1)
	    mask_.set_bit(base + idx, 1);
      source_value_ = vvp_vector4_t();
}

void vvp_fun_force::remove_range(unsigned base, unsigned wid)
{
      if (mask_.size() == 0)
	    return;
      for (unsigned idx = 0 ; idx < mask_.size() ; idx += 1)
	    if (idx >= base && idx - base < wid)
		  mask_.set_bit(idx, 0);
}

void vvp_fun_force::deactivate()
{
      mask_ = vvp_vector2_t();
}

bool vvp_fun_force::active() const
{
      return mask_.size() != 0 && !mask_.is_zero();
}

bool vvp_fun_force::configured_for(unsigned base, unsigned wid) const
{
      return base_ == base && width_ == wid;
}

void vvp_fun_force::recv_vec4(vvp_net_ptr_t ptr, const vvp_vector4_t&bit,
			      vvp_context_t)
{
      assert(ptr.port() == 0);
      vvp_net_t*net = ptr.ptr();

      vvp_net_t*dst = net->port[3].ptr();
      assert(dst->fil);

      if (!active())
	    return;

      vvp_signal_value*sig = dst->fil->as_signal_value();
      assert(sig);
      vvp_vector4_t value;
      sig->vec4_value(value);
      source_value_ = bit;
      vvp_vector4_t source = source_value_.subvalue(source_base_, width_);
      for (unsigned idx = 0 ; idx < width_ ; idx += 1)
	    if (mask_.value(base_ + idx))
		  value.set_bit(base_ + idx, source.value(idx));
      dst->force_vec4(value, mask_);
}

void vvp_fun_force::recv_vec4_pv(vvp_net_ptr_t ptr,
				 const vvp_vector4_t&bit,
				 unsigned base, unsigned vwid,
				 vvp_context_t)
{
      assert(ptr.port() == 0);
      if (!active())
	    return;

      vvp_net_t*net = ptr.ptr();
      if (source_value_.size() != vwid) {
	    source_value_ = vvp_vector4_t(vwid, BIT4_Z);
            /* Only a partial vec4 delivery needs the previous source bits.
             * Prime them lazily here, where the delivery type proves that
             * vec4_value is valid. A real force link calls recv_real and
             * must never be queried through the vec4 interface. */
            if (vvp_net_t*source = net->port[2].ptr()) {
		  if (source->fil) {
			if (vvp_signal_value*sig =
			      source->fil->as_signal_value())
			      sig->vec4_value(source_value_);
		  }
            }
      }
      if (base <= vwid && bit.size() <= vwid - base)
	    source_value_.set_vec(base, bit);

      vvp_net_t*dst = net->port[3].ptr();
      assert(dst->fil);
      vvp_signal_value*sig = dst->fil->as_signal_value();
      assert(sig);
      vvp_vector4_t value;
      sig->vec4_value(value);
      vvp_vector4_t source = source_value_.subvalue(source_base_, width_);
      for (unsigned idx = 0 ; idx < width_ ; idx += 1)
	    if (mask_.value(base_ + idx))
		  value.set_bit(base_ + idx, source.value(idx));
      dst->force_vec4(value, mask_);
}

void vvp_fun_force::recv_real(vvp_net_ptr_t ptr, double bit, vvp_context_t)
{
      assert(ptr.port() == 0);
      vvp_net_t*net = ptr.ptr();
      vvp_net_t*dst = net->port[3].ptr();
      if (!active())
	    return;
      dst->force_real(bit, vvp_vector2_t(vvp_vector2_t::FILL1, 1));
}

vvp_wire_base::vvp_wire_base()
{
}

vvp_wire_base::~vvp_wire_base()
{
}

vvp_bit4_t vvp_wire_base::driven_value(unsigned) const
{
      assert(0);
      return BIT4_X;
}

bool vvp_wire_base::is_forced(unsigned) const
{
      assert(0);
      return false;
}

vvp_wire_vec4::vvp_wire_vec4(unsigned wid, vvp_bit4_t init)
: bits4_(wid, init)
{
      needs_init_ = true;
      hist_enabled_ = false;
      hist_valid_ = false;
      hist_time_ = 0;
}

/* Record the pre-change value the first time the signal changes in a
   given time step. Later changes in the same step keep the original
   snapshot, so hist_prev_ is always the value from the end of the
   previous time step. */
void vvp_wire_vec4::hist_snapshot_()
{
      if (!hist_enabled_) return;
      vvp_time64_t now = schedule_simtime();
      if (hist_valid_ && hist_time_ == now) return;
      vec4_value(hist_prev_);
      hist_time_ = now;
      hist_valid_ = true;
}

/* The Preponed-region value: if the signal has changed during the
   current time step, the value it had when the step started;
   otherwise the current value. */
void vvp_wire_vec4::vec4_preponed_value(vvp_vector4_t&val) const
{
      if (hist_enabled_ && hist_valid_
	  && hist_time_ == schedule_simtime()) {
	    val = hist_prev_;
	    return;
      }
      vec4_value(val);
}

vvp_net_fil_t::prop_t vvp_wire_vec4::filter_vec4(const vvp_vector4_t&bit, vvp_vector4_t&rep,
						 unsigned base, unsigned vwid)
{
      if (two_state_) {
	    if (base == 0 && vwid == 0) {
		  vvp_vector4_t zeros (bits4_.size(), BIT4_0);
		  prop_t r = filter_vec4(zeros, rep, 0, bits4_.size());
		  if (r == PROP) { rep = zeros; return REPL; }
		  return r;
	    }
	    if (bit.has_xz()) {
		    // The cleaned value must also be what the net propagates.
		  vvp_vector4_t clean (bit);
		  for (unsigned idx = 0 ; idx < clean.size() ; idx += 1) {
			vvp_bit4_t b = clean.value(idx);
			if (b != BIT4_0 && b != BIT4_1)
			      clean.set_bit(idx, BIT4_0);
		  }
		  prop_t r = filter_vec4(clean, rep, base, vwid);
		  if (r == PROP) { rep = clean; return REPL; }
		  return r;
	    }
      }
	// Special case! the input bit is 0 wid. Interpret this as a
	// vector of BIT4_X to match the width of the bits4_ vector.
	// FIXME! This is a hack to work around some buggy gate
	// implementations! This should be removed!
      if (base==0 && vwid==0) {
	    vvp_vector4_t tmp (bits4_.size(), BIT4_X);
	    if (bits4_ .eeq(tmp) && !needs_init_) return STOP;
	    hist_snapshot_();
	    bits4_ = tmp;
	    needs_init_ = false;
	    return filter_mask_(tmp, force4_, rep, 0);
      }

      if (vwid != bits4_.size()) {
	    cerr << "Internal error: Input vector expected width="
		 << bits4_.size() << ", got "
		 << "bit=" << bit << ", base=" << base << ", vwid=" << vwid
		 << endl;
      }
      assert(bits4_.size() == vwid);

	// Keep track of the value being driven from this net, even if
	// it is not ultimately what survives the force filter.
      if (base==0 && bit.size()==vwid) {
	    if (bits4_ .eeq( bit ) && !needs_init_) return STOP;
	    hist_snapshot_();
	    bits4_ = bit;
      } else {
	    hist_snapshot_();
	    bool rc = bits4_.set_vec(base, bit);
	    if (rc == false && !needs_init_) return STOP;
      }

      needs_init_ = false;
      return filter_mask_(bit, force4_, rep, base);
}

vvp_net_fil_t::prop_t vvp_wire_vec4::filter_vec8(const vvp_vector8_t&bit,
                                                 vvp_vector8_t&rep,
                                                 unsigned base,
                                                 unsigned vwid)
{
      assert(bits4_.size() == vwid);

	// Keep track of the value being driven from this net, even if
	// it is not ultimately what survives the force filter.
      vvp_vector4_t bit4 (reduce4(bit));
      if (base==0 && bit4.size()==vwid) {
	    if (bits4_ .eeq( bit4 ) && !needs_init_) return STOP;
	    hist_snapshot_();
	    bits4_ = bit4;
      } else {
	    hist_snapshot_();
	    bool rc = bits4_.set_vec(base, bit4);
	    if (rc == false && !needs_init_) return STOP;
      }

      needs_init_ = false;
      return filter_mask_(bit, vvp_vector8_t(force4_,6,6), rep, base);
}

unsigned vvp_wire_vec4::filter_size() const
{
      return bits4_.size();
}

void vvp_wire_vec4::force_fil_vec4(const vvp_vector4_t&val, const vvp_vector2_t&mask)
{
      hist_snapshot_();
      force_mask(mask);

      if (force4_.size() == 0) {
	    force4_ = val;
      } else {
	    for (unsigned idx = 0; idx < mask.size() ; idx += 1) {
		  if (mask.value(idx) == 0)
			continue;

		  force4_.set_bit(idx, val.value(idx));
	    }
      }
      run_vector_callbacks(0, mask.size(), &mask);
}

void vvp_wire_vec4::force_fil_vec8(const vvp_vector8_t&, const vvp_vector2_t&)
{
      assert(0);
}

void vvp_wire_vec4::force_fil_real(double, const vvp_vector2_t&)
{
      assert(0);
}

void vvp_wire_vec4::release(vvp_net_ptr_t ptr, bool net_flag)
{
      hist_snapshot_();
      vvp_vector2_t mask (vvp_vector2_t::FILL1, bits4_.size());
      if (net_flag) {
	      // Wires revert to their unforced value after release.
            release_mask(mask);
	    needs_init_ = ! force4_ .eeq(bits4_);
	    ptr.ptr()->send_vec4(bits4_, 0);
	    run_vpi_callbacks_in_boundary();
      } else {
	      // Variables keep the current value.
	    vvp_vector4_t res (bits4_.size());
	    for (unsigned idx=0; idx<bits4_.size(); idx += 1)
		  res.set_bit(idx,value(idx));
            release_mask(mask);
	    ptr.ptr()->fun->recv_vec4(ptr, res, 0);
      }
}

void vvp_wire_vec4::release_pv(vvp_net_ptr_t ptr, unsigned base, unsigned wid, bool net_flag)
{
      assert(bits4_.size() >= base + wid);

      hist_snapshot_();
      vvp_vector2_t mask (vvp_vector2_t::FILL0, bits4_.size());
      for (unsigned idx = 0 ; idx < wid ; idx += 1)
	    mask.set_bit(base+idx, 1);

      if (net_flag) {
	      // Wires revert to their unforced value after release.
	    release_mask(mask);
	    needs_init_ = ! force4_.subvalue(base,wid) .eeq(bits4_.subvalue(base,wid));
	    ptr.ptr()->send_vec4_pv(bits4_.subvalue(base,wid),
				    base, bits4_.size(), 0);
	    run_vpi_callbacks_in_boundary();
      } else {
	      // Variables keep the current value.
	    vvp_vector4_t res (wid);
	    for (unsigned idx=0; idx<wid; idx += 1)
		  res.set_bit(idx,value(base+idx));
	    release_mask(mask);
	    ptr.ptr()->fun->recv_vec4_pv(ptr, res, base, bits4_.size(), 0);
      }
}

unsigned vvp_wire_vec4::value_size() const
{
      return bits4_.size();
}

vvp_bit4_t vvp_wire_vec4::filtered_value_(unsigned idx) const
{
      if (test_force_mask(idx))
	    return force4_.value(idx);
      else
	    return bits4_.value(idx);
}

vvp_bit4_t vvp_wire_vec4::value(unsigned idx) const
{
      return filtered_value_(idx);
}

vvp_scalar_t vvp_wire_vec4::scalar_value(unsigned idx) const
{
      return vvp_scalar_t(value(idx),6,6);
}

void vvp_wire_vec4::vec4_value(vvp_vector4_t&val) const
{
      val = bits4_;
      if (test_force_mask_is_zero())
	    return;

      for (unsigned idx = 0 ; idx < bits4_.size() ; idx += 1)
	    val.set_bit(idx, filtered_value_(idx));
}

void vvp_wire_vec4::vec4_part_value(vvp_vector4_t&val, unsigned base,
                                    unsigned wid) const
{
      assert(base + wid <= bits4_.size());
      val = bits4_.subvalue(base, wid);
      if (test_force_mask_is_zero())
	    return;

      for (unsigned idx = 0 ; idx < wid ; idx += 1)
	    val.set_bit(idx, filtered_value_(base+idx));
}

vvp_bit4_t vvp_wire_vec4::driven_value(unsigned idx) const
{
      return bits4_.value(idx);
}

bool vvp_wire_vec4::is_forced(unsigned idx) const
{
      return test_force_mask(idx);
}

void vvp_fun_mixed_var::recv_vec4(vvp_net_ptr_t port, const vvp_vector4_t&val,
                                 vvp_context_t context)
{
      recv_vec4_pv(port, val, 0, val.size(), context);
}

void vvp_fun_mixed_var::recv_vec4_pv(vvp_net_ptr_t port, const vvp_vector4_t&val,
                                    unsigned base, unsigned width, vvp_context_t context)
{
      if (width != driven_.size() || base > width || val.size() > width - base) {
	    cerr << "vvp: .var/mixed input width does not match storage width" << endl;
	    vpip_set_return_value(1);
	    schedule_finish(1);
	    return;
      }

      vvp_net_t*net = port.ptr();
      auto*fil = static_cast<vvp_wire_vec4*>(net->fil);
      vvp_vector4_t merged = fil->vec4_unfiltered_value();
      if (port.port() == 0) {
	    merged.set_vec(base, val);
      } else {
	    assert(port.port() == 1);
	      // A driven Z is a value. Only holes retain their stored bits.
	    for (unsigned bit = 0; bit < val.size(); bit += 1)
		  if (driven_.value(base + bit))
			merged.set_bit(base + bit, val.value(bit));
      }
      net->send_vec4(merged, context);
}

vvp_wire_vec8::vvp_wire_vec8(unsigned wid)
: needs_init_(true), width_error_reported_(false), bits8_(wid),
  hist_enabled_(false), hist_valid_(false), hist_time_(0), hist_prev_()
{
}

/* Record the visible value (including forces) at the start of the slot. */
void vvp_wire_vec8::hist_snapshot_()
{
      if (!hist_enabled_) return;
      vvp_time64_t now = schedule_simtime();
      if (hist_valid_ && hist_time_ == now) return;
      hist_prev_ = vec8_value();
      hist_time_ = now;
      hist_valid_ = true;
}

void vvp_wire_vec8::vec4_preponed_value(vvp_vector4_t&val) const
{
      if (hist_enabled_ && hist_valid_
	  && hist_time_ == schedule_simtime()) {
	    val = reduce4(hist_prev_);
	    return;
      }
      vec4_value(val);
}

vvp_net_fil_t::prop_t vvp_wire_vec8::filter_vec4(const vvp_vector4_t&bit,
                                                 vvp_vector4_t&rep,
                                                 unsigned base,
                                                 unsigned vwid)
{
      if (vwid != bits8_.size() || base > vwid || bit.size() > vwid-base) {
            if (!width_error_reported_) {
                  fprintf(stderr, "vvp error: strength net declaration width does not match source signal.\n");
                  width_error_reported_ = true;
            }
            vpip_set_return_value(1);
            return STOP;
      }
	// QUESTION: Is it really correct to propagate a vec4 if this
	// is a vec8 node? In fact, it is really possible for a vec4
	// value to get through to a vec8 filter?
      vvp_vector8_t rep8;
      prop_t rc = filter_vec8(vvp_vector8_t(bit,6,6), rep8, base, vwid);
      if (rc == REPL)
	    rep = reduce4(rep8);

      needs_init_ = false;
      return rc;
}

vvp_net_fil_t::prop_t vvp_wire_vec8::filter_vec8(const vvp_vector8_t&bit, vvp_vector8_t&rep, unsigned base, unsigned vwid)
{
      if (vwid != bits8_.size() || base > vwid ||
          bit.size() > vwid-base) {
            if (!width_error_reported_) {
                  fprintf(stderr, "vvp error: strength net declaration width does not match source signal.\n");
                  width_error_reported_ = true;
            }
            vpip_set_return_value(1);
            return STOP;
      }
      if (two_state_) {
            vvp_vector8_t clean(bit);
            bool changed = false;
            for (unsigned idx = 0; idx < clean.size(); ++idx) {
                  vvp_bit4_t value = clean.value(idx).value();
                  if (value == BIT4_X || value == BIT4_Z) {
                        clean.set_bit(idx, vvp_scalar_t(BIT4_0, 6, 6));
                        changed = true;
                  }
            }
            if (changed) {
                  prop_t result = filter_vec8(clean, rep, base, vwid);
                  if (result == PROP) { rep = clean; return REPL; }
                  return result;
            }
      }
	// Keep track of the value being driven from this net, even if
	// it is not ultimately what survives the force filter.
      hist_snapshot_();
      if (base==0 && bit.size()==vwid) {
	    bits8_ = bit;
      } else {
	    if (bits8_.size() == 0)
		  bits8_ = vvp_vector8_t(vwid);
	    bits8_.set_vec(base, bit);
      }
      needs_init_ = false;
      return filter_mask_(bit, force8_, rep, base);
}

vvp_net_fil_t::prop_t vvp_wire_vec8::filter_input_vec8(const vvp_vector8_t&bit, vvp_vector8_t&rep) const
{
      return filter_input_mask_(bit, force8_, rep);
}

unsigned vvp_wire_vec8::filter_size() const
{
      return bits8_.size();
}

void vvp_wire_vec8::force_fil_vec4(const vvp_vector4_t&val, const vvp_vector2_t&mask)
{
      force_fil_vec8(vvp_vector8_t(val,6,6), mask);
}

void vvp_wire_vec8::force_fil_vec8(const vvp_vector8_t&val, const vvp_vector2_t&mask)
{
      hist_snapshot_();
      force_mask(mask);

      if (force8_.size() == 0) {
	    force8_ = val;
      } else {
	    for (unsigned idx = 0; idx < mask.size() ; idx += 1) {
		  if (mask.value(idx) == 0)
			continue;

		  force8_.set_bit(idx, val.value(idx));
	    }
      }
      run_vector_callbacks(0, mask.size(), &mask);
}

void vvp_wire_vec8::force_fil_real(double, const vvp_vector2_t&)
{
      assert(0);
}

static bool release_charge_island_(vvp_net_t*net)
{
      auto*port = dynamic_cast<vvp_island_port*>(net->fun);
      if (!port || !port->island()->has_charge_feedback())
	    return false;

	// The cached drive can include the previous force through the
	// island. Recompute using the new mask and republish this port.
      port->island()->run_island(net);
      return true;
}

void vvp_wire_vec8::release(vvp_net_ptr_t ptr, bool net_flag)
{
      hist_snapshot_();
	// Wires revert to their unforced value after release.
      vvp_vector2_t mask (vvp_vector2_t::FILL1, bits8_.size());
      release_mask(mask);
      if (net_flag) {
	    if (release_charge_island_(ptr.ptr()))
		  return;
	    needs_init_ = !force8_ .eeq(bits8_);
	    ptr.ptr()->send_vec8(bits8_);
      } else {
	// Variable do not know about strength so this should not be able
	// to happen. If for some reason it can then it should not be too
	// hard to fix this code like was done for vvp_wire_vec4 above.
	    assert(0);
//	    ptr.ptr()->fun->recv_vec8(ptr, force8_);
      }
}

void vvp_wire_vec8::release_pv(vvp_net_ptr_t ptr, unsigned base, unsigned wid, bool net_flag)
{
      assert(bits8_.size() >= base + wid);

      hist_snapshot_();
      vvp_vector2_t mask (vvp_vector2_t::FILL0, bits8_.size());
      for (unsigned idx = 0 ; idx < wid ; idx += 1)
	    mask.set_bit(base+idx, 1);

      release_mask(mask);

      if (net_flag) {
	    if (!release_charge_island_(ptr.ptr())) {
		  needs_init_ = !force8_.subvalue(base,wid) .eeq((bits8_.subvalue(base,wid)));
		  ptr.ptr()->send_vec8_pv(bits8_.subvalue(base,wid),
					  base, bits8_.size());
	    }
	    run_vpi_callbacks_in_boundary();
      } else {
	// Variable do not know about strength so this should not be able
	// to happen. If for some reason it can then it should not be too
	// hard to fix this code like was done for vvp_wire_vec4 above.
	    assert(0);
//	    ptr.ptr()->fun->recv_vec8_pv(ptr, force8_.subvalue(base,wid),
//					 base, force8_.size());
      }
}

unsigned vvp_wire_vec8::value_size() const
{
      return bits8_.size();
}

vvp_scalar_t vvp_wire_vec8::filtered_value_(unsigned idx) const
{
      if (test_force_mask(idx))
	    return force8_.value(idx);
      else
	    return bits8_.value(idx);
}

vvp_bit4_t vvp_wire_vec8::value(unsigned idx) const
{
      return filtered_value_(idx).value();
}

vvp_scalar_t vvp_wire_vec8::scalar_value(unsigned idx) const
{
      return filtered_value_(idx);
}

vvp_vector8_t vvp_wire_vec8::vec8_value() const
{
      vvp_vector8_t tmp = bits8_;
      for (unsigned idx = 0 ; idx < bits8_.size() ; idx += 1)
	    tmp.set_bit(idx, filtered_value_(idx));
      return tmp;
}

void vvp_wire_vec8::vec4_value(vvp_vector4_t&val) const
{
      val = reduce4(vec8_value());
}

vvp_bit4_t vvp_wire_vec8::driven_value(unsigned idx) const
{
      return bits8_.value(idx).value();
}

bool vvp_wire_vec8::is_forced(unsigned idx) const
{
      return test_force_mask(idx);
}

vvp_wire_real::vvp_wire_real()
: bit_(0.0), force_(0.0), hist_enabled_(false), hist_valid_(false),
  hist_time_(0), hist_prev_(0.0)
{
}

/* R11: snapshot the value the signal held when this time step began, the
   first time it changes within the step. The real twin of
   vvp_wire_vec4::hist_snapshot_. */
void vvp_wire_real::hist_snapshot_()
{
      if (!hist_enabled_) return;
      vvp_time64_t now = schedule_simtime();
      if (hist_valid_ && hist_time_ == now) return;
      hist_prev_ = real_value();
      hist_time_ = now;
      hist_valid_ = true;
}

/* The Preponed-region value: if the signal has changed during the current
   time step, the value it had when the step started; otherwise the current
   value. */
double vvp_wire_real::real_preponed_value() const
{
      if (hist_enabled_ && hist_valid_ && hist_time_ == schedule_simtime())
	    return hist_prev_;
      return real_value();
}

vvp_net_fil_t::prop_t vvp_wire_real::filter_real(double&bit)
{
      hist_snapshot_();
      bit_ = bit;
      return filter_mask_(bit, force_);
}

unsigned vvp_wire_real::filter_size() const
{
      return 1;
}

void vvp_wire_real::force_fil_vec4(const vvp_vector4_t&, const vvp_vector2_t&)
{
      assert(0);
}

void vvp_wire_real::force_fil_vec8(const vvp_vector8_t&, const vvp_vector2_t&)
{
      assert(0);
}

void vvp_wire_real::force_fil_real(double val, const vvp_vector2_t&mask)
{
      hist_snapshot_();
      force_mask(mask);
      if (mask.value(0))
	    force_ = val;

      run_vpi_callbacks_in_boundary();
}

void vvp_wire_real::release(vvp_net_ptr_t ptr, bool net_flag)
{
      hist_snapshot_();
      vvp_vector2_t mask (vvp_vector2_t::FILL1, 1);
      if (net_flag) {
	      // Wires revert to their unforced value after release.
	    release_mask(mask);
	    ptr.ptr()->send_real(bit_, 0);
      } else {
	      // Variables keep the current value.
	    double res =  real_value();
	    release_mask(mask);
	    ptr.ptr()->fun->recv_real(ptr, res, 0);
      }
}

void vvp_wire_real::release_pv(vvp_net_ptr_t, unsigned, unsigned, bool)
{
      assert(0);
#if 0
	// A real is a single value. If for some reason this part release
	// can happen the following code should work correctly (requires
	// a base of 0 and a width of 1).
      vvp_vector2_t mask (vvp_vector2_t::FILL1, 1);
      assert(base == 0 && wid == 1);

      if (net_flag) {
	      // Wires revert to their unforced value after release.
	    release_mask(mask);
	    ptr.ptr()->send_real(bit_, 0);
      } else {
	      // Variables keep the current value.
	    double res =  real_value();
	    release_mask(mask);
	    ptr.ptr()->fun->recv_real(ptr, res, 0);
      }
#endif
}

unsigned vvp_wire_real::value_size() const
{
      assert(0);
      return 1;
}

vvp_bit4_t vvp_wire_real::value(unsigned) const
{
      assert(0);
      return BIT4_X;
}

vvp_scalar_t vvp_wire_real::scalar_value(unsigned) const
{
      assert(0);
      return vvp_scalar_t();
}

void vvp_wire_real::vec4_value(vvp_vector4_t&) const
{
      assert(0);
}

double vvp_wire_real::real_value() const
{
      if (test_force_mask(0))
	    return force_;
      else
	    return bit_;
}

#if 0
vvp_wire_string::vvp_wire_string()
{
}

unsigned vvp_wire_string::filter_size() const
{
      assert(0);
      return 0;
}

void vvp_wire_string::force_fil_vec4(const vvp_vector4_t&, const vvp_vector2_t&)
{
      assert(0);
}
void vvp_wire_string::force_fil_vec8(const vvp_vector8_t&, const vvp_vector2_t&)
{
      assert(0);
}
void vvp_wire_string::force_fil_real(double, const vvp_vector2_t&)
{
      assert(0);
}

void vvp_wire_string::release(vvp_net_ptr_t ptr, bool net_flag)
{
      assert(0);
}

void vvp_wire_string::release_pv(vvp_net_ptr_t, unsigned, unsigned, bool)
{
      assert(0);
}

unsigned vvp_wire_string::value_size() const
{
      assert(0);
      return 1;
}

vvp_bit4_t vvp_wire_string::value(unsigned) const
{
      assert(0);
      return BIT4_X;
}

vvp_scalar_t vvp_wire_string::scalar_value(unsigned) const
{
      assert(0);
      return vvp_scalar_t();
}

void vvp_wire_string::vec4_value(vvp_vector4_t&) const
{
      assert(0);
}

double vvp_wire_string::real_value() const
{
      assert(0);
      return 0.0;
}
#endif
