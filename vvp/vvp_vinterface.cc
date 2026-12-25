/*
 * Copyright (c) 2026 Stephen Williams (steve@icarus.com)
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

# include  "vvp_vinterface.h"
# include  "class_type.h"
# include  "vpi_priv.h"
# include  "vthread.h"
# include  "vvp_net.h"
# include  "vvp_net_sig.h"
# include  "vvp_darray.h"
# include  "schedule.h"
# include  <cassert>
# include  <cstddef>

namespace {

static vvp_darray* darray_value_(vpiHandle handle)
{
      __vpiDarrayVar*var = dynamic_cast<__vpiDarrayVar*>(handle);
      return var ? var->get_vvp_darray_value() : nullptr;
}

static vvp_vector4_t resize_vec4_(const vvp_vector4_t&val, unsigned wid)
{
      if (!wid || wid == val.size())
	    return val;
      vvp_vector4_t tmp(wid, BIT4_0);
      unsigned n = val.size() < wid ? val.size() : wid;
      for (unsigned b = 0 ; b < n ; b += 1)
	    tmp.set_bit(b, val.value(b));
      return tmp;
}

static vpiHandle find_named_item_(__vpiScope*scope, const std::string&name)
{
      if (!scope)
	    return 0;

      for (std::vector<__vpiHandle*>::const_iterator cur = scope->intern.begin()
		 ; cur != scope->intern.end() ; ++cur) {
	    vpiHandle item = *cur;
	    if (!item)
		  continue;

	    if (!dynamic_cast<__vpiSignal*>(item)
		&& !dynamic_cast<__vpiRealVar*>(item)
		&& !dynamic_cast<__vpiStringVar*>(item)
		&& !dynamic_cast<__vpiBaseVar*>(item)
		&& !dynamic_cast<__vpiArray*>(item))
		  continue;

	    char*item_name = item->vpi_get_str(vpiName);
	    if (item_name && name == item_name)
		  return item;
      }

      return 0;
}

static vvp_signal_value* get_signal_value_(__vpiSignal*sig)
{
      if (!sig || !sig->node)
	    return 0;

      vvp_signal_value*vsig = vvp_fil_signal_value(sig->node->fil);
      if (!vsig)
	    vsig = dynamic_cast<vvp_signal_value*>(sig->node->fun);
      return vsig;
}

static void seed_signal_functor_(__vpiSignal*sig, vvp_net_t*probe_net)
{
      vvp_signal_value*vsig = get_signal_value_(sig);
      if (!vsig || !probe_net || !probe_net->fun)
	    return;

      vvp_vector4_t cur;
      vsig->vec4_value(cur);
      probe_net->fun->recv_vec4(vvp_net_ptr_t(probe_net, 0), cur, 0);
}

static __vpiSignal* resolve_signal_index_(__vpiSignal*sig, size_t idx)
{
      if (!sig || idx == 0)
	    return sig;

      vpiHandle word = sig->vpi_index((int)idx);
      __vpiSignal*word_sig = dynamic_cast<__vpiSignal*>(word);
      return word_sig && !word_sig->packed_parent ? word_sig : sig;
}

static __vpiBaseVar* resolve_basevar_index_(__vpiBaseVar*var, size_t idx)
{
      if (!var || idx == 0)
	    return var;

      vpiHandle word = var->vpi_index((int)idx);
      __vpiBaseVar*word_var = dynamic_cast<__vpiBaseVar*>(word);
      return word_var ? word_var : var;
}

static vvp_fun_signal_object* get_object_fun_(__vpiBaseVar*var)
{
      if (!var || !var->get_net())
	    return 0;

      vvp_fun_signal_object*fun = dynamic_cast<vvp_fun_signal_object*>(var->get_net()->fun);
      if (!fun)
	    fun = dynamic_cast<vvp_fun_signal_object*>(var->get_net()->fil);
      return fun;
}

static vvp_object_t get_container_object_(vpiHandle handle)
{
      __vpiDarrayVar*var = dynamic_cast<__vpiDarrayVar*>(handle);
      if (!var)
	    return vvp_object_t();
      vvp_fun_signal_object*fun = get_object_fun_(var);
      return fun ? fun->get_object() : vvp_object_t();
}

static vvp_fun_signal_string* get_string_fun_(__vpiBaseVar*var)
{
      if (!var || !var->get_net())
	    return 0;

      vvp_fun_signal_string*fun = dynamic_cast<vvp_fun_signal_string*>(var->get_net()->fun);
      if (!fun)
	    fun = dynamic_cast<vvp_fun_signal_string*>(var->get_net()->fil);
      return fun;
}

static vvp_signal_value* get_real_value_(__vpiRealVar*var)
{
      if (!var || !var->net)
	    return 0;

      vvp_signal_value*vsig = dynamic_cast<vvp_signal_value*>(var->net->fun);
      if (!vsig)
	    vsig = vvp_fil_signal_value(var->net->fil);
      return vsig;
}

static PLI_INT32 vif_darray_unused_cb(p_cb_data)
{
      return 0;
}

static s_cb_data* vif_darray_dummy_cb_data()
{
      static s_cb_data data = {};
      static bool initialized = false;
      if (!initialized) {
            data.cb_rtn = vif_darray_unused_cb;
            initialized = true;
      }
      return &data;
}

/* A dynamic-array or queue member is a container object, so its element
   changes arrive as object-mutation notifications on the member's root
   signal. Compare the live element bits and drive the same edge functor a
   fixed-array word probe uses. The callback always returns false so the VPI
   callback walker keeps it attached without invoking a user callback. */
