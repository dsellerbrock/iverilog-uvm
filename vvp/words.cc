/*
 * Copyright (c) 2003-2025 Stephen Williams (steve@icarus.com)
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

# include  "compile.h"
# include  "vpi_priv.h"
# include  "array.h"
# include  "vvp_net_sig.h"
# include  "logic.h"
# include  "resolv.h"
# include  "schedule.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
#endif
# include  <cstdio>
# include  <cstdlib>
# include  <cstring>
# include  <cctype>
# include  <cerrno>
# include  <limits>
# include  <climits>
# include  <iostream>
# include  <cassert>

using namespace std;

class packed_dims_resolv_t : public resolv_list_s {
    public:
      packed_dims_resolv_t(char*label,
            const vector<__vpiSignal::packed_range_t>&ranges,
            unsigned width, bool unpacked)
      : resolv_list_s(label), ranges_(ranges), width_(width),
        unpacked_(unpacked), obj_(0)
      {
            if (__vpiArray*array = array_find(label)) obj_ = array;
      }

      void resolve_handle()
      { compile_vpi_lookup(&obj_, strdup(label())); }

      bool resolve(bool message_flag) override
      {
            if (!obj_) {
                  if (message_flag)
                        yyerror("unresolved packed dimension metadata target");
                  return false;
            }
            if (__vpiSignal*sig = dynamic_cast<__vpiSignal*>(obj_)) {
                  if (width_ != sig->width()) {
                        yyerror("packed dimension metadata width mismatch");
                        compile_errors += 1;
                  } else {
                        sig->declared_packed_ranges = ranges_;
                        if (ranges_.size() > 1)
                              sig->packed_ranges = ranges_;
                        sig->packed_depth = 0;
                        sig->value_base = 0;
                        sig->value_width = width_;
                        sig->msb.set_value(ranges_[0].left);
                        sig->lsb.set_value(ranges_[0].right);
                        vpip_trim_packed_base_dimension(sig);
                  }
            } else if (__vpiArray*array = dynamic_cast<__vpiArray*>(obj_)) {
                  if (unpacked_) {
                        array->unpacked_ranges = ranges_;
                        return true;
                  }
                  /* A net array may be declared before the source of its
                     first word.  In that case compile_netw queues the word
                     attachment, so the array exists but nets[0] is null.
                     Leave this resolver pending until linking attaches it. */
                  if (array->nets && array->get_size() && !array->nets[0]) {
                        if (!message_flag) return false;
                        yyerror("packed array dimension metadata word unresolved");
                        compile_errors += 1;
                        return true;
                  }
                  if (array->get_size() == 0 ||
                      (array->nets && !dynamic_cast<__vpiSignal*>(array->nets[0])) ||
                      (!array->nets && !array->vals4 && !array->vals) ||
                      (array->vals && array->value_kind !=
                            __vpiArray::ARRAY_VALUE_INTEGRAL)) {
                        yyerror("packed array dimension metadata target is not integral storage");
                        compile_errors += 1;
                        return true;
                  }
                  if (width_ != static_cast<unsigned>(array->get_word_size())) {
                        yyerror("packed array dimension metadata width mismatch");
                        compile_errors += 1;
                  } else {
                        array->packed_ranges = ranges_;
                  }
            } else {
                  yyerror("packed dimension metadata target is not integral storage");
                  compile_errors += 1;
            }
            return true;
      }

    private:
      vector<__vpiSignal::packed_range_t> ranges_;
      unsigned width_;
      bool unpacked_;
      vpiHandle obj_;
};

class source_location_resolv_t : public resolv_list_s {
    public:
      source_location_resolv_t(char*label, unsigned file_idx, unsigned lineno)
      : resolv_list_s(label), file_idx_(file_idx), lineno_(lineno) { }

      bool resolve(bool message_flag) override
      {
            vpiHandle obj = vvp_lookup_handle(label());
            if (!obj) {
                  if (message_flag) {
                        yyerror("unresolved VPI source location target");
                        compile_errors += 1;
                        return true;
                  }
                  return false;
            }
            if (__vpiSignal*sig = dynamic_cast<__vpiSignal*>(obj)) {
                  sig->set_source_location(file_idx_, lineno_);
            } else if (__vpiCobjectVar*var =
                       dynamic_cast<__vpiCobjectVar*>(obj)) {
                  var->set_source_location(file_idx_, lineno_);
            } else {
                  yyerror("VPI source location target is not a supported source object");
                  compile_errors += 1;
            }
            return true;
      }

    private:
      unsigned file_idx_;
      unsigned lineno_;
};

class net_type_resolv_t : public resolv_list_s {
    public:
      net_type_resolv_t(char*label, int net_type)
      : resolv_list_s(label), net_type_(net_type) { }

      bool resolve(bool message_flag) override
      {
            vpiHandle obj = vvp_lookup_handle(label());
            if (!obj && !message_flag) return false;

            if (auto*sig = dynamic_cast<__vpiSignal*>(obj)) {
                  if (net_type_ != vpiNettypeNet
                      && sig->get_type_code() == vpiNet && !sig->is_netarray) {
                        sig->declared_net_type = net_type_;
                        return true;
                  }
            } else if (auto*array = dynamic_cast<__vpiArray*>(obj)) {
                  if (net_type_ != vpiNettypeNet && array->nets) {
                        array->declared_net_type = net_type_;
                        return true;
                  }
            } else if (auto*var = dynamic_cast<__vpiCobjectVar*>(obj)) {
                  if (net_type_ == vpiNettypeNet) {
                        var->set_declared_net_type(net_type_);
                        return true;
                  }
            }
            yyerror("VPI net type target is not a net declaration");
            compile_errors += 1;
            return true;
      }

