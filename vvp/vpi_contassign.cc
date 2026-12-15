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

/*
 * Continuous assignment objects (IEEE 1800-2023 37.47). The behavior of
 * an assignment is the structural netlist; this object only describes
 * it. Its value is the value its driver last sent. A design that never
 * asks for a value-change callback pays nothing: the tap that records
 * the driver's output is installed when the first callback is placed.
 */

# include  "compile.h"
# include  "delay.h"
# include  "logic.h"
# include  "vpi_priv.h"
# include  "vvp_net.h"
# include  <cstdlib>
# include  <cstring>
# include  <vector>
# include  <algorithm>
# include  <map>
# include  <tuple>
# include  <climits>

/* vpi_user.h does not define these Annex K codes. */
static const int IEEE_vpiNetDeclAssign = 43;
static const int IEEE_vpiContAssignBit = 128;
static const int IEEE_vpiOffset = 60;

class __vpiContAssign;

/* A scalar view of one bit of a continuous assignment's driven value. */
class __vpiContAssignBit : public __vpiHandle {
    public:
      __vpiContAssignBit(__vpiContAssign*parent, unsigned offset)
      : parent_(parent), offset_(offset) { }

      int get_type_code(void) const override { return vpiContAssign; }
      int get_vpi_type_code(void) const override { return IEEE_vpiContAssignBit; }
      int vpi_get(int code) override;
      void vpi_get_value(p_vpi_value vp) override;
      vpiHandle vpi_handle(int code) override;
      __vpiContAssign* parent() const { return parent_; }
      unsigned offset() const { return offset_; }

    private:
      __vpiContAssign*parent_;
      unsigned offset_;
};

class contassign_bit_callback : public value_callback {
    public:
      explicit contassign_bit_callback(p_cb_data data);
      bool test_value_callback_ready(void) override;

    private:
      static PLI_INT32 dispatch(p_cb_data data);
      char value_;
      PLI_INT32 (*callback_)(p_cb_data);
      const PLI_BYTE8*user_data_;
      int format_;
};

/* A filter on the driver's own output that remembers the last value. */
class contassign_tap_fil : public vvp_net_fil_t {
    public:
      contassign_tap_fil() : have_vec_(false), have_real_(false), real_(0.0) { }

      prop_t filter_vec4(const vvp_vector4_t&val, vvp_vector4_t&,
			 unsigned, unsigned) override
      {
	    if (have_vec_ && vec_.size() == val.size() && vec_.eeq(val))
		  return PROP;
	    vec_ = val;
	    have_vec_ = true;
	    run_vpi_callbacks_in_boundary();
	    return PROP;
      }
      prop_t filter_vec8(const vvp_vector8_t&val, vvp_vector8_t&,
			 unsigned base, unsigned vwid) override
      {
	    vvp_vector4_t rep;
	    return filter_vec4(reduce4(val), rep, base, vwid);
      }
      prop_t filter_real(double&val) override
      {
	    if (have_real_ && real_ == val) return PROP;
	    real_ = val;
	    have_real_ = true;
	    run_vpi_callbacks_in_boundary();
	    return PROP;
      }

      void release(vvp_net_ptr_t, bool) override { }
      void release_pv(vvp_net_ptr_t, unsigned, unsigned, bool) override { }
      unsigned filter_size() const override { return vec_.size(); }
      void force_fil_vec4(const vvp_vector4_t&, const vvp_vector2_t&) override { }
      void force_fil_vec8(const vvp_vector8_t&, const vvp_vector2_t&) override { }
      void force_fil_real(double, const vvp_vector2_t&) override { }

	/* The value at installation, so the first send after it reports
	   only a real change. */
      void seed(const vvp_vector4_t&val)
      {
	    vec_ = val;
	    have_vec_ = true;
      }

      bool have_value() const { return have_vec_ || have_real_; }
      void get_value(struct t_vpi_value*vp) override
      {
	    if (have_real_)
		  vpip_real_get_value(real_, vp);
	    else
		  vpip_vec4_get_value(vec_, vec_.size(), false, vp);
      }

    private:
      bool have_vec_, have_real_;
      vvp_vector4_t vec_;
      double real_;
};

class __vpiContAssign : public __vpiHandle {
    public:
      __vpiContAssign(int flags, int str0, int str1, unsigned file_idx,
		      unsigned lineno, unsigned argc, vpiHandle*argv)
      : scope_(vpip_peek_current_scope()), argc_(argc), argv_(argv),
	driver_(0), tap_(0), flags_(flags), str0_(str0), str1_(str1),
	file_idx_(file_idx), lineno_(lineno) { }

      int get_type_code(void) const override { return vpiContAssign; }
      int vpi_get(int code) override;
      char* vpi_get_str(int code) override;
      void vpi_get_value(p_vpi_value vp) override;
      void vpi_get_delays(p_vpi_delay del) override;
      vpiHandle vpi_handle(int code) override;
      vpiHandle vpi_iterate(int code) override;

      bool add_value_callback(value_callback*cb);
      value_callback* add_bit_value_callback(unsigned offset, p_cb_data data);
      vpiHandle bit(unsigned offset);

	/* The handles may be resolved after construction, in place: the
	   l-value (flag 2), the r-value, then the delays (flag 4). */
      unsigned rhs_index() const { return (flags_ & 2) ? 1 : 0; }
      vpiHandle lhs() const
      { return (flags_ & 2) && argc_ >= 2 ? argv_[0] : 0; }
      vpiHandle rhs() const
      { return rhs_index() < argc_ ? argv_[rhs_index()] : 0; }
      unsigned delay_count() const
      { return (flags_ & 4) ? argc_ - rhs_index() - 1 : 0; }
      vpiHandle delay();

      __vpiScope*scope_;
      unsigned argc_;
      vpiHandle*argv_;
      vvp_net_t*driver_;
      contassign_tap_fil*tap_;
      int flags_, str0_, str1_;
      unsigned file_idx_, lineno_;
      std::vector<vpiHandle> bits_;
      vpiHandle delay_list_ = 0;
};

/* Several delays as one expression (37.1): a vpiOperation vpiListOp. */
class __vpiDelayList : public __vpiHandle {
    public:
      __vpiDelayList(unsigned n, vpiHandle*ops) : n_(n), ops_(ops) { }
      int get_type_code(void) const override { return vpiOperation; }
      int vpi_get(int code) override
      { return code == vpiOpType ? vpiListOp : vpiUndefined; }
      vpiHandle vpi_iterate(int code) override
      { return code == vpiOperand ? vpip_make_iterator(n_, ops_, false) : 0; }
    private:
      unsigned n_;
      vpiHandle*ops_;
};