class vif_darray_edge_callback : public value_callback {
    public:
      vif_darray_edge_callback(__vpiDarrayVar*var, unsigned word,
                               vvp_net_fun_t*fun, vvp_net_t*probe_net)
      : value_callback(vif_darray_dummy_cb_data()), var_(var), word_(word),
        fun_(fun), probe_net_(probe_net), have_(false), toggle_(false)
      {
            if (word_ == static_cast<unsigned>(-1)) {
                  vvp_vector4_t initial(1, BIT4_0);
                  fun_->recv_vec4(vvp_net_ptr_t(probe_net_, 0), initial, 0);
            } else {
                  vvp_vector4_t initial;
                  if (read_word_(initial)) {
                        last_ = initial;
                        have_ = true;
                        fun_->recv_vec4(vvp_net_ptr_t(probe_net_, 0),
                                        initial, 0);
                  }
            }
      }

      bool test_value_callback_ready() override
      {
            if (word_ == static_cast<unsigned>(-1)) {
                  toggle_ = !toggle_;
                  vvp_vector4_t bit(1, toggle_ ? BIT4_1 : BIT4_0);
                  fun_->recv_vec4(vvp_net_ptr_t(probe_net_, 0), bit, 0);
                  return false;
            }
            vvp_vector4_t current;
            if (!read_word_(current)) return false;
            if (!have_) {
                  last_ = current;
                  have_ = true;
                  fun_->recv_vec4(vvp_net_ptr_t(probe_net_, 0), current, 0);
                  return false;
            }
            if (last_.eeq(current)) return false;
            last_ = current;
            fun_->recv_vec4(vvp_net_ptr_t(probe_net_, 0), current, 0);
            return false;
      }

    private:
      bool read_word_(vvp_vector4_t&out) const
      {
            vvp_darray*array = var_ ? var_->get_vvp_darray_value() : 0;
            if (!array || word_ >= array->get_size()) return false;
            array->get_word(word_, out);
            return out.size() > 0;
      }

      __vpiDarrayVar*const var_;
      unsigned word_;
      vvp_net_fun_t*const fun_;
      vvp_net_t*const probe_net_;
      vvp_vector4_t last_;
      bool have_;
      bool toggle_;
};