    private:
      int net_type_;
};

class charge_strength_resolv_t : public resolv_list_s {
    public:
      charge_strength_resolv_t(char*label, int strength)
      : resolv_list_s(label), strength_(strength) { }

      bool resolve(bool message_flag) override
      {
            vpiHandle obj = vvp_lookup_handle(label());
            if (!obj && !message_flag) return false;

            if (auto*sig = dynamic_cast<__vpiSignal*>(obj)) {
                  if (sig->get_type_code() == vpiNet && !sig->is_netarray) {
                        sig->charge_strength = strength_;
                        return true;
                  }
            } else if (auto*array = dynamic_cast<__vpiArray*>(obj)) {
                  if (array->nets) {
                        array->charge_strength = strength_;
                        return true;
                  }
            }
            yyerror("VPI charge strength target is not a net declaration");
            compile_errors += 1;
            return true;
      }

    private:
      int strength_;
};

void compile_packed_dims(char*label, char*layout)
{
      vector<__vpiSignal::packed_range_t> ranges;
      const char*cur = layout;
      bool unpacked = cur[0] == 'U' && cur[1] == ':';
      if (unpacked) cur += 2;
      bool syntax_valid = true;
      while (*cur) {
            char*end = 0;
            long left = strtol(cur, &end, 10);
            if (end == cur || *end != ':') break;
            cur = end + 1;
            long right = strtol(cur, &end, 10);
            if (end == cur || (*end != ',' && *end != 0)) break;
            if (left < INT_MIN || left > INT_MAX ||
                right < INT_MIN || right > INT_MAX) break;
            __vpiSignal::packed_range_t range;
            range.left = static_cast<int>(left);
            range.right = static_cast<int>(right);
            ranges.push_back(range);
            if (*end == ',' && end[1] == 0) {
                  syntax_valid = false;
                  cur = end + 1;
                  break;
            }
            cur = *end ? end + 1 : end;
      }

      uint64_t width = 1;
      bool valid = syntax_valid && !ranges.empty() && *cur == 0;
      for (const auto&range : ranges) {
            int64_t left = range.left;
            int64_t right = range.right;
            uint64_t dim = static_cast<uint64_t>(
                  left >= right ? left - right : right - left) + 1;
            if (dim == 0 || width > UINT_MAX / dim) valid = false;
            else width *= dim;
      }

      if (!valid) {
            yyerror("invalid packed dimension metadata");
            compile_errors += 1;
            free(label);
      } else {
            packed_dims_resolv_t*res = new packed_dims_resolv_t(
                  label, ranges, static_cast<unsigned>(width), unpacked);
            if (array_find(label)) {
                  resolv_submit(res);
            } else {
                  /* Queue this consumer before its handle lookup.  Both use
                     the same label, so targeted resolution and the final
                     cleanup pass visit the producer first.  The consumer's
                     obj_ storage consequently remains live until the nested
                     lookup has either found the forward net or installed its
                     focused null sentinel. */
                  resolv_submit(res);
                  res->resolve_handle();
            }
      }

      delete[] layout;
}

static bool use_automatic_storage_(int lifetime_flag)
{
      if (lifetime_flag > 0)
            return true;
      if (lifetime_flag < 0)
            return false;
      return vpip_peek_current_scope()->is_automatic();
}

static vvp_fun_signal_object::init_obj_kind_t queue_init_kind_from_text_(const char*type)
{
      using init_t = vvp_fun_signal_object::init_obj_kind_t;

      if (!type || !*type)
            return init_t::INIT_OBJ_NONE;

      if (strncmp(type, "Qr", 2) == 0
	  && (type[2] == '\0' || type[2] == '@' || type[2] == '#'
	      || type[2] == '!'))
            return init_t::INIT_OBJ_QUEUE_REAL;
      if (strncmp(type, "Qf", 2) == 0
	  && (type[2] == '\0' || type[2] == '@' || type[2] == '#'
	      || type[2] == '!'))
            return init_t::INIT_OBJ_QUEUE_SHORTREAL;
      if (strncmp(type, "QS", 2) == 0
	  && (type[2] == '\0' || type[2] == '@' || type[2] == '#'
	      || type[2] == '!'))
            return init_t::INIT_OBJ_QUEUE_STRING;
      if (strncmp(type, "Qv", 2) == 0
	  && (type[2] == '\0' || type[2] == '@' || type[2] == '#'
	      || type[2] == '!'))
            return init_t::INIT_OBJ_QUEUE_VEC4;
      if (strncmp(type, "Qo", 2) == 0
	  && (type[2] == '\0' || type[2] == '@' || type[2] == '#'
	      || type[2] == '!'))
            return init_t::INIT_OBJ_QUEUE_OBJECT;
      if (strncmp(type, "Mr", 2) == 0
	  && (type[2] == '\0' || type[2] == '#' || type[2] == '!'
	      || type[2] == 'I'))
            return init_t::INIT_OBJ_ASSOC_REAL;
      if (strncmp(type, "Mf", 2) == 0
	  && (type[2] == '\0' || type[2] == '#' || type[2] == '!'
	      || type[2] == 'I'))
            return init_t::INIT_OBJ_ASSOC_SHORTREAL;
      if (strncmp(type, "MS", 2) == 0
	  && (type[2] == '\0' || type[2] == '#' || type[2] == '!'
	      || type[2] == 'I'))
            return init_t::INIT_OBJ_ASSOC_STRING;
      if (strncmp(type, "Mv", 2) == 0
	  && (type[2] == '\0' || type[2] == '#' || type[2] == '!'
	      || type[2] == 'I'))
            return init_t::INIT_OBJ_ASSOC_VEC4;
      if (strncmp(type, "Mo", 2) == 0
	  && (type[2] == '\0' || type[2] == '#' || type[2] == '!'
	      || type[2] == 'I'))
            return init_t::INIT_OBJ_ASSOC_OBJECT;

      return init_t::INIT_OBJ_NONE;
}

