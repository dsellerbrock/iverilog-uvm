/*
 * Copyright (c) 2012-2025 Picture Elements, Inc.
 *    Stephen Williams (steve@icarus.com)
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
# include  "class_type.h"
# include  "vpi_priv.h"
# include  "sv_vpi_user.h"
# include  "vvp_cobject.h"
# include  "vvp_vinterface.h"
# include  "vvp_darray.h"
# include  "vvp_assoc.h"
# include  "vvp_net_sig.h"
# include  "vvp_vpi_callback.h"
# include  "array_common.h"
# include  "config.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
#endif
# include  "vthread.h"
# include  <algorithm>
# include  <cstring>
# include  <string>
# include  <cstdlib>
# include  <map>
# include  <memory>
# include  <vector>

namespace {

static vvp_fun_signal_object* get_object_fun_(const __vpiBaseVar*var)
{
      if (!var || !var->get_net())
            return 0;

      vvp_fun_signal_object*fun =
            dynamic_cast<vvp_fun_signal_object*>(var->get_net()->fun);
      if (!fun)
            fun = dynamic_cast<vvp_fun_signal_object*>(var->get_net()->fil);
      return fun;
}

static const char* describe_class_object_(const vvp_object_t&obj)
{
      if (obj.test_nil())
            return "null";

      if (vvp_cobject*cobj = obj.peek<vvp_cobject>()) {
            const class_type*defn = cobj->get_defn();
            if (defn)
                  return defn->class_name().c_str();
      }

      return "<object>";
}

static vvp_cobject* get_class_object_(const vvp_object_t&obj)
{
      vvp_cobject*cobj = obj.peek<vvp_cobject>();
      if (!cobj) return 0;
      const class_type*defn = cobj->get_defn();
      return defn && !defn->is_struct_type() && !defn->is_union_type()
	    ? cobj : 0;
}

static class_type* get_declared_class_type_(vvp_fun_signal_object*fun)
{
      return fun ? fun->declared_type() : 0;
}

static void report_vinterface_property_write_()
{
      fprintf(stderr, "vvp error: writing a virtual-interface property "
                      "through VPI is not supported; use an ordinary "
                      "assignment or a clocking drive.\n");
      vpip_set_return_value(1);
}

/* L33: a nested class-property write (e.g. obj.inner.s) chains through an
   intermediate object-typed property. If that intermediate handle is
   still null (the containing class hasn't run `inner = new;` yet), there
   is nowhere to write. Silently dropping the write is exactly the bug
   this class exists to avoid one level up, so this stays loud. */
static void report_null_property_container_write_()
{
      fprintf(stderr, "vvp error: class property write through a null "
                      "intermediate class handle in a nested property "
                      "chain (e.g. obj.inner.s where obj.inner is not "
                      "yet assigned).\n");
      vpip_set_return_value(1);
}

}

static void append_quoted_string_(std::string&out, const std::string&value);

static std::string format_cobject_property_(vvp_cobject* cobj,
					    const class_type* defn,
					    size_t prop, size_t leaf, int depth)
{
	const std::string& bt = defn->property_base_type(prop);
	if (bt == "r") {
		char b[64];
		snprintf(b, sizeof b, "%g", cobj->get_real(prop, leaf));
		return b;
	}
	if (bt == "S") {
		std::string out;
		append_quoted_string_(out, cobj->get_string(prop, leaf));
		return out;
	}
	const vvp_container_layout_s*layout = defn->property_container_layout(prop);
	if (layout || (!bt.empty() && bt[0] == 'o')) {
		vvp_object_t sub;
		cobj->get_object(prop, sub, leaf);
		return vvp_format_cobject_p(sub, depth+1, false, layout,
		      defn->property_typespec(prop), defn->property_assoc_index_signed(prop));
	}
	vvp_vector4_t v;
	cobj->get_vec4(prop, v, leaf);
	if (vpiHandle typespec = defn->property_typespec(prop))
		return vpip_format_packed_value(typespec, std::move(v));
	if (defn->property_is_enum(prop)) {
		const std::vector<vvp_vector4_t>& values = defn->property_enum_values(prop);
		const std::vector<std::string>& names = defn->property_enum_names(prop);
		for (size_t ei = 0; ei < values.size(); ei += 1) {
			if (values[ei].size() != v.size()) continue;
			bool equal = true;
			for (unsigned bit = 0; bit < v.size(); bit += 1)
				if (v.value(bit) != values[ei].value(bit)) { equal = false; break; }
			if (equal && ei < names.size() && !names[ei].empty())
				return names[ei];
		}
	}
	bool is_signed = !bt.empty() && bt[0] == 's';
	return vpip_format_integral_decimal(v, is_signed);
}

/* Declared fixed dimensions of a scalar class property (real, string,
 * vector): render every slot in declared order (IEEE 1800-2017 21.2.1.7,
 * 1800-2023 21.2.1.6). */
static std::string format_fixed_scalar_property_(
      vvp_cobject*cobj, const class_type*defn, size_t prop,
      const std::vector<std::pair<int,int> >&dims, size_t dim,
      uint64_t leaf, int depth)
{
      if (dim == dims.size())
	    return format_cobject_property_(cobj, defn, prop, (size_t)leaf,
					  depth);
      const int64_t left = dims[dim].first;
      const int64_t right = dims[dim].second;
      const int64_t low = std::min(left, right);
      const uint64_t count = std::max(left, right) - low + 1;
      const int step = left <= right ? 1 : -1;
      std::string out = "'{";
      for (int64_t idx = left;; idx += step) {
	    if (idx != left) out += ", ";
	    out += format_fixed_scalar_property_(cobj, defn, prop, dims,
						 dim + 1, leaf * count + (idx - low),
						 depth);
	    if (idx == right) break;
      }
      out += "}";
      return out;
}


static void format_packed_property_(std::string&out, vvp_cobject*cobj,
				    const class_type*defn, size_t prop,
				    int depth = 0, size_t dimension = 0,
				    uint64_t leaf = 0)
{
      const auto&dims = defn->property_dimensions(prop);
      if (dimension == dims.size()) {
	    out += format_cobject_property_(cobj, defn, prop, leaf, depth);
	    return;
      }

      int64_t left = dims[dimension].first;
      int64_t right = dims[dimension].second;
      int64_t low = std::min(left, right);
      uint64_t count = std::max(left, right) - low + 1;
      int step = left <= right ? 1 : -1;
      out += "'{";
      // The rightmost dimension varies fastest and storage offsets start
      // at the numeric low bound, irrespective of declared direction.
      for (int64_t idx = left;; idx += step) {
	    if (idx != left) out += ", ";
	    format_packed_property_(out, cobj, defn, prop, depth, dimension + 1,
				    leaf * count + (idx - low));
	    if (idx == right) break;
      }
      out += '}';
}

static void append_quoted_string_(std::string&out, const std::string&value)
{
      out += '"';
      for (unsigned char ch : value) {
	    if (ch == '"' || ch == '\\') out += '\\';
	    if (ch >= 32 && ch <= 126) {
		  out += static_cast<char>(ch);
	    } else {
		  char escaped[5];
		  snprintf(escaped, sizeof escaped, "\\%03o", static_cast<unsigned>(ch));
		  out += escaped;
	    }
      }
      out += '"';
}

/* Return true when KEY is a reserved Verilog or SystemVerilog keyword. */
static int sv_keyword_is_reserved(const char*key)
{
  static const char kw[] =
    " accept_on alias always always_comb always_ff always_latch and assert assign"
    " assume automatic before begin bind bins binsof bit break buf bufif0 bufif1 "
    "byte case casex casez cell chandle checker class clocking cmos config const "
    "constraint context continue cover covergroup coverpoint cross deassign "
    "default defparam design disable dist do edge else end endcase endchecker "
    "endconfig endclass endclocking endfunction endgenerate endgroup endinterface"
    " endmodule endpackage endprimitive endprogram endproperty endspecify "
    "endsequence endtable endtask enum event eventually expect export extends "
    "extern final first_match for foreach force forever fork forkjoin function "
    "generate genvar global highz0 highz1 if iff ifnone ignore_bins illegal_bins "
    "implies implements import incdir include initial inout input inside instance"
    " int integer interconnect interface intersect join join_any join_none large "
    "let liblist library local localparam logic longint macromodule matches "
    "medium modport module nand negedge nettype new nexttime nmos nor "
    "noshowcancelled not notif0 notif1 null or output package packed parameter "
    "pmos posedge primitive priority program property protected pull0 pull1 "
    "pulldown pullup pulsestyle_onevent pulsestyle_ondetect pure rand randc "
    "randcase randsequence rcmos real realtime ref reg reject_on release repeat "
    "restrict return rnmos rpmos rtran rtranif0 rtranif1 s_always s_eventually "
    "s_nexttime s_until s_until_with scalared sequence shortint shortreal "
    "showcancelled signed small soft solve specify specparam static string strong"
    " strong0 strong1 super supply0 supply1 sync_accept_on sync_reject_on table "
    "tagged task this throughout time timeprecision timeunit tran tranif0 tranif1"
    " tri tri0 tri1 triand trior trireg type typedef union unique unique0 "
    "unsigned until until_with untyped use uwire var vectored virtual void wait "
    "wait_order wand weak weak0 weak1 while wildcard wire with within wone wor "
    "xnor xor ";
  size_t n;
  const char *p;
  if (!key || !key[0]) return 0;
  n = strlen(key);
  p = kw;
  while ((p = strstr(p, key)) != 0) {
    if (p > kw && p[-1] == ' ' && p[n] == ' ') return 1;
    p += n;
  }
  return 0;
}

/* A string index is printed bare when it is a simple identifier that is not
   a reserved keyword, and quoted otherwise (empty, space, punctuation, or
   keyword). This keeps the compact `'{a:1}' form for ordinary keys and still
   disambiguates `""', reserved words, and keys with quotes or braces
   (IEEE 1800-2017/2023 21.2.1.6). */
static bool string_key_is_bare_(const std::string&key)
{
      if (key.empty()) return false;
      /* Reserved words, including the assignment-pattern `default' label,
         must stay quoted so they cannot be confused with syntax. */
      if (sv_keyword_is_reserved(key.c_str())) return false;
      for (size_t i = 0; i < key.size(); i += 1) {
	    unsigned char ch = key[i];
	    bool alpha = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
	    bool digit = (ch >= '0' && ch <= '9');
	    if (i == 0 ? !(alpha || ch == '_') : !(alpha || digit || ch == '_'))
		  return false;
      }
      return true;
}

/* `%p' for an associative array whose index is not an integral vector
   (a string-keyed map) or whose value is not a plain packed leaf. Every
   value kind is rendered, so a map whose values are themselves maps or
   queues prints its entries instead of a placeholder (IEEE 1800-2017/2023
   21.2.1.6). */
static std::string format_packed_assoc_(const vvp_assoc_base&assoc,
					vpiHandle leaf, bool signed_index,
					int depth = 0,
					const vvp_container_layout_s*layout = nullptr)
{
      const vvp_container_layout_s*value_layout = layout
	    ? layout->element.get() : nullptr;
      const bool value_signed = layout ? layout->assoc.value_signed : false;
      std::string out = "'{";
      const size_t count = assoc.size();
      for (size_t pos = 0; pos < count; ++pos) {
	    std::string key, text;
	    vvp_vector4_t value;
	    vvp_object_t object;
	    double real = 0;
	    int kind = -1;
	    bool string_key = false;
	    if (!assoc.peek_entry(pos, key, value, real, text,
				  kind, signed_index, &string_key, &object))
		  break;
	    if (pos) out += ", ";
	    if (string_key && !string_key_is_bare_(key))
		  append_quoted_string_(out, key);
	    else
		  out += key;
	    out += ':';
	    switch (kind) {
		case 1: {
		  char buf[64];
		  snprintf(buf, sizeof buf, "%g", real);
		  out += buf;
		  break;
		}
		case 2:
		  append_quoted_string_(out, text);
		  break;
		case 3:
		  out += vvp_format_cobject_p(object, depth + 1, value_signed,
					      value_layout, leaf);
		  break;
		default:
		  if (leaf)
			out += vpip_format_packed_value(leaf, std::move(value));
		  else
			out += vpip_format_integral_decimal(value, value_signed);
		  break;
	    }
      }
      vvp_vector4_t def_value;
      vvp_object_t def_object;
      double def_real = 0;
      std::string def_text;
      int def_kind = assoc.peek_default(def_value, def_real, def_text,
					def_object);
      if (def_kind >= 0) {
	    if (count) out += ", ";
	    out += "default:";
	    switch (def_kind) {
		case 1: {
		  char buf[64];
		  snprintf(buf, sizeof buf, "%g", def_real);
		  out += buf;
		  break;
		}
		case 2:
		  append_quoted_string_(out, def_text);
		  break;
		case 3:
		  out += vvp_format_cobject_p(def_object, depth + 1, value_signed,
					      value_layout, leaf);
		  break;
		default:
		  if (leaf)
			out += vpip_format_packed_value(leaf, std::move(def_value));
		  else
			out += vpip_format_integral_decimal(def_value, value_signed);
		  break;
	    }
      }
      out += '}';
      return out;
}

static std::string format_integral_assoc_(const vvp_assoc_base*assoc,
					  const vvp_container_layout_s&layout,
					  vpiHandle packed_leaf, int depth)
{
      std::string out = "'{";
      const auto&decl = layout.assoc;
      const size_t count = assoc ? assoc->size() : 0;
      size_t pos = 0;
      for (; pos <= count; ++pos) {
	    const bool fallback = pos == count;
	    std::string key, text;
	    vvp_vector4_t vec;
	    vvp_object_t object;
	    double real = 0;
	    int kind = -1;
	    if (fallback) {
		  if (assoc) kind = assoc->peek_default(vec, real, text, object);
		  if (kind < 0 && count) break;
		  key = "default";
	    } else if (!assoc->peek_entry(pos, key, vec, real, text, kind,
					   decl.index_signed, nullptr, &object)) {
		  break;
	    }
	    if (pos) out += ", ";
	    out += key;
	    out += ':';
	    switch (kind) {
		case 0:
		  out += packed_leaf
			? vpip_format_packed_value(packed_leaf, std::move(vec), true)
			: vpip_format_integral_literal(vec, decl.value_signed);
		  break;
		case 1: {
		  char buf[64];
		  snprintf(buf, sizeof buf, "%g", real);
		  out += buf;
		  break;
		}
		case 2:
		  append_quoted_string_(out, text);
		  break;
		case 3:
		  out += vvp_format_cobject_p(object, depth + 1);
		  break;
		default:
		  // The empty map needs a legal default-only pattern.
		  switch (decl.value_kind) {
		      case 'b':
		      case 'v':
			if (packed_leaf && layout.packed_leaf_width) {
			      vvp_vector4_t value(layout.packed_leaf_width,
					  decl.value_kind == 'b' ? BIT4_0 : BIT4_X);
			      out += vpip_format_packed_value(packed_leaf, std::move(value), true);
			} else {
			      out += decl.value_kind == 'b' ? "'0" : "'x";
			}
			break;
		      case 'f':
		      case 'r': out += "0.0"; break;
		      case 'S': out += "\"\""; break;
		      case 'o': out += "null"; break;
		  }
		  break;
	    }
	    if (fallback) break;
      }
      out += '}';
      return out;
}

/* Shared object -> `'{name:value, ...}` renderer for %p and object string
   value fetches (see vpi_priv.h). Used by the static-array element path
   (array.cc), the dynamic-array/queue element path (the thread object stack
   handle in vpi_vthr_vector.cc), and any other object string fetch. */
/* Track the active object/container rendering path so a cycle that runs
 * through a queue, dynamic array, associative array, or class member
 * stops at its first repeat instead of growing exponentially through the
 * depth guard. */
static std::vector<const void*> format_p_active_;
static std::vector<uint64_t> format_p_active_ids_;

extern "C" int vpip_format_p_push_id(long long id)
{
      if (id <= 0) return 1;
      uint64_t uid = (uint64_t)id;
      for (uint64_t active : format_p_active_ids_) {
	    if (active == uid) return 0;
      }
      format_p_active_ids_.push_back(uid);
      return 1;
}

extern "C" void vpip_format_p_pop_id(void)
{
      if (!format_p_active_ids_.empty())
	    format_p_active_ids_.pop_back();
}

struct format_p_active_guard_ {
      explicit format_p_active_guard_(const vvp_object_t&obj)
      {
	    if (const vvp_cobject*cobj = obj.peek<vvp_cobject>()) {
		  key_ = cobj;
		  object_id_ = cobj->object_id();
	    } else if (const vvp_darray*da = obj.peek<vvp_darray>())
		  key_ = da;
	    else if (const vvp_assoc_base*assoc = obj.peek<vvp_assoc_base>())
		  key_ = assoc;
	    if (!key_) return;
	    for (const void*active : format_p_active_) {
		  if (active == key_) {
			cycle_ = true;
			return;
		  }
	    }
	    if (object_id_ != 0) {
		  for (uint64_t active : format_p_active_ids_) {
			if (active == object_id_) {
			      cycle_ = true;
			      return;
			}
		  }
	    }
	    format_p_active_.push_back(key_);
	    pushed_ = true;
	    if (object_id_ != 0) {
		  format_p_active_ids_.push_back(object_id_);
		  pushed_id_ = true;
	    }
      }
      ~format_p_active_guard_()
      {
	    if (pushed_id_) format_p_active_ids_.pop_back();
	    if (pushed_) format_p_active_.pop_back();
      }
      bool cycle() const { return cycle_; }

    private:
      const void*key_ = nullptr;
      uint64_t object_id_ = 0;
      bool cycle_ = false;
      bool pushed_ = false;
      bool pushed_id_ = false;
};