static void attach_darray_edge_callback_(vpiHandle handle, size_t word,
                                         vvp_net_fun_t*fun,
                                         vvp_net_t*probe_net)
{
      __vpiDarrayVar*var = dynamic_cast<__vpiDarrayVar*>(handle);
      vvp_fun_signal_base*sig = var ? var->get_callback_functor() : 0;
      if (!sig) return;
      sig->add_vpi_callback(new vif_darray_edge_callback(
            var, static_cast<unsigned>(word), fun, probe_net));
}

}

vvp_vinterface::vvp_vinterface(__vpiScope*scope, const class_type*defn)
: scope_(scope), defn_(defn)
{
      resolve_slots_();
}

vvp_vinterface::~vvp_vinterface()
{
}

void vvp_vinterface::resolve_slots_(void)
{
      size_t count = defn_ ? defn_->property_count() : 0;
      slots_.assign(count, slot_t());

      for (size_t idx = 0 ; idx < count ; idx += 1) {
	    vpiHandle item = find_named_item_(scope_, defn_->property_name(idx));
	    if (!item)
		  continue;

	    slot_t&slot = slots_[idx];
	    slot.handle = item;

	    if (dynamic_cast<__vpiArray*>(item)) {
		  slot.kind = SLOT_ARRAY;
    } else if (dynamic_cast<__vpiDarrayVar*>(item)) {
		  slot.kind = SLOT_DARRAY;
	    } else if (dynamic_cast<__vpiSignal*>(item)) {
		  slot.kind = SLOT_SIGNAL;
	    } else if (dynamic_cast<__vpiRealVar*>(item)) {
		  slot.kind = SLOT_REAL;
	    } else if (dynamic_cast<__vpiStringVar*>(item)) {
		  slot.kind = SLOT_STRING;
	    } else if (dynamic_cast<__vpiBaseVar*>(item)) {
		  slot.kind = SLOT_OBJECT;
	    }
      }
}

void vvp_vinterface::bind_slot(size_t pid, vpiHandle item)
{
      if (pid < slots_.size() && dynamic_cast<__vpiSignal*>(item)) {
	    slots_[pid].handle = item;
	    slots_[pid].kind = SLOT_SIGNAL;
      }
}

vvp_vinterface::slot_t vvp_vinterface::get_slot_(size_t pid) const
{
      if (pid >= slots_.size())
	    return slot_t();
      return slots_[pid];
}

bool vvp_vinterface::has_array_word(size_t pid, size_t word) const
{
      slot_t slot = get_slot_(pid);
      if (slot.kind == SLOT_DARRAY) {
	    vvp_darray*dar = darray_value_(slot.handle);
	    if (dar)
		  return word < dar->get_size();
	    __vpiDarrayVar*var = dynamic_cast<__vpiDarrayVar*>(slot.handle);
	    return var && word < var->get_size();
      }
      if (slot.kind != SLOT_ARRAY)
	    return false;
      __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
      return arr && word < arr->get_size();
}

bool vvp_vinterface::get_vec4_source(size_t pid, size_t word,
                                     vvp_net_t*&source,
                                     vvp_vector4_t&value) const
{
      source = 0;
      slot_t slot = get_slot_(pid);
      if (slot.kind != SLOT_SIGNAL)
            return false;

      size_t index = word == static_cast<size_t>(-1) ? 0 : word;
      __vpiSignal*sig = resolve_signal_index_(
            dynamic_cast<__vpiSignal*>(slot.handle), index);
      vvp_signal_value*signal = get_signal_value_(sig);
      if (!sig || !sig->node || !signal)
            return false;

      signal->vec4_value(value);
      source = sig->node;
      return true;
}

__vpiArray* vvp_vinterface::member_array(size_t pid) const
{
      slot_t slot = get_slot_(pid);
      if (slot.kind != SLOT_ARRAY)
            return nullptr;
      return dynamic_cast<__vpiArray*>(slot.handle);
}