/* 38.10 vpi_get_delays() on a continuous assignment (37.47): the delays
   the tool actually uses are those of the .delay functor driving it. An
   assignment without a delay has zero delays. */
void __vpiContAssign::vpi_get_delays(p_vpi_delay del)
{
      vvp_fun_delay*fun = driver_ ? dynamic_cast<vvp_fun_delay*>(driver_->fun) : 0;
      vvp_time64_t values[3] = {0, 0, 0};
      if (fun) {
	    values[0] = fun->get_delay(BIT4_0, BIT4_1);
	    values[1] = fun->get_delay(BIT4_1, BIT4_0);
	    values[2] = fun->get_delay(BIT4_0, BIT4_Z);
      }
      for (int idx = 0; idx < del->no_of_delays && idx < 3; idx += 1) {
	    if (del->time_type == vpiSimTime)
		  vpip_time_to_timestruct(del->da + idx, values[idx]);
	    else if (del->time_type == vpiScaledRealTime)
		  del->da[idx].real = vpip_time_to_scaled_real(values[idx], scope_);
      }
}

/* 37.47 vpiDelay, 37.1: one delay is its expression, several a list. */
vpiHandle __vpiContAssign::delay()
{
      unsigned n = delay_count();
      vpiHandle*ops = argv_ + rhs_index() + 1;
      if (n == 0) return 0;
      if (n == 1) return ops[0];
      if (!delay_list_) delay_list_ = new __vpiDelayList(n, ops);
      return delay_list_;
}

int __vpiContAssignBit::vpi_get(int code)
{
      switch (code) {
          case IEEE_vpiOffset:
            return offset_;
          case vpiSize:
          case vpiScalar:
            return 1;
          case vpiAutomatic:
            return 0;
          case vpiSigned:
          case vpiVector:
            return 0;
          default:
            return vpiUndefined;
      }
}

void __vpiContAssignBit::vpi_get_value(p_vpi_value vp)
{
      s_vpi_value full;
      full.format = vpiBinStrVal;
      parent_->vpi_get_value(&full);
      unsigned width = ::vpi_get(vpiSize, parent_);
      if (width == 0 || offset_ >= width) {
            vpip_vec4_get_value(vvp_vector4_t(1, BIT4_X), 1, false, vp);
            return;
      }
      vvp_vector4_t vec = vec4_from_vpi_value(&full, width);
      vvp_vector4_t bit(1, vec.value(offset_));
      vpip_vec4_get_value(bit, 1, false, vp);
}

vpiHandle __vpiContAssignBit::vpi_handle(int code)
{
      switch (code) {
          case vpiParent:
            return parent_;
          case vpiScope:
          case vpiModule:
            return parent_->vpi_handle(code);
          default:
            return 0;
      }
}

contassign_bit_callback::contassign_bit_callback(p_cb_data data)
: value_callback(data), value_(0), callback_(data->cb_rtn),
  user_data_(data->user_data), format_(data->value ? data->value->format
							  : vpiSuppressVal)
{
      s_vpi_value value;
      value.format = vpiBinStrVal;
      data->obj->vpi_get_value(&value);
      value_ = value.value.str[0];
      cb_data.cb_rtn = dispatch;
      cb_data.user_data = reinterpret_cast<const PLI_BYTE8*>(this);
	/* The driver filter normally supplies the whole assignment value. The
	   trampoline fills the caller's requested format from this bit handle. */
      cb_value.format = vpiSuppressVal;
}

PLI_INT32 contassign_bit_callback::dispatch(p_cb_data data)
{
      const contassign_bit_callback*obj =
	    reinterpret_cast<const contassign_bit_callback*>(data->user_data);
      s_vpi_value value;
      value.format = obj->format_;
      data->obj->vpi_get_value(&value);
      p_vpi_value save_value = data->value;
      const PLI_BYTE8*save_user_data = data->user_data;
      data->value = &value;
      data->user_data = obj->user_data_;
      PLI_INT32 result = obj->callback_(data);
      data->value = save_value;
      data->user_data = save_user_data;
      return result;
}

bool contassign_bit_callback::test_value_callback_ready(void)
{
      s_vpi_value value;
      value.format = vpiBinStrVal;
      cb_data.obj->vpi_get_value(&value);
      if (value_ == value.value.str[0])
            return false;
      value_ = value.value.str[0];
      return true;
}

int __vpiContAssign::vpi_get(int code)
{
      switch (code) {
	  case vpiStrength0:
	    return str0_;
	  case vpiStrength1:
	    return str1_;
	  case vpiLineNo:
	    return lineno_;
	  case vpiAutomatic:
	    return 0;
	  case vpiSize:
	    return lhs() ? ::vpi_get(vpiSize, lhs()) : ::vpi_get(vpiSize, rhs());
	  default:
	    if (code == IEEE_vpiNetDeclAssign)
		  return (flags_ & 1) != 0;
	    return vpiUndefined;
      }
}

char* __vpiContAssign::vpi_get_str(int code)
{
      if (code == vpiFile && file_idx_ < file_names.size())
	    return simple_set_rbuf_str(file_names[file_idx_]);
      return 0;
}

void __vpiContAssign::vpi_get_value(p_vpi_value vp)
{
	/* The driver's last output; before the first change after the
	   tap went in, the r-value read now. */
      if (tap_ && tap_->have_value()) {
	    tap_->get_value(vp);
	    return;
      }
	/* A staged time-zero driver delivers nothing until its first
	   Active event, so it reports Z until then (38.36.1, 38.36.3),
	   never its r-value. */
      vvp_fun_bufz_t0*t0 = driver_
	? dynamic_cast<vvp_fun_bufz_t0*>(driver_->fun) : 0;
      if (t0) {
	    vvp_vector4_t del;
	    if (t0->delivered_value(del)) {
		  vpip_vec4_get_value(del, del.size(), false, vp);
		  return;
	    }
	    int wid = ::vpi_get(vpiSize, lhs());
	    if (wid <= 0)
		  wid = ::vpi_get(vpiSize, rhs());
	    if (wid > 0)
		  vpip_vec4_get_value(vvp_vector4_t((unsigned)wid, BIT4_Z),
				   (unsigned)wid, false, vp);
	    return;
      }
      ::vpi_get_value(rhs(), vp);
}

vpiHandle __vpiContAssign::vpi_handle(int code)
{
      switch (code) {
	  case vpiLhs:
	    return lhs();
	  case vpiRhs:
	    return rhs();
	  case vpiDelay:
	    return delay();
	  case vpiParent:
	  case vpiScope:
	    return scope_;
	  case vpiModule:
	    return vpip_module(scope_);
	  default:
	    return 0;
      }
}