static std::string vvp_format_cobject_p_inner(const vvp_object_t&obj, int depth,
                                              bool element_signed,
                                              const vvp_container_layout_s*layout,
                                              vpiHandle packed_leaf,
                                              bool assoc_index_signed)
{
      if (layout && layout->assoc.index_width) {
	    const auto*assoc = obj.peek<vvp_assoc_base>();
	    if (assoc || obj.test_nil())
		  return depth > 32 ? "..."
			: format_integral_assoc_(assoc, *layout, packed_leaf, depth);
      }
      if (layout && obj.test_nil())
	    return std::string("'{}");
      if (layout && layout->kind == VVP_CONTAINER_ASSOC && packed_leaf) {
	    if (const auto*assoc = obj.peek<vvp_assoc_vec4>())
		  return format_packed_assoc_(*assoc, packed_leaf, assoc_index_signed,
					      depth);
      }
	// A string-keyed map, or one whose values are containers rather than
	// packed leaves: render every entry by its value kind (21.2.1.6).
      if (const auto*assoc = obj.peek<vvp_assoc_base>()) {
	    if (depth > 32) return std::string("...");
	    return format_packed_assoc_(*assoc, packed_leaf,
					layout ? layout->assoc.index_signed : false,
					depth, layout);
      }
	// A container value (queue/darray element that is itself a
	// queue or dynamic array — e.g. `int qq[$][$]`): render its
	// elements recursively. Reading such an element through the
	// vec4 path aborted the decimal formatter on a garbage width.
      if (vvp_darray*da = obj.peek<vvp_darray>()) {
	    // A typed declaration advances through its finite layout chain.
	    // Untyped object walks still need a guard for cyclic graphs.
	    if (depth > 32 && !(layout && packed_leaf))
		  return std::string("...");
	    bool is_real = dynamic_cast<vvp_queue_real*>(da)
		  || dynamic_cast<vvp_darray_real*>(da);
	    bool is_str = dynamic_cast<vvp_queue_string*>(da)
		  || dynamic_cast<vvp_darray_string*>(da);
	    bool is_obj = dynamic_cast<vvp_queue_object*>(da)
		  || dynamic_cast<vvp_darray_object*>(da);
	        const vvp_container_layout_s*element_layout = layout
		  ? layout->element.get() : da->declared_element_container_layout().get();
	// A fixed array of queues records the signedness of its integral
	// elements in the element layout; the caller has no scalar type to
	// pass, so honour the declaration here (IEEE 1800-2023 21.2.1.6).
    const bool value_signed = element_signed
		  || (layout && layout->queue_element_signed);
    std::string out = "'{";
	    size_t sz = da->get_size();
	    for (size_t i = 0 ; i < sz ; i += 1) {
		  if (i) out += ", ";
		  if (is_real) {
			double d = 0.0;
			da->get_word(i, d);
			char b[64];
			snprintf(b, sizeof b, "%g", d);
			out += b;
		  } else if (is_str) {
			std::string s;
			da->get_word(i, s);
			append_quoted_string_(out, s);
		            } else if (is_obj) {
			vvp_object_t sub;
			da->get_word(i, sub);
			out += vvp_format_cobject_p(sub, depth+1, value_signed,
				   element_layout, packed_leaf);
		  } else {
			vvp_vector4_t v;
			da->get_word(i, v);
			if (packed_leaf && layout && layout->packed_leaf_width) {
			      out += vpip_format_packed_value(packed_leaf, std::move(v));
			            } else {
			      out += vpip_format_integral_decimal(v, value_signed);
			  }
		  }
	    }
	    out += "}";
	    return out;
      }

      vvp_cobject*cobj = obj.peek<vvp_cobject>();
      if (!cobj)
	    return obj.test_nil() ? std::string("null")
	                          : std::string("<object>");
      const class_type*defn = cobj->get_defn();
      if (!defn)
	    return obj.test_nil() ? std::string("null")
	                          : std::string("<object>");
	// Bound recursion so a cyclic object graph (a class handle that
	// references itself, directly or transitively) cannot loop forever.
      if (depth > 32)
	    return std::string("...");

      std::string out = "'{";
      int active = defn->is_tagged_union_type()
	    ? cobj->union_active_member() : -1;
      bool first = true;
      size_t property_count = defn->property_count();
	// An untagged union has no active-member tag. IEEE 1800 requires
	// %p to print only its first declared member.
      if (defn->is_union_type() && !defn->is_tagged_union_type())
	    property_count = 1;
      for (size_t i = 0 ; i < property_count ; i += 1) {
	    if (defn->is_tagged_union_type() && active != (int)i)
		  continue;
	    if (!first) out += ", ";
	    first = false;
	    out += defn->property_name(i);
	    if (defn->property_is_void(i))
		  continue;
	    out += ":";
	    if (defn->property_base_type(i) == "V") continue;
	    const auto*property_layout = defn->property_container_layout(i);
	    if (!defn->property_base_type(i).empty()
		&& defn->property_base_type(i)[0] == 'M'
		&& !defn->property_typespec(i)
		&& !property_layout) {
		  out += "<container>";
		  continue;
	    }
	    if (defn->property_typespec(i)) {
		  format_packed_property_(out, cobj, defn, i, depth);
		  continue;
	    }
	    const auto&fixed_dims = defn->property_dimensions(i);
	    if (!fixed_dims.empty()) {
		  out += format_fixed_scalar_property_(cobj, defn, i, fixed_dims,
						   0, 0, depth);
		  continue;
	    }
	    uint64_t count = defn->property_array_size(i);
	    if (count > 1) out += "'{";
	    for (uint64_t leaf = 0; leaf < count; leaf += 1) {
		  if (leaf) out += ", ";
		  out += format_cobject_property_(cobj, defn, i, (size_t)leaf, depth);
	    }
	    if (count > 1) out += "}";
      }
      out += "}";
      return out;
}

std::string vvp_format_cobject_p(const vvp_object_t&obj, int depth,
                                 bool element_signed,
                                 const vvp_container_layout_s*layout,
                                 vpiHandle packed_leaf, bool assoc_index_signed)
{
      format_p_active_guard_ guard(obj);
      if (guard.cycle())
	    return std::string("...");
      return vvp_format_cobject_p_inner(obj, depth, element_signed,
                                        layout, packed_leaf,
                                        assoc_index_signed);
}

__vpiCobjectVar::__vpiCobjectVar(__vpiScope*sc, const char*na, vvp_net_t*ne,
                                 bool automatic_storage,
                                 bool virtual_interface,
                                 bool virtual_interface_modport)
: __vpiBaseVar(sc, na, ne, automatic_storage)
, virtual_interface_(virtual_interface)
, virtual_interface_modport_(virtual_interface_modport)
{
}

const class_type* __vpiCobjectVar::declared_class_type() const
{
      return get_declared_class_type_(get_object_fun_(this));
}

vvp_fun_signal_object* __vpiCobjectVar::signal_object_fun() const
{
      return get_object_fun_(this);
}

int __vpiCobjectVar::get_type_code(void) const
{
      if (virtual_interface_) return vpiVirtualInterfaceVar;
      const class_type*defn = get_declared_class_type_(get_object_fun_(this));
      const bool net = is_nettype_net();
      if (defn && defn->is_union_type())
	    return net ? vpiUnionNet : vpiUnionVar;
      if (defn && defn->is_struct_type())
	    return net ? vpiStructNet : vpiStructVar;
      return vpiClassVar;
}

int __vpiCobjectVar::vpi_get(int code)
{
      switch (code) {
	case vpiNetType:
	    return is_nettype_net() ? vpiNettypeNet : vpiUndefined;
	case vpiPacked:
	    if (get_type_code() == vpiStructVar || get_type_code() == vpiUnionVar
		|| get_type_code() == vpiStructNet || get_type_code() == vpiUnionNet)
		  return 0;
	    break;
	case vpiTagged: {
	      if (get_type_code() != vpiUnionVar && get_type_code() != vpiUnionNet)
		    return 0;
	      const class_type*defn =
		    get_declared_class_type_(get_object_fun_(this));
	      return defn && defn->is_tagged_union_type();
	}
	case vpiIsModPort:
	    return virtual_interface_modport_ ? 1 : 0;
	case vpiIsStruct: {
	      vvp_fun_signal_object*fun = get_object_fun_(this);
	      const class_type*defn = get_declared_class_type_(fun);
	      return defn && defn->is_struct_type() && !defn->is_union_type();
	}
	case vpiLineNo:
	    return get_source_lineno();

	case vpiSize:
	    return 64;

	case vpiConstType:
	    return vpiNullConst;

	case vpiSigned:
	    return 0;

	case vpiAutomatic:
	    return automatic_storage() ? 1 : 0;

#if defined(CHECK_WITH_VALGRIND) || defined(BR916_STOPGAP_FIX)
	case _vpiFromThr:
	    return _vpiNoThr;
#endif

	default:
	    break;
      }
      fprintf(stderr, "vvp error: get %d not supported by vpiClassVar\n", code);
      return vpiUndefined;
}

char* __vpiCobjectVar::vpi_get_str(int code)
{
      if (code == vpiFile) {
	    if (has_source_loc() && get_source_file_idx() < file_names.size())
		  return simple_set_rbuf_str(file_names[get_source_file_idx()]);
	    return NULL;
      }
      return __vpiBaseVar::vpi_get_str(code);
}

void __vpiCobjectVar::vpi_get_value(p_vpi_value val)
{
      vvp_fun_signal_object*fun = get_object_fun_(this);
      assert(fun);
	// An unpacked struct or union is a value, not a nullable class handle.
	// Reading it through VPI (including a direct %p display) must therefore
	// materialize its default value just like an ordinary member read does.
	// Class-handle signals still remain null because they have no init_defn_.
      vvp_object_t obj = fun->get_object();

      switch (val->format) {
	case vpiObjTypeVal:
	    val->value.misc = reinterpret_cast<char*>(obj.peek<vvp_object>());
	    break;
	case vpiBinStrVal:
	case vpiDecStrVal:
	case vpiOctStrVal:
	case vpiHexStrVal:
	case vpiStringVal:
	    {
	          std::string aggregate;
	          const char*desc = 0;
	          if (vvp_cobject*cobj = obj.peek<vvp_cobject>()) {
			const class_type*defn = cobj->get_defn();
			if (defn && defn->is_struct_type()) {
			      aggregate = vvp_format_cobject_p(obj);
			      desc = aggregate.c_str();
			}
	          }
	          if (!desc)
			desc = describe_class_object_(obj);
	          char*rbuf = static_cast<char *>(need_result_buf(strlen(desc)+1, RBUF_VAL));
	          strcpy(rbuf, desc);
	    val->value.str = rbuf;
	    }
	    break;

	case vpiScalarVal:
	    val->value.scalar = obj.test_nil() ? vpi0 : vpi1;
	    break;

	case vpiIntVal:
	    val->value.integer = obj.test_nil() ? 0 : 1;
	    break;

	case vpiVectorVal:
	    val->value.vector = static_cast<p_vpi_vecval>
	                        (need_result_buf(2*sizeof(s_vpi_vecval),
	                                         RBUF_VAL));
	    val->value.vector[0].aval = obj.test_nil() ? 0 : 1;
	    val->value.vector[0].bval = 0;
	    val->value.vector[1].aval = 0;
	    val->value.vector[1].bval = 0;
	    break;

	case vpiRealVal:
	    val->value.real = obj.test_nil() ? 0.0 : 1.0;
	    break;

	case vpiStrengthVal:
	    /* A class handle has no strength; suppress the format so callers
	       such as $display warn without a vvp error on stderr. */
	    val->format = vpiSuppressVal;
	    break;

	default:
	    fprintf(stderr, "vvp error: format %d not supported "
	                    "by vpiClassVar\n", (int)val->format);
	    val->format = vpiSuppressVal;
	    break;
      }
}

int64_t __vpiCobjectVar::vpi_get64(int code)
{
      if (code != vpiObjId || virtual_interface_)
	    return __vpiBaseVar::vpi_get64(code);
      vvp_fun_signal_object*fun = get_object_fun_(this);
      if (!fun) return 0;
      vvp_object_t obj = fun->peek_object();
      vvp_cobject*cobj = get_class_object_(obj);
      return cobj ? (int64_t)cobj->object_id() : 0;
}

class __vpiClassObject : public __vpiHandle {
    public:
      explicit __vpiClassObject(vvp_cobject*object) : object_(object) { }

      int get_type_code(void) const override { return vpiClassObj; }

      int64_t vpi_get64(int code) override
      {
	    if (code != vpiObjId || !vvp_object::pointer_is_live(object_))
		  return __vpiHandle::vpi_get64(code);
	    return (int64_t)object_->object_id();
      }

      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiClassTypespec
		&& vvp_object::pointer_is_live(object_)) {
		  const class_type*type = object_->get_defn();
		  if (type)
			if (vpiHandle typespec = type->class_typespec())
			      return typespec;
		  return const_cast<class_type*>(type);
	    }
	    return __vpiHandle::vpi_handle(code);
      }

    private:
      vvp_cobject*object_;
};

static vpiHandle class_object_handle_(vvp_cobject*object)
{
      return object ? new __vpiClassObject(object) : 0;
}

vpiHandle __vpiCobjectVar::vpi_handle(int code)
{
      vvp_fun_signal_object*fun = get_object_fun_(this);

      switch (code) {
	  case vpiTypespec:
	    if (virtual_interface_) return interface_typespec_;
	    if (typespec_) return typespec_;
	    if (const class_type*defn = get_declared_class_type_(fun)) {
		  if (!defn->is_struct_type() && !defn->is_union_type())
			return vpip_declared_class_typespec(defn);
	    }
	    return __vpiBaseVar::vpi_handle(code);
	  case vpiExpr: {
		if (!virtual_interface_ || !fun)
		      return 0;
		vvp_object_t obj = fun->peek_object();
		vvp_vinterface*vif = obj.peek<vvp_vinterface>();
		return vif ? vif->vif_scope() : 0;
	  }
          case vpiClassTypespec:
            return vpip_declared_class_typespec(get_declared_class_type_(fun));

          case vpiClassDefn:
            if (fun) {
                  vvp_object_t obj = fun->peek_object();
                  if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
                        return const_cast<class_type*>(cobj->get_defn());
            }
            return 0;

          case vpiClassObj:
            if (fun) {
                  vvp_object_t obj = fun->peek_object();
                  return class_object_handle_(get_class_object_(obj));
            }
            return 0;

          default:
            return __vpiBaseVar::vpi_handle(code);
      }
}

vpiHandle __vpiCobjectVar::vpi_put_value(p_vpi_value val, int)
{
      vvp_object_t obj;

      switch (val->format) {
	  case vpiObjTypeVal: {
	    vvp_object*raw = reinterpret_cast<vvp_object*>(val->value.misc);
	    if (raw && (!vvp_object::pointer_is_live(raw)
		      || !dynamic_cast<vvp_cobject*>(raw))) {
		  fprintf(stderr, "vvp error: vpiClassVar put rejected an invalid "
			  "or non-class VVP object pointer.\n");
		  return 0;
	    }
	    obj = raw;
            break;
	  }

	  case vpiIntVal:
	    if (val->value.integer != 0) {
		  fprintf(stderr, "vvp error: vpiClassVar integer put accepts only "
			  "0 (null), got %d.\n", (int)val->value.integer);
		  return 0;
	    }
	    obj.reset();
	    break;

          case vpiStringVal:
            if (val->value.str
                && strcmp(val->value.str, "null") != 0
                && strcmp(val->value.str, "    null") != 0) {
                  /* iverilog emits the wrapping vpiClassVar handle
                     when a class-property of string type is used as
                     the destination of $value$plusargs (or similar
                     VPI lvalue). VPI doesn't have a way for us to
                     reach the inner string field from here, so this
                     assignment is silently dropped. The plusarg's
                     return value (matched/not-matched) is unaffected.
                     One-shot warning so the user knows the value did
                     not propagate. */
                  static bool warned = false;
                  if (!warned) {
                        fprintf(stderr, "vvp warning: dropping string put"
                                " of '%s' to a vpiClassVar — class string"
                                " properties cannot yet receive VPI string"
                                " writes (further similar warnings"
                                " suppressed)\n", val->value.str);
                        warned = true;
                  }
                  return 0;
            }
            break;

          default:
            fprintf(stderr, "vvp error: format %d not supported "
                            "for vpiClassVar put\n", (int)val->format);
            return 0;
      }

      vvp_net_ptr_t dest(get_net(), 0);
      vvp_send_object(dest, obj, vthread_get_wt_context());
      return 0;
}


/*
 * M12: a VPI handle for one member (property) of a live class object.
 * The handle binds the OWNING class variable and a property index; the
 * live object is re-fetched on every access, so the handle stays valid
 * across object re-assignment (and reports nil values when the
 * variable holds null).
 */
/* M12-7 (defined below): iterate covergroup items of the object held
 * by a variable or nested member handle. */
static vpiHandle covgrp_iterate_items_(vpiHandle root, int code);

/* Fixed dimensions of a container-typed class property: read each slot in
 * declared order and format it as its own pattern, so %p of the containing
 * class keeps every element (IEEE 1800-2017 21.2.1.7,
 * 1800-2023 21.2.1.6). */
static std::string format_fixed_object_member_(
      vvp_cobject*cobj, const class_type*defn, size_t prop,
      const std::vector<std::pair<int,int> >&dims, size_t dim,
      uint64_t leaf, const vvp_container_layout_s*layout)
{
      if (dim == dims.size()) {
	    vvp_object_t sub;
	    cobj->get_object(prop, sub, leaf);
	    return vvp_format_cobject_p(sub, 1, false, layout, 0,
				defn->property_assoc_index_signed(prop));
      }
      const int64_t left = dims[dim].first;
      const int64_t right = dims[dim].second;
      const int64_t low = std::min(left, right);
      const uint64_t count = std::max(left, right) - low + 1;
      const int step = left <= right ? 1 : -1;
      std::string out = "'{";
      for (int64_t idx = left;; idx += step) {
	    if (idx != left) out += ", ";
	    out += format_fixed_object_member_(cobj, defn, prop, dims,
					       dim + 1, leaf * count + (idx - low),
					       layout);
	    if (idx == right) break;
      }
      out += "}";
      return out;
}

class __vpiClassMember;
static vpiHandle make_class_packed_member_(__vpiClassMember*root,
                                           vpiHandle member_spec,
                                           unsigned offset, unsigned total_width,
                                           vpiHandle parent);

static int class_typespec_aggregate_code_(vpiHandle spec)
{
      for (int depth = 0 ; spec && depth < 16 ; depth += 1) {
            int type = spec->get_type_code();
            if (type == vpiStructTypespec) return vpiStructVar;
            if (type == vpiUnionTypespec) return vpiUnionVar;
            if (type == vpiArrayTypespec) return 0;
            vpiHandle next = spec->vpi_handle(vpiTypedefAlias);
            if (!next || next == spec) break;
            spec = next;
      }
      return 0;
}

class __vpiClassMember;
class __vpiClassSubArray;

class __vpiClassMember : public __vpiDarrayVar {
    public:
      __vpiClassMember(__vpiCobjectVar*parent, const class_type*defn,
		       unsigned idx)
      : __vpiDarrayVar(0, defn->property_name(idx).c_str(),
		       parent ? parent->get_net() : 0),
	parent_(parent), parent_member_(0), defn_(defn), idx_(idx)
      {
	    decode_type_();
      }
	/* M12-5: a nested member — the containing object is itself an
	   object-valued member, re-fetched through the parent chain on
	   every access so the handle stays valid across re-assignment
	   anywhere along the path. */
      __vpiClassMember(__vpiClassMember*parent_member, const class_type*defn,
		       unsigned idx)
      : __vpiDarrayVar(0, defn->property_name(idx).c_str(),
		       parent_member ? parent_member->get_net() : 0),
	parent_(0), parent_member_(parent_member), defn_(defn), idx_(idx)
      {
	    decode_type_();
      }
	/* A member of the object held in one word of a fixed array of
	   class handles. The containing object is re-fetched through the
	   owning array member on every access. */
      __vpiClassMember(__vpiClassMember*parent_array, const class_type*defn,
		       unsigned idx, unsigned leaf)
      : __vpiDarrayVar(0, defn->property_name(idx).c_str(),
		       parent_array ? parent_array->get_net() : 0),
	parent_(0), parent_member_(parent_array), parent_leaf_(leaf),
	parent_array_word_(true), defn_(defn), idx_(idx)
      {
	    decode_type_();
      }

      int get_type_code(void) const override
      {
	    return (is_fixed_array_() || is_container_())
		 ? vpiArrayVar : type_code_;
      }

      const vvp_container_layout_s*container_layout() const override
      {
	    return defn_->property_container_layout(idx_);
      }

      std::string format_packed_p()
      {
	    const auto*layout = container_layout();
	    const auto&dims = defn_->property_dimensions(idx_);
	    if (layout && !dims.empty()) {
		  vvp_cobject*cobj = live_object_();
		  if (!cobj) return "null";
		  return format_fixed_object_member_(cobj, defn_, idx_, dims, 0, 0,
					    layout);
	    }
	    if (layout && layout->kind == VVP_CONTAINER_ASSOC
		&& dims.empty())
		  return vvp_format_cobject_p(live_member_value_(), 0, false,
					      layout, defn_->property_typespec(idx_));
	    if (!dims.empty() && !defn_->property_typespec(idx_)) {
		  vvp_cobject*cobj = live_object_();
		  if (!cobj) return "null";
		  return format_fixed_scalar_property_(cobj, defn_, idx_, dims, 0, 0,
						0);
	    }
	    if (!defn_->property_typespec(idx_)) return {};
	    vvp_cobject*cobj = live_object_();
	    if (!cobj) return {};
	    std::string result;
	    format_packed_property_(result, cobj, defn_, idx_);
	    return result;
      }

      bool is_nettype_select_() const
      {
	    if (parent_member_) return parent_member_->is_nettype_select_();
	    return parent_ && parent_->is_nettype_net();
      }