vvp_net_t* vvp_vinterface::member_signal_net(size_t pid, size_t word) const
{
      slot_t slot = get_slot_(pid);
      if (slot.kind == SLOT_SIGNAL) {
            size_t index = word == static_cast<size_t>(-1) ? 0 : word;
            __vpiSignal*sig = resolve_signal_index_(
                  dynamic_cast<__vpiSignal*>(slot.handle), index);
            return sig ? sig->node : 0;
      }
      if (slot.kind == SLOT_DARRAY) {
            __vpiDarrayVar*var = dynamic_cast<__vpiDarrayVar*>(slot.handle);
            return var ? var->get_net() : 0;
      }
      if (slot.kind == SLOT_REAL) {
            __vpiRealVar*var = dynamic_cast<__vpiRealVar*>(slot.handle);
            return var ? var->net : 0;
      }
      if (slot.kind == SLOT_STRING || slot.kind == SLOT_OBJECT) {
            __vpiBaseVar*var = dynamic_cast<__vpiBaseVar*>(slot.handle);
            return var ? var->get_net() : 0;
      }
      return 0;
}

void vvp_vinterface::set_vec4(size_t pid, const vvp_vector4_t&val, size_t idx)
{
      slot_t slot = get_slot_(pid);

	// An unpacked-array member: the element index selects the word.
	// The array's own word width wins, for the same reason the signal
	// path below resizes -- the interface class type is elaborated
	// once with DEFAULT parameters, so a parameterized instance's
	// width can differ.
      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (!arr || idx >= arr->get_size())
		  return;
	    unsigned wid = (unsigned) arr->get_word_size();
	    if (wid != 0 && wid != val.size()) {
		  vvp_vector4_t tmp(wid, BIT4_0);
		  unsigned n = val.size() < wid ? val.size() : wid;
		  for (unsigned b = 0 ; b < n ; b += 1)
			tmp.set_bit(b, val.value(b));
		  arr->set_word((unsigned)idx, 0, tmp);
	    } else {
		  arr->set_word((unsigned)idx, 0, val);
	    }
	    return;
      }

      if (slot.kind == SLOT_DARRAY) {
	    vvp_darray*dar = darray_value_(slot.handle);
	    if (!dar) return;
	    const size_t size = dar->get_size();
	    if (idx > size) return;
	    unsigned wid = defn_ ? defn_->property_vec4_width(pid) : 0;
	    vvp_vector4_t tmp = resize_vec4_(val, wid);
	    if (idx == size) {
		  vvp_queue*q = dynamic_cast<vvp_queue*>(dar);
		  if (!q) return;
		  uint64_t max_size = defn_ ? defn_->property_queue_max_size(pid) : 0;
		  q->set_word_max((unsigned)idx, tmp, max_size);
	    } else {
		  dar->set_word((unsigned)idx, tmp);
	    }
	    return;
      }

      if (slot.kind != SLOT_SIGNAL)
	    return;

      __vpiSignal*sig = resolve_signal_index_(dynamic_cast<__vpiSignal*>(slot.handle), idx);
      if (!sig || !sig->node)
	    return;

      if (reject_continuous_write(pid, idx))
            return;

	// The interface CLASS type is elaborated once per interface
	// definition with DEFAULT parameter values, so the property
	// width can differ from this instance's actual signal width
	// (parameterized interfaces). Resize at the boundary — the
	// signal functor asserts on width mismatch. Zero-extend on
	// widen; truncate on narrow. The proper fix (recorded) is a
	// per-specialization interface class type.
      vvp_signal_value*vsig = get_signal_value_(sig);
      unsigned sig_wid = vsig ? vsig->value_size() : val.size();
      vvp_net_ptr_t dest(sig->node, 0);
      if (sig_wid != val.size()) {
	    vvp_vector4_t tmp(sig_wid, BIT4_0);
	    unsigned n = val.size() < sig_wid ? val.size() : sig_wid;
	    for (unsigned b = 0 ; b < n ; b += 1)
		  tmp.set_bit(b, val.value(b));
	    vvp_send_vec4(dest, tmp, vthread_get_wt_context());
	    return;
      }
      vvp_send_vec4(dest, val, vthread_get_wt_context());
}