bool vvp_parse_assoc_index_suffix(const char*type, unsigned&width,
				 bool&is_signed, size_t&base_length)
{
      width = 0;
      is_signed = false;
      if (strlen(type) <= base_length || type[base_length] != 'I')
	    return true;

      const char*digits = type + base_length + 1;
      char*end = 0;
      errno = 0;
      unsigned long parsed = strtoul(digits, &end, 10);
      if (end == digits || errno || parsed == 0 || parsed > UINT_MAX)
	    return false;
      if (*end != 's' && *end != 'u')
	    return false;

      is_signed = *end == 's';
      ++end;
      if (*end && *end != '!' && *end != '@' && *end != '#')
	    return false;
      width = static_cast<unsigned>(parsed);
      base_length = static_cast<size_t>(end - type);
      return true;
}

static void __compile_var_real(char*label, char*name,
			       vvp_array_t array, unsigned long array_addr,
			       int lifetime_flag, int binary32)
{
      vvp_net_t*net = new vvp_net_t;
      bool use_auto = use_automatic_storage_(lifetime_flag);

      if (use_auto) {
	    vvp_fun_signal_real_aa*tmp = new vvp_fun_signal_real_aa(binary32);
	    net->fil = tmp;
	    net->fun = tmp;
      } else {
	    net->fil = new vvp_wire_real;
	    net->fun = new vvp_fun_signal_real_sa(binary32);
      }

      define_functor_symbol(label, net);

      vpiHandle obj = vpip_make_real_var(name, net, use_auto);
      compile_vpi_symbol(label, obj);

      if (name) {
	    assert(!array);
	    vpip_attach_to_current_scope(obj);
            if (!use_auto)
                  schedule_init_vector(vvp_net_ptr_t(net,0), 0.0);
      }
      if (array) {
	    assert(!name);
	    array->attach_word(array_addr, obj);
      }
      free(label);
      delete[] name;
}

void compile_var_real(char*label, char*name, int lifetime_flag, int binary32)
{
      __compile_var_real(label, name, 0, 0, lifetime_flag, binary32);
}

void compile_var_string(char*label, char*name, int lifetime_flag)
{
      vvp_net_t*net = new vvp_net_t;
      bool use_auto = use_automatic_storage_(lifetime_flag);

      if (use_auto) {
	    vvp_fun_signal_string_aa*tmp = new vvp_fun_signal_string_aa;
	    net->fil = tmp;
	    net->fun = tmp;
      } else {
	    net->fil = 0;
	    net->fun = new vvp_fun_signal_string_sa;
      }

      define_functor_symbol(label, net);

      vpiHandle obj = vpip_make_string_var(name, net, use_auto);
      compile_vpi_symbol(label, obj);

      vpip_attach_to_current_scope(obj);
      free(label);
      delete[] name;
}

void compile_var_darray(char*label, char*name, unsigned size,
			int lifetime_flag, bool element_signed,
			char*element_type, char*container_type)
{
      vvp_net_t*net = new vvp_net_t;
      bool use_auto = use_automatic_storage_(lifetime_flag);

      if (use_auto) {
	    vvp_fun_signal_object_aa*tmp = new vvp_fun_signal_object_aa(size);
	    net->fil = tmp;
	    net->fun = tmp;
      } else {
	    net->fil = 0;
	    net->fun = new vvp_fun_signal_object_sa(size);
      }

	// An object-backed unpacked-struct element type: record the element
	// class definition so a nil element can be lazily default-constructed
	// on the first member access (%load/dar/obj). Class-handle darrays
	// carry no element type and their elements correctly default to null.
      if (element_type) {
	    if (vvp_fun_signal_object*obj =
		    vvp_fun_as_signal_object(net->fun))
		  compile_vpi_lookup(reinterpret_cast<vpiHandle*>
				     (&obj->declared_type_ref()), element_type);
      }

	/* New images carry the complete Q/D/A declaration chain. Legacy D#N is
	 * accepted as a one-child chain. */
      if (container_type) {
	    vvp_container_layout_t layout;
	    size_t base_length = 0;
	        if (!vvp_parse_container_layout_type(
		  container_type, VVP_CONTAINER_DARRAY, layout, base_length)
	|| !((base_length == 1
	      || (base_length == 2 && container_type[1] == 'f'))
	     && container_type[0] == 'D')) {
		  yyerror("malformed container-layout suffix in .var/darray "
			  "type encoding");
		  compile_errors += 1;
	    } else if (vvp_fun_signal_object*obj =
		       vvp_fun_as_signal_object(net->fun)) {
		  obj->default_container_layout(layout);
	    }
      }

      define_functor_symbol(label, net);

      vpiHandle obj = vpip_make_darray_var(name, net, use_auto,
                                           element_signed, size);
      compile_vpi_symbol(label, obj);

      vpip_attach_to_current_scope(obj);
      free(label);
      delete[] name;
      free(container_type);
}