      int vpi_get(int code) override
      {
	    if (code == vpiNetType)
		  return is_nettype_select_() ? vpiNettypeNetSelect : vpiUndefined;
	    if (code == vpiHasActual)
		  return defn_->property_is_static(idx_) || live_object_() != 0;
	    if (code == vpiAutomatic && !defn_->property_is_static(idx_))
		  return parent_member_ ? parent_member_->vpi_get(code)
		                        : parent_->vpi_get(code);
	    if (is_fixed_array_()) {
		  switch (code) {
		      case vpiArrayType:
			return vpiStaticArray;
		      case vpiSize:
			return (int)get_size();
		      case vpiSigned:
			return signed_ ? 1 : 0;
		      case vpiAutomatic:
			return 0;
		      default:
			return vpiUndefined;
		  }
	    }
	    if (is_container_()) {
		  switch (code) {
		      case vpiArrayType:
			if (get_vvp_assoc()) return vpiAssocArray;
			if (vvp_darray*array = get_vvp_darray())
			      return dynamic_cast<vvp_queue*>(array)
				   ? vpiQueueArray : vpiDynamicArray;
			if (kind_ == 'q')
			      return declared_array_type_;
			return vpiDynamicArray;
		      case vpiSize:
			return (int)get_size();
		      default:
			return __vpiDarrayVar::vpi_get(code);
		  }
	    }
	    switch (code) {
		case vpiPacked:
		      if (type_code_ == vpiStructVar || type_code_ == vpiUnionVar
			  || type_code_ == vpiStructNet || type_code_ == vpiUnionNet)
			return kind_ == 'v' ? 1 : 0;
		      return 0;
		case vpiTagged: {
		      if (type_code_ != vpiUnionVar && type_code_ != vpiUnionNet)
			return 0;
		      const class_type*member_type =
			    defn_->property_declared_class_type(idx_);
		      return member_type && member_type->is_tagged_union_type();
		}
		case vpiIsStruct: {
		      if (type_code_ == vpiStructVar) return 1;
		      if (type_code_ == vpiUnionVar) return 0;
		      const class_type*member_type =
			    defn_->property_declared_class_type(idx_);
		      return member_type && member_type->is_struct_type()
			    && !member_type->is_union_type();
		}
		case vpiSize:      return (int)width_;
		case vpiSigned:    return signed_ ? 1 : 0;
		case vpiAutomatic: return 0;
		case vpiArrayType:
		  return (kind_ == 'q') ? vpiQueueArray : vpiUndefined;
		default:
		  return vpiUndefined;
	    }
      }

      int64_t vpi_get64(int code) override
      {
	    if (code != vpiObjId || kind_ != 'o' || is_container_())
		  return __vpiDarrayVar::vpi_get64(code);
	    vvp_object_t obj = live_member_value_();
	    vvp_cobject*cobj = get_class_object_(obj);
	    return cobj ? (int64_t)cobj->object_id() : 0;
      }

      char* vpi_get_str(int code) override
      {
	    const std::string&nm = defn_->property_name(idx_);
	    switch (code) {
		case vpiName: {
		      char*rbuf = (char*)need_result_buf(nm.size()+1, RBUF_STR);
		      strcpy(rbuf, nm.c_str());
		      return rbuf;
		}
		case vpiFullName: {
		      char*pn = parent_member_
			    ? parent_member_->vpi_get_str(vpiFullName)
			    : parent_->vpi_get_str(vpiFullName);
		      std::string full = std::string(pn ? pn : "?") + "." + nm;
		      char*rbuf = (char*)need_result_buf(full.size()+1, RBUF_STR);
		      strcpy(rbuf, full.c_str());
		      return rbuf;
		}
		default:
		  return 0;
	    }
      }

      void read_member_value_(size_t leaf, p_vpi_value val)
      {
	    vvp_cobject*cobj = live_object_();
	    if (!cobj) {
		  val->format = vpiSuppressVal;
		  return;
	    }
	    switch (kind_) {
		case 'v': {
		      vvp_vector4_t vec;
		      cobj->get_vec4(idx_, vec, leaf);
		      if (val->format == vpiObjTypeVal)
			    val->format = (width_ <= 32) ? vpiIntVal
							 : vpiVectorVal;
		      vpip_vec4_get_value(vec, vec.size() ? vec.size() : width_,
					  signed_, val);
		      return;
		}
		case 'r': {
		      if (val->format == vpiObjTypeVal)
			    val->format = vpiRealVal;
		      if (val->format == vpiRealVal) {
			    val->value.real = cobj->get_real(idx_, leaf);
			    return;
		      }
		      vpip_real_get_value(cobj->get_real(idx_, leaf), val);
		      return;
		}
		case 'S': {
		      std::string s = cobj->get_string(idx_, leaf);
		      val->format = vpiStringVal;
		      char*rbuf = (char*)need_result_buf(s.size()+1, RBUF_VAL);
		      memcpy(rbuf, s.c_str(), s.size()+1);
		      val->value.str = rbuf;
		      return;
		}
		case 'o': {
		      vvp_object_t obj;
		      cobj->get_object(idx_, obj, leaf);
		      val->format = vpiStringVal;
		      const char*desc = describe_class_object_(obj);
		      char*rbuf = (char*)need_result_buf(strlen(desc)+1, RBUF_VAL);
		      strcpy(rbuf, desc);
		      val->value.str = rbuf;
		      return;
		}
		case 'q':
		case 'd': {
		      vvp_object_t obj;
		      cobj->get_object(idx_, obj, leaf);
		      if (val->format == vpiObjTypeVal) {
			    val->value.misc = reinterpret_cast<char*>(
				  obj.peek<vvp_object>());
			    return;
		      }
		      switch (val->format) {
			  case vpiBinStrVal:
			  case vpiOctStrVal:
			  case vpiDecStrVal:
			  case vpiHexStrVal:
			  case vpiStringVal: {
				std::string text = vvp_format_cobject_p(
				      obj, 0, false,
				      defn_->property_container_layout(idx_),
				      defn_->property_typespec(idx_),
				      defn_->property_assoc_index_signed(idx_));
				char*rbuf = (char*)need_result_buf(
				      text.size()+1, RBUF_VAL);
				strcpy(rbuf, text.c_str());
				val->format = vpiStringVal;
				val->value.str = rbuf;
				return;
			  }
			  default:
				break;
		      }
		      val->format = vpiSuppressVal;
		      return;
		}
		default:
		  fprintf(stderr, "vpi sorry: reading class member '%s' "
			  "(type '%s') through VPI is not supported.\n",
			  defn_->property_name(idx_).c_str(),
			  defn_->property_base_type(idx_).c_str());
		  val->format = vpiSuppressVal;
		  return;
	    }
      }

      vpiHandle write_member_value_(size_t leaf, p_vpi_value val)
      {
	    vvp_cobject*cobj = live_object_();
	    if (!cobj)
		  return 0;
	    switch (kind_) {
		case 'v': {
		      vvp_vector4_t vec(width_, BIT4_0);
		      if (val->format == vpiIntVal) {
			    unsigned long raw =
				  (unsigned long)(PLI_UINT32)val->value.integer;
			    unsigned w32 = width_ < 32 ? width_ : 32;
			    vec.setarray(0, w32, &raw);
			      // sign-extend negative ints into wider members
			    if (width_ > 32 && val->value.integer < 0)
				  for (unsigned b = 32 ; b < width_ ; b += 1)
					vec.set_bit(b, BIT4_1);
		      } else if (val->format == vpiScalarVal) {
			    vvp_bit4_t bit;
			    switch (val->value.scalar) {
				case vpi0: bit = BIT4_0; break;
				case vpi1: bit = BIT4_1; break;
				case vpiZ: bit = BIT4_Z; break;
				case vpiX: bit = BIT4_X; break;
				default:
				  fprintf(stderr, "vpi error: invalid scalar value %d "
					  "for class member write.\n",
					  (int)val->value.scalar);
				  return 0;
			    }
			    vec.set_bit(0, bit);
		      } else if (val->format == vpiVectorVal) {
			    p_vpi_vecval vp = val->value.vector;
			    for (unsigned b = 0 ; b < width_ ; b += 1) {
				  int word = b / 32, bit = b % 32;
				  int a = (vp[word].aval >> bit) & 1;
				  int bb = (vp[word].bval >> bit) & 1;
				  vec.set_bit(b, (vvp_bit4_t)((bb << 1) | a));
			    }
		      } else {
			    fprintf(stderr, "vpi sorry: format %d not "
				    "supported for class member writes.\n",
				    (int)val->format);
			    return 0;
		      }
		      cobj->set_vec4(idx_, vec, leaf);
		      return 0;
		}
		case 'r':
		  if (val->format == vpiRealVal) {
			cobj->set_real(idx_, val->value.real, leaf);
		  } else if (val->format == vpiIntVal) {
			cobj->set_real(idx_, (double)val->value.integer, leaf);
		  } else {
			fprintf(stderr, "vpi sorry: format %d not supported "
				"for real class member writes.\n",
				(int)val->format);
		  }
		  return 0;
		case 'S':
		  if (val->format == vpiStringVal && val->value.str) {
			cobj->set_string(idx_, std::string(val->value.str), leaf);
		  } else {
			fprintf(stderr, "vpi sorry: format %d not supported "
				"for string class member writes.\n",
				(int)val->format);
		  }
		  return 0;
		default:
		  fprintf(stderr, "vpi sorry: writing class member '%s' "
			  "(type '%s') through VPI is not supported.\n",
			  defn_->property_name(idx_).c_str(),
			  defn_->property_base_type(idx_).c_str());
		  return 0;
	    }
      }

      void vpi_get_value(p_vpi_value val) override
      {
	    if (is_fixed_array_() || is_container_()) {
		  __vpiDarrayVar::vpi_get_value(val);
		  return;
	    }
	    if (defn_->property_is_static(idx_)) {
		  canonical_storage_()->vpi_get_value(val);
		  return;
	    }
	    read_member_value_(0, val);
      }

      vpiHandle vpi_put_value(p_vpi_value val, int) override
      {
	    if (is_fixed_array_() || is_container_()) {
		  fprintf(stderr, "vpi sorry: writing a whole runtime-container "
			  "class property is not supported; write an element.\n");
		  return 0;
	    }
	    if (defn_->property_is_static(idx_))
		  return canonical_storage_()->vpi_put_value(val, vpiNoDelay);
	    return write_member_value_(0, val);
      }

      vpiHandle vpi_handle(int code) override
      {
	    if (code == vpiPrefix && !defn_->property_is_static(idx_))
		  return parent_member_ ? static_cast<vpiHandle>(parent_member_)
		                        : static_cast<vpiHandle>(parent_);
	    if (code == vpiTypespec && !is_fixed_array_() && !is_container_()) {
		  if (packed_spec_) return packed_spec_;
		  if (type_code_ == vpiIntVar)
			return vpip_make_builtin_typespec(vpiIntTypespec);
		  if (type_code_ == vpiRealVar)
			return vpip_make_builtin_typespec(vpiRealTypespec);
		  if (type_code_ == vpiStringVar)
			return vpip_make_builtin_typespec(vpiStringTypespec);
	    }
	    if (code == vpiClassObj)
		  return class_object_handle_(get_class_object_(live_member_value_()));
	    if (code == vpiClassTypespec && kind_ == 'o') {
		  if (vvp_cobject*cobj = member_object_())
			return const_cast<class_type*>(cobj->get_defn());
		  return 0;
	    }
	    if (is_fixed_array_() || is_container_()) {
		  if (code == vpiLeftRange)
			return get_left_range();
		  if (code == vpiRightRange)
			return get_right_range();
	    }
	    if (code == vpiParent || code == vpiScope) {
		  if (parent_member_) return parent_member_;
		  return parent_;
	    }
	    return 0;
      }

	/* M12-5: iterate / find members of an OBJECT-VALUED member, so
	   dotted paths and vpiMember recursion descend any depth. The
	   member set follows the LIVE stored object's class (a null
	   object has no members). */
      vpiHandle vpi_iterate(int code) override
      {
	    if ((is_fixed_array_() || is_container_())
		&& (code == vpiMember || code == vpiMemoryWord
		    || code == vpiReg))
		  return vpi_array_base_iterate(code);
	    if (code == vpiCoverpoint || code == vpiCoverCross)
		  return covgrp_iterate_items_(this, code);
	    if (code != vpiMember && code != vpiVariables)
		  return 0;
	    refresh_children_();
	    if (children_.empty())
		  return 0;
	    vpiHandle*args = (vpiHandle*)malloc(children_.size() * sizeof(vpiHandle));
	    for (size_t idx = 0 ; idx < children_.size() ; idx += 1)
		  args[idx] = children_[idx];
	    return vpip_make_iterator(children_.size(), args, true);
      }

      vpiHandle member_by_name(const char*name)
      {
	    refresh_children_();
	    for (size_t idx = children_.size() ; idx > 0 ; idx -= 1) {
		  const char*child_name =
			::vpi_get_str(vpiName, children_[idx-1]);
		  if (child_name && strcmp(child_name, name) == 0)
			return children_[idx-1];
	    }
	    return 0;
      }

	/* The object stored IN this member (nil-safe). */
      vvp_cobject* member_object_()
      {
	    if (kind_ != 'o' || is_container_() || is_fixed_array_()) return 0;
	    vvp_object_t obj = live_member_value_();
	    return obj.peek<vvp_cobject>();
      }

      vvp_cobject* member_object_at_(unsigned leaf) const
      {
	    if (!is_fixed_array_()) return 0;
	    vvp_object_t obj;
	    if (defn_->property_is_static(idx_)) {
		  defn_->get_object(0, idx_, obj, leaf);
	    } else {
		  vvp_cobject*cobj = live_object_();
		  if (!cobj) return 0;
		  cobj->get_object(idx_, obj, leaf);
	    }
	    return get_class_object_(obj);
      }

      vpiHandle member_by_word(const char*name, unsigned leaf)
      {
	    vvp_cobject*obj = member_object_at_(leaf);
	    if (!obj || !obj->get_defn()) return 0;
	    const class_type*row = obj->get_defn();
	    for (size_t i = 0 ; i < row->property_count() ; i += 1)
		  if (row->property_name(i) == name)
			return new __vpiClassMember(this, row, (unsigned)i, leaf);
	    return 0;
      }

      unsigned property_width_() const { return width_; }
      vvp_vector4_t property_value_vec_() const
      {
	    vvp_vector4_t vec(width_, BIT4_0);
	    if (kind_ == 'v') {
		  if (vvp_cobject*cobj = live_object_())
			cobj->get_vec4(idx_, vec);
	    }
	    if (vec.size() < width_) vec.resize(width_, BIT4_0);
	    return vec;
      }
      void put_property_value_vec_(const vvp_vector4_t&vec)
      {
	    if (kind_ != 'v') return;
	    if (vvp_cobject*cobj = live_object_())
		  cobj->set_vec4(idx_, vec);
      }

      vpiHandle vpi_index(int index) override;

      vpiHandle get_left_range() override
      {
	    if (!is_fixed_array_())
		  return __vpiDarrayVar::get_left_range();
	    const std::vector<std::pair<int,int> >&dims =
		  defn_->property_dimensions(idx_);
	    fixed_left_range_.set_value(dims.empty() ? 0 : dims[0].first);
	    return &fixed_left_range_;
      }

      vpiHandle get_right_range() override
      {
	    if (!is_fixed_array_())
		  return __vpiDarrayVar::get_right_range();
	    const std::vector<std::pair<int,int> >&dims =
		  defn_->property_dimensions(idx_);
	    fixed_right_range_.set_value(dims.empty() ? -1 : dims[0].second);
	    return &fixed_right_range_;
      }

      int get_word_size() const override
      {
	    if (!is_fixed_array_())
		  return __vpiDarrayVar::get_word_size();
	    if (defn_->property_is_static(idx_))
		  return canonical_array_()->get_word_size();
	    return (int)width_;
      }

      int get_word_has_actual() override { return vpi_get(vpiHasActual); }
      vpiHandle get_word_prefix() override { return vpi_handle(vpiPrefix); }

      void get_word_value(struct __vpiArrayWord*word,
			  p_vpi_value value) override
      {
	    if (is_fixed_array_() && defn_->property_is_static(idx_)) {
		  canonical_array_()->get_word_value(word, value);
		  return;
	    }
	    if (is_fixed_array_()) {
		  read_member_value_(word->get_index(), value);
		  return;
	    }
	    __vpiDarrayVar::get_word_value(word, value);
      }

      void put_word_value(struct __vpiArrayWord*word, p_vpi_value value,
			  int flags) override
      {
	    if (is_fixed_array_() && defn_->property_is_static(idx_)) {
		  canonical_array_()->put_word_value(word, value, flags);
		  return;
	    }
	    if (is_fixed_array_()) {
		  write_member_value_(word->get_index(), value);
		  return;
	    }
	    __vpiDarrayVar::put_word_value(word, value, flags);
      }

      vpiHandle get_iter_index(struct __vpiArrayIterator*iter,
			       int index) override
      {
	    if (!is_fixed_array_())
		  return __vpiDarrayVar::get_iter_index(iter, index);
	    if (index < 0 || (unsigned)index >= get_size())
		  return 0;
	    make_vals_words();
	    return &vals_words[index].as_word;
      }

      int get_word_declared_index(unsigned index) const override
      {
	    if (!is_fixed_array_())
		  return (int)index;
	    const std::vector<std::pair<int,int> >&dims =
		  defn_->property_dimensions(idx_);
	    if (dims.empty())
		  return (int)index;
	    if (dims.size() == 1) {
		  int low = dims[0].first < dims[0].second
			  ? dims[0].first : dims[0].second;
		  return low + (int)index;
	    }
	    std::vector<int> indices;
	    get_fixed_word_indices_(index, indices);
	    return indices.empty() ? (int)index : indices.back();
      }

      void get_fixed_word_indices_(unsigned flat,
				   std::vector<int>&out) const
      {
	    out.clear();
	    const std::vector<std::pair<int,int> >&dims =
		  defn_->property_dimensions(idx_);
	    if (dims.empty()) { out.push_back((int)flat); return; }
	    out.assign(dims.size(), 0);
	    for (size_t d = dims.size() ; d-- > 0 ; ) {
		  int64_t left = dims[d].first, right = dims[d].second;
		  int64_t low = std::min(left, right);
		  uint64_t count = (uint64_t)(std::max(left, right) - low + 1);
		  out[d] = (int)(low + flat % count);
		  flat /= (unsigned)count;
	    }
      }

      std::string fixed_leaf_suffix_(unsigned flat) const
      {
	    std::vector<int> indices;
	    get_fixed_word_indices_(flat, indices);
	    std::string out;
	    for (int idx : indices)
		  out += "[" + std::to_string(idx) + "]";
	    return out;
      }

      vpiHandle fixed_word_handle_(unsigned flat)
      {
	    if (flat >= get_size()) return 0;
	    make_vals_words();
	    return &vals_words[flat].as_word;
      }

      const std::vector<std::pair<int,int> >&fixed_dimensions_() const
      {
	    return defn_->property_dimensions(idx_);
      }

      vvp_fun_signal_base*get_callback_functor() const override
      {
	    if (defn_->property_is_static(idx_) && !is_fixed_array_()) {
		  __vpiBaseVar*var =
			dynamic_cast<__vpiBaseVar*>(canonical_storage_());
		  if (!var || !var->get_net())
			return 0;
		  vvp_fun_signal_base*fun =
			dynamic_cast<vvp_fun_signal_base*>(var->get_net()->fun);
		  if (!fun)
			fun = dynamic_cast<vvp_fun_signal_base*>(var->get_net()->fil);
		  return fun;
	    }
	    return __vpiDarrayVar::get_callback_functor();
      }

      unsigned get_size() const override
      {
	    if (is_fixed_array_()) {
		  if (defn_->property_is_static(idx_))
			return canonical_array_()->get_size();
		  return (unsigned)defn_->property_array_size(idx_);
	    }
	    if (const vvp_darray*array = get_vvp_darray())
		  return (unsigned)array->get_size();
	    if (const vvp_assoc_base*assoc = get_vvp_assoc())
		  return (unsigned)assoc->size();
	    return 0;
      }

      __vpiScope*get_scope() const override
      {
	    if (parent_member_)
		  return parent_member_->get_scope();
	    return parent_
		 ? dynamic_cast<__vpiScope*>(parent_->vpi_handle(vpiScope)) : 0;
      }