bool vvp_vinterface::reject_continuous_write(size_t pid, size_t idx) const
{
      slot_t slot = get_slot_(pid);
      if (slot.kind != SLOT_SIGNAL)
            return false;
      __vpiSignal*sig = resolve_signal_index_(
            dynamic_cast<__vpiSignal*>(slot.handle), idx);
      if (!sig || !sig->node || sig->get_type_code() != vpiNet)
            return false;

      // A continuous assignment coerces an interface variable to a net in
      // the VVP image. Reject an actual VIF alias before any write or NBA
      // no-change shortcut can hide the conflict.
      fprintf(stderr, "vvp error: procedural write to continuously driven interface member '%s'.\n",
              sig->id.name ? sig->id.name : "<unnamed>");
      vpip_set_return_value(1);
      schedule_finish(1);
      return true;
}

bool vvp_vinterface::sig_changed_this_step(size_t pid) const
{
      slot_t slot = get_slot_(pid);
      if (slot.kind != SLOT_SIGNAL)
	    return false;

      __vpiSignal*sig = resolve_signal_index_(dynamic_cast<__vpiSignal*>(slot.handle), 0);
      if (!sig || !sig->node)
	    return false;

      vvp_wire_vec4*wire = dynamic_cast<vvp_wire_vec4*>(sig->node->fil);
      if (!wire)
	    return false;

      vvp_vector4_t pre, cur;
      wire->vec4_preponed_value(pre);
      wire->vec4_value(cur);
      return ! pre.eeq(cur);
}

void vvp_vinterface::get_vec4(size_t pid, vvp_vector4_t&val, size_t idx) const
{
      slot_t slot = get_slot_(pid);

	// An unpacked-array member: the element index selects the word.
      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (arr && idx < arr->get_size())
		  val = arr->get_word((unsigned)idx);
	    else
		  val = vvp_vector4_t();
	    return;
      }

      if (slot.kind == SLOT_DARRAY) {
	    vvp_darray*dar = darray_value_(slot.handle);
	    if (dar && idx < dar->get_size())
		  dar->get_word((unsigned)idx, val);
	    return;
      }

      if (slot.kind != SLOT_SIGNAL) {
	    val = vvp_vector4_t();
	    return;
      }

      __vpiSignal*sig = resolve_signal_index_(dynamic_cast<__vpiSignal*>(slot.handle), idx);
      vvp_signal_value*vsig = get_signal_value_(sig);
      if (!sig || !vsig) {
	    val = vvp_vector4_t();
	    return;
      }

      vsig->vec4_value(val);
}

void vvp_vinterface::set_real(size_t pid, double val, size_t idx)
{
      slot_t slot = get_slot_(pid);

      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (arr && idx < arr->get_size())
		  arr->set_word((unsigned)idx, val);
	    return;
      }

      if (slot.kind == SLOT_DARRAY) {
	    vvp_darray*dar = darray_value_(slot.handle);
	    if (!dar) return;
	    const size_t size = dar->get_size();
	    if (idx == size) {
		  vvp_queue*q = dynamic_cast<vvp_queue*>(dar);
		  if (!q) return;
		  uint64_t max_size = defn_ ? defn_->property_queue_max_size(pid) : 0;
		  q->set_word_max((unsigned)idx, val, max_size);
	    } else if (idx < size) {
		  dar->set_word((unsigned)idx, val);
	    }
	    return;
      }

      if (slot.kind != SLOT_REAL)
	    return;

      __vpiRealVar*var = dynamic_cast<__vpiRealVar*>(slot.handle);
      if (!var || !var->net)
	    return;

      vvp_net_ptr_t dest(var->net, 0);
      vvp_send_real(dest, val, vthread_get_wt_context());
}