vpiHandle __vpiContAssign::bit(unsigned offset)
{
      if (bits_.empty()) {
            unsigned width = vpi_get(vpiSize);
            for (unsigned idx = 0; idx < width; ++idx)
                  bits_.push_back(new __vpiContAssignBit(this, idx));
      }
      return offset < bits_.size() ? bits_[offset] : 0;
}

vpiHandle __vpiContAssign::vpi_iterate(int code)
{
      if (code != vpiBit) return 0;
      unsigned width = vpi_get(vpiSize);
      vpiHandle*args = static_cast<vpiHandle*>(
	    calloc(width, sizeof(vpiHandle)));
      for (unsigned idx = 0; idx < width; ++idx)
            args[idx] = bit(idx);
      return vpip_make_iterator(width, args, true);
}

bool __vpiContAssign::add_value_callback(value_callback*cb)
{
      if (!driver_)
	    return false;
	/* A driver that is itself a signal reports through its own filter. */
      if (vvp_vpi_callback*fil = dynamic_cast<vvp_vpi_callback*>(driver_->fil)) {
	    if (!tap_ || fil != tap_) {
		  fil->add_vpi_callback(cb);
		  return true;
	    }
      }
      if (!driver_->fil) {
	    tap_ = new contassign_tap_fil;
	    vvp_fun_bufz_t0*t0 = dynamic_cast<vvp_fun_bufz_t0*>(driver_->fun);
	    if (t0) {
		/* The staged-delivery driver reads as Z until its
		   time-zero Active event delivers, so seed the tap from
		   the delivered state, not the r-value (38.36.1,
		   38.36.3). */
		  vvp_vector4_t del;
		  if (t0->delivered_value(del)) {
			tap_->seed(del);
		  } else {
			int wid = ::vpi_get(vpiSize, lhs());
			if (wid <= 0)
			  wid = ::vpi_get(vpiSize, rhs());
			if (wid > 0)
			  tap_->seed(vvp_vector4_t((unsigned)wid, BIT4_Z));
		  }
	    } else {
		  s_vpi_value val;
		  val.format = vpiObjTypeVal;
		  ::vpi_get_value(rhs(), &val);
		  int wid = ::vpi_get(vpiSize, rhs());
		  if (val.format == vpiVectorVal && wid > 0)
			tap_->seed(vec4_from_vpi_value(&val, wid));
	    }
	    driver_->fil = tap_;
      }
      tap_->add_vpi_callback(cb);
      return true;
}

value_callback* __vpiContAssign::add_bit_value_callback(unsigned offset,
								 p_cb_data data)
{
      if (!driver_ || offset >= static_cast<unsigned>(vpi_get(vpiSize)))
            return 0;
      contassign_bit_callback*bit_cb = new contassign_bit_callback(data);
      if (add_value_callback(bit_cb))
            return bit_cb;
      delete bit_cb;
      return 0;
}

bool vpip_contassign_add_callback(vpiHandle ref, value_callback*cb)
{
      __vpiContAssign*obj = dynamic_cast<__vpiContAssign*>(ref);
      return obj && obj->add_value_callback(cb);
}

value_callback* vpip_contassign_add_bit_callback(vpiHandle ref, p_cb_data data)
{
      __vpiContAssignBit*bit = dynamic_cast<__vpiContAssignBit*>(ref);
      return bit ? bit->parent()->add_bit_value_callback(bit->offset(), data) : 0;
}

void vpip_contassign_set_driver(vpiHandle ref, vvp_net_t*net)
{
      if (__vpiContAssign*obj = dynamic_cast<__vpiContAssign*>(ref))
	    obj->driver_ = net;
}

vpiHandle vpip_make_contassign(int flags, int str0, int str1,
			       unsigned file_idx, unsigned lineno,
			       unsigned argc, vpiHandle*argv)
{
      if (argc == 0) {
	    free(argv);
	    return 0;
      }
      vpiHandle obj = new __vpiContAssign(flags, str0, str1, file_idx, lineno,
					  argc, argv);
      vpip_attach_to_current_scope(obj);
      return obj;
}

/*
 * Drivers and loads (IEEE 1800-2023 37.16, 37.21, 37.46). The objects that
 * drive or load a net or variable are indexed from the VPI records on the
 * first iteration: a design that never asks pays nothing.
 */

/* One object an assignment or port touches: a signal, or a word of an
   array, and the canonical bits of it (lo < 0 for all of them). */
struct conn_ref_ {
      vpiHandle root;
      long word;
      long lo, hi;
};

/* A live leaf of a force/release concatenation LHS. The base handle
   keeps the declared name, bounds, and live four-state value; this
   wrapper only supplies the concat operation as vpiParent. */
class __vpiForceOperand : public __vpiHandle {
    public:
      __vpiForceOperand(vpiHandle base, vpiHandle parent)
      : base_(base), parent_(parent) { }
      int get_type_code(void) const override
      {
	 __vpiPV*pv = dynamic_cast<__vpiPV*>(base_);
	 if (pv && pv->width == 1) return vpiBitSelect;
	 return base_->get_type_code();
      }
      int vpi_get(int code) override { return base_->vpi_get(code); }
      char* vpi_get_str(int code) override
      {
	 __vpiPV*pv = dynamic_cast<__vpiPV*>(base_);
	 if (pv && pv->width == 1
	     && (code == vpiName || code == vpiFullName)) {
	       const char*nm = pv->parent
			 ? ::vpi_get_str(code, pv->parent) : 0;
	       if (!nm) return 0;
	       size_t len = strlen(nm) + 32;
	       char*buf = static_cast<char*>(malloc(len));
	       snprintf(buf, len, "%s[%d]", nm, base_->vpi_get(vpiLeftRange));
	       char*res = simple_set_rbuf_str(buf);
	       free(buf);
	       return res;
	 }
	 return base_->vpi_get_str(code);
      }
      void vpi_get_value(p_vpi_value val) override
      { base_->vpi_get_value(val); }
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override
      { return base_->vpi_put_value(val, flags); }
      vpiHandle vpi_handle(int code) override
      {
	 if (code == vpiParent) return parent_;
	 return base_->vpi_handle(code);
      }
    private:
      vpiHandle base_;
      vpiHandle parent_;
};

/* A vpiOperation/vpiConcatOp for a force/release LHS (37.77/37.79).
   Its operands are in source order and keep the nested grouping. */