      char*get_word_str(struct __vpiArrayWord*word, int code) override
      {
	    unsigned index = word->get_index();
	    if (is_fixed_array_()) {
		  if (code == vpiFile)
			return simple_set_rbuf_str(file_names[0]);
		  std::string suffix = fixed_leaf_suffix_(index);
		  std::string word_name = suffix.size() >= 2
			? suffix.substr(1, suffix.size() - 2) : suffix;
		  if (code == vpiName)
			return simple_set_rbuf_str(word_name.c_str());
		  if (code == vpiFullName) {
			const char*parent_name = vpi_get_str(vpiFullName);
			std::string full = std::string(parent_name ? parent_name : "?")
				     + suffix;
			return simple_set_rbuf_str(full.c_str());
		  }
		  return 0;
	    }
	    std::string label;
	    if (const vvp_assoc_base*assoc = get_vvp_assoc()) {
		  std::string key, sval;
		  vvp_vector4_t vval;
		  double rval = 0.0;
		  int value_kind = -1;
		  if (assoc->peek_entry(index, key, vval, rval, sval, value_kind,
					assoc_order_signed()))
			label = key;
	    }
	    if (label.empty()) {
		  char ibuf[32];
		  snprintf(ibuf, sizeof ibuf, "%u", index);
		  label = ibuf;
	    }

	    if (code == vpiName)
		  return simple_set_rbuf_str(label.c_str());
	    if (code == vpiFullName) {
		  const char*parent_name = vpi_get_str(vpiFullName);
		  std::string full = std::string(parent_name ? parent_name : "?")
				   + "[" + label + "]";
		  return simple_set_rbuf_str(full.c_str());
	    }
	    if (code == vpiFile)
		  return simple_set_rbuf_str(file_names[0]);
	    return 0;
      }

    private:
      bool is_fixed_array_() const
      {
	    return !defn_->property_dimensions(idx_).empty();
      }

      vpiHandle canonical_storage_() const
      {
	    return defn_->static_property_storage(idx_);
      }

      __vpiArray*canonical_array_() const
      {
	    __vpiArray*array = dynamic_cast<__vpiArray*>(canonical_storage_());
	    if (!array) {
		  fprintf(stderr,
			  "internal error: fixed static class member is not backed "
			  "by an array (class=%s pid=%u name=%s)\n",
			  defn_->class_name().c_str(), idx_,
			  defn_->property_name(idx_).c_str());
		  abort();
	    }
	    return array;
      }

      vpiHandle canonical_word_storage_(unsigned index) const
      {
	    __vpiArray*array = canonical_array_();
	    if (index >= array->get_size())
		  return 0;
	    return array->get_iter_index(0, (int)index);
      }

      vvp_cobject* live_object_() const
      {
	    if (parent_array_word_)
		  return parent_member_ ? parent_member_->member_object_at_(parent_leaf_)
		                        : 0;
	    if (parent_member_)
		  return parent_member_->member_object_();
	    vvp_fun_signal_object*fun = get_object_fun_(parent_);
	    if (!fun) return 0;
	    vvp_object_t obj = fun->peek_object();
	    return obj.peek<vvp_cobject>();
      }

      vvp_object_t live_member_value_() const
      {
	    vvp_object_t value;
	    if (defn_->property_is_static(idx_) && !parent_array_word_)
		  defn_->get_object(0, idx_, value, 0);
	    else if (vvp_cobject*cobj = live_object_())
		  cobj->get_object(idx_, value, 0);
	    return value;
      }

      vvp_darray*get_vvp_darray() const override
      {
	    vvp_object_t value = live_member_value_();
	    return value.peek<vvp_darray>();
      }

      const vvp_assoc_base*get_vvp_assoc() const override
      {
	    vvp_object_t value = live_member_value_();
	    return value.peek<vvp_assoc_base>();
      }

      bool is_container_() const
      {
	    if (kind_ == 'q' || kind_ == 'd')
		  return true;
	    if (kind_ != 'o')
		  return false;
	      // Compatibility with older .vvp files that encoded a dynamic
	      // array property as the generic object type.
	    vvp_object_t value = live_member_value_();
	    return value.peek<vvp_darray>() || value.peek<vvp_assoc_base>();
      }

      void refresh_children_()
      {
	    if (packed_spec_
		&& (type_code_ == vpiStructVar || type_code_ == vpiUnionVar)) {
		  if (children_packed_spec_ == packed_spec_)
			return;
		  children_.clear();
		  children_defn_ = nullptr;
		  children_packed_spec_ = packed_spec_;
		  std::vector<vpiHandle> members;
		  vpiHandle it = packed_spec_->vpi_iterate(vpiTypespecMember);
		  while (vpiHandle member = it ? vpi_scan(it) : 0)
			members.push_back(member);
		  bool is_union = type_code_ == vpiUnionVar;
		  unsigned total = width_;
		  if (!is_union) {
			unsigned sum = 0;
			for (vpiHandle member : members)
			      sum += (unsigned)::vpi_get(vpiSize, member);
			if (sum) total = sum;
		  }
		  unsigned remaining = total;
		  for (vpiHandle member : members) {
			unsigned width = (unsigned)::vpi_get(vpiSize, member);
			unsigned offset = 0;
			if (!is_union) {
			      if (remaining >= width) remaining -= width;
			      else remaining = 0;
			      offset = remaining;
			}
			children_.push_back(make_class_packed_member_(
			      this, member, offset, total, this));
		  }
		  return;
		  }
	    children_packed_spec_ = nullptr;
	      // Nested class-handle members are declared views too. Prefer the
	      // class recorded for the property; older VVP streams encoded only
	      // bare `o`, so retain the live-type fallback for compatibility.
	    vvp_cobject*mobj = member_object_();
	    const class_type*declared =
		  defn_->property_declared_class_type(idx_);
	    const class_type*defn = 0;
	    if (mobj)
	      defn = declared ? declared : mobj->get_defn();
	    else if (kind_ == 'o' && declared &&
		     (declared->is_struct_type() || declared->is_union_type()))
	      defn = declared;
	    if (defn == children_defn_)
	      return;
	    children_.clear();
	    children_defn_ = defn;
	    if (!defn)
	      return;
	    /* A tagged union exposes only its active member through VPI, so
       iterating or reading an inactive alternative (including a void one)
       is not allowed (IEEE 1800-2023 7.3.1 / 21.2.1.7). */
    if (defn->is_tagged_union_type() && mobj) {
      int active = mobj->union_active_member();
      if (active >= 0 && (size_t)active < defn->property_count())
        children_.push_back(new __vpiClassMember(this, defn, (size_t)active));
    } else {
      for (size_t idx = 0 ; idx < defn->property_count() ; idx += 1)
        children_.push_back(new __vpiClassMember(this, defn, idx));
    }
      }

	// Decode the property base-type string into (vpi type code,
	// width, signedness, access kind). kinds: 'v' vec4, 'r' real,
	// 'S' string, 'o' object, 'q' queue/assoc, 'd' dynamic array,
	// '?' unknown.
      void decode_type_()
      {
	    const std::string&bt = defn_->property_base_type(idx_);
	    signed_ = false;
	    width_ = 32;
	    kind_ = '?';
	    type_code_ = vpiClassVar;
	    const char*t = bt.c_str();
	    if (bt == "r") {
		  kind_ = 'r'; type_code_ = vpiRealVar; width_ = 1;
		  return;
	    }
	    if (bt == "S") {
		  kind_ = 'S'; type_code_ = vpiStringVar; width_ = 8;
		  return;
	    }
	    if (defn_->property_is_virtual_interface(idx_)) {
		  kind_ = 'o'; type_code_ = vpiVirtualInterfaceVar; width_ = 64;
		  return;
	    }
	    if (bt == "o" || bt.compare(0, 3, "oc:") == 0) {
		  kind_ = 'o'; type_code_ = vpiClassVar; width_ = 64;
		  const class_type*declared =
			defn_->property_declared_class_type(idx_);
		  if (declared && declared->is_union_type())
			type_code_ = vpiUnionVar;
		  else if (declared && declared->is_struct_type())
			type_code_ = vpiStructVar;
		  return;
	    }
	    if (bt.size() >= 1 && (t[0] == 'Q' || t[0] == 'M')) {
		  kind_ = 'q'; type_code_ = vpiArrayVar; width_ = 0;
		  declared_array_type_ = t[0] == 'M'
					   ? vpiAssocArray : vpiQueueArray;
		  if (const auto*layout = container_layout()) {
			signed_ = layout->assoc.value_signed;
			set_element_signed(signed_);
		  }
		  return;
	    }
	    if (bt.size() >= 2 && t[0] == 'D') {
		  kind_ = 'd'; type_code_ = vpiArrayVar; width_ = 0;
		  declared_array_type_ = vpiDynamicArray;
		  const char*elem = t + 1;
		  if (*elem == 's') {
			signed_ = true;
			set_element_signed(true);
			elem += 1;
		  }
		  if (*elem == 'v') {
			width_ = (unsigned)strtoul(elem+1, 0, 0);
			if (width_ == 0) width_ = 1;
		  } else if (*elem == 'r') {
			width_ = 1;
		  } else if (*elem == 'S') {
			width_ = 8;
		  }
		  return;
	    }
	    bool sgn = (t[0] == 's');
	    const char*base = sgn ? t+1 : t;
	    if (base[0] == 'b' || base[0] == 'L') {
		  bool logic = (base[0] == 'L');
		  unsigned w = (unsigned)strtoul(base+1, 0, 0);
		  if (w == 0) w = 1;
		  signed_ = sgn;
		  set_element_signed(signed_);
		  width_ = w;
		  kind_ = 'v';
		  if (logic) {
			type_code_ = vpiLogicVar;
		  } else switch (w) {
		      case 8:  type_code_ = vpiByteVar; break;
		      case 16: type_code_ = vpiShortIntVar; break;
		      case 32: type_code_ = vpiIntVar; break;
		      case 64: type_code_ = vpiLongIntVar; break;
		      default: type_code_ = vpiBitVar; break;
		  }
		  if (defn_->property_dimensions(idx_).empty()
		      && !defn_->property_container_layout(idx_)) {
			vpiHandle spec = defn_->property_typespec(idx_);
			int agg = class_typespec_aggregate_code_(spec);
			if (agg) {
			      type_code_ = agg;
			      packed_spec_ = spec;
			}
		  }
		  return;
	    }
      }

      __vpiCobjectVar*parent_;
      __vpiClassMember*parent_member_;
      unsigned parent_leaf_ = 0;
      bool parent_array_word_ = false;
      const class_type*defn_;
      unsigned idx_;
      int type_code_;
      unsigned width_;
      bool signed_;
      char kind_;
      int declared_array_type_ = vpiUndefined;
	__vpiDecConst fixed_left_range_, fixed_right_range_;
      std::vector<vpiHandle> children_;
      const class_type*children_defn_ = nullptr;
      vpiHandle packed_spec_ = nullptr;
      vpiHandle children_packed_spec_ = nullptr;

      friend vpiHandle vpip_class_member_static_storage(vpiHandle obj);
      friend class __vpiClassSubArray;
};

class __vpiClassSubArray : public __vpiHandle {
    public:
      __vpiClassSubArray(__vpiClassMember*parent,
			 const std::vector<int>&indices,
			 unsigned base, unsigned count)
      : parent_(parent), indices_(indices), base_(base), count_(count)
      {
	    const auto&dims = parent_->fixed_dimensions_();
	    size_t depth = indices_.size();
	    if (depth < dims.size()) {
		  left_.set_value(dims[depth].first);
		  right_.set_value(dims[depth].second);
	    }
	    if (!indices_.empty()) index_.set_value(indices_.back());
      }

      int get_type_code(void) const override { return vpiArrayVar; }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return (int)count_;
		case vpiArrayMember: return 1;
		case vpiIndex: return indices_.empty() ? 0 : indices_.back();
		case vpiArrayType: return parent_->vpi_get(vpiArrayType);
		case vpiSigned: return parent_->vpi_get(vpiSigned);
		case vpiAutomatic: return parent_->vpi_get(vpiAutomatic);
		case vpiHasActual: return parent_->vpi_get(vpiHasActual);
		case vpiLeftRange: return left_.get_value();
		case vpiRightRange: return right_.get_value();
		default: return vpiUndefined;
	    }
      }

      char* vpi_get_str(int code) override
      {
	    if (code != vpiName && code != vpiFullName) return 0;
	    const char*pn = parent_->vpi_get_str(code);
	    std::string name = pn ? pn : "";
	    for (int idx : indices_)
		  name += "[" + std::to_string(idx) + "]";
	    return simple_set_rbuf_str(name.c_str());
      }

      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiParent: return parent_;
		case vpiLeftRange: return &left_;
		case vpiRightRange: return &right_;
		case vpiIndex: return &index_;
		case vpiScope: return parent_->vpi_handle(vpiScope);
		default: return 0;
	    }
      }

      vpiHandle vpi_iterate(int code) override
      {
	    if (code == vpiMemoryWord || code == vpiReg || code == vpiMember) {
		  std::vector<vpiHandle> words;
		  for (unsigned i = 0 ; i < count_ ; i += 1) {
			vpiHandle word = parent_->fixed_word_handle_(base_ + i);
			if (word) words.push_back(word);
		  }
		  if (words.empty()) return 0;
		  vpiHandle*args = (vpiHandle*)malloc(words.size()
						      * sizeof(vpiHandle));
		  for (size_t i = 0 ; i < words.size() ; i += 1)
			args[i] = words[i];
		  return vpip_make_iterator(words.size(), args, true);
	    }
	    if (code == vpiIndex) {
		  std::vector<vpiHandle> indices;
		  for (size_t i = indices_.size() ; i-- > 0 ; ) {
			__vpiDecConst*value = new __vpiDecConst(indices_[i]);
			indices.push_back(value);
		  }
		  vpiHandle*args = (vpiHandle*)malloc(indices.size()
						      * sizeof(vpiHandle));
		  for (size_t i = 0 ; i < indices.size() ; i += 1)
			args[i] = indices[i];
		  return vpip_make_iterator(indices.size(), args, true);
	    }
	    return 0;
      }

      vpiHandle vpi_index(int idx) override
      {
	    const auto&dims = parent_->fixed_dimensions_();
	    size_t depth = indices_.size();
	    if (depth >= dims.size()) return 0;
	    int64_t left = dims[depth].first, right = dims[depth].second;
	    int64_t low = std::min(left, right);
	    int64_t count = std::max(left, right) - low + 1;
	    if (idx < low || (int64_t)idx >= low + count) return 0;
	    std::vector<int> next = indices_;
	    next.push_back(idx);
	    uint64_t flat = 0;
	    for (size_t d = 0 ; d < next.size() ; d += 1) {
		  int64_t l = dims[d].first, r = dims[d].second;
		  int64_t lo = std::min(l, r);
		  uint64_t sz = (uint64_t)(std::max(l, r) - lo + 1);
		  flat = flat * sz + (uint64_t)(next[d] - lo);
	    }
	    uint64_t rem = 1;
	    for (size_t d = next.size() ; d < dims.size() ; d += 1) {
		  int64_t l = dims[d].first, r = dims[d].second;
		  int64_t lo = std::min(l, r);
		  rem *= (uint64_t)(std::max(l, r) - lo + 1);
	    }
	    flat *= rem;
	    if (next.size() == dims.size())
		  return parent_->fixed_word_handle_((unsigned)flat);
	    return new __vpiClassSubArray(parent_, next,
					  (unsigned)flat, (unsigned)rem);
      }

    private:
      __vpiClassMember*parent_;
      std::vector<int> indices_;
      unsigned base_, count_;
      __vpiDecConst left_, right_, index_;
};

vpiHandle __vpiClassMember::vpi_index(int index)
{
      if (is_fixed_array_()) {
	    const std::vector<std::pair<int,int> >&dims =
		  defn_->property_dimensions(idx_);
	    if (dims.empty()) return 0;
	    int64_t left = dims[0].first, right = dims[0].second;
	    int64_t low = std::min(left, right);
	    int64_t count = std::max(left, right) - low + 1;
	    if (index < low || (int64_t)index >= low + count) return 0;
	    uint64_t flat = (uint64_t)(index - low);
	    if (dims.size() == 1)
		  return fixed_word_handle_((unsigned)flat);
	    uint64_t rem = 1;
	    for (size_t d = 1 ; d < dims.size() ; d += 1) {
		  int64_t l = dims[d].first, r = dims[d].second;
		  int64_t lo = std::min(l, r);
		  rem *= (uint64_t)(std::max(l, r) - lo + 1);
	    }
	    std::vector<int> indices(1, index);
	    return new __vpiClassSubArray(this, indices,
					  (unsigned)(flat * rem), (unsigned)rem);
      }
      if (!is_container_())
	    return 0;
      return __vpiDarrayVar::vpi_index(index);
}

class __vpiClassPackedMember : public __vpiHandle {
    public:
      __vpiClassPackedMember(__vpiClassMember*root, vpiHandle member,
                             unsigned offset, unsigned total_width,
                             vpiHandle parent)
      : root_(root), parent_(parent), member_(member), offset_(offset),
        total_width_(total_width),
        width_((unsigned)::vpi_get(vpiSize, member))
      {
            if (width_ == 0) width_ = 1;
            const char*nm = ::vpi_get_str(vpiName, member);
            name_ = nm ? nm : "";
            spec_ = ::vpi_handle(vpiTypespec, member);
            type_code_ = public_type_(spec_);
            signed_ = spec_ ? (::vpi_get(vpiSigned, spec_) != 0) : false;
      }

      int get_type_code(void) const override { return type_code_; }

      int vpi_get(int code) override
      {
            switch (code) {
            case vpiSize: return (int)width_;
            case vpiSigned: return signed_ ? 1 : 0;
            case vpiAutomatic:
                  return parent_ ? parent_->vpi_get(vpiAutomatic) : 0;
            case vpiPacked:
                  return (type_code_ == vpiStructVar
                          || type_code_ == vpiUnionVar) ? 1 : 0;
            case vpiIsStruct: return type_code_ == vpiStructVar ? 1 : 0;
            case vpiTagged: return 0;
            default: return vpiUndefined;
            }
      }

      char* vpi_get_str(int code) override
      {
            if (code == vpiName)
                  return simple_set_rbuf_str(name_.c_str());
            if (code == vpiFullName) {
                  const char*pn = parent_
                        ? ::vpi_get_str(vpiFullName, parent_) : 0;
                  std::string full = std::string(pn ? pn : "?") + "."
                        + name_;
                  return simple_set_rbuf_str(full.c_str());
            }
            return 0;
      }

      void vpi_get_value(p_vpi_value val) override
      {
            if (!root_ || !val) return;
            vvp_vector4_t full = root_->property_value_vec_();
            vvp_vector4_t sub(width_, BIT4_0);
            for (unsigned b = 0 ; b < width_ ; b += 1) {
                  unsigned bit = offset_ + b;
                  if (bit < full.size()) sub.set_bit(b, full.value(bit));
            }
            if (val->format == vpiObjTypeVal)
                  val->format = width_ <= 32 ? vpiIntVal : vpiVectorVal;
            vpip_vec4_get_value(sub, (unsigned)width_, signed_, val);
      }

      vpiHandle vpi_put_value(p_vpi_value val, int flags) override
      {
            (void)flags;
            if (!root_ || !val || width_ == 0) return 0;
            vvp_vector4_t sub(width_, BIT4_0);
            if (val->format == vpiIntVal) {
                  unsigned long raw =
                        (unsigned long)(PLI_UINT32)val->value.integer;
                  unsigned w32 = width_ < 32 ? width_ : 32;
                  sub.setarray(0, w32, &raw);
                  if (width_ > 32 && val->value.integer < 0)
                        for (unsigned b = 32 ; b < width_ ; b += 1)
                              sub.set_bit(b, BIT4_1);
            } else if (val->format == vpiScalarVal) {
                  vvp_bit4_t bit = BIT4_0;
                  switch (val->value.scalar) {
                  case vpi0: bit = BIT4_0; break;
                  case vpi1: bit = BIT4_1; break;
                  case vpiZ: bit = BIT4_Z; break;
                  case vpiX: bit = BIT4_X; break;
                  default: return 0;
                  }
                  sub.set_bit(0, bit);
            } else if (val->format == vpiVectorVal) {
                  p_vpi_vecval vp = val->value.vector;
                  for (unsigned b = 0 ; b < width_ ; b += 1) {
                        int word = b / 32, bit = b % 32;
                        int a = (vp[word].aval >> bit) & 1;
                        int bb = (vp[word].bval >> bit) & 1;
                        sub.set_bit(b, (vvp_bit4_t)((bb << 1) | a));
                  }
            } else {
                  return 0;
            }
            vvp_vector4_t full = root_->property_value_vec_();
            for (unsigned b = 0 ; b < width_ ; b += 1) {
                  unsigned bit = offset_ + b;
                  if (bit < full.size()) full.set_bit(bit, sub.value(b));
            }
            root_->put_property_value_vec_(full);
            return 0;
      }