double vvp_vinterface::get_real(size_t pid, size_t idx) const
{
      slot_t slot = get_slot_(pid);

      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (arr && idx < arr->get_size())
		  return arr->get_word_r((unsigned)idx);
	    return 0.0;
      }

      if (slot.kind == SLOT_DARRAY) {
	    vvp_darray*dar = darray_value_(slot.handle);
	    double val = 0.0;
	    if (dar && idx < dar->get_size()) {
		  dar->get_word((unsigned)idx, val);
		  return val;
	    }
	    return 0.0;
      }

      if (slot.kind != SLOT_REAL)
	    return 0.0;

      __vpiRealVar*var = dynamic_cast<__vpiRealVar*>(slot.handle);
      vvp_signal_value*vsig = get_real_value_(var);
      if (!vsig)
	    return 0.0;

      return vsig->real_value();
}

void vvp_vinterface::set_string(size_t pid, const std::string&val, size_t idx)
{
      slot_t slot = get_slot_(pid);

      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (arr && idx < arr->get_size())
		  arr->set_word((unsigned)idx, val);
	    return;
      }

      if (slot.kind == SLOT_DARRAY) {
	    vvp_darray*dar = darray_value_(slot.handle);
	    if (!dar) return;
	    const size_t size = dar->get_size();
	    if (idx == size) {
		  vvp_queue*q = dynamic_cast<vvp_queue*>(dar);
		  if (!q) return;
		  uint64_t max_size = defn_ ? defn_->property_queue_max_size(pid) : 0;
		  q->set_word_max((unsigned)idx, val, max_size);
	    } else if (idx < size) {
		  dar->set_word((unsigned)idx, val);
	    }
	    return;
      }

      if (slot.kind != SLOT_STRING)
	    return;

      __vpiBaseVar*var = resolve_basevar_index_(dynamic_cast<__vpiBaseVar*>(slot.handle), 0);
      if (!var || !var->get_net())
	    return;

      vvp_net_ptr_t dest(var->get_net(), 0);
      vvp_send_string(dest, val, vthread_get_wt_context());
}

std::string vvp_vinterface::get_string(size_t pid, size_t idx) const
{
      slot_t slot = get_slot_(pid);

      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (arr && idx < arr->get_size())
		  return arr->get_word_str((unsigned)idx);
	    return std::string();
      }

      if (slot.kind == SLOT_DARRAY) {
	    vvp_darray*dar = darray_value_(slot.handle);
	    std::string val;
	    if (dar && idx < dar->get_size()) {
		  dar->get_word((unsigned)idx, val);
		  return val;
	    }
	    return std::string();
      }

      if (slot.kind != SLOT_STRING)
	    return std::string();

      __vpiBaseVar*var = dynamic_cast<__vpiBaseVar*>(slot.handle);
      vvp_fun_signal_string*fun = get_string_fun_(var);
      if (!fun)
	    return std::string();

      return fun->get_string();
}

void vvp_vinterface::set_object(size_t pid, const vvp_object_t&val, size_t idx)
{
      slot_t slot = get_slot_(pid);

	// An OBJECT-element array member -- an unpacked array of structs.
	// The element index selects the word, exactly as for the vec4,
	// real and string element kinds.
      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (arr && idx < arr->get_size())
		  arr->set_word((unsigned)idx, val);
	    return;
      }

      if (slot.kind == SLOT_DARRAY) {
	    __vpiDarrayVar*var = dynamic_cast<__vpiDarrayVar*>(slot.handle);
	    if (!var || !var->get_net())
		  return;

	    vvp_net_ptr_t dest(var->get_net(), 0);
	    vvp_send_object(dest, val, vthread_get_wt_context());
	    return;
      }

      if (slot.kind != SLOT_OBJECT)
	    return;

      __vpiBaseVar*var = resolve_basevar_index_(dynamic_cast<__vpiBaseVar*>(slot.handle), idx);
      if (!var || !var->get_net())
	    return;

      vvp_net_ptr_t dest(var->get_net(), 0);
      vvp_send_object(dest, val, vthread_get_wt_context());
}