class __vpiForceConcat : public __vpiHandle {
    public:
      explicit __vpiForceConcat(vpiHandle parent) : parent_(parent) { }
      int get_type_code(void) const override { return vpiOperation; }
      int vpi_get(int code) override
      {
	 if (code == vpiOpType) return vpiConcatOp;
	 return __vpiHandle::vpi_get(code);
      }
      vpiHandle vpi_iterate(int code) override
      {
	 if (code != vpiOperand || kids_.empty()) return 0;
	 vpiHandle*args = static_cast<vpiHandle*>(
		 malloc(sizeof(vpiHandle) * kids_.size()));
	 for (size_t idx = 0 ; idx < kids_.size() ; idx += 1)
	       args[idx] = kids_[idx];
	 return vpip_make_iterator(static_cast<unsigned>(kids_.size()),
				   args, false);
      }
      vpiHandle vpi_handle(int code) override
      {
	 if (code == vpiParent) return parent_;
	 return __vpiHandle::vpi_handle(code);
      }
      void add_kid(vpiHandle kid) { kids_.push_back(kid); }
    private:
      vpiHandle parent_;
      std::vector<vpiHandle> kids_;
};

struct force_conn_;

struct conn_item_ {
      vpiHandle obj;
      __vpiScope*module;
      bool drives;
      bool joins;	/* a port connecting one whole net to another */
      std::vector<conn_ref_> refs;
	/* A force or assign statement: counts only while it is active. */
      force_conn_*stmt;
};

/* What a force, release, assign or deassign statement drives and reads
   (.vpi_force_conn). Only an active force or assign is a driver or load
   (37.16 details 14 and 15); forces and assigns are separate layers. */
struct force_conn_ {
      vpiHandle identity;	/* the %file_line statement identity */
      vpiHandle node;		/* the statement tree node, or nil */
      __vpiScope*scope;
      int type;
	/* The l-values, then the r-value (if any). The handles are resolved
	   in place after the record is compiled, so the array is kept. */
      unsigned nlval, argc;
      vpiHandle*argv;
      bool active;

      vpiHandle lval(unsigned idx) const { return argv[idx]; }
      vpiHandle rval() const { return argc > nlval ? argv[nlval] : 0; }
};

static std::vector<force_conn_*> force_conns_;

struct force_operand_node_ {
      bool concat;
      unsigned parent;
      unsigned argc;
      vpiHandle*argv;
      std::vector<unsigned> children;
};

struct force_operand_record_ {
      uint64_t stmt_id;
      __vpiScope*scope;
      vpiHandle identity;
      vpiHandle node;
      bool valid;
      bool have_root;
      unsigned root_id;
      std::map<unsigned, force_operand_node_*> nodes;
      vpiHandle root;

      force_operand_record_()
      : stmt_id(0), scope(0), identity(0), node(0), valid(true),
        have_root(false), root_id(0), root(0) { }
};

static std::vector<force_operand_record_*> force_operands_;

/* ponytail: each query scans the whole index (and once more per joined
   net); key it by root object if iterating over many nets gets slow. */
static std::vector<conn_item_> conn_index_;
static std::vector<__vpiModPath*> conn_paths_;
static std::set<__vpiInterModPathDelay*> conn_intermodpaths_;
static std::map<vpiHandle, std::vector<conn_ref_>> conn_mediated_;
static std::set<vpiHandle> conn_stage_ports_;
static std::set<vpiHandle> conn_stage_bridges_;
static std::vector<std::vector<conn_ref_>> conn_output_aliases_;
static bool conn_built_ = false;

void vpip_index_intermodpath(__vpiInterModPathDelay*device)
{
      if (conn_intermodpaths_.insert(device).second)
	    conn_built_ = false;
}

static long conn_int_(vpiHandle ref)
{
      s_vpi_value val;
      val.format = vpiIntVal;
      ::vpi_get_value(ref, &val);
      return val.value.integer;
}

static __vpiScope*conn_module_(__vpiScope*scope)
{
      while (scope && scope->get_type_code() != vpiModule)
	    scope = scope->scope;
      return scope;
}

/* The root object and bits one handle names; false for a constant or a
   handle the index cannot trace. */
static bool conn_ref_of_(vpiHandle ref, conn_ref_&res)
{
      if (!ref) return false;
      res.word = -1;
      res.lo = res.hi = -1;

      vpiHandle array;
      unsigned word;
      if (vpip_array_word_of(ref, array, word)) {
	    res.root = array;
	    res.word = word;
	    return true;
      }
      if (dynamic_cast<__vpiArray*>(ref)) {
	    res.root = ref;
	    return true;
      }
      if (__vpiBit::as_bit_t*as_bit = dynamic_cast<__vpiBit::as_bit_t*>(ref)) {
	    __vpiBit*bit = reinterpret_cast<__vpiBit*>(as_bit);
	    __vpiSignal*sig = bit->get_parent();
	    if (!conn_ref_of_(sig, res)) return false;
	    res.lo = res.hi = sig->value_base + bit->get_norm_index();
	    return true;
      }
      if (__vpiSignal*sig = dynamic_cast<__vpiSignal*>(ref)) {
	    __vpiSignal*root = sig;
	    while (root->packed_view_parent) root = root->packed_view_parent;
	    if (root != sig) {
		  if (!conn_ref_of_(root, res)) return false;
		  res.lo = sig->value_base;
		  res.hi = sig->value_base + sig->width() - 1;
		  return true;
	    }
	    res.root = sig;
	    return true;
      }
	/* A constant part of a signal (&PV<label, base, width>). */
      if (__vpiPV*pv = dynamic_cast<__vpiPV*>(ref)) {
	    if (pv->sbase || !conn_ref_of_(pv->parent, res)) return false;
	    long base = res.lo < 0 ? 0 : res.lo;
	    res.lo = base + pv->tbase;
	    res.hi = res.lo + (long)pv->width - 1;
	    return true;
      }
	/* A constant select of a whole vector (37.58, 37.59). */
      int type = ref->get_type_code();
      if (type == vpiBitSelect || type == vpiPartSelect) {
	    vpiHandle parent = ref->vpi_handle(vpiParent);
	    __vpiSignal*sig = dynamic_cast<__vpiSignal*>(parent);
	    if (!sig || !conn_ref_of_(parent, res)) return false;
	    long left, right;
	    if (type == vpiBitSelect) {
		  vpiHandle idx = ref->vpi_handle(vpiIndex);
		  if (!idx) return false;
		  left = right = conn_int_(idx);
	    } else {
		  vpiHandle lh = ref->vpi_handle(vpiLeftRange);
		  vpiHandle rh = ref->vpi_handle(vpiRightRange);
		  if (!lh || !rh) return false;
		  left = conn_int_(lh);
		  right = conn_int_(rh);
	    }
	    long msb = sig->msb.get_value(), lsb = sig->lsb.get_value();
	    long a = msb >= lsb ? left - lsb : lsb - left;
	    long b = msb >= lsb ? right - lsb : lsb - right;
	    long base = res.lo < 0 ? 0 : res.lo;
	    res.lo = base + (a < b ? a : b);
	    res.hi = base + (a < b ? b : a);
	    return true;
      }
      return false;
}