      vpiHandle vpi_handle(int code) override
      {
            if (code == vpiTypespec) return spec_;
            if (code == vpiParent) return parent_;
            if (code == vpiScope)
                  return parent_ ? parent_->vpi_handle(vpiScope) : 0;
            return 0;
      }

      vpiHandle vpi_iterate(int code) override
      {
            if (code != vpiMember || !spec_) return 0;
            std::vector<vpiHandle> children = packed_children_();
            if (children.empty()) return 0;
            vpiHandle*args = (vpiHandle*)malloc(children.size()
                                                * sizeof(vpiHandle));
            for (size_t i = 0 ; i < children.size() ; i += 1)
                  args[i] = children[i];
            return vpip_make_iterator(children.size(), args, true);
      }

      vpiHandle member_by_name(const char*name)
      {
            std::vector<vpiHandle> children = packed_children_();
            for (vpiHandle child : children) {
                  const char*cn = ::vpi_get_str(vpiName, child);
                  if (cn && strcmp(cn, name) == 0) return child;
            }
            return 0;
      }

    private:
      static int public_type_(vpiHandle spec)
      {
            for (int depth = 0 ; spec && depth < 16 ; depth += 1) {
                  int type = spec->get_type_code();
                  if (type == vpiStructTypespec) return vpiStructVar;
                  if (type == vpiUnionTypespec) return vpiUnionVar;
                  if (type == vpiBitTypespec) return vpiBitVar;
                  if (type == vpiArrayTypespec) return vpiReg;
                  vpiHandle next = spec->vpi_handle(vpiTypedefAlias);
                  if (!next || next == spec) break;
                  spec = next;
            }
            return vpiReg;
      }

      std::vector<vpiHandle> packed_children_()
      {
            std::vector<vpiHandle> out;
            if (!spec_) return out;
            int type = spec_->get_type_code();
            vpiHandle next = spec_;
            while (type != vpiStructTypespec && type != vpiUnionTypespec) {
                  next = next->vpi_handle(vpiTypedefAlias);
                  if (!next) return out;
                  type = next->get_type_code();
            }
            bool is_union = type == vpiUnionTypespec;
            std::vector<vpiHandle> members;
            vpiHandle it = spec_->vpi_iterate(vpiTypespecMember);
            while (vpiHandle member = it ? vpi_scan(it) : 0)
                  members.push_back(member);
            unsigned total = width_;
            if (!is_union) {
                  unsigned sum = 0;
                  for (vpiHandle member : members)
                        sum += (unsigned)::vpi_get(vpiSize, member);
                  if (sum) total = sum;
            }
            unsigned remaining = total;
            for (vpiHandle member : members) {
                  unsigned cw = (unsigned)::vpi_get(vpiSize, member);
                  unsigned coff = 0;
                  if (!is_union) {
                        if (remaining >= cw) remaining -= cw;
                        else remaining = 0;
                        coff = remaining;
                  }
                  out.push_back(make_class_packed_member_(
                        root_, member, offset_ + coff, total_width_, this));
            }
            return out;
      }

      __vpiClassMember*root_;
      vpiHandle parent_;
      vpiHandle member_;
      vpiHandle spec_ = nullptr;
      unsigned offset_;
      unsigned total_width_;
      unsigned width_;
      int type_code_;
      bool signed_;
      std::string name_;
};

static vpiHandle make_class_packed_member_(__vpiClassMember*root,
                                           vpiHandle member_spec,
                                           unsigned offset, unsigned total_width,
                                           vpiHandle parent)
{
      return new __vpiClassPackedMember(root, member_spec, offset,
                                        total_width, parent);
}


vpiHandle vpip_class_member_static_storage(vpiHandle obj)
{
      if (__vpiClassMember*member = dynamic_cast<__vpiClassMember*>(obj)) {
	    if (!member->defn_->property_is_static(member->idx_))
		  return 0;
	    return member->canonical_storage_();
      }

      __vpiArrayWord*word = array_var_word_from_handle(obj);
      if (!word)
	    return 0;
      __vpiClassMember*member =
	    dynamic_cast<__vpiClassMember*>(word->get_parent());
      if (!member || !member->is_fixed_array_()
	  || !member->defn_->property_is_static(member->idx_))
	    return 0;
      return member->canonical_word_storage_(word->get_index());
}

/* M12-5: dotted-path descent helper — resolve one member name on
   either a class VARIABLE handle or a (nested) class MEMBER handle,
   so vpi_handle_by_name walks object chains of any depth. */
static vpiHandle class_member_exact_by_name_(vpiHandle base, const char*name)
{
      if (__vpiCobjectVar*cv = dynamic_cast<__vpiCobjectVar*>(base))
	    return cv->member_by_name(name);
      if (__vpiClassMember*cm = dynamic_cast<__vpiClassMember*>(base))
	    return cm->member_by_name(name);
      if (__vpiArrayWord*word = array_var_word_from_handle(base)) {
	    if (__vpiClassMember*cm =
		  dynamic_cast<__vpiClassMember*>(word->get_parent()))
		  return cm->member_by_word(name, word->get_index());
      }
      if (__vpiClassPackedMember*pm =
		  dynamic_cast<__vpiClassPackedMember*>(base))
	    return pm->member_by_name(name);
      return vpip_packed_member_by_name(base, name);
}

vpiHandle vpip_class_member_by_name(vpiHandle base, const char*name)
{
      const char*br = strchr(name, '[');
      if (!br)
	    return class_member_exact_by_name_(base, name);
      if (br == name)
	    return 0;
      std::string property(name, br - name);
      vpiHandle current = class_member_exact_by_name_(base, property.c_str());
      const char*p = br;
      while (current && *p) {
	    if (*p != '[')
		  return 0;
	    char*end = 0;
	    long index = strtol(p + 1, &end, 10);
	    if (end == p + 1 || *end != ']'
		|| index < -2147483647L || index > 2147483647L)
		  return 0;
	    int current_type = current->get_type_code();
	    if ((current_type == vpiArrayVar || current_type == vpiNetArray)
		&& vpi_get(vpiArrayType, current) == vpiAssocArray)
		  return 0;
	    current = current->vpi_index((int)index);
	    p = end + 1;
      }
      return current;
}

/* M12-7: covergroup drill-down handles. The root is the class
 * VARIABLE (or nested MEMBER) handle holding the covergroup object;
 * the live object is re-fetched through it on every access, so item
 * and bin handles follow re-assignment just like member handles. */
static vvp_cobject* live_cobject_of_(vpiHandle root)
{
      if (__vpiCobjectVar*cv = dynamic_cast<__vpiCobjectVar*>(root)) {
	    vvp_fun_signal_object*fun = get_object_fun_(cv);
	    if (!fun) return 0;
	    vvp_object_t obj = fun->peek_object();
	    return obj.peek<vvp_cobject>();
      }
      if (__vpiClassMember*cm = dynamic_cast<__vpiClassMember*>(root))
	    return cm->member_object_();
      return 0;
}

static uint32_t cov_prop_count_(vvp_cobject*cobj, unsigned prop)
{
      vvp_vector4_t cur(32, BIT4_0);
      cobj->get_vec4(prop, cur);
      uint32_t count = 0;
      for (unsigned b = 0 ; b < cur.size() && b < 32 ; b += 1)
	    if (cur.value(b) == BIT4_1)
		  count |= ((uint32_t)1 << b);
      return count;
}

class __vpiCovBin : public __vpiHandle {
    public:
      __vpiCovBin(vpiHandle root, const class_type*defn,
		  unsigned prop, unsigned item)
      : root_(root), defn_(defn), prop_(prop), item_(item) { }

      int get_type_code(void) const override { return vpiCoverBin; }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiCoverCount: {
		      vvp_cobject*cobj = live_cobject_of_(root_);
		      if (!cobj) return 0;
		      return (int)cov_prop_count_(cobj, prop_);
		}
		case vpiCoverTypeCount:
		  return (int)defn_->type_count(prop_);
		case vpiCoverAtLeast:
		  if (item_ < defn_->covgrp_item_count())
			return (int)defn_->covgrp_item_at_least(
			      live_cobject_of_(root_), item_);
		  return 1;
		case vpiCoverWeight:
		  if (item_ < defn_->covgrp_item_count())
			return (int)defn_->covgrp_item_weight(
			      live_cobject_of_(root_), item_);
		  return 1;
		default:
		  return vpiUndefined;
	    }
      }

      char* vpi_get_str(int code) override
      {
	    if (code != vpiName && code != vpiFullName)
		  return 0;
	    const std::string&nm = defn_->property_name(prop_);
	    char*rbuf = (char*)need_result_buf(nm.size()+1, RBUF_STR);
	    strcpy(rbuf, nm.c_str());
	    return rbuf;
      }

    private:
      vpiHandle root_;
      const class_type*defn_;
      unsigned prop_;
      unsigned item_;
};

class __vpiCovItem : public __vpiHandle {
    public:
      __vpiCovItem(vpiHandle root, const class_type*defn, unsigned item)
      : root_(root), defn_(defn), item_(item) { }

      int get_type_code(void) const override
      {
	    if (item_ < defn_->covgrp_item_count()
		&& defn_->covgrp_item(item_).is_cross)
		  return vpiCoverCross;
	    return vpiCoverpoint;
      }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiCoverAtLeast:
		  if (item_ < defn_->covgrp_item_count())
			return (int)defn_->covgrp_item_at_least(
			      live_cobject_of_(root_), item_);
		  return 1;
		case vpiCoverWeight:
		  if (item_ < defn_->covgrp_item_count())
			return (int)defn_->covgrp_item_weight(
			      live_cobject_of_(root_), item_);
		  return 1;
		case vpiSize:
		  return (int)countable_props_().size();
		default:
		  return vpiUndefined;
	    }
      }

      char* vpi_get_str(int code) override
      {
	    if (code != vpiName && code != vpiFullName)
		  return 0;
	    std::string nm;
	    if (item_ < defn_->covgrp_item_count())
		  nm = defn_->covgrp_item(item_).name;
	    if (nm.empty())
		  nm = "<item>";
	    char*rbuf = (char*)need_result_buf(nm.size()+1, RBUF_STR);
	    strcpy(rbuf, nm.c_str());
	    return rbuf;
      }

	/* The item's INSTANCE coverage percent, the same per-item
	   model as get_inst_coverage: countable bins with count >=
	   at_least over countable bins. */
      void vpi_get_value(p_vpi_value val) override
      {
	    std::vector<unsigned> props = countable_props_();
	    vvp_cobject*cobj = live_cobject_of_(root_);
	    double result = 0.0;
	    if (cobj && !props.empty()) {
		  unsigned at_least = 1;
		  if (item_ < defn_->covgrp_item_count())
			at_least = defn_->covgrp_item_at_least(cobj, item_);
		  unsigned hits = 0;
		  for (size_t i = 0 ; i < props.size() ; i += 1)
			if (cov_prop_count_(cobj, props[i]) >= at_least)
			      hits += 1;
		  result = 100.0 * (double)hits / (double)props.size();
	    }
	    val->format = vpiRealVal;
	    val->value.real = result;
      }

      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiCoverBin)
		  return 0;
	      /* M12-8: build the bin handles once and reuse them.
		 The bin SET is fixed by the class definition (only
		 the counts change, and those are read live), so a
		 fresh alloc per iterate call was a per-call leak. The
		 handles live for the simulation, like member handles;
		 the iterator only frees its own args-array copy. */
	    if (!bins_built_) {
		  bins_built_ = true;
		  std::vector<unsigned> props = countable_props_();
		  for (size_t i = 0 ; i < props.size() ; i += 1)
			bins_.push_back(new __vpiCovBin(root_, defn_,
							props[i], item_));
	    }
	    if (bins_.empty())
		  return 0;
	    vpiHandle*args = (vpiHandle*)malloc(bins_.size() * sizeof(vpiHandle));
	    for (size_t i = 0 ; i < bins_.size() ; i += 1)
		  args[i] = bins_[i];
	    return vpip_make_iterator((unsigned)bins_.size(), args, true);
      }

    private:
	/* Distinct counter properties of this item's countable bins
	   (normal + transition records; ignore/illegal/default are
	   excluded from coverage, matching the runtime model). */
      std::vector<unsigned> countable_props_() const
      {
	    std::vector<unsigned> out;
	    for (size_t bi = 0 ; bi < defn_->covgrp_bin_count() ; bi += 1) {
		  const class_type::cov_bin_t&bin = defn_->covgrp_bin(bi);
		  if (bin.item_idx != item_) continue;
		  unsigned k = bin.kind & 7;
		  if (k == 1 || k == 2 || k == 3 || k == 5 || k == 6 || k == 7)
			continue;
		  if (bin.prop_idx == class_type::COV_NO_PROP) continue;
		  bool seen = false;
		  for (size_t i = 0 ; i < out.size() ; i += 1)
			if (out[i] == bin.prop_idx) { seen = true; break; }
		  if (!seen) out.push_back(bin.prop_idx);
	    }
	    return out;
      }

      vpiHandle root_;
      const class_type*defn_;
      unsigned item_;
      std::vector<vpiHandle> bins_;
      bool bins_built_ = false;
};

/* Build the item iterator for a covergroup object held by `root'
 * (a class variable or nested member handle).
 *
 * M12-8: the item handles are cached per (root, defn, kind). A
 * covergroup instance's class is fixed after construction, so the
 * item set never changes; a fresh alloc per iterate call was a
 * per-call leak. Cached handles live for the simulation (like member
 * handles) and are keyed by defn too, so the rare case of a variable
 * reused for a different covergroup type still resolves correctly.
 * The iterator frees only its own args-array copy. */
static vpiHandle covgrp_iterate_items_(vpiHandle root, int code)
{
      vvp_cobject*cobj = live_cobject_of_(root);
      if (!cobj) return 0;
      const class_type*defn = cobj->get_defn();
      if (!defn || !defn->is_covergroup()) return 0;
      bool want_cross = (code == vpiCoverCross);

      struct item_cache_key {
	    vpiHandle root;
	    const class_type*defn;
	    bool cross;
	    bool operator < (const item_cache_key&that) const
	    { if (root != that.root) return root < that.root;
	      if (defn != that.defn) return defn < that.defn;
	      return cross < that.cross; }
      };
      static std::map<item_cache_key, std::vector<vpiHandle> > cache;
      item_cache_key key = { root, defn, want_cross };
      std::map<item_cache_key, std::vector<vpiHandle> >::iterator it
	    = cache.find(key);
      if (it == cache.end()) {
	    std::vector<vpiHandle> items;
	    for (size_t i = 0 ; i < defn->covgrp_item_count() ; i += 1) {
		  if (defn->covgrp_item(i).is_cross != want_cross)
			continue;
		  items.push_back(new __vpiCovItem(root, defn, (unsigned)i));
	    }
	    it = cache.insert(std::make_pair(key, items)).first;
      }
      const std::vector<vpiHandle>&items = it->second;
      if (items.empty()) return 0;
      vpiHandle*args = (vpiHandle*)malloc(items.size() * sizeof(vpiHandle));
      for (size_t i = 0 ; i < items.size() ; i += 1)
	    args[i] = items[i];
      return vpip_make_iterator((unsigned)items.size(), args, true);
}

void __vpiCobjectVar::refresh_members_()
{
      vvp_fun_signal_object*fun = get_object_fun_(this);
	// A VPI variable is a declared view. In particular, a base-typed
	// handle that currently stores a derived object must continue to expose
	// the base property selected by that view; otherwise a hidden derived
	// static of the same name silently replaces it. Use the live type only
	// when no declared class metadata is available.
      const class_type*defn = get_declared_class_type_(fun);
      if (!defn && fun) {
	    vvp_object_t obj = fun->peek_object();
	    if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
		  defn = cobj->get_defn();
      }
      if (defn == members_defn_)
	    return;
      members_.clear();
      members_defn_ = defn;
      if (!defn)
	    return;
      for (size_t idx = 0 ; idx < defn->property_count() ; idx += 1)
	    members_.push_back(new __vpiClassMember(this, defn, idx));
}

vpiHandle __vpiCobjectVar::vpi_iterate(int code)
{
      if (code == vpiCoverpoint || code == vpiCoverCross)
	    return covgrp_iterate_items_(this, code);
      if (code != vpiMember && code != vpiVariables)
	    return 0;
      refresh_members_();
      if (members_.empty())
	    return 0;
	// Hand the iterator its own malloc'd copy of the handle array
	// (freed with the iterator); the member handles themselves are
	// owned by this variable and stay stable.
      vpiHandle*args = (vpiHandle*)malloc(members_.size() * sizeof(vpiHandle));
      for (size_t idx = 0 ; idx < members_.size() ; idx += 1)
	    args[idx] = members_[idx];
      return vpip_make_iterator(members_.size(), args, true);
}

vpiHandle __vpiCobjectVar::member_by_name(const char*name)
{
      refresh_members_();
      if (!members_defn_)
	    return 0;
	for (size_t idx = members_.size() ; idx > 0 ; idx -= 1) {
	    if (members_defn_->property_name(idx-1) == name)
		  return members_[idx-1];
      }
      return 0;
}

vpiHandle vpip_make_cobject_var(const char*name, vvp_net_t*net,
                                bool automatic_storage,
                                bool virtual_interface,
                                bool virtual_interface_modport)
{
      __vpiScope*scope = vpip_peek_current_scope();
      const char*use_name = name ? vpip_name_string(name) : NULL;

      __vpiCobjectVar*obj = new __vpiCobjectVar(scope, use_name, net,
                                                automatic_storage,
                                                virtual_interface,
                                                virtual_interface_modport);

      return obj;
}

static const vvp_vector4_t* property_element_index_bits_(vpiHandle index)
{
      vpip_vthr_stack_kind_t kind;
      unsigned depth;
      if (vpip_get_vthr_stack_ref(index, &kind, &depth)) {
            if (kind != VPIP_VTHR_STACK_VEC4 || !vpip_current_vthread)
                  return nullptr;
            return &vthread_get_vec4_stack(vpip_current_vthread, depth);
      }
      if (__vpiBinaryConst*constant =
            dynamic_cast<__vpiBinaryConst*>(index))
            return &constant->bits;
      return nullptr;
}

/* The compiler supplies a flattened word index. Read its full width without
   disturbing the VPI result buffer, which can hold a live %s argument. */
static bool vinterface_property_element_index_(vpiHandle index, size_t&elem)
{
      const vvp_vector4_t*bits = property_element_index_bits_(index);
      vvp_time64_t word;
      bool overflow;
      if (!bits || !vector4_to_value(*bits, overflow, word)
          || overflow || word > SIZE_MAX)
            return false;
      elem = static_cast<size_t>(word);
      return true;
}

/* #2475, #2745: resolve the element of class property PID that the index
   handle INDEX currently selects. A fixed-array property stores its
   elements in property slots (DAR is left nil); a dynamic-array or queue
   property stores one container object, returned in DAR, whose current
   size bounds the index. An X/Z or out-of-range index selects nothing, as
   for a variable array (IEEE 1800-2023 7.4.5): reads then give the element
   type's default and writes are dropped. */
static bool cobject_property_element_(vvp_cobject*cobj, size_t pid,
                                      vpiHandle index, size_t&elem,
                                      vvp_darray*&dar, bool writing = false)
{
      const std::string&kind = cobj->get_defn()->property_base_type(pid);
      uint64_t size;
      dar = nullptr;
      if (!kind.empty() && (kind[0] == 'D' || kind[0] == 'Q')) {
            vvp_object_t held;
            cobj->get_object(pid, held, 0);
            dar = held.peek<vvp_darray>();
            if (!dar) return false;
            size = dar->get_size();
      } else {
            size = cobj->get_defn()->property_array_size(pid);
      }
      const vvp_vector4_t*bits = property_element_index_bits_(index);
      if (!bits || bits->has_xz())
            return false;
      uint64_t word = 0;
      bool overflow = false;
      if (!vector4_to_value(*bits, overflow, word) || overflow)
            return false;
      if (writing && !kind.empty() && kind[0] == 'Q') {
            if (word > size)
                  return false;
      } else {
            if (word >= size)
                  return false;
      }
      elem = (size_t)word;
      return true;
}