void vvp_vinterface::get_object(size_t pid, vvp_object_t&val, size_t idx) const
{
      slot_t slot = get_slot_(pid);

	// An OBJECT-element array member: without this, a struct-typed
	// array member reached through a handle read as null -- so
	// `vif.sarr[i].field' read zero, silently, while the same access
	// through the interface instance was correct.
      if (slot.kind == SLOT_ARRAY) {
	    __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
	    if (arr && idx < arr->get_size())
		  arr->get_word_obj((unsigned)idx, val);
	    else
		  val.reset();
	    return;
      }

      if (slot.kind == SLOT_DARRAY) {
	    val = get_container_object_(slot.handle);
	    return;
      }

      if (slot.kind != SLOT_OBJECT) {
	    val.reset();
	    return;
      }

      __vpiBaseVar*var = resolve_basevar_index_(dynamic_cast<__vpiBaseVar*>(slot.handle), idx);
      vvp_fun_signal_object*fun = get_object_fun_(var);
      if (!fun) {
	    val.reset();
	    return;
      }

      val = fun->get_object();
}

vvp_fun_edge_sa* vvp_vinterface::get_posedge_functor(size_t M, size_t word)
{
      slot_t slot = get_slot_(M);
      if (slot.kind == SLOT_ARRAY || slot.kind == SLOT_DARRAY) {
	    std::pair<size_t, size_t>key(M, word);
	    std::map<std::pair<size_t, size_t>, vvp_fun_edge_sa*>::iterator found =
		  array_posedge_functors_.find(key);
	    if (found != array_posedge_functors_.end())
		  return found->second;
	    vvp_fun_edge_sa*fun = new vvp_fun_edge_sa(vvp_edge_posedge);
	    vvp_net_t*edge_net = new vvp_net_t;
	    edge_net->fun = fun;
	    if (slot.kind == SLOT_DARRAY) {
		  attach_darray_edge_callback_(slot.handle, word, fun, edge_net);
	    } else {
		  __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
		  if (arr && word < arr->get_size())
			arr->attach_word_edge_probe((unsigned)word, edge_net);
	    }
	    array_posedge_functors_[key] = fun;
	    return fun;
      }
      if (M >= posedge_functors_.size())
	    posedge_functors_.resize(M + 1, nullptr);

      if (posedge_functors_[M] == nullptr) {
	    slot = get_slot_(M);
	    assert(slot.kind == SLOT_SIGNAL);
	    __vpiSignal*sig = dynamic_cast<__vpiSignal*>(slot.handle);
	    assert(sig && sig->node);

	    vvp_fun_edge_sa*fun = new vvp_fun_edge_sa(vvp_edge_posedge);
	    vvp_net_t*edge_net = new vvp_net_t;
	    edge_net->fun = fun;

	    seed_signal_functor_(sig, edge_net);
	    sig->node->link(vvp_net_ptr_t(edge_net, 0));
	    posedge_functors_[M] = fun;
      }

      return posedge_functors_[M];
}