/* Every object an expression reads or writes. */
static void conn_refs_(vpiHandle ref, std::vector<conn_ref_>&out)
{
      unsigned nops;
      vpiHandle*ops;
      if (vpip_lazy_expr_operands(ref, nops, ops)) {
	    for (unsigned idx = 0; idx < nops; idx += 1)
		  conn_refs_(ops[idx], out);
	    return;
      }
      conn_ref_ res;
      if (conn_ref_of_(ref, res)) out.push_back(res);
}

static void conn_add_(vpiHandle obj, __vpiScope*module, bool drives,
		      bool joins, vpiHandle expr, force_conn_*stmt = 0)
{
      conn_item_ item;
      item.obj = obj;
      item.module = module;
      item.drives = drives;
      item.joins = joins;
      item.stmt = stmt;
      conn_refs_(expr, item.refs);
      if (!item.refs.empty()) conn_index_.push_back(item);
}

static bool conn_is_net_(vpiHandle ref)
{
      return ref && dynamic_cast<__vpiSignal*>(ref)
	    && ref->get_type_code() == vpiNet;
}

static bool conn_range_(vpiHandle expr, unsigned base, unsigned width, conn_ref_&ref)
{
      if (!width || !conn_ref_of_(expr, ref)) return false;
      ref.lo = (ref.lo < 0 ? 0 : ref.lo) + base;
      ref.hi = ref.lo + width - 1;
      return true;
}

static void conn_scan_scope_(__vpiScope*scope)
{
      for (vpiHandle item : scope->intern) {
	    if (__vpiScope*child = dynamic_cast<__vpiScope*>(item)) {
		  conn_scan_scope_(child);
		  continue;
	    }
	    if (__vpiContAssign*ca = dynamic_cast<__vpiContAssign*>(item)) {
		  __vpiScope*module = conn_module_(ca->scope_);
		  if (ca->lhs()) conn_add_(ca, module, true, false, ca->lhs());
		  conn_add_(ca, module, false, false, ca->rhs());
		  continue;
	    }
	    if (__vpiModPath*path = dynamic_cast<__vpiModPath*>(item)) {
		  conn_paths_.push_back(path);
		  continue;
	    }
	    if (auto*terms = vpip_primitive_terms(item)) {
		  for (vpiHandle term : *terms) {
			unsigned base;
			vpiHandle net = vpip_primitive_term_net(term, base);
			conn_ref_ ref;
			if (!net || !conn_range_(net, base, term->vpi_get(vpiSize), ref))
			      continue;
			int dir = term->vpi_get(vpiDirection);
			__vpiScope*module = conn_module_(scope);
			if (dir != vpiInput)
			      conn_index_.push_back({term, module, true, false, {ref}, 0});
			if (dir != vpiOutput)
			      conn_index_.push_back({term, module, false, false, {ref}, 0});
		  }
		  continue;
	    }
	    vpiPortInfo*port = dynamic_cast<vpiPortInfo*>(item);
	    if (!port) continue;
	    int dir = port->get_direction();
	    bool in = dir == vpiInput || dir == vpiInout;
	    bool out = dir == vpiOutput || dir == vpiInout;
	    vpiHandle low = port->vpi_handle(vpiLowConn);
	    vpiHandle high = port->vpi_handle(vpiHighConn);
	    bool joins = conn_is_net_(low) && conn_is_net_(high)
		  && low->vpi_get(vpiSize) == high->vpi_get(vpiSize);
	      /* 37.16 detail 17: seen from a net inside the module, an input
		 port drives it and an output port loads it. */
	    __vpiScope*module = conn_module_(scope);
	    if (low && in) conn_add_(port, module, true, joins, low);
	    if (low && out) conn_add_(port, module, false, joins, low);
	      /* Seen from the instantiating module the roles swap: the
		 actual of an input port is a load (37.46 detail 1). */
	    __vpiScope*outer = conn_module_(scope->scope);
	    if (high && in) conn_add_(port, outer, false, joins, high);
	    if (high && out) conn_add_(port, outer, true, joins, high);
      }
}

static void conn_build_modpaths_();

static void conn_build_(void)
{
      if (conn_built_) return;
      conn_built_ = true;
      conn_index_.clear();
      conn_paths_.clear();
      conn_mediated_.clear();
      conn_stage_ports_.clear();
      conn_stage_bridges_.clear();
      conn_output_aliases_.clear();
      vpiHandle*table;
      unsigned ntable;
      vpip_make_root_iterator(table, ntable);
      for (unsigned idx = 0; idx < ntable; idx += 1)
	    if (__vpiScope*scope = dynamic_cast<__vpiScope*>(table[idx]))
		  conn_scan_scope_(scope);
      for (force_conn_*rec : force_conns_) {
	    if (!rec->nlval) continue;
	    if (!rec->type && rec->identity)
		  rec->type = rec->identity->get_type_code();
	    if (rec->type != vpiForce && rec->type != vpiAssignStmt) continue;
	    vpiHandle obj = rec->node ? rec->node : rec->identity;
	    __vpiScope*module = conn_module_(rec->scope);
	    for (unsigned idx = 0; idx < rec->nlval; idx += 1)
		  conn_add_(obj, module, true, false, rec->lval(idx), rec);
	    if (rec->rval())
		  conn_add_(obj, module, false, false, rec->rval(), rec);
      }

      for (__vpiInterModPathDelay*device : conn_intermodpaths_) {
	    /* Replace only the delayed port's direct connection. Other
	       loads of the actual remain joined as before. */
	    conn_stage_bridges_.insert(device->path.port2);
	    conn_add_(&device->delay_term_in, conn_module_(device->scope->scope),
		      false, false, device->actual);
	    conn_add_(&device->delay_term_out, conn_module_(device->scope),
		      true, false, device->formal);
      }
      conn_build_modpaths_();
}

static bool conn_overlap_(const conn_ref_&a, const conn_ref_&b)
{
      if (a.root != b.root) return false;
      if (a.word >= 0 && b.word >= 0 && a.word != b.word) return false;
      if (a.lo < 0 || b.lo < 0) return true;
      return a.lo <= b.hi && b.lo <= a.hi;
}

static bool conn_touches_(const conn_item_&item, const conn_ref_&ref)
{
      for (const conn_ref_&cur : item.refs)
	    if (conn_overlap_(cur, ref)) return true;
      return false;
}