/*
 * Phase 51: a VPI handle that targets a specific string property of a
 * class instance or virtual interface. The wrapping object handle does not
 * carry a property index; without one, a vpi_put_value(vpiStringVal)
 * has nowhere to write to. tgt-vvp emits this property-aware handle
 * when a string property is passed as an lvalue to a sysfunc such as
 * $value$plusargs.
 *
 * Class-property reads and writes delegate to the containing object at the
 * captured property index. Virtual-interface properties remain readable,
 * but writes are rejected loudly: direct mutation here would bypass modport
 * direction checks and clocking-block sampling/drive scheduling.
 *
 * L33: prop_path_ may hold more than one index for a nested class-property
 * chain (e.g. obj.inner.s): every entry but the last is an intermediate
 * object-typed property hop, walked at each access since the class handle
 * stored there can change at runtime; the last entry is the leaf string
 * property on whatever object that walk lands on.
 */
static int property_automatic_(vvp_net_t*net)
{
      if (!net) return 0;
      vvp_fun_signal_object*fun = vvp_fun_as_signal_object(net->fun);
      if (!fun) fun = vvp_fil_as_signal_object(net->fil);
      return fun && dynamic_cast<automatic_signal_base*>(fun) ? 1 : 0;
}

static void notify_vpi_property_write_(vvp_cobject*cobj, vvp_net_t*root_net)
{
      if (!cobj) return;
      vvp_object_t recv(cobj);
      recv.notify_signal_aliases();
      vvp_object_t root;
      vvp_fun_signal_object*fun = root_net
            ? vvp_fun_as_signal_object(root_net->fun) : nullptr;
      if (!fun && root_net)
            fun = vvp_fil_as_signal_object(root_net->fil);
      if (fun) root = fun->get_object();
      if (!root.test_nil() && root != recv)
            root.notify_alias_mutation();
      if (root_net) {
            vvp_object_t deliver = root.test_nil() ? recv : root;
            vvp_send_object(vvp_net_ptr_t(root_net, 0), deliver,
                            vthread_get_wt_context());
      }
}

class __vpiClassPropertyStringVar : public __vpiHandle {
    public:
      __vpiClassPropertyStringVar(const std::vector<size_t>&prop_path)
            : cobj_net_(nullptr), index_(nullptr), prop_path_(prop_path) {}

      vvp_net_t*cobj_net_;
	/* #2745: for an element of a fixed-array, dynamic-array or queue
	   string property, the handle that yields its index (else nil). */
      vpiHandle index_;

      int get_type_code(void) const override { return vpiStringVar; }

      vvp_object_t callback_leaf_object() { return resolve_container_(); }

      vvp_fun_signal_object*callback_signal() const
      {
            if (!cobj_net_) return nullptr;
            vvp_fun_signal_object*fun =
                  vvp_fun_as_signal_object(cobj_net_->fun);
            return fun ? fun : vvp_fil_as_signal_object(cobj_net_->fil);
      }

      vvp_fun_signal_base*callback_member_signal()
      {
            vvp_vinterface*vif = resolve_container_().peek<vvp_vinterface>();
            if (!vif) return nullptr;
            vvp_net_t*net = vif->member_signal_net(prop_path_.back());
            if (!net) return nullptr;
            vvp_fun_signal_base*fun =
                  dynamic_cast<vvp_fun_signal_base*>(net->fun);
            if (!fun)
                  fun = dynamic_cast<vvp_fun_signal_base*>(net->fil);
            return fun;
      }

      __vpiArray*callback_member_array()
      {
            vvp_vinterface*vif = resolve_container_().peek<vvp_vinterface>();
            if (!vif) return nullptr;
            return vif->member_array(prop_path_.back());
      }

      int vpi_get(int code) override
      {
            switch (code) {
		/* As for a string variable: the current length in
		   characters, so an empty string displays as nothing. */
                case vpiSize:        return read_property_string_().size();
                case vpiAutomatic:   return property_automatic_(cobj_net_);
                case vpiSigned:      return 0;
                case vpiConstType:   return vpiNullConst;
                default: return 0;
            }
      }

      char* vpi_get_str(int) override { return nullptr; }

	/* #4516: `%p' of a fixed string array read as an expression keeps
	   every declared slot, in declared order (IEEE 1800-2017 21.2.1.7,
	   1800-2023 21.2.1.6). Without this entry point the value falls back
	   to the scalar string read, which is slot zero. */
      std::string format_packed_p()
      {
	    if (index_) return {};
	    vvp_object_t obj = resolve_container_();
	    if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
		  const class_type*defn = vif->get_defn();
		  if (!defn) return {};
		  const size_t prop = prop_path_.back();
		  const std::vector<std::pair<int,int> >&dims =
			defn->property_dimensions(prop);
		  if (dims.empty()) return {};
		  return format_vinterface_fixed_string_(vif, prop, dims, 0, 0);
	    }
	    vvp_cobject*cobj = obj.peek<vvp_cobject>();
	    if (!cobj) return {};
	    const class_type*defn = cobj->get_defn();
	    if (!defn) return {};
	    const size_t prop = prop_path_.back();
	    const std::vector<std::pair<int,int> >&dims =
		  defn->property_dimensions(prop);
	    if (dims.empty()) return {};
	    return format_fixed_scalar_property_(cobj, defn, prop, dims, 0, 0, 0);
      }

      void vpi_get_value(p_vpi_value val) override
      {
            std::string current = read_property_string_();
            if (val->format == vpiObjTypeVal)
                  val->format = vpiStringVal;
            if (val->format != vpiStringVal) {
                  val->format = vpiSuppressVal;
                  return;
            }
            char*rbuf = static_cast<char*>(
                  need_result_buf(current.size()+1, RBUF_VAL));
            memcpy(rbuf, current.c_str(), current.size()+1);
            val->value.str = rbuf;
      }

      vpiHandle vpi_put_value(p_vpi_value val, int) override
      {
            if (val->format != vpiStringVal || !val->value.str)
                  return 0;
            write_property_string_(val->value.str);
            return 0;
      }

      vpiHandle vpi_handle(int) override { return nullptr; }

    private:
      std::vector<size_t> prop_path_;

      std::string format_vinterface_fixed_string_(vvp_vinterface*vif, size_t pid,
				    const std::vector<std::pair<int,int> >&dims,
				    size_t dim, uint64_t leaf) const
      {
	    if (dim == dims.size()) {
		  std::string out;
		  append_quoted_string_(out, vif->get_string(pid, leaf));
		  return out;
	    }
	    const int64_t left = dims[dim].first;
	    const int64_t right = dims[dim].second;
	    const int64_t low = std::min(left, right);
	    const uint64_t count = std::max(left, right) - low + 1;
	    const int step = left <= right ? 1 : -1;
	    std::string out = "'{";
	    for (int64_t idx = left;; idx += step) {
		  if (idx != left) out += ", ";
		  out += format_vinterface_fixed_string_(vif, pid, dims, dim + 1,
				    leaf * count + (idx - low));
		  if (idx == right) break;
	    }
	    out += "}";
	    return out;
      }

      /* Walk every hop but the last as an intermediate object-typed
         property, landing on whatever object owns the leaf string
         property (prop_path_.back()). An empty result means either the
         root signal has no object yet or a hop mid-chain is null. */
      vvp_object_t resolve_container_(bool*via_vif = nullptr)
      {
            if (via_vif) *via_vif = false;
            vvp_object_t obj;
            vvp_fun_signal_object*fun =
                  cobj_net_ ? vvp_fun_as_signal_object(cobj_net_->fun) : nullptr;
            if (!fun)
                  fun = cobj_net_ ? vvp_fil_as_signal_object(cobj_net_->fil) : nullptr;
            if (fun) obj = fun->get_object();
            for (size_t i = 0 ; i + 1 < prop_path_.size() ; i += 1) {
                  if (via_vif && obj.peek<vvp_vinterface>())
                        *via_vif = true;
                  vvp_object_t next;
                  if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
                        cobj->get_object(prop_path_[i], next, 0);
                  else if (vvp_vinterface*vif = obj.peek<vvp_vinterface>())
                        vif->get_object(prop_path_[i], next, 0);
                  else
                        return vvp_object_t();
                  obj = next;
            }
            if (via_vif && obj.peek<vvp_vinterface>())
                  *via_vif = true;
            return obj;
      }

      std::string read_property_string_()
      {
            vvp_object_t obj = resolve_container_();
            if (index_) {
                  size_t elem;
                  if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
                        if (vinterface_property_element_index_(index_, elem))
                              return vif->get_string(prop_path_.back(), elem);
                        return std::string();
                  }
                  vvp_cobject*cobj = obj.peek<vvp_cobject>();
                  vvp_darray*dar = nullptr;
                  std::string value;
                  if (cobj && cobject_property_element_(cobj,
                                          prop_path_.back(), index_, elem, dar)) {
                        if (dar)
                              dar->get_word(elem, value);
                        else
                              value = cobj->get_string(prop_path_.back(), elem);
                  }
                  return value;
            }
            if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
                  return cobj->get_string(prop_path_.back());
            if (vvp_vinterface*vif = obj.peek<vvp_vinterface>())
                  return vif->get_string(prop_path_.back());
            return std::string();
      }

      void write_property_string_(const char*s)
      {
            bool via_vif = false;
            vvp_object_t obj = resolve_container_(&via_vif);
            if (via_vif) {
                  report_vinterface_property_write_();
                  return;
            }
            size_t elem = 0;
            vvp_darray*dar = nullptr;
            if (vvp_cobject*cobj = obj.peek<vvp_cobject>()) {
                  if (!index_)
                        cobj->set_string(prop_path_.back(), std::string(s));
                  else if (cobject_property_element_(cobj, prop_path_.back(),
                                                     index_, elem, dar, true)) {
                        if (dar) {
                              if (vvp_queue*q = dynamic_cast<vvp_queue*>(dar);
                                  q && elem == dar->get_size()) {
                                    uint64_t max_size = dar->declared_queue_bound_known()
                                          ? dar->declared_queue_max_size() : 0;
                                    q->set_word_max(elem, std::string(s), max_size);
                              } else {
                                    dar->set_word(elem, std::string(s));
                              }
                        } else
                              cobj->set_string(prop_path_.back(),
                                               std::string(s), elem);
                  }
                  notify_vpi_property_write_(cobj, cobj_net_);
            }
            else if (obj.peek<vvp_vinterface>())
                  report_vinterface_property_write_();
            else
                  report_null_property_container_write_();
      }

};

vpiHandle vpip_make_cobject_property_string_var(char*label, unsigned prop_cnt,
                                                 long*prop_idx)
{
      std::vector<size_t> path(prop_idx, prop_idx + prop_cnt);
      __vpiClassPropertyStringVar*obj = new __vpiClassPropertyStringVar(path);
      functor_ref_lookup(&obj->cobj_net_, label);
      return obj;
}

vpiHandle vpip_make_cobject_property_string_elem(char*label, unsigned prop_cnt,
                                                  long*prop_idx,
                                                  char*index_label)
{
      __vpiClassPropertyStringVar*obj = static_cast<__vpiClassPropertyStringVar*>(
            vpip_make_cobject_property_string_var(label, prop_cnt, prop_idx));
      compile_vpi_lookup(&obj->index_, index_label);
      return obj;
}

/* A VPI lvalue for an integral class or virtual-interface property. The
   ordinary object-variable handle identifies the containing object only,
   while a vec4-stack argument is a temporary whose vpi_put_value result is
   discarded after the system function returns. Retaining the property index
   gives ordinary class properties a real writable destination and lets
   virtual-interface properties be read. Virtual-interface writes are a loud
   unsupported boundary because they would evade modport and clocking rules.

   L34: prop_path_ may hold more than one index for a nested class-property
   chain (e.g. obj.inner.n), the same generalization L33 gave the string
   sibling above -- every entry but the last is an intermediate object-typed
   property hop, walked at each access since the class handle stored there
   can change at runtime; the last entry is the leaf integral property on
   whatever object that walk lands on. */
class __vpiClassPropertyRealVar : public __vpiHandle {
    public:
      __vpiClassPropertyRealVar(const std::vector<size_t>&prop_path)
            : cobj_net_(nullptr), index_(nullptr), prop_path_(prop_path) {}

      vvp_net_t*cobj_net_;
	/* #2745: for an element of a fixed-array, dynamic-array or queue
	   string property, the handle that yields its index (else nil). */
      vpiHandle index_;

      int get_type_code(void) const override { return vpiRealVar; }

      vvp_object_t callback_leaf_object() { return resolve_container_(); }

      vvp_fun_signal_object*callback_signal() const
      {
            if (!cobj_net_) return nullptr;
            vvp_fun_signal_object*fun =
                  vvp_fun_as_signal_object(cobj_net_->fun);
            return fun ? fun : vvp_fil_as_signal_object(cobj_net_->fil);
      }

      vvp_vpi_callback*callback_member_signal()
      {
            if (index_) return nullptr;
            vvp_object_t obj = resolve_container_();
            vvp_vinterface*vif = obj.peek<vvp_vinterface>();
            if (!vif) return nullptr;
            vvp_net_t*net = vif->member_signal_net(prop_path_.back());
            if (!net) return nullptr;
            return dynamic_cast<vvp_vpi_callback*>(net->fil);
      }

      vvp_fun_signal_base*callback_member_fun()
      {
            vvp_object_t obj = resolve_container_();
            vvp_vinterface*vif = obj.peek<vvp_vinterface>();
            if (!vif) return nullptr;
            vvp_net_t*net = vif->member_signal_net(prop_path_.back());
            if (!net) return nullptr;
            vvp_fun_signal_base*fun =
                  dynamic_cast<vvp_fun_signal_base*>(net->fun);
            if (!fun)
                  fun = dynamic_cast<vvp_fun_signal_base*>(net->fil);
            return fun;
      }

      __vpiArray*callback_member_array()
      {
            vvp_vinterface*vif = resolve_container_().peek<vvp_vinterface>();
            if (!vif) return nullptr;
            return vif->member_array(prop_path_.back());
      }

      int vpi_get(int code) override
      {
            switch (code) {
		/* As for a string variable: the current length in
		   characters, so an empty string displays as nothing. */
                case vpiSize:        return 0;
                case vpiAutomatic:   return property_automatic_(cobj_net_);
                case vpiSigned:      return 0;
                case vpiConstType:   return vpiNullConst;
                default: return 0;
            }
      }

      char* vpi_get_str(int) override { return nullptr; }

	/* #4516: `%p' of a fixed string array read as an expression keeps
	   every declared slot, in declared order (IEEE 1800-2017 21.2.1.7,
	   1800-2023 21.2.1.6). Without this entry point the value falls back
	   to the scalar string read, which is slot zero. */
      std::string format_packed_p()
      {
	    if (index_) return {};
	    vvp_object_t obj = resolve_container_();
	    if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
		  const class_type*defn = vif->get_defn();
		  if (!defn) return {};
		  const size_t prop = prop_path_.back();
		  const std::vector<std::pair<int,int> >&dims =
			defn->property_dimensions(prop);
		  if (dims.empty()) return {};
		  return format_vinterface_fixed_real_(vif, prop, dims, 0, 0);
	    }
	    vvp_cobject*cobj = obj.peek<vvp_cobject>();
	    if (!cobj) return {};
	    const class_type*defn = cobj->get_defn();
	    if (!defn) return {};
	    const size_t prop = prop_path_.back();
	    const std::vector<std::pair<int,int> >&dims =
		  defn->property_dimensions(prop);
	    if (dims.empty()) return {};
	    return format_fixed_scalar_property_(cobj, defn, prop, dims, 0, 0, 0);
      }

      void vpi_get_value(p_vpi_value val) override
      {
            double current = read_property_real_();
            if (val->format == vpiObjTypeVal)
                  val->format = vpiRealVal;
            if (val->format == vpiRealVal) {
                  val->value.real = current;
                  return;
            }
            vpip_real_get_value(current, val);
      }

      vpiHandle vpi_put_value(p_vpi_value val, int) override
      {
            if (val->format == vpiRealVal)
                  write_property_real_(val->value.real);
            else if (val->format == vpiIntVal)
                  write_property_real_((double)val->value.integer);
            return 0;
      }

      vpiHandle vpi_handle(int) override { return nullptr; }

    private:
      std::vector<size_t> prop_path_;

      std::string format_vinterface_fixed_real_(vvp_vinterface*vif, size_t pid,
				  const std::vector<std::pair<int,int> >&dims,
				  size_t dim, uint64_t leaf) const
      {
	    if (dim == dims.size()) {
		  char b[64];
		  snprintf(b, sizeof b, "%g", vif->get_real(pid, leaf));
		  return b;
	    }
	    const int64_t left = dims[dim].first;
	    const int64_t right = dims[dim].second;
	    const int64_t low = std::min(left, right);
	    const uint64_t count = std::max(left, right) - low + 1;
	    const int step = left <= right ? 1 : -1;
	    std::string out = "'{";
	    for (int64_t idx = left;; idx += step) {
		  if (idx != left) out += ", ";
		  out += format_vinterface_fixed_real_(vif, pid, dims, dim + 1,
				  leaf * count + (idx - low));
		  if (idx == right) break;
	    }
	    out += "}";
	    return out;
      }

      /* Walk every hop but the last as an intermediate object-typed
         property, landing on whatever object owns the leaf string
         property (prop_path_.back()). An empty result means either the
         root signal has no object yet or a hop mid-chain is null. */
      vvp_object_t resolve_container_(bool*via_vif = nullptr)
      {
            if (via_vif) *via_vif = false;
            vvp_object_t obj;
            vvp_fun_signal_object*fun =
                  cobj_net_ ? vvp_fun_as_signal_object(cobj_net_->fun) : nullptr;
            if (!fun)
                  fun = cobj_net_ ? vvp_fil_as_signal_object(cobj_net_->fil) : nullptr;
            if (fun) obj = fun->get_object();
            for (size_t i = 0 ; i + 1 < prop_path_.size() ; i += 1) {
                  if (via_vif && obj.peek<vvp_vinterface>())
                        *via_vif = true;
                  vvp_object_t next;
                  if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
                        cobj->get_object(prop_path_[i], next, 0);
                  else if (vvp_vinterface*vif = obj.peek<vvp_vinterface>())
                        vif->get_object(prop_path_[i], next, 0);
                  else
                        return vvp_object_t();
                  obj = next;
            }
            if (via_vif && obj.peek<vvp_vinterface>())
                  *via_vif = true;
            return obj;
      }

      double read_property_real_()
      {
            vvp_object_t obj = resolve_container_();
            if (index_) {
                  size_t elem;
                  vvp_cobject*cobj = obj.peek<vvp_cobject>();
                  vvp_darray*dar = nullptr;
                  if (cobj && cobject_property_element_(cobj,
                                          prop_path_.back(), index_, elem, dar)) {
                        if (dar) {
                              double d = 0.0;
                              dar->get_word(elem, d);
                              return d;
                        }
                        return cobj->get_real(prop_path_.back(), elem);
                  }
                  if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
                        const size_t pid = prop_path_.back();
                        if (vinterface_property_element_index_(index_, elem)
                            && vif->has_array_word(pid, elem))
                              return vif->get_real(pid, elem);
                  }
                  return 0.0;
            }
            if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
                  return cobj->get_real(prop_path_.back());
            if (vvp_vinterface*vif = obj.peek<vvp_vinterface>())
                  return vif->get_real(prop_path_.back());
            return 0.0;
      }

      void write_property_real_(double v)
      {
            bool via_vif = false;
            vvp_object_t obj = resolve_container_(&via_vif);
            if (via_vif) {
                  report_vinterface_property_write_();
                  return;
            }
            size_t elem = 0;
            vvp_darray*dar = nullptr;
            if (vvp_cobject*cobj = obj.peek<vvp_cobject>()) {
                  if (!index_)
                        cobj->set_real(prop_path_.back(), v);
                  else if (cobject_property_element_(cobj, prop_path_.back(),
                                                     index_, elem, dar, true)) {
                        if (dar) {
                              if (vvp_queue*q = dynamic_cast<vvp_queue*>(dar);
                                  q && elem == dar->get_size()) {
                                    uint64_t max_size = dar->declared_queue_bound_known()
                                          ? dar->declared_queue_max_size() : 0;
                                    q->set_word_max(elem, v, max_size);
                              } else {
                                    dar->set_word(elem, v);
                              }
                        } else
                              cobj->set_real(prop_path_.back(), v, elem);
                  }
                  notify_vpi_property_write_(cobj, cobj_net_);
            }
            else if (obj.peek<vvp_vinterface>())
                  report_vinterface_property_write_();
            else
                  report_null_property_container_write_();
      }

};