void compile_var_queue(char*label, char*name, unsigned size,
		       char*type, int lifetime_flag, bool element_signed,
		       char*element_type)
{
      vvp_net_t*net = new vvp_net_t;
      bool use_auto = use_automatic_storage_(lifetime_flag);
      unsigned assoc_index_width = 0;
      bool assoc_index_signed = false;
      const bool declared_assoc = type && type[0] == 'M';

      if (use_auto) {
	    vvp_fun_signal_object_aa*tmp = new vvp_fun_signal_object_aa(size);
	    net->fil = tmp;
	    net->fun = tmp;
      } else {
	    net->fil = 0;
	    net->fun = new vvp_fun_signal_object_sa(size);
      }

      if (vvp_fun_signal_object*obj =
              vvp_fun_as_signal_object(net->fun)) {
	      /* Historical images used the three-operand .var/queue form and
	       * supplied no runtime element-kind or declaration-layout record.
	       * Preserve that deliberately unknown state: legacy opcodes provide
	       * their static fallback when they later materialize or mutate it. */
	    if (type) {
		  const vvp_fun_signal_object::init_obj_kind_t init_kind =
			queue_init_kind_from_text_(type);
		  const bool is_queue = type[0] == 'Q';
		  const bool is_assoc = type[0] == 'M';
		  size_t expected_base_length = 2;
		  const bool valid_assoc_index = !is_assoc
			|| vvp_parse_assoc_index_suffix(type, assoc_index_width,
						       assoc_index_signed,
						       expected_base_length);
		  vvp_container_layout_t layout;
		  size_t base_length = 0;
		  if (init_kind == vvp_fun_signal_object::INIT_OBJ_NONE
		      || (!is_queue && !is_assoc)
		      || !valid_assoc_index
		      || !vvp_parse_container_layout_type(
			    type, is_queue ? VVP_CONTAINER_QUEUE
					   : VVP_CONTAINER_ASSOC,
			    layout, base_length)
		      || base_length != expected_base_length) {
			yyerror("malformed container-layout suffix in .var/queue "
				"type encoding");
			compile_errors += 1;
		  } else {
			obj->default_object_kind(init_kind);
			obj->default_container_layout(layout);
		  }
	    }
	      // An object-backed unpacked-struct element type: record the
	      // element class definition so an absent element can be lazily
	      // default-constructed and inserted on the first member write
	      // (%aa/loadlv/sig/obj/*). Class-handle queues carry no element
	      // type and their elements correctly default to null.
	    if (element_type)
		  compile_vpi_lookup(reinterpret_cast<vpiHandle*>
			     (&obj->declared_type_ref()), element_type);
      }

      define_functor_symbol(label, net);

      vpiHandle obj = vpip_make_queue_var(name, net, use_auto,
					  element_signed, size,
					  assoc_index_width,
					  assoc_index_signed);
      if (declared_assoc)
	    static_cast<__vpiDarrayVar*>(obj)->set_declared_array_type(vpiAssocArray);
      compile_vpi_symbol(label, obj);

      vpip_attach_to_current_scope(obj);
      free(label);
      delete[] name;
      free(type);
}

void compile_var_cobject(char*label, char*name, char*type, int lifetime_flag,
                         bool virtual_interface,
                         bool virtual_interface_modport,
                         bool local_flag)
{
      vvp_net_t*net = new vvp_net_t;
      bool use_auto = use_automatic_storage_(lifetime_flag);
      bool declared_only = false;
      char*declared_type = 0;

      if (type) {
	    if (type[0] == 'T') {
		  declared_only = true;
		  declared_type = strdup(type+1);
	    } else {
		  declared_type = strdup(type);
	    }
      }

      if (use_auto) {
	    vvp_fun_signal_object_aa*tmp = new vvp_fun_signal_object_aa(1);
	    if (declared_type)
		  compile_vpi_lookup(reinterpret_cast<vpiHandle*>(&tmp->declared_type_ref()), declared_type);
	    if (type && !declared_only)
		  compile_vpi_lookup(reinterpret_cast<vpiHandle*>(&tmp->init_defn_), type);
	    net->fil = tmp;
	    net->fun = tmp;
      } else {
	    vvp_fun_signal_object_sa*tmp = new vvp_fun_signal_object_sa(1);
	    if (declared_type)
		  compile_vpi_lookup(reinterpret_cast<vpiHandle*>(&tmp->declared_type_ref()), declared_type);
	    if (type && !declared_only)
		  compile_vpi_lookup(reinterpret_cast<vpiHandle*>(&tmp->init_defn_), type);
	    net->fil = 0;
	    net->fun = tmp;
      }

      if (type && declared_only)
	    free(type);

      define_functor_symbol(label, net);

      vpiHandle obj = vpip_make_cobject_var(name, net, use_auto,
                                            virtual_interface,
                                            virtual_interface_modport);
      if (!local_flag && !virtual_interface && name)
            static_cast<__vpiCobjectVar*>(obj)->toggle_coverage_declaration = true;
      compile_vpi_symbol(label, obj);

      vpip_attach_to_current_scope(obj);
      free(label);
      delete[] name;
}

/*
 * A variable is a special functor, so we allocate that functor and
 * write the label into the symbol table.
 */