static __vpiScope*conn_root_module_(vpiHandle root);

/* Walk joined ports with the same canonical bit offsets. A port that
   supplies a stage's input is itself a driver, and separates the sides. */
static void conn_joined_nets_(std::vector<conn_ref_>&nets)
{
      using range = std::tuple<long, long, long>;
      std::map<vpiHandle, std::set<range>> visited;
      for (const conn_ref_&ref : nets)
	    visited[ref.root].emplace(ref.word, ref.lo, ref.hi);
      for (size_t pos = 0; pos < nets.size(); ++pos) {
	    const conn_ref_ cur = nets[pos];
	    auto add = [&](conn_ref_ other) {
		  other.lo = cur.lo;
		  other.hi = cur.hi;
		  if (visited[other.root].emplace(other.word, other.lo, other.hi).second)
			nets.push_back(other);
	    };
	    for (const auto&aliases : conn_output_aliases_) {
		  auto same_word = [&](const conn_ref_&ref) {
			return cur.root == ref.root && cur.word == ref.word;
		  };
		  if (std::any_of(aliases.begin(), aliases.end(), same_word))
			for (const conn_ref_&alias : aliases) add(alias);
	    }
	    for (const conn_item_&item : conn_index_) {
		  if (!item.joins || conn_stage_ports_.count(item.obj)
		      || conn_stage_bridges_.count(item.obj)
		      || !conn_touches_(item, cur)) continue;
		  vpiHandle low = item.obj->vpi_handle(vpiLowConn);
		  vpiHandle high = item.obj->vpi_handle(vpiHighConn);
		  for (vpiHandle side : {low, high}) {
			conn_ref_ other;
			if (conn_ref_of_(side, other)) add(other);
		  }
	    }
      }
}

static std::vector<conn_ref_> conn_stage_outputs_(__vpiModPath*path)
{
      std::vector<conn_ref_> nets;
      for (const auto&edge : path->connections) {
	    conn_ref_ ref;
	    if (edge.output && conn_range_(edge.obj, edge.net_base, edge.width, ref))
		  nets.push_back(ref);
      }
	/* Images predating .modpath_conn carry just the destination. */
      if (nets.empty()) conn_refs_(path->path_term_out.expr, nets);
      return nets;
}

static void conn_build_modpaths_()
{
      for (__vpiModPath*path : conn_paths_) {
	    for (const auto&edge : path->connections)
		  if (edge.obj->get_type_code() == vpiPort)
			conn_stage_ports_.insert(edge.obj);
	    auto aliases = conn_stage_outputs_(path);
	    if (aliases.size() > 1)
		  conn_output_aliases_.push_back(std::move(aliases));
      }

	/* An output buffer can carry an inner output net into an outer
	   specify stage. If the same two nets are described as a joined
	   port, that port must not bypass the stage in either direction. */
      for (__vpiModPath*path : conn_paths_)
	    for (const auto&src : path->connections) {
		  if (src.output || src.obj->get_type_code() != vpiNet || src.net_base)
			continue;
		  for (const conn_item_&item : conn_index_) {
			if (!item.joins || !item.drives || conn_stage_bridges_.count(item.obj))
			      continue;
			auto*port = static_cast<vpiPortInfo*>(item.obj);
			if (src.width != static_cast<unsigned>(port->get_width())) continue;
			vpiHandle pre = port->vpi_handle(port->get_direction() == vpiInput
							? vpiHighConn : vpiLowConn);
			if (src.obj != pre) continue;
			vpiHandle post = port->vpi_handle(port->get_direction() == vpiInput
							 ? vpiLowConn : vpiHighConn);
			for (const auto&out : path->connections)
			      if (out.output && out.obj == post && !out.net_base
				  && out.width == src.width) {
				    conn_stage_bridges_.insert(port);
				    break;
			      }
		  }
	    }

      for (__vpiModPath*path : conn_paths_) {
	    __vpiScope*module = conn_module_(path->scope);
	    auto dest = conn_stage_outputs_(path);
	    if (!dest.empty())
		  conn_index_.push_back({&path->delay_term_out, module, true, false, dest, 0});
	    for (const auto&src : path->connections) {
		  if (src.output) continue;
		  if (src.obj->get_type_code() == vpiNet) {
			conn_ref_ ref;
			if (conn_range_(src.obj, src.net_base, src.width, ref))
			      conn_index_.push_back({&path->delay_term_in,
				  conn_root_module_(ref.root), false, false, {ref}, 0});
			continue;
		  }

		    /* Remove only the source object's mediated destination
		       range, including the names reached through joined ports. */
		  std::vector<conn_ref_> mediated;
		  for (const auto&out : path->connections) {
			if (!out.output) continue;
			unsigned lo = std::max(out.base, src.base);
			unsigned hi = std::min(out.base + out.width, src.base + src.width);
			conn_ref_ ref;
			if (lo < hi && conn_range_(out.obj, out.net_base + lo - out.base,
						   hi - lo, ref))
			      mediated.push_back(ref);
		  }
		  conn_joined_nets_(mediated);
		  auto&ranges = conn_mediated_[src.obj];
		  ranges.insert(ranges.end(), mediated.begin(), mediated.end());
	    }
      }
      for (auto&entry : conn_mediated_)
	    std::sort(entry.second.begin(), entry.second.end(),
		      [](const conn_ref_&a, const conn_ref_&b) { return a.lo < b.lo; });
}

static __vpiScope*conn_root_module_(vpiHandle root)
{
      if (__vpiArrayBase*array = dynamic_cast<__vpiArrayBase*>(root))
	    return conn_module_(array->get_scope());
      return conn_module_(dynamic_cast<__vpiScope*>(::vpi_handle(vpiScope, root)));
}

/* Check whether the intersection still contains any direct connection
   after subtracting the ranges routed through delay stages. */
static bool conn_driver_touches_(const conn_item_&item, const conn_ref_&query)
{
      auto pos = conn_mediated_.find(item.obj);
      if (pos == conn_mediated_.end()) return conn_touches_(item, query);

      for (const conn_ref_&ref : item.refs) {
	    if (!conn_overlap_(ref, query)) continue;
	    long lo = std::max(0L, std::max(ref.lo, query.lo));
	    long word = ref.word < 0 ? query.word : ref.word;
	    long hi = LONG_MAX;
	    if (auto*sig = dynamic_cast<__vpiSignal*>(ref.root))
		  hi = static_cast<long>(sig->width()) - 1;
	    else if (auto*array = dynamic_cast<__vpiArray*>(ref.root)) {
		  if (array->nets && word >= 0 && static_cast<unsigned long>(word) < array->get_size())
			if (auto*element = dynamic_cast<__vpiSignal*>(array->nets[word]))
			      hi = static_cast<long>(element->width()) - 1;
	    }
	    if (ref.hi >= 0) hi = std::min(hi, ref.hi);
	    if (query.hi >= 0) hi = std::min(hi, query.hi);
	    for (const conn_ref_&mask : pos->second)
		  if (mask.root == ref.root && mask.word == word
		      && mask.lo <= lo && mask.hi >= lo) {
			if (mask.hi >= hi) {
			      hi = -1;
			      break;
			}
			lo = mask.hi + 1;
		  }
	    if (lo <= hi) return true;
      }
      return false;
}