vpiHandle vpip_make_cobject_property_real_var(char*label, unsigned prop_cnt,
                                                long*prop_idx)
{
      std::vector<size_t> path(prop_idx, prop_idx + prop_cnt);
      __vpiClassPropertyRealVar*obj = new __vpiClassPropertyRealVar(path);
      functor_ref_lookup(&obj->cobj_net_, label);
      return obj;
}

vpiHandle vpip_make_cobject_property_real_elem(char*label, unsigned prop_cnt,
                                                long*prop_idx,
                                                char*index_label)
{
      __vpiClassPropertyRealVar*obj = static_cast<__vpiClassPropertyRealVar*>(
            vpip_make_cobject_property_real_var(label, prop_cnt, prop_idx));
      compile_vpi_lookup(&obj->index_, index_label);
      return obj;
}




class __vpiClassPropertyVecVar : public __vpiHandle {
    public:
      __vpiClassPropertyVecVar(unsigned width, unsigned flags,
                               const std::vector<size_t>&prop_path)
            : cobj_net_(nullptr), index_(nullptr), width_(width),
              signed_flag_(flags & 1), two_state_(flags & 2),
              prop_path_(prop_path) {}

      vvp_net_t*cobj_net_;
	/* #2475: for an element of a fixed-array property, the handle that
	   yields its storage index (else nil). */
      vpiHandle index_;
      vpiHandle typespec = nullptr;

      int get_type_code(void) const override { return vpiReg; }

      bool has_index() const { return index_ != nullptr; }
      unsigned width() const { return width_; }
      vvp_object_t callback_leaf_object() { return resolve_container_(); }

      vvp_fun_signal_object*callback_signal() const { return object_fun_(); }

      vvp_vpi_callback*callback_member_signal()
      {
            vvp_vinterface*vif = resolve_container_().peek<vvp_vinterface>();
            if (!vif) return nullptr;
            vvp_net_t*net = vif->member_signal_net(prop_path_.back());
            if (!net) return nullptr;
            return dynamic_cast<vvp_vpi_callback*>(net->fil);
      }

      vvp_fun_signal_base*callback_member_fun()
      {
            vvp_vinterface*vif = resolve_container_().peek<vvp_vinterface>();
            if (!vif) return nullptr;
            vvp_net_t*net = vif->member_signal_net(prop_path_.back());
            if (!net) return nullptr;
            vvp_fun_signal_base*fun =
                  dynamic_cast<vvp_fun_signal_base*>(net->fun);
            if (!fun)
                  fun = dynamic_cast<vvp_fun_signal_base*>(net->fil);
            return fun;
      }

      __vpiArray*callback_member_array()
      {
            vvp_vinterface*vif = resolve_container_().peek<vvp_vinterface>();
            if (!vif) return nullptr;
            return vif->member_array(prop_path_.back());
      }

      int vpi_get(int code) override
      {
            switch (code) {
                case vpiSize:        return width_;
                case vpiAutomatic:   return property_automatic_(cobj_net_);
                case vpiSigned:      return signed_flag_ ? 1 : 0;
                case vpiConstType:   return vpiNullConst;
                default: return 0;
            }
      }

      char* vpi_get_str(int) override { return nullptr; }

      std::string format_packed_p()
      {
            vvp_object_t obj = resolve_container_();
            if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
                  std::string result;
                  return format_vinterface_property_(vif, result)
                        ? result : std::string();
            }
            vvp_cobject*cobj = obj.peek<vvp_cobject>();
            if (!cobj) return {};
            const class_type*defn = cobj->get_defn();
            size_t prop = prop_path_.back();
            vpiHandle spec = defn->property_typespec(prop);
            const std::string& bt = defn->property_base_type(prop);
            if (!spec && !defn->property_container_layout(prop)
                && (bt.empty() || bt[0] != 'o')) return {};
            if (!index_) {
                  std::string result;
                  format_packed_property_(result, cobj, defn, prop);
                  return result;
            }
            size_t leaf;
            vvp_darray*dar = nullptr;
            if (cobject_property_element_(cobj, prop, index_, leaf, dar)) {
                  const vvp_container_layout_s*layout =
                        defn->property_container_layout(prop);
                  if (dar && layout && layout->packed_leaf_width
                      && spec) {
                        vvp_vector4_t bits;
                        dar->get_word(leaf, bits);
                        return vpip_format_packed_value(spec, std::move(bits));
                  }
                  return format_cobject_property_(cobj, defn, prop, leaf, 0);
            }
            return vpip_format_packed_value(spec,
                        vvp_vector4_t(width_, two_state_ ? BIT4_0 : BIT4_X));
      }

      bool snapshot_use_dec()
      {
            vvp_object_t obj = resolve_container_();
            vvp_cobject*cobj = obj.peek<vvp_cobject>();
            vvp_vinterface*vif = obj.peek<vvp_vinterface>();
            const class_type*defn = cobj ? cobj->get_defn()
                                          : vif ? vif->get_defn() : nullptr;
            if (!defn) return false;
            const size_t prop = prop_path_.back();
            if (defn->property_container_layout(prop)) return true;
            const std::string& bt = defn->property_base_type(prop);
            if (!bt.empty() && bt[0] == 'o') return true;
            if (!index_ && !defn->property_dimensions(prop).empty()
                && !defn->property_vec4_width(prop)) return true;
            return false;
      }

      std::string snapshot_bits()
      {
            vvp_object_t obj = resolve_container_();
            vvp_cobject*cobj = obj.peek<vvp_cobject>();
            vvp_vinterface*vif = obj.peek<vvp_vinterface>();
            const class_type*defn = cobj ? cobj->get_defn()
                                          : vif ? vif->get_defn() : nullptr;
            if (!defn) return {};
            const size_t prop = prop_path_.back();
            if (index_) {
                  const std::string& bt = defn->property_base_type(prop);
                  const bool object_element = bt == "o"
                        || bt.compare(0, 3, "oc:") == 0
                        || (bt.size() >= 2
                            && (bt[0] == 'D' || bt[0] == 'Q' || bt[0] == 'M')
                            && bt[1] == 'o');
                  if (object_element) return {};
                  vvp_vector4_t current(width_,
                                        two_state_ ? BIT4_0 : BIT4_X);
                  size_t elem = 0;
                  vvp_darray*dar = nullptr;
                  if (cobj && cobject_property_element_(cobj, prop, index_,
                                                        elem, dar)) {
                        if (dar) {
                              if (elem < dar->get_size())
                                    dar->get_word(elem, current);
                        } else {
                              cobj->get_vec4(prop, current, elem);
                        }
                  } else if (vif && vinterface_property_element_index_(
                                          index_, elem)
                             && vif->has_array_word(prop, elem)) {
                        vif->get_vec4(prop, current, elem);
                  }
                  s_vpi_value bv;
                  bv.format = vpiBinStrVal;
                  vpip_vec4_get_value(current, width_, false, &bv);
                  if (bv.format != vpiBinStrVal || !bv.value.str) return {};
                  return bv.value.str;
            }
            const auto&dims = defn->property_dimensions(prop);
            if (dims.empty() || defn->property_container_layout(prop))
                  return {};
            const unsigned elem_width = defn->property_vec4_width(prop);
            if (!elem_width) return {};
            const bool elem_signed = !defn->property_base_type(prop).empty()
                  && defn->property_base_type(prop)[0] == 's';
            uint64_t count = 1;
            for (const auto&dim : dims) {
                  uint64_t span = (dim.first >= dim.second)
                        ? (uint64_t)dim.first - (uint64_t)dim.second + 1
                        : (uint64_t)dim.second - (uint64_t)dim.first + 1;
                  if (span && count > UINT64_MAX / span) return {};
                  count *= span;
            }
            std::string out;
            for (uint64_t leaf = 0; leaf < count; leaf += 1) {
                  vvp_vector4_t value(elem_width, BIT4_X);
                  if (cobj) cobj->get_vec4(prop, value, leaf);
                  else vif->get_vec4(prop, value, leaf);
                  s_vpi_value bv;
                  bv.format = vpiBinStrVal;
                  vpip_vec4_get_value(value, elem_width, elem_signed, &bv);
                  if (bv.format != vpiBinStrVal || !bv.value.str) return {};
                  if (leaf) out += ';';
                  out += bv.value.str;
            }
            return out;
      }

      void vpi_get_value(p_vpi_value val) override
      {
            vvp_object_t obj = resolve_container_();
            vvp_cobject*cobj = obj.peek<vvp_cobject>();
            if (!cobj && !index_) {
                  if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
                        std::string result;
                        if (val->format == vpiDecStrVal
                            && format_vinterface_property_(vif, result)) {
                              char*rbuf = static_cast<char *>(
                                    need_result_buf(result.size()+1, RBUF_VAL));
                              strcpy(rbuf, result.c_str());
                              val->value.str = rbuf;
                              return;
                        }
                  }
            }
            if (!index_ && val->format != vpiDecStrVal) {
                  const class_type*defn = nullptr;
                  const std::vector<std::pair<int,int> >*dims = nullptr;
                  vvp_vinterface*vif = nullptr;
                  if (cobj) defn = cobj->get_defn();
                  else if ((vif = obj.peek<vvp_vinterface>()))
                        defn = vif->get_defn();
                  if (defn) {
                        const size_t pid = prop_path_.back();
                        dims = &defn->property_dimensions(pid);
                        if (!dims->empty()) {
                              val->format = vpiSuppressVal;
                              return;
                        }
                  }
            }
            if (index_) {
                  vvp_vector4_t current(width_, two_state_? BIT4_0 : BIT4_X);
                  size_t elem;
                  vvp_darray*dar = nullptr;
                  if (cobj && cobject_property_element_(cobj,
                                          prop_path_.back(), index_, elem, dar)) {
                        if (dar)
                              dar->get_word(elem, current);
                        else
                              cobj->get_vec4(prop_path_.back(), current, elem);
                  } else if (vvp_vinterface*vif = obj.peek<vvp_vinterface>()) {
                        const size_t pid = prop_path_.back();
                        if (vinterface_property_element_index_(index_, elem)
                            && vif->has_array_word(pid, elem))
                              vif->get_vec4(pid, current, elem);
                  }
                  vpip_vec4_get_value(current, width_, signed_flag_, val);
                  return;
            }
            if (cobj && val->format == vpiDecStrVal) {
                  const class_type*defn = cobj->get_defn();
                  const size_t pid = prop_path_.back();
                  const std::vector<std::pair<int,int> >&dims =
                        defn->property_dimensions(pid);
                  if (!dims.empty()) {
                        const std::string& bt =
                              defn->property_base_type(pid);
                        if (defn->property_container_layout(pid)
                            || (!bt.empty() && bt[0] == 'o')) {
                              std::string result;
                              format_packed_property_(result, cobj, defn, pid);
                              char*rbuf = static_cast<char *>(
                                    need_result_buf(result.size()+1, RBUF_VAL));
                              strcpy(rbuf, result.c_str());
                              val->value.str = rbuf;
                              return;
                        }
                        const unsigned elem_width =
                              defn->property_vec4_width(pid);
                        const bool elem_signed =
                              !defn->property_base_type(pid).empty()
                              && defn->property_base_type(pid)[0] == 's';
                        std::string result = "'{";
                        for (uint64_t idx = 0 ;
                             idx < defn->property_array_size(pid) ; idx += 1) {
                              if (idx) result += ", ";
                              vvp_vector4_t element(elem_width, BIT4_X);
                              cobj->get_vec4(pid, element, idx);
                              s_vpi_value element_value;
                              element_value.format = vpiDecStrVal;
                              vpip_vec4_get_value(element, elem_width,
                                                  elem_signed, &element_value);
                              result += element_value.value.str;
                        }
                        result += "}";
                        char*rbuf = static_cast<char *>(
                              need_result_buf(result.size()+1, RBUF_VAL));
                        strcpy(rbuf, result.c_str());
                        val->value.str = rbuf;
                        return;
                  }
                  const std::string& bt = defn->property_base_type(pid);
                  if (defn->property_container_layout(pid)
                      || (!bt.empty() && bt[0] == 'o')) {
                        std::string result;
                        format_packed_property_(result, cobj, defn, pid);
                        char*rbuf = static_cast<char *>(
                              need_result_buf(result.size()+1, RBUF_VAL));
                        strcpy(rbuf, result.c_str());
                        val->value.str = rbuf;
                        return;
                  }
            }
            vvp_vector4_t current(width_, BIT4_X);
            if (cobj)
                  cobj->get_vec4(prop_path_.back(), current);
            else if (vvp_vinterface*vif = obj.peek<vvp_vinterface>())
                  vif->get_vec4(prop_path_.back(), current);
            vpip_vec4_get_value(current, width_, signed_flag_, val);
      }

      vpiHandle vpi_put_value(p_vpi_value val, int) override
      {
            /* Convert first: reading the index reuses the VPI result
               buffer that a vector or string VAL may point into. */
            vvp_vector4_t value = vec4_from_vpi_value(val, width_);
            bool via_vif = false;
            vvp_object_t obj = resolve_container_(&via_vif);
            if (via_vif) {
                  report_vinterface_property_write_();
                  return 0;
            }
            size_t elem = 0;
            vvp_darray*dar = nullptr;
            if (vvp_cobject*cobj = obj.peek<vvp_cobject>()) {
                  bool wrote = false;
                  if (!index_) {
                        cobj->set_vec4(prop_path_.back(), value, 0);
                        wrote = true;
                  } else if (cobject_property_element_(cobj, prop_path_.back(),
                                                       index_, elem, dar, true)) {
                        if (dar) {
                              if (vvp_queue*q = dynamic_cast<vvp_queue*>(dar);
                                  q && elem == dar->get_size()) {
                                    uint64_t max_size = dar->declared_queue_bound_known()
                                          ? dar->declared_queue_max_size() : 0;
                                    q->set_word_max(elem, value, max_size);
                              } else {
                                    dar->set_word(elem, value);
                              }
                        } else
                              cobj->set_vec4(prop_path_.back(), value, elem);
                        wrote = true;
                  }
                  if (wrote)
                        notify_vpi_property_write_(cobj, cobj_net_);
            }
            else if (obj.peek<vvp_vinterface>())
                  report_vinterface_property_write_();
            else
                  report_null_property_container_write_();
            return 0;
      }

      vpiHandle vpi_handle(int code) override
      {
            if (code == vpiTypespec && typespec) return typespec;
            if (code != vpiTypespec || index_) return nullptr;
            const class_type*defn = get_declared_class_type_(object_fun_());
            for (size_t i = 0 ; defn && i + 1 < prop_path_.size() ; i += 1) {
                  if (prop_path_[i] >= defn->property_count()) return nullptr;
                  defn = defn->property_declared_class_type(prop_path_[i]);
            }
            size_t prop = prop_path_.back();
            if (!defn || prop >= defn->property_count()) return nullptr;
            vpiHandle spec = defn->property_typespec(prop);
            if (!spec || defn->property_container_layout(prop)
                || !defn->property_dimensions(prop).empty()
                || width_ != defn->property_vec4_width(prop))
                  return nullptr;
            return spec;
      }

    private:
      unsigned width_;
      bool signed_flag_;
      bool two_state_;
      std::vector<size_t> prop_path_;

      bool format_vinterface_property_(vvp_vinterface*vif) const
      {
            std::string out;
            return format_vinterface_property_(vif, out);
      }

      void append_vinterface_integral_(std::string&out,
                                       const vvp_vector4_t&value,
                                       const class_type*defn, size_t pid,
                                       vpiHandle spec,
                                       bool is_signed) const
      {
            if (spec) {
                  std::string formatted =
                        vpip_format_packed_value(spec, value);
                  if (!formatted.empty()) {
                        out += formatted;
                        return;
                  }
            }
            if (defn && defn->property_is_enum(pid)) {
                  const std::vector<vvp_vector4_t>&values =
                        defn->property_enum_values(pid);
                  const std::vector<std::string>&names =
                        defn->property_enum_names(pid);
                  for (size_t ei = 0; ei < values.size(); ei += 1) {
                        if (values[ei].size() != value.size()) continue;
                        bool equal = true;
                        for (unsigned bit = 0; bit < value.size(); bit += 1)
                              if (value.value(bit) != values[ei].value(bit)) {
                                    equal = false;
                                    break;
                              }
                        if (equal && ei < names.size()
                            && !names[ei].empty()) {
                              out += names[ei];
                              return;
                        }
                  }
            }
            out += vpip_format_integral_decimal(value, is_signed);
      }

      void format_vinterface_default_element_(std::string&out,
                                              const class_type*defn,
                                              size_t pid,
                                              const vvp_container_layout_s*layout,
                                              vpiHandle spec) const
      {
            const std::string&bt = defn
                  ? defn->property_base_type(pid) : std::string();
            if (bt == "r"
                || (layout && layout->queue_element_shortreal)
                || (layout && layout->kind == VVP_CONTAINER_ASSOC
                    && layout->assoc.value_kind == 'f')) {
                  out += "0";
                  return;
            }
            if (bt == "S") {
                  append_quoted_string_(out, "");
                  return;
            }
            unsigned width = width_ ? width_
                  : (defn ? defn->property_vec4_width(pid) : 0);
            if (width) {
                  const bool is_signed = layout
                        ? (layout->kind == VVP_CONTAINER_ASSOC
                              ? layout->assoc.value_signed
                              : layout->queue_element_signed)
                        : false;
                  vvp_vector4_t value(width,
                                      two_state_ ? BIT4_0 : BIT4_X);
                  append_vinterface_integral_(out, value, defn, pid, spec,
                                              is_signed);
                  return;
            }
            out += "null";
      }

      void format_vinterface_fixed_(std::string&out, vvp_vinterface*vif,
                                    size_t pid,
                                    const std::vector<std::pair<int,int> >&dims,
                                    size_t dim, uint64_t leaf,
                                    unsigned elem_width,
                                    bool elem_signed) const
      {
            if (dim == dims.size()) {
                  vvp_vector4_t current(elem_width,
                                        two_state_ ? BIT4_0 : BIT4_X);
                  vif->get_vec4(pid, current, leaf);
                  s_vpi_value element_value;
                  element_value.format = vpiDecStrVal;
                  vpip_vec4_get_value(current, elem_width, elem_signed,
                                      &element_value);
                  if (element_value.value.str)
                        out += element_value.value.str;
                  return;
            }
            const int64_t left = dims[dim].first;
            const int64_t right = dims[dim].second;
            const int64_t low = std::min(left, right);
            const uint64_t count = std::max(left, right) - low + 1;
            const int step = left <= right ? 1 : -1;
            out += "'{";
            for (int64_t idx = left;; idx += step) {
                  if (idx != left) out += ", ";
                  format_vinterface_fixed_(out, vif, pid, dims, dim + 1,
                                           leaf * count + (idx - low),
                                           elem_width, elem_signed);
                  if (idx == right) break;
            }
            out += "}";
      }

      void format_vinterface_object_fixed_(std::string&out,
                                           vvp_vinterface*vif,
                                           const class_type*defn,
                                           size_t pid,
                                           const std::vector<std::pair<int,int> >&dims,
                                           size_t dim, uint64_t leaf) const
      {
            if (dim == dims.size()) {
                  vvp_object_t sub;
                  vif->get_object(pid, sub, static_cast<size_t>(leaf));
                  out += vvp_format_cobject_p(sub, 0, false,
                        defn->property_container_layout(pid),
                        defn->property_typespec(pid),
                        defn->property_assoc_index_signed(pid));
                  return;
            }
            const int64_t left = dims[dim].first;
            const int64_t right = dims[dim].second;
            const int64_t low = std::min(left, right);
            const uint64_t count = std::max(left, right) - low + 1;
            const int step = left <= right ? 1 : -1;
            out += "'{";
            for (int64_t idx = left;; idx += step) {
                  if (idx != left) out += ", ";
                  format_vinterface_object_fixed_(out, vif, defn, pid, dims,
                                                  dim + 1,
                                                  leaf * count + (idx - low));
                  if (idx == right) break;
            }
            out += "}";
      }

      bool format_vinterface_container_element_(std::string&out,
                                           vvp_vinterface*vif,
                                           size_t pid, size_t elem,
                                           const class_type*defn,
                                           const vvp_container_layout_s*layout,
                                           vpiHandle spec) const
      {
            vvp_object_t container;
            vif->get_object(pid, container, 0);
            if (vvp_darray*dar = container.peek<vvp_darray>()) {
                  if (elem >= dar->get_size()) return false;
                  if (dynamic_cast<vvp_darray_real*>(dar)
                      || dynamic_cast<vvp_queue_real*>(dar)) {
                        double value = 0;
                        dar->get_word((unsigned)elem, value);
                        char buf[64];
                        snprintf(buf, sizeof buf, "%g", value);
                        out += buf;
                        return true;
                  }
                  if (dynamic_cast<vvp_darray_string*>(dar)
                      || dynamic_cast<vvp_queue_string*>(dar)) {
                        std::string value;
                        dar->get_word((unsigned)elem, value);
                        append_quoted_string_(out, value);
                        return true;
                  }
                  if (dynamic_cast<vvp_darray_object*>(dar)
                      || dynamic_cast<vvp_queue_object*>(dar)) {
                        vvp_object_t value;
                        dar->get_word((unsigned)elem, value);
                        out += vvp_format_cobject_p(value, 0, false,
                              layout ? layout->element.get() : nullptr, spec,
                              defn->property_assoc_index_signed(pid));
                        return true;
                  }
                  vvp_vector4_t value;
                  dar->get_word((unsigned)elem, value);
                  append_vinterface_integral_(out, value, defn, pid, spec,
                        layout && layout->queue_element_signed);
                  return true;
            }
            if (const vvp_assoc_base*assoc = container.peek<vvp_assoc_base>()) {
                  if (elem >= assoc->size()) return false;
                  std::string key, text;
                  vvp_vector4_t value;
                  vvp_object_t object;
                  double real = 0;
                  int kind = -1;
                  bool string_key = false;
                  const bool signed_index = layout
                        ? layout->assoc.index_signed
                        : defn->property_assoc_index_signed(pid);
                  if (!assoc->peek_entry(elem, key, value, real, text,
                                         kind, signed_index, &string_key,
                                         &object))
                        return false;
                  const bool value_signed = layout
                        ? layout->assoc.value_signed : false;
                  switch (kind) {
                    case 1: {
                          char buf[64];
                          snprintf(buf, sizeof buf, "%g", real);
                          out += buf;
                          break;
                    }
                    case 2:
                          append_quoted_string_(out, text);
                          break;
                    case 3:
                          out += vvp_format_cobject_p(object, 0,
                                value_signed,
                                layout ? layout->element.get() : nullptr,
                                spec);
                          break;
                    default:
                          append_vinterface_integral_(out, value, defn, pid,
                                spec, value_signed);
                          break;
                  }
                  return true;
            }
            return false;
      }

      bool format_vinterface_property_(vvp_vinterface*vif,
                                       std::string&out) const
      {
            const size_t pid = prop_path_.back();
            const class_type*defn = vif->get_defn();
            if (!defn) return false;
            const auto& dims = defn->property_dimensions(pid);
            const unsigned elem_width = defn->property_vec4_width(pid);
            if (!dims.empty() && elem_width) {
                  const std::string& bt = defn->property_base_type(pid);
                  const bool elem_signed = !bt.empty() && bt[0] == 's';
                  if (index_) {
                        vvp_vector4_t current(elem_width,
                                              two_state_ ? BIT4_0 : BIT4_X);
                        size_t elem;
                        if (vinterface_property_element_index_(index_, elem)
                            && vif->has_array_word(pid, elem))
                              vif->get_vec4(pid, current, elem);
                        s_vpi_value element_value;
                        element_value.format = vpiDecStrVal;
                        vpip_vec4_get_value(current, elem_width, elem_signed,
                                            &element_value);
                        if (element_value.value.str)
                              out += element_value.value.str;
                        return true;
                  }
                  format_vinterface_fixed_(out, vif, pid, dims, 0, 0,
                                           elem_width, elem_signed);
                  return true;
            }
            const vvp_container_layout_s*layout =
                  defn->property_container_layout(pid);
            const std::string& bt = defn->property_base_type(pid);
            if (!layout && (bt.empty() || bt[0] != 'o'))
                  return false;
            if (!dims.empty() && !index_) {
                  format_vinterface_object_fixed_(out, vif, defn, pid, dims,
                                                  0, 0);
                  return true;
            }
            vvp_object_t sub;
            if (index_ && layout && layout->kind != VVP_CONTAINER_FIXED) {
                  size_t elem;
                  if (vinterface_property_element_index_(index_, elem)
                      && format_vinterface_container_element_(out, vif,
                              pid, elem, defn, layout,
                              defn->property_typespec(pid)))
                        return true;
                  format_vinterface_default_element_(out, defn, pid, layout,
                        defn->property_typespec(pid));
                  return true;
            }
            size_t leaf = 0;
            if (index_) {
                  if (!vinterface_property_element_index_(index_, leaf)
                      || !vif->has_array_word(pid, leaf))
                        leaf = static_cast<size_t>(-1);
            }
            if (leaf != static_cast<size_t>(-1))
                  vif->get_object(pid, sub, leaf);
            out = vvp_format_cobject_p(sub, 0, false, layout,
                  defn->property_typespec(pid),
                  defn->property_assoc_index_signed(pid));
            return true;
      }

      vvp_fun_signal_object*object_fun_() const
      {
            if (!cobj_net_) return nullptr;
            auto*fun = vvp_fun_as_signal_object(cobj_net_->fun);
            return fun ? fun : vvp_fil_as_signal_object(cobj_net_->fil);
      }

      /* Same walk as __vpiClassPropertyStringVar::resolve_container_():
         every hop but the last is an intermediate object-typed property,
         landing on whatever object owns the leaf integral property
         (prop_path_.back()). An empty result means either the root signal
         has no object yet or a hop mid-chain is null. */
      vvp_object_t resolve_container_(bool*via_vif = nullptr)
      {
            if (via_vif) *via_vif = false;
            vvp_object_t obj;
            if (auto*fun = object_fun_()) obj = fun->get_object();
            for (size_t i = 0 ; i + 1 < prop_path_.size() ; i += 1) {
                  if (via_vif && obj.peek<vvp_vinterface>())
                        *via_vif = true;
                  vvp_object_t next;
                  if (vvp_cobject*cobj = obj.peek<vvp_cobject>())
                        cobj->get_object(prop_path_[i], next, 0);
                  else if (vvp_vinterface*vif = obj.peek<vvp_vinterface>())
                        vif->get_object(prop_path_[i], next, 0);
                  else
                        return vvp_object_t();
                  obj = next;
            }
            if (via_vif && obj.peek<vvp_vinterface>())
                  *via_vif = true;
            return obj;
      }
};