void compile_variable(char*label, char*name,
		      int msb, int lsb, int vpi_type_code,
		      bool signed_flag, bool local_flag,
		      int lifetime_flag, bool decl_init)
{
      unsigned wid = ((msb > lsb)? msb-lsb : lsb-msb) + 1;

      vvp_net_t*net = new vvp_net_t;
      bool use_auto = use_automatic_storage_(lifetime_flag);

      vvp_bit4_t init;
      if (vpi_type_code == vpiIntVar)
	    init = BIT4_0;
      else
	    init = BIT4_X;

      if (use_auto) {
	    vvp_fun_signal4_aa*tmp = new vvp_fun_signal4_aa(net, wid, init);
	    net->fil = tmp;
            net->fun = tmp;
      } else {
	    net->fil = new vvp_wire_vec4(wid, init);
            net->fun = new vvp_fun_signal4_sa(wid);
      }
      const vvp_signal_value*vfil = vvp_fil_signal_value(net->fil);

      define_functor_symbol(label, net);

      vpiHandle obj = 0;
        /* Even an ivl-local temporary needs a direct VPI handle when it is
           passed to a system function. Keep that handle out of scope
           iteration below, but register it by label so expressions such as
           $countones(a_covergroup_sample_formal) read the temporary instead
           of compile_vpi_lookup()'s null-handle recovery. */
	 switch (vpi_type_code) {
	     case vpiLogicVar:
	       obj = vpip_make_var4(name, msb, lsb, signed_flag, net,
                                    use_auto);
	       break;
	     case vpiIntegerVar:
	       obj = vpip_make_int4(name, msb, lsb, net, use_auto);
	       break;
	     case vpiTimeVar:
	       obj = vpip_make_time_var(name, msb, lsb, net, use_auto);
	       break;
	     case vpiIntVar: // This handles all the atom2 int types
	       obj = vpip_make_int2(name, msb, lsb, signed_flag, net,
                                    use_auto);
	       break;
	     default:
	       fprintf(stderr, "internal error: %s: vpi_type_code=%d\n", name, vpi_type_code);
	       break;
      }
	 assert(obj);
	 compile_vpi_symbol(label, obj);
	// If the signal has a name, then it goes into the current
	// scope as a signal.
      if (name) {
	    if (!local_flag) {
		  static_cast<__vpiSignal*>(obj)->toggle_coverage_declaration = true;
		  vpip_attach_to_current_scope(obj);
	    }
            if (!use_auto) {
		  if (init == BIT4_X && !decl_init) {
			/* Deliver an uninitialized four-state variable's current
			 * value (after static initialization) at time 0, so a net
			 * driven from the variable keeps its z default until the
			 * continuous assignment settles (IEEE 1800-2017/2023 6.7,
			 * 10.3). Reading the value when the event runs, rather than
			 * now, keeps a static initializer value from being replaced
			 * by the compile-time default x. */
			schedule_set_current_vector(net);
		  } else {
			/* A two-state variable always holds a value (0 by default,
			 * Table 6-7), so publish it on the initialization list. A
			 * time-zero assignment driver stages that value and
			 * delivers it once in the Active region, so the net keeps
			 * its pre-time-0 value until that delivery (IEEE
			 * 1800-2017/2023 4.9.1, 6.8 Table 6-7, 9.4.2). */
			vvp_vector4_t tmp;
			vfil->vec4_value(tmp);
			schedule_init_vector(vvp_net_ptr_t(net,0), tmp);
		  }
	    }
      }

      free(label);
      delete[] name;
}

void compile_vpi_source_location(char*label, uint64_t file_idx,
                                 uint64_t lineno)
{
      if (file_idx > UINT_MAX || lineno > UINT_MAX) {
	    yyerror("VPI source location is out of range");
	    compile_errors += 1;
	  } else {
	    resolv_submit(new source_location_resolv_t(
		  label, static_cast<unsigned>(file_idx),
		  static_cast<unsigned>(lineno)));
	    return;
      }
      free(label);
}

void compile_vpi_net_type(char*label, uint64_t net_type)
{
	  /* vpiNone is not a declared net kind and is never emitted. */
      if ((net_type >= vpiWire && net_type <= vpiUwire
           && net_type != vpiNone) || net_type == vpiNettypeNet) {
            resolv_submit(new net_type_resolv_t(label, (int)net_type));
            return;
      }
      yyerror("invalid VPI net type");
      compile_errors += 1;
      free(label);
}

void compile_vpi_charge_strength(char*label, uint64_t strength)
{
      if (strength == vpiSmallCharge || strength == vpiMediumCharge ||
          strength == vpiLargeCharge) {
            resolv_submit(new charge_strength_resolv_t(label, strength));
            return;
      }
      yyerror("invalid VPI charge strength");
      compile_errors += 1;
      free(label);
}


class interconnect_resolv_t : public resolv_list_s {
    public:
      interconnect_resolv_t(char*label, unsigned packed_rank)
      : resolv_list_s(label), packed_rank_(packed_rank) { }

      bool resolve(bool message_flag) override
      {
            vpiHandle obj = vvp_lookup_handle(label());
            if (!obj && !message_flag) return false;

            if (auto*sig = dynamic_cast<__vpiSignal*>(obj)) {
                  if (sig->get_type_code() == vpiNet &&
                      (!sig->is_netarray || sig->within.parent->interconnect_vpi_type() ==
                                           vpiInterconnectArray)) {
                        if (packed_rank_ > sig->declared_packed_ranges.size()) {
                              if (!message_flag) return false;
                              yyerror("VPI interconnect packed rank exceeds dimension metadata");
                              compile_errors += 1;
                              return true;
                        }
                        if (packed_rank_ != 0 && sig->packed_ranges.empty())
                              sig->packed_ranges = sig->declared_packed_ranges;
                        sig->interconnect_packed_rank = packed_rank_;
                        sig->is_interconnect = true;
                        return true;
                  }
            } else if (auto*real = dynamic_cast<__vpiRealVar*>(obj)) {
                  if (real->is_wire && packed_rank_ == 0 &&
                      (!real->is_netarray || real->within.parent->interconnect_vpi_type() ==
                                            vpiInterconnectArray)) {
                        real->is_interconnect = true;
                        return true;
                  }
            } else if (auto*array = dynamic_cast<__vpiArray*>(obj)) {
                  if (packed_rank_ == 0 && array->mark_interconnect())
                        return true;
            }
            yyerror(obj ? "invalid VPI interconnect declaration metadata target"
                        : "unresolved VPI interconnect target");
            compile_errors += 1;
            return true;
      }