static void conn_append_(vpiHandle obj, std::vector<vpiHandle>&found)
{
      if (std::find(found.begin(), found.end(), obj) == found.end())
	    found.push_back(obj);
}

static vpiHandle conn_iterator_(const std::vector<vpiHandle>&found)
{
      if (found.empty()) return 0;
      auto*args = static_cast<vpiHandle*>(calloc(found.size(), sizeof(vpiHandle)));
      std::copy(found.begin(), found.end(), args);
      return vpip_make_iterator(found.size(), args, true);
}

static void conn_collect_(const std::vector<conn_ref_>&nets, bool drives,
			   bool local, __vpiScope*module, std::vector<vpiHandle>&found)
{
      for (const conn_item_&item : conn_index_) {
	    if (item.drives != drives) continue;
	    if (item.stmt && !item.stmt->active) continue;
	    if (conn_stage_bridges_.count(item.obj)) continue;
	    if (local ? item.module != module
		      : (item.joins && !conn_stage_ports_.count(item.obj))) continue;
	    for (const conn_ref_&ref : nets) {
		  bool hit = drives ? conn_driver_touches_(item, ref) : conn_touches_(item, ref);
		  if (!hit) continue;
		  conn_append_(item.obj, found);
		  break;
	    }
      }
}

vpiHandle __vpiModPath::term_iterate(bool input, int code)
{
      if (code != (input ? vpiDriver : vpiLoad)) return 0;
      conn_build_();
      std::vector<conn_ref_> nets;
      std::vector<vpiHandle> found;
      if (!input) {
	    nets = conn_stage_outputs_(this);
      } else {
	    for (const auto&edge : connections) {
		  if (edge.output) continue;
		  if (edge.obj->get_type_code() != vpiNet)
			conn_append_(edge.obj, found);
		  else {
			conn_ref_ ref;
			if (conn_range_(edge.obj, edge.net_base, edge.width, ref))
			      nets.push_back(ref);
		  }
	    }
      }
      if (!nets.empty()) {
	    conn_joined_nets_(nets);
	    conn_collect_(nets, input, false, nullptr, found);
      }
      return conn_iterator_(found);
}

vpiHandle __vpiInterModPathDelay::term_iterate(bool input, int code)
{
      if (code != (input ? vpiDriver : vpiLoad)) return 0;
      conn_build_();
      std::vector<conn_ref_> nets;
      conn_refs_(input ? actual : formal, nets);
      conn_joined_nets_(nets);
      std::vector<vpiHandle> found;
      conn_collect_(nets, input, false, nullptr, found);
      return conn_iterator_(found);
}

/* vpiUse (37.58 details 1 and 2): every continuous assignment, port and
   force or assign statement in which the object appears, read or written.
   A use of the whole vector, or of a select containing the bit, is a use
   of the bit; uses are not followed through ports. */
static vpiHandle conn_uses_(const conn_ref_&query)
{
      conn_build_();
      std::vector<vpiHandle> found;
      for (const conn_item_&item : conn_index_) {
	    int type = item.obj->get_type_code();
	    if (type == vpiPrimTerm || (type == vpiDelayTerm && !item.drives)) continue;
	    if (!conn_touches_(item, query)) continue;
	    conn_append_(item.obj, found);
      }
      return conn_iterator_(found);
}

vpiHandle vpip_conn_iterate(int code, vpiHandle ref)
{
      bool local = code == vpiLocalDriver || code == vpiLocalLoad;
      bool drives = code == vpiDriver || code == vpiLocalDriver;
      if (code == vpiUse) {
	    conn_ref_ query;
	    return conn_ref_of_(ref, query) ? conn_uses_(query) : 0;
      }
      if (!local && code != vpiDriver && code != vpiLoad) return 0;
      conn_ref_ query;
      if (!conn_ref_of_(ref, query)) return 0;
	/* 37.21 defines only vpiDriver and vpiLoad for variables. */
      __vpiArray*array = dynamic_cast<__vpiArray*>(query.root);
      bool net = array ? array->nets != 0
	    : query.root->get_type_code() == vpiNet;
      if (local && !net) return 0;
      conn_build_();

	/* The nets that are one simulated net with this one: whole nets
	   joined through ports (37.16 details 4 and 22). Local iteration
	   stays inside the net's own module instance. */
      std::vector<conn_ref_> nets(1, query);
      if (!local) conn_joined_nets_(nets);
      std::vector<vpiHandle> found;
      conn_collect_(nets, drives, local, conn_root_module_(query.root), found);
      return conn_iterator_(found);
}

static vpiHandle force_operand_stmt_node_(__vpiScope*scope, uint64_t id)
{
      for ( ; scope ; scope = scope->scope) {
	    std::map<uint64_t, vpiHandle>::iterator found =
		  scope->statement_node_by_id.find(id);
	    if (found != scope->statement_node_by_id.end())
		  return found->second;
      }
      return 0;
}

static void force_operand_error_(void)
{
      yyerror("invalid .vpi_force_operand metadata");
      compile_errors += 1;
}