vvp_fun_edge_sa* vvp_vinterface::get_negedge_functor(size_t M, size_t word)
{
      slot_t slot = get_slot_(M);
      if (slot.kind == SLOT_ARRAY || slot.kind == SLOT_DARRAY) {
	    std::pair<size_t, size_t>key(M, word);
	    std::map<std::pair<size_t, size_t>, vvp_fun_edge_sa*>::iterator found =
		  array_negedge_functors_.find(key);
	    if (found != array_negedge_functors_.end())
		  return found->second;
	    vvp_fun_edge_sa*fun = new vvp_fun_edge_sa(vvp_edge_negedge);
	    vvp_net_t*edge_net = new vvp_net_t;
	    edge_net->fun = fun;
	    if (slot.kind == SLOT_DARRAY) {
		  attach_darray_edge_callback_(slot.handle, word, fun, edge_net);
	    } else {
		  __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
		  if (arr && word < arr->get_size())
			arr->attach_word_edge_probe((unsigned)word, edge_net);
	    }
	    array_negedge_functors_[key] = fun;
	    return fun;
      }
      if (M >= negedge_functors_.size())
	    negedge_functors_.resize(M + 1, nullptr);

      if (negedge_functors_[M] == nullptr) {
	    slot = get_slot_(M);
	    assert(slot.kind == SLOT_SIGNAL);
	    __vpiSignal*sig = dynamic_cast<__vpiSignal*>(slot.handle);
	    assert(sig && sig->node);

	    vvp_fun_edge_sa*fun = new vvp_fun_edge_sa(vvp_edge_negedge);
	    vvp_net_t*edge_net = new vvp_net_t;
	    edge_net->fun = fun;

	    seed_signal_functor_(sig, edge_net);
	    sig->node->link(vvp_net_ptr_t(edge_net, 0));
	    negedge_functors_[M] = fun;
      }

      return negedge_functors_[M];
}

vvp_fun_anyedge_sa* vvp_vinterface::get_anyedge_functor(size_t M, size_t word)
{
      slot_t slot = get_slot_(M);
      if (slot.kind == SLOT_ARRAY || slot.kind == SLOT_DARRAY) {
	    std::pair<size_t, size_t>key(M, word);
	    std::map<std::pair<size_t, size_t>, vvp_fun_anyedge_sa*>::iterator found =
		  array_anyedge_functors_.find(key);
	    if (found != array_anyedge_functors_.end())
		  return found->second;
	    vvp_fun_anyedge_sa*fun = new vvp_fun_anyedge_sa;
	    vvp_net_t*edge_net = new vvp_net_t;
	    edge_net->fun = fun;
	    if (slot.kind == SLOT_DARRAY) {
		  attach_darray_edge_callback_(slot.handle, word, fun, edge_net);
	    } else {
		  __vpiArray*arr = dynamic_cast<__vpiArray*>(slot.handle);
		  if (arr && (word == static_cast<size_t>(-1)
			  || word < arr->get_size()))
			arr->attach_word_edge_probe((unsigned)word, edge_net);
	    }
	    array_anyedge_functors_[key] = fun;
	    return fun;
      }
      if (M >= anyedge_functors_.size())
	    anyedge_functors_.resize(M + 1, nullptr);

      if (anyedge_functors_[M] == nullptr) {
	    slot = get_slot_(M);
	    assert(slot.kind == SLOT_SIGNAL);
	    __vpiSignal*sig = dynamic_cast<__vpiSignal*>(slot.handle);
	    assert(sig && sig->node);

	    vvp_fun_anyedge_sa*fun = new vvp_fun_anyedge_sa;
	    vvp_net_t*edge_net = new vvp_net_t;
	    edge_net->fun = fun;

	    seed_signal_functor_(sig, edge_net);
	    sig->node->link(vvp_net_ptr_t(edge_net, 0));
	    anyedge_functors_[M] = fun;
      }

      return anyedge_functors_[M];
}

void vvp_vinterface::shallow_copy(const vvp_object*that)
{
      const vvp_vinterface*src = dynamic_cast<const vvp_vinterface*>(that);
      assert(src);
      scope_ = src->scope_;
      defn_ = src->defn_;
      slots_ = src->slots_;
}

vvp_object* vvp_vinterface::duplicate(void) const
{
      vvp_vinterface*tmp = new vvp_vinterface(scope_, defn_);
      tmp->slots_ = slots_;
      return tmp;
}