    private:
      unsigned packed_rank_;
};

void compile_vpi_interconnect(char*label, uint64_t packed_rank)
{
      if (packed_rank > UINT_MAX) {
            yyerror("VPI interconnect packed rank is out of range");
            compile_errors += 1;
            free(label);
            return;
      }
      resolv_submit(new interconnect_resolv_t(label, packed_rank));
}

static void compile_ref_variable_(char*label, char*name, int msb, int lsb,
			  bool local_flag, bool two_state)
{
      unsigned wid = ((msb > lsb)? msb-lsb : lsb-msb) + 1;

      vvp_net_t*net = new vvp_net_t;
      vvp_ref_signal_aa*tmp = new vvp_ref_signal_aa(wid, two_state);
      net->fil = tmp;
      net->fun = tmp;

      define_functor_symbol(label, net);

	/* A ref formal has no storage of its own, so there is nothing to
	   initialize and nothing a VPI handle could usefully report that
	   the bound variable does not already report itself. It is still
	   attached to the scope so that $display of the formal name and
	   the automatic-context machinery both see a signal there. */
      if (! local_flag && name) {
	    vpiHandle obj = vpip_make_int2(
	          name, msb, lsb, true, net,
	          vpip_peek_current_scope()->is_automatic());
	    if (obj) {
		  compile_vpi_symbol(label, obj);
		  vpip_attach_to_current_scope(obj);
	    }
      }

      free(label);
      delete[] name;
}

void compile_ref_variable(char*label, char*name, int msb, int lsb,
                          bool local_flag)
{
      compile_ref_variable_(label, name, msb, lsb, local_flag, false);
}

void compile_ref_variable_2state(char*label, char*name, int msb, int lsb,
                                 bool local_flag)
{
      compile_ref_variable_(label, name, msb, lsb, local_flag, true);
}

/*
 * A `ref' formal whose underlying type is real (R25 stretch). Same
 * mechanism as compile_ref_variable() -- a vvp_ref_signal_aa with no
 * storage of its own -- but the VPI handle attached to it (for
 * $display/$strobe/etc. of the formal by name, and so that vpi_get_value
 * on it reads through the binding) must be a REAL-flavored handle
 * (__vpiRealVar, built the same way an ordinary `.var/real` builds one),
 * not the integer one compile_ref_variable() always used: a real
 * functor never implements the int/vec4 accessors (value_size(), et
 * al. -- there is no meaningful "width" or "bit" for a real, so those
 * are unimplemented stubs, see vvp_wire_real / vvp_fun_signal_real_aa),
 * only real_value()/get_signal_value(). __vpiRealVar's read/write always
 * goes through exactly those two, which vvp_ref_signal_aa already
 * forwards correctly (see vvp_net_sig.cc) -- so requesting the matching
 * VPI handle kind is the entire fix; nothing about the forwarding
 * functor itself needed to change.
 */
void compile_ref_variable_real(char*label, char*name, bool local_flag)
{
      vvp_net_t*net = new vvp_net_t;
      vvp_ref_signal_aa*tmp = new vvp_ref_signal_aa(1);
      net->fil = tmp;
      net->fun = tmp;

      define_functor_symbol(label, net);

      if (! local_flag && name) {
	    vpiHandle obj = vpip_make_real_var(
	          name, net, vpip_peek_current_scope()->is_automatic());
	    if (obj) {
		  compile_vpi_symbol(label, obj);
		  vpip_attach_to_current_scope(obj);
	    }
      }

      free(label);
      delete[] name;
}

void compile_ref_variable_string(char*label, char*name, bool local_flag)
{
      vvp_net_t*net = new vvp_net_t;
      vvp_ref_signal_aa*tmp = new vvp_ref_signal_aa(1);
      net->fil = tmp;
      net->fun = tmp;

      define_functor_symbol(label, net);

      if (name) {
            vpiHandle obj = vpip_make_string_var(
                  name, net, vpip_peek_current_scope()->is_automatic());
            if (obj) {
                  compile_vpi_symbol(label, obj);
                  vpip_attach_to_current_scope(obj);
            }
      }

      (void)local_flag;
      free(label);
      delete[] name;
}

vvp_net_t* create_constant_node(const char*val_str)
{
      if (c4string_test(val_str)) {
	    vvp_net_t*net = new vvp_net_t;
	    net->fun = new vvp_fun_bufz;
	    schedule_init_vector(vvp_net_ptr_t(net,0), c4string_to_vector4(val_str));
	    return net;
      }

      if (c8string_test(val_str)) {
	    vvp_net_t*net = new vvp_net_t;
	    net->fun = new vvp_fun_bufz;
	    schedule_init_vector(vvp_net_ptr_t(net,0), c8string_to_vector8(val_str));
	    return net;
      }

      if (crstring_test(val_str)) {
	    vvp_net_t*net = new vvp_net_t;
	    net->fun = new vvp_fun_bufz;
	    schedule_init_vector(vvp_net_ptr_t(net,0), crstring_to_double(val_str));
	    return net;
      }

      return 0;
}