void compile_vpi_force_operand(unsigned node_id, unsigned parent_id,
			       uint64_t stmt_id, long kind, char*label,
			       unsigned argc, vpiHandle*argv)
{
      if (node_id == 0 || stmt_id == 0 || label == 0
	  || (kind != 0 && kind != 1)) {
	    free(label);
	    force_operand_error_();
	    return;
      }
      __vpiScope*scope = vpip_peek_current_scope();
      force_operand_record_*rec = 0;
      for (size_t idx = 0 ; idx < force_operands_.size() ; idx += 1)
	    if (force_operands_[idx]->stmt_id == stmt_id
		&& force_operands_[idx]->scope == scope) {
		  rec = force_operands_[idx];
		  break;
	    }
      bool label_consumed = false;
      if (!rec) {
	    rec = new force_operand_record_;
	    rec->stmt_id = stmt_id;
	    rec->scope = scope;
	    rec->node = force_operand_stmt_node_(scope, stmt_id);
	    int type = rec->node ? rec->node->get_type_code() : vpiUndefined;
	    if (!rec->node || (type != vpiForce && type != vpiRelease)) {
		  rec->valid = false;
		  force_operand_error_();
	    } else {
		  compile_vpi_lookup(&rec->identity, label);
		  label_consumed = true;
	    }
	    force_operands_.push_back(rec);
      }
      if (!label_consumed) free(label);
      if (!rec->valid) return;
      if (rec->nodes.find(node_id) != rec->nodes.end()
	  || (kind == 0 && argc != 0) || (kind == 1 && argc != 1)) {
	    rec->valid = false;
	    force_operand_error_();
	    return;
      }
      if (parent_id == 0) {
	    if (rec->have_root) {
		  rec->valid = false;
		  force_operand_error_();
		  return;
	    }
	    rec->have_root = true;
	    rec->root_id = node_id;
      } else {
	    std::map<unsigned, force_operand_node_*>::iterator par =
		  rec->nodes.find(parent_id);
	    if (par == rec->nodes.end() || !par->second->concat) {
		  rec->valid = false;
		  force_operand_error_();
		  return;
	    }
	    par->second->children.push_back(node_id);
      }
      force_operand_node_*node = new force_operand_node_;
      node->concat = kind == 0;
      node->parent = parent_id;
      node->argc = argc;
      node->argv = argv;
      rec->nodes[node_id] = node;
}

void compile_vpi_force_conn(char*label, uint64_t stmt_id, unsigned long nlval,
			    unsigned argc, vpiHandle*argv)
{
	/* A metadata-only record carries the RHS and zero l-values. */
      if (argc == 0 || nlval > argc || argc - nlval > 1) {
	    free(label);
	    free(argv);
	    return;
      }
      force_conn_*rec = new force_conn_;
      rec->identity = 0;
      rec->node = 0;
      rec->scope = vpip_peek_current_scope();
      rec->type = 0;
      rec->nlval = nlval;
      rec->argc = argc;
      rec->argv = argv;
      rec->active = false;
	/* The RHS is emitted at the execution site in its lexical scope.
	   The process or task that owns the statement tree can enclose it. */
      for (__vpiScope*scope = rec->scope; stmt_id && scope; scope = scope->scope) {
	    auto node = scope->statement_node_by_id.find(stmt_id);
	    if (node != scope->statement_node_by_id.end()) {
		  rec->node = node->second;
		  break;
	    }
      }
      compile_vpi_lookup(&rec->identity, label);
      force_conns_.push_back(rec);
}

static force_conn_*force_conn_of_(vpiHandle stmt)
{
      if (!stmt) return 0;
	/* ponytail: linear scan over the force/assign statements; map them
	   by identity if a design runs many of them often. */
      for (force_conn_*rec : force_conns_)
	    if (rec->identity == stmt || rec->node == stmt) return rec;
      return 0;
}

static bool force_conn_overlap_(const force_conn_*a, const force_conn_*b)
{
      std::vector<conn_ref_> ra, rb;
      for (unsigned idx = 0; idx < a->nlval; idx += 1)
	    conn_refs_(a->lval(idx), ra);
      for (unsigned idx = 0; idx < b->nlval; idx += 1)
	    conn_refs_(b->lval(idx), rb);
      for (const conn_ref_&x : ra)
	    for (const conn_ref_&y : rb)
		  if (conn_overlap_(x, y)) return true;
      return false;
}

void vpip_force_statement_ran(vpiHandle statement)
{
      if (!statement || force_conns_.empty()) return;
      force_conn_*rec = force_conn_of_(statement);
      if (!rec || !rec->nlval) return;
      if (!rec->type) rec->type = rec->identity->get_type_code();
	/* A force or assign replaces, and a release or deassign ends, the
	   active statement of its own layer on the bits it names. */
      bool force_layer = rec->type == vpiForce || rec->type == vpiRelease;
      int layer_type = force_layer ? vpiForce : vpiAssignStmt;
      for (force_conn_*other : force_conns_) {
	    if (other == rec || !other->active || other->type != layer_type)
		  continue;
	    if (force_conn_overlap_(rec, other)) other->active = false;
      }
      rec->active = rec->type == layer_type;
}

static vpiHandle force_operand_build_node_(force_operand_record_*rec,
					       unsigned node_id, vpiHandle parent)
{
      std::map<unsigned, force_operand_node_*>::iterator found =
	    rec->nodes.find(node_id);
      if (found == rec->nodes.end()) return 0;
      force_operand_node_*node = found->second;
      if (node->concat) {
	    __vpiForceConcat*concat = new __vpiForceConcat(parent);
	    for (unsigned idx = 0 ; idx < node->children.size() ; idx += 1) {
		  vpiHandle kid = force_operand_build_node_(rec,
							   node->children[idx], concat);
		  if (!kid) return 0;
		  concat->add_kid(kid);
	    }
	    return concat;
      }
      if (node->argc != 1 || !node->argv || !node->argv[0]) return 0;
      return new __vpiForceOperand(node->argv[0], parent);
}

static force_operand_record_*force_operand_of_(vpiHandle stmt)
{
      for (size_t idx = 0 ; idx < force_operands_.size() ; idx += 1) {
	    force_operand_record_*rec = force_operands_[idx];
	    if (!rec->valid || !rec->have_root) continue;
	    if (rec->identity == stmt || rec->node == stmt) return rec;
      }
      return 0;
}

static vpiHandle force_operand_lhs_(vpiHandle stmt)
{
      force_operand_record_*rec = force_operand_of_(stmt);
      if (!rec) return 0;
      if (!rec->root)
	    rec->root = force_operand_build_node_(rec, rec->root_id, 0);
      return rec->root;
}

vpiHandle vpip_force_conn_relation(vpiHandle stmt, int code)
{
      if (code != vpiLhs && code != vpiRhs) return 0;
      if (code == vpiLhs) {
	    if (vpiHandle lhs = force_operand_lhs_(stmt)) return lhs;
      }
      force_conn_*rec = force_conn_of_(stmt);
      if (!rec) return 0;
	/* Runtime-only modules have no operand record. A concatenated LHS
	   must then answer null for both relations, as ruled for #3057. */
      if (rec->nlval > 1 && !force_operand_of_(stmt)) return 0;
      if (code == vpiRhs) return rec->rval();
      return rec->nlval == 1 ? rec->lval(0) : 0;
}

vpiHandle vpip_force_conn_identity(vpiHandle node)
{
      for (force_conn_*rec : force_conns_)
	    if (rec->node == node) return rec->identity;
      return 0;
}