static std::string class_property_snapshot(vpiHandle obj)
{
      if (__vpiClassPropertyVecVar*prop =
            dynamic_cast<__vpiClassPropertyVecVar*>(obj)) {
            if (prop->has_index()) {
                  std::string exact = prop->snapshot_bits();
                  if (!exact.empty()) return exact;
                  std::string packed = prop->format_packed_p();
                  if (!packed.empty()) return packed;
            }
      }
      if (__vpiClassPropertyStringVar*prop =
            dynamic_cast<__vpiClassPropertyStringVar*>(obj)) {
            std::string packed = prop->format_packed_p();
            if (!packed.empty()) return packed;
      }
      if (__vpiClassPropertyRealVar*prop =
            dynamic_cast<__vpiClassPropertyRealVar*>(obj)) {
            std::string packed = prop->format_packed_p();
            if (!packed.empty()) return packed;
      }
      s_vpi_value value;
      switch (vpi_get(vpiType, obj)) {
	  case vpiStringVar:
	    value.format = vpiStringVal;
	    obj->vpi_get_value(&value);
	    return value.value.str ? value.value.str : "";
	  case vpiRealVar: {
	    value.format = vpiRealVal;
	    obj->vpi_get_value(&value);
	    char buf[64];
	    snprintf(buf, sizeof buf, "%a", value.value.real);
	    return buf;
	  }
	  case vpiReg:
	    /* Compare exact four-state bits so X/Z-only changes are not lost.
	       Aggregate/container properties keep their dec rendering, and whole
	       fixed arrays use an explicit per-element bit snapshot. */
	    if (__vpiClassPropertyVecVar*prop =
	          dynamic_cast<__vpiClassPropertyVecVar*>(obj)) {
	          if (prop->snapshot_use_dec()) {
	                value.format = vpiDecStrVal;
	                obj->vpi_get_value(&value);
	                return value.value.str ? value.value.str : "";
	          }
	          std::string exact = prop->snapshot_bits();
	          if (!exact.empty()) return exact;
	    }
	    value.format = vpiBinStrVal;
	    obj->vpi_get_value(&value);
	    if (value.format == vpiBinStrVal && value.value.str)
	          return value.value.str;
	    value.format = vpiDecStrVal;
	    obj->vpi_get_value(&value);
	    return value.value.str ? value.value.str : "";
	  default:
	    value.format = vpiDecStrVal;
	    obj->vpi_get_value(&value);
	    return value.value.str ? value.value.str : "";
      }
}

struct class_property_monitor_state {
      std::string previous;
};

class class_property_member_callback : public value_callback {
    public:
      class_property_member_callback(p_cb_data data, vpiHandle prop,
                                     std::shared_ptr<class_property_monitor_state> state)
      : value_callback(data), prop_(prop), state_(state) { }

      bool test_value_callback_ready() override
      {
            std::string current = class_property_snapshot(prop_);
            if (current == state_->previous) return false;
            state_->previous = current;
            return true;
      }

    private:
      vpiHandle prop_;
      std::shared_ptr<class_property_monitor_state> state_;
};

struct class_property_member_target {
      vvp_vpi_callback*filter = nullptr;
      vvp_fun_signal_base*fun = nullptr;
      __vpiArray*array = nullptr;
      vvp_cobject*object = nullptr;
};

static class_property_member_target class_property_member_filter(vpiHandle obj)
{
      class_property_member_target target;
      if (__vpiClassPropertyVecVar*prop =
            dynamic_cast<__vpiClassPropertyVecVar*>(obj)) {
            target.filter = prop->callback_member_signal();
            if (!target.filter)
                  target.fun = prop->callback_member_fun();
            if (!target.filter && !target.fun)
                  target.array = prop->callback_member_array();
            if (!target.filter && !target.fun && !target.array)
                  target.object = prop->callback_leaf_object().peek<vvp_cobject>();
      } else if (__vpiClassPropertyRealVar*prop =
            dynamic_cast<__vpiClassPropertyRealVar*>(obj)) {
            target.filter = prop->callback_member_signal();
            if (!target.filter)
                  target.fun = prop->callback_member_fun();
            if (!target.filter && !target.fun)
                  target.array = prop->callback_member_array();
            if (!target.filter && !target.fun && !target.array)
                  target.object = prop->callback_leaf_object().peek<vvp_cobject>();
      }       else if (__vpiClassPropertyStringVar*prop =
            dynamic_cast<__vpiClassPropertyStringVar*>(obj)) {
            target.fun = prop->callback_member_signal();
            if (!target.fun)
                  target.array = prop->callback_member_array();
            if (!target.fun && !target.array)
                  target.object = prop->callback_leaf_object().peek<vvp_cobject>();
      }
      return target;
}

class class_property_callback;
static vvp_net_t* make_class_property_touch_relay_(class_property_callback*cb);

class class_property_callback : public value_callback {
    public:
      explicit class_property_callback(p_cb_data data)
      : value_callback(data),
        state_(std::make_shared<class_property_monitor_state>())
      {
            state_->previous = class_property_snapshot(data->obj);
            bind_member_();
      }

      bool test_value_callback_ready() override
      {
            bind_member_();
            std::string current = class_property_snapshot(cb_data.obj);
            if (current == state_->previous) return false;
            state_->previous = current;
            return true;
      }

      void run_touch_callback()
      {
            if (!cb_data.cb_rtn) return;
            if (!test_value_callback_ready()) return;
            if (cb_data.value && cb_data.value->format != vpiSuppressVal
                && cb_data.obj)
                  cb_data.obj->vpi_get_value(cb_data.value);
            callback_execute(this);
      }

      PLI_INT32 remove() override
      {
            if (member_cb_) {
                  member_cb_->remove();
                  member_cb_ = nullptr;
            }
            detach_touch_relay_();
            return value_callback::remove();
      }

    private:
      void detach_touch_relay_()
      {
            if (touch_relay_ && touch_object_.peek<vvp_object>())
                  touch_object_.peek<vvp_object>()->remove_touch_relay(touch_relay_);
            touch_relay_ = nullptr;
            touch_object_ = vvp_object_t();
      }

      void bind_member_()
      {
            class_property_member_target target =
                  class_property_member_filter(cb_data.obj);
            if (target.filter == member_filter_
                && target.fun == member_fun_
                && target.array == member_array_
                && target.object == member_object_) return;
            if (member_cb_) {
                  member_cb_->remove();
                  member_cb_ = nullptr;
            }
            member_filter_ = target.filter;
            member_fun_ = target.fun;
            member_array_ = target.array;
            member_object_ = target.object;
            member_cb_ = nullptr;
            if (target.filter || target.fun || target.array) {
                  member_cb_ = new class_property_member_callback(
                        &cb_data, cb_data.obj, state_);
                  if (target.filter)
                        target.filter->add_vpi_callback(member_cb_);
                  else if (target.fun)
                        target.fun->add_vpi_callback(member_cb_);
                  else {
                        member_cb_->next = target.array->vpi_callbacks;
                        target.array->vpi_callbacks = member_cb_;
                  }
            }
            vvp_object_t target_obj(target.object);
            if (target_obj != touch_object_) {
                  detach_touch_relay_();
                  if (target_obj.peek<vvp_object>()) {
                        if (!touch_relay_)
                              touch_relay_ = make_class_property_touch_relay_(this);
                        target_obj.peek<vvp_object>()->add_touch_relay(touch_relay_);
                        touch_object_ = target_obj;
                  }
            }
      }

      std::shared_ptr<class_property_monitor_state> state_;
      vvp_vpi_callback*member_filter_ = nullptr;
      vvp_fun_signal_base*member_fun_ = nullptr;
      __vpiArray*member_array_ = nullptr;
      vvp_cobject*member_object_ = nullptr;
      class_property_member_callback*member_cb_ = nullptr;
      vvp_net_t*touch_relay_ = nullptr;
      vvp_object_t touch_object_;
};

class class_property_touch_fun : public vvp_net_fun_t {
    public:
      explicit class_property_touch_fun(class_property_callback*cb) : cb_(cb) { }
      void recv_object(vvp_net_ptr_t, vvp_object_t, vvp_context_t) override
      { cb_->run_touch_callback(); }
    private:
      class_property_callback*cb_;
};

static vvp_net_t* make_class_property_touch_relay_(class_property_callback*cb)
{
      void*storage = ::operator new(sizeof(vvp_net_t));
      vvp_net_t*relay = ::new (storage) vvp_net_t;
      relay->fun = new class_property_touch_fun(cb);
      return relay;
}

value_callback*vpip_class_property_change_target(p_cb_data data,
                                                 vpiHandle target)
{
      vvp_fun_signal_object*object = nullptr;
      if (__vpiClassPropertyVecVar*prop =
            dynamic_cast<__vpiClassPropertyVecVar*>(target))
            object = prop->callback_signal();
      else if (__vpiClassPropertyStringVar*prop =
            dynamic_cast<__vpiClassPropertyStringVar*>(target))
            object = prop->callback_signal();
      else if (__vpiClassPropertyRealVar*prop =
            dynamic_cast<__vpiClassPropertyRealVar*>(target))
            object = prop->callback_signal();
      else
            return 0;
      if (!object) return 0;
      class_property_callback*cb = new class_property_callback(data);
      object->add_vpi_callback(cb);
      return cb;
}

vpiHandle vpip_make_cobject_property_vec_var(char*label, unsigned width,
                                             unsigned flags,
                                             unsigned prop_cnt, long*prop_idx)
{
      std::vector<size_t> path(prop_idx, prop_idx + prop_cnt);
      __vpiClassPropertyVecVar*obj =
            new __vpiClassPropertyVecVar(width, flags, path);
      functor_ref_lookup(&obj->cobj_net_, label);
      return obj;
}

vpiHandle vpip_make_cobject_property_vec_elem(char*label, unsigned width,
                                              unsigned flags,
                                              unsigned prop_cnt, long*prop_idx,
                                              char*index_label)
{
      __vpiClassPropertyVecVar*obj = static_cast<__vpiClassPropertyVecVar*>(
            vpip_make_cobject_property_vec_var(label, width, flags,
                                               prop_cnt, prop_idx));
      compile_vpi_lookup(&obj->index_, index_label);
      return obj;
}

/* Private system module bridge. The caller copies the returned VPI buffer
   before its next VPI call. */
bool vpip_bind_item_typespec(vpiHandle item, char*label)
{
      if (auto*prop = dynamic_cast<__vpiClassPropertyVecVar*>(item)) {
            compile_packed_typespec_ref(&prop->typespec, label, prop->width());
            return true;
      }
      if (auto*word = dynamic_cast<__vpiDarrayVthrW*>(item)) {
            compile_packed_typespec_ref(&word->typespec, label, 0);
            return true;
      }
      return false;
}

extern "C" const char*vpip_format_packed_p(vpiHandle item)
{
      std::string result;
      if (auto*member = dynamic_cast<__vpiClassMember*>(item)) {
	    result = member->format_packed_p();
      } else if (auto*prop = dynamic_cast<__vpiClassPropertyVecVar*>(item)) {
	    result = prop->format_packed_p();
      } else if (auto*sprop = dynamic_cast<__vpiClassPropertyStringVar*>(item)) {
	    result = sprop->format_packed_p();
      } else if (auto*rprop = dynamic_cast<__vpiClassPropertyRealVar*>(item)) {
	    result = rprop->format_packed_p();
      } else {
	    if (dynamic_cast<__vpiArrayBase*>(item)) return nullptr;
	    vpiHandle spec = vpi_handle(vpiTypespec, item);
	    if (!spec || (spec->get_type_code() != vpiStructTypespec
	                  && spec->get_type_code() != vpiEnumTypespec))
		  return nullptr;
	    if (spec->get_type_code() == vpiStructTypespec
	        && !vpi_get(vpiPacked, spec))
		  return nullptr;
	    int width = vpi_get(vpiSize, item);
	    if (width <= 0) return nullptr;
	    s_vpi_value value = {};
	    value.format = vpiVectorVal;
	    vpi_get_value(item, &value);
	    if (value.format != vpiVectorVal || !value.value.vector)
		  return nullptr;
	    // Own the bits before any other VPI call can reuse the value buffer.
	    vvp_vector4_t bits = vec4_from_vpi_value(&value, width);
	    result = vpip_format_packed_value(spec, std::move(bits));
      }
      return result.empty() ? nullptr : simple_set_rbuf_str(result.c_str());
}

#ifdef CHECK_WITH_VALGRIND
void class_delete(vpiHandle item)
{
      __vpiCobjectVar*obj = dynamic_cast<__vpiCobjectVar*>(item);
      delete obj;
}
#endif