class base_net_resolv : public resolv_list_s {
    public:
      explicit base_net_resolv(char*ref_label, vvp_array_t array,
			       __vpiScope*scope,
			       char*my_label, char*name,
			       unsigned array_addr, bool local_flag)
      : resolv_list_s(ref_label)
      { my_label_ = my_label;
	array_ = array;
	name_ = name;
	scope_ = scope;
	array_addr_ = array_addr;
	local_flag_ = local_flag;
      }

    protected:
      char*my_label_;
      vvp_array_t array_;
      char*name_;
      __vpiScope*scope_;
      unsigned array_addr_;
      bool local_flag_;
};

class __compile_net_resolv : public base_net_resolv {

    public:
      explicit __compile_net_resolv(char*ref_label, vvp_array_t array,
				    __vpiScope*scope,
				    char*my_label, char*name,
				    int msb, int lsb, unsigned array_addr,
				    int vpi_type_code, bool signed_flag, bool local_flag)
      : base_net_resolv(ref_label, array, scope, my_label, name, array_addr, local_flag)
      { msb_ = msb;
	lsb_ = lsb;
	vpi_type_code_ = vpi_type_code;
	signed_flag_ = signed_flag;
      }

      ~__compile_net_resolv() override { }

      bool resolve(bool message_flag) override;

    private:
      int msb_, lsb_;
      int vpi_type_code_;
      bool signed_flag_;
};

/*
 * Here we handle .net records from the vvp source:
 *
 *    .net   <name>, <msb>, <lsb>, <input> ;
 *    .net/s <name>, <msb>, <lsb>, <input> ;
 *    .net8   <name>, <msb>, <lsb>, <input> ;
 *    .net8/s <name>, <msb>, <lsb>, <input> ;
 *
 * Create a VPI handle to represent it, and fill that handle in with
 * references into the net.
 */

static void do_compile_net(vvp_net_t*node, vvp_array_t array,
			   __vpiScope*scope,
			   char*my_label, char*name,
			   int msb, int lsb, unsigned array_addr,
			   int vpi_type_code, bool signed_flag, bool local_flag)
{
      unsigned wid = ((msb > lsb)? msb-lsb : lsb-msb) + 1;
      assert(node);

      vvp_wire_base*vsig = dynamic_cast<vvp_wire_base*>(node->fil);

      /* A .net/.net8 record is a VPI view of its source node, not a width
       * converter. Reject malformed bytecode before installing a handle
       * whose declared width disagrees with the existing filter; delivering
       * the first value to such a view would otherwise hit a filter assert. */
      if (vsig && vsig->value_size() != wid) {
            yyerror("net declaration width does not match source signal");
            compile_errors += 1;
            free(my_label);
            delete[] name;
            return;
      }

      if (vsig == 0) {
	    switch (vpi_type_code) {
		case vpiIntVar:
		  vsig = new vvp_wire_vec4(wid,BIT4_0);
		  break;
		case vpiLogicVar:
		  vsig = new vvp_wire_vec4(wid,BIT4_Z);
		  break;
		case -vpiLogicVar:
		case -vpiIntVar:
		  vsig = new vvp_wire_vec8(wid);
		  break;
	    }
	    assert(vsig);
	    node->fil = vsig;
      }
      /* A tri0/tri1 net's pull is part of the net type, so give the
       * resolver its starting value now that the width is known. */
      if (resolv_tri*resolv = dynamic_cast<resolv_tri*>(node->fun))
	    resolv->seed_implicit_pull(wid);

      if (vpi_type_code == vpiIntVar)
	    if (vvp_wire_vec4*wire4 = dynamic_cast<vvp_wire_vec4*>(vsig))
		  wire4->set_two_state();
      if (vpi_type_code == -vpiIntVar)
            if (vvp_wire_vec8*wire8 = dynamic_cast<vvp_wire_vec8*>(vsig))
                  wire8->set_two_state();

      vpiHandle obj = 0;
      if (! local_flag) {
	      /* Make the vpiHandle for the reg. */
	    obj = vpip_make_net4(scope, name, msb, lsb, signed_flag, node);
	      /* This attaches the label to the vpiHandle */
	    compile_vpi_symbol(my_label, obj);
      }
#ifdef CHECK_WITH_VALGRIND
      else pool_local_net(node);
#endif

	// REMOVE ME! Giving the net a label is a legacy of the times
	// when the .net was a functor of its own. In the long run, we
	// must fix the code generator to not rely on the label of the
	// .net, then we will remove that label.
      define_functor_symbol(my_label, node);

      if (array)
	    array->attach_word(array_addr, obj);
      else if (obj) {
	    static_cast<__vpiSignal*>(obj)->toggle_coverage_declaration = true;
	    vpip_attach_to_scope(scope, obj);
      }

      free(my_label);
      delete[] name;
}

static void __compile_net(char*label,
			  char*name, char*array_label, unsigned long array_addr,
			  int msb, int lsb,
			  int vpi_type_code, bool signed_flag, bool local_flag,
			  unsigned argc, struct symb_s*argv)
{
      vvp_array_t array = array_label? array_find(array_label) : NULL;
      assert(array_label ? array!=0 : true);

      free(array_label);

      assert(argc == 1);
      vvp_net_t*node = vvp_net_lookup(argv[0].text);
#if 1
      if (node == 0) {
	      /* No existing net, but the string value may be a
		 constant. In that case, we will wind up generating a
		 bufz node that can carry the constant value.

	         NOTE: This is a hack! The code generator should be
	         fixed so that this is no longer needed. */
	    node = create_constant_node(argv[0].text);
      }
#endif
      if (node == 0) {
	    __vpiScope*scope = vpip_peek_current_scope();
	    __compile_net_resolv*res
		  = new __compile_net_resolv(argv[0].text,
					     array, scope, label, name,
					     msb, lsb, array_addr,
					     vpi_type_code, signed_flag, local_flag);
	    resolv_submit(res);
	    free(argv);
	    return;
      }
      assert(node);

      __vpiScope*scope = vpip_peek_current_scope();
      do_compile_net(node, array, scope, label, name, msb, lsb, array_addr,
		     vpi_type_code, signed_flag, local_flag);

      free(argv[0].text);
      free(argv);
}

bool __compile_net_resolv::resolve(bool msg_flag)
{
      vvp_net_t*node = vvp_net_lookup(label());
      if (node == 0) {
	    if (msg_flag)
		  cerr << "Unable to resolve label " << label() << endl;
	    return false;
      }

      do_compile_net(node, array_, scope_, my_label_, name_, msb_, lsb_, array_addr_, vpi_type_code_, signed_flag_, local_flag_);
      return true;
}

void compile_net(char*label, char*name, int msb, int lsb,
		 int vpi_type_code, bool signed_flag, bool local_flag,
		 unsigned argc, struct symb_s*argv)
{
      __compile_net(label, name, 0, 0, msb, lsb,
		    vpi_type_code, signed_flag, local_flag,
		    argc, argv);
}

void compile_netw(char*label, char*array_label, unsigned long array_addr,
		  int msb, int lsb, int vpi_type_code, bool signed_flag,
		  unsigned argc, struct symb_s*argv)
{
      __compile_net(label, 0, array_label, array_addr,
		    msb, lsb, vpi_type_code, signed_flag, false,
		    argc, argv);
}

class __compile_real_net_resolv : public base_net_resolv {

    public:
      explicit __compile_real_net_resolv(char*ref_label, vvp_array_t array,
					 __vpiScope*scope,
					 char*my_label, char*name,
					 unsigned array_addr, bool local_flag)
      : base_net_resolv(ref_label, array, scope, my_label, name, array_addr, local_flag)
      {
      }

      ~__compile_real_net_resolv() override { }

      bool resolve(bool message_flag) override;

    private:
};

static void __compile_real_net2(vvp_net_t*node, vvp_array_t array,
				__vpiScope*scope,
				char*my_label, char*name,
				unsigned array_addr, bool local_flag)
{
      vvp_wire_base*fil = dynamic_cast<vvp_wire_base*> (node->fil);

      if (fil == 0) {
	    fil = new vvp_wire_real;
	    node->fil = fil;
      }

      vpiHandle obj = 0;
      if (!local_flag) {
	    obj = vpip_make_real_net(scope, name, node);
	    compile_vpi_symbol(my_label, obj);
      }
#ifdef CHECK_WITH_VALGRIND
      else pool_local_net(node);
#endif

	// REMOVE ME! Giving the net a label is a legacy of the times
	// when the .net was a functor of its own. In the long run, we
	// must fix the code generator to not rely on the label of the
	// .net, then we will remove that label.
      define_functor_symbol(my_label, node);

     if (array)
	    array->attach_word(array_addr, obj);
      else if (obj)
	    vpip_attach_to_scope(scope, obj);

      free(my_label);
      delete[] name;
}

static void __compile_real(char*label, char*name,
                           char*array_label, unsigned long array_addr,
                           int msb, int lsb, bool local_flag,
                           unsigned argc, struct symb_s*argv)
{
      assert(msb == 0 && lsb == 0);
      vvp_array_t array = array_label ? array_find(array_label) : NULL;
      assert(array_label ? array!=0 : true);

      free(array_label);

      assert(argc == 1);
      vvp_net_t*node = vvp_net_lookup(argv[0].text);
      if (node == 0) {
	      /* No existing net, but the string value may be a
		 constant. In that case, we will wind up generating a
		 bufz node that can carry the constant value. */
	    node = create_constant_node(argv[0].text);
      }
      __vpiScope*scope = vpip_peek_current_scope();
      if (node == 0) {
	    __compile_real_net_resolv*res
		  = new __compile_real_net_resolv(argv[0].text, array,
						  scope, label, name,
						  array_addr, local_flag);
	    resolv_submit(res);
	    free(argv);
	    return;
      }

      assert(node);
      __compile_real_net2(node, array, scope, label, name, array_addr,
                          local_flag);
      free(argv[0].text);
      free(argv);
}

bool __compile_real_net_resolv::resolve(bool msg_flag)
{
      vvp_net_t*node = vvp_net_lookup(label());
      if (node == 0) {
	    if (msg_flag)
		  cerr << "Unable to resolve label " << label() << endl;
	    return false;
      }

      __compile_real_net2(node, array_, scope_, my_label_, name_, array_addr_, local_flag_);
      return true;
}

void compile_net_real(char*label, char*name, int msb, int lsb, bool local_flag,
		      unsigned argc, struct symb_s*argv)
{
      __compile_real(label, name, 0, 0,
                     msb, lsb, local_flag, argc, argv);
}

void compile_netw_real(char*label, char*array_label, unsigned long array_addr,
                       int msb, int lsb,
                       unsigned argc, struct symb_s*argv)
{
      __compile_real(label, 0, array_label, array_addr,
                     msb, lsb, false, argc, argv);
}
