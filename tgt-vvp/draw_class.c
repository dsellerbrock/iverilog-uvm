/*
 * Copyright (c) 2012 Stephen Williams (steve@icarus.com)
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


# include  "vvp_priv.h"
# include  "sv_vpi_user.h"
# include  <stdlib.h>
# include  <string.h>
# include  <assert.h>
# include  <inttypes.h>

static const char *covgrp_comment_metadata(const char *type_comment,
					   const char *instance_comment)
{
	static char *metadata;
	static size_t metadata_size;
	if (!type_comment) type_comment = "";
	if (!instance_comment) instance_comment = "";
	int len = snprintf(NULL, 0, "\001IVL-COV-COMMENT-1:%zu:%s%s",
			    strlen(type_comment), type_comment, instance_comment);
	if (len < 0) return "";
	if ((size_t)len + 1 > metadata_size) {
		metadata = realloc(metadata, (size_t)len + 1);
		metadata_size = (size_t)len + 1;
	}
	snprintf(metadata, metadata_size, "\001IVL-COV-COMMENT-1:%zu:%s%s",
		 strlen(type_comment), type_comment, instance_comment);
	return metadata;
}

static void show_prop_type(ivl_type_t ptype, const char*rand_prefix,
			   int class_property);

struct emitted_struct_cobject_s {
      ivl_type_t type;
      struct emitted_struct_cobject_s*next;
};

static struct emitted_struct_cobject_s*emitted_struct_cobjects_ = 0;

enum emitted_class_state_e {
      CLASS_EMITTING,
      CLASS_EMITTED
};

struct emitted_class_s {
      ivl_type_t type;
      enum emitted_class_state_e state;
      struct emitted_class_s*next;
};

static struct emitted_class_s*emitted_classes_ = 0;

static struct emitted_class_s*find_emitted_class_(ivl_type_t type)
{
      struct emitted_class_s*cur;
      for (cur = emitted_classes_ ; cur ; cur = cur->next) {
	    if (cur->type == type)
		  return cur;
      }
      return 0;
}

static struct emitted_class_s*mark_class_emitting_(ivl_type_t type)
{
      struct emitted_class_s*node = calloc(1, sizeof(*node));
      node->type = type;
      node->state = CLASS_EMITTING;
      node->next = emitted_classes_;
      emitted_classes_ = node;
      return node;
}

static int emitted_struct_cobject_(ivl_type_t type)
{
      struct emitted_struct_cobject_s*cur;
      for (cur = emitted_struct_cobjects_ ; cur ; cur = cur->next) {
	    if (cur->type == type)
		  return 1;
      }
      return 0;
}

static void mark_struct_cobject_emitted_(ivl_type_t type)
{
      struct emitted_struct_cobject_s*node;
      if (!type || emitted_struct_cobject_(type))
	    return;

      node = calloc(1, sizeof(*node));
      node->type = type;
      node->next = emitted_struct_cobjects_;
      emitted_struct_cobjects_ = node;
}

static int is_unpacked_array_property_type(ivl_type_t ptype)
{
      return type_is_fixed_uarray_property_(ptype);
}

static int property_array_kind(ivl_type_t type)
{
      if (is_unpacked_array_property_type(type)) return vpiStaticArray;
      if (ivl_type_base(type) == IVL_VT_DARRAY) return vpiDynamicArray;
      if (ivl_type_base(type) == IVL_VT_QUEUE)
	    return ivl_type_queue_assoc_compat(type) ? vpiAssocArray : vpiQueueArray;
      return 0;
}

static uint64_t draw_member_dimensions(ivl_type_t type, unsigned dimensions,
				       int emit)
{
      uint64_t count = 1;
      for (unsigned dim = 0; dim < dimensions; ++dim) {
	    int left = ivl_type_packed_msb(type, dim);
	    int right = ivl_type_packed_lsb(type, dim);
	    if (emit) fprintf(vvp_out, " [%d:%d]", left, right);
	    count *= (uint64_t)llabs((int64_t)left - right) + 1;
      }
      return count;
}

void draw_class_properties(ivl_scope_t scope)
{
      for (unsigned i = 0; i < ivl_scope_class_properties(scope); ++i) {
	    ivl_type_t layout;
	    const char*name;
	    int qual;
	    int slot = ivl_scope_class_property(scope, i, &layout, &name, &qual);
	    ivl_type_t type = slot >= 0 ? ivl_type_prop_type(layout, slot) : 0;
	    int array_kind = property_array_kind(type);
	    ivl_type_t element = type;
	    for (int kind = array_kind; kind; kind = property_array_kind(element)) {
		  element = ivl_type_element(element);
	    }

	    unsigned packed_ranges;
	    int shape;
	    int kind = ivl_type_vpi_variable(element, &packed_ranges, &shape);
	    uint64_t size = 0;
	    if (!array_kind) {
		  size = shape ? ivl_type_packed_width(type) : 0;
		  if (!shape && (kind == vpiStructVar || kind == vpiUnionVar))
			size = ivl_type_properties(type);
	    } else if (array_kind == vpiStaticArray) {
		  size = 1;
		  for (ivl_type_t dim = type; is_unpacked_array_property_type(dim);
		       dim = ivl_type_element(dim))
			size *= draw_member_dimensions(dim, ivl_type_packed_dimensions(dim), 0);
	    }

	    fprintf(vvp_out, " .class/member \"%s\" %d %d %d %d %" PRIu64 " %d",
		    vvp_mangle_name(name), array_kind ? vpiArrayVar : kind, qual,
		    element && ivl_type_signed(element), shape, size, array_kind);
	    if (slot >= 0) fprintf(vvp_out, " C%p %d", layout, slot);
	    if (array_kind) {
		  for (ivl_type_t dim = type; dim != element; dim = ivl_type_element(dim)) {
			if (is_unpacked_array_property_type(dim))
			      draw_member_dimensions(dim,
				    ivl_type_packed_dimensions(dim), 1);
			else
			      fputs(" []", vvp_out);
		  }
	    } else {
		  draw_member_dimensions(type, packed_ranges, 1);
	    }
	    fputs(";\n", vvp_out);
      }
}

static void emit_struct_cobject_dependencies_(ivl_type_t ptype);

static unsigned runtime_property_qualifier_(ivl_type_t type, unsigned qual)
{
      if (is_unpacked_array_property_type(type))
	    type = ivl_type_element(type);
      // Class storage encodes both chandle and a 64-bit value as b64.
      // Preserve the distinction for the class unpack layout check.
      if (ivl_type_is_chandle(type)) qual |= 64U;
      // A shortreal property keeps the historical "r" storage code so
      // every existing real reader, writer, copy and VPI view keeps
      // working, and carries its binary32 precision as a qualifier bit
      // instead (IEEE 1800-2017/2023 6.12: shortreal is binary32).
      if (type && ivl_type_is_shortreal(type)) qual |= 128U;
      return qual;
}

static void emit_struct_cobject_definition_(ivl_type_t struct_type)
{
      int idx;
      const char*name;
      const char*directive;

      if (!struct_type || emitted_struct_cobject_(struct_type))
	    return;

      mark_struct_cobject_emitted_(struct_type);

      for (idx = 0 ; idx < ivl_type_properties(struct_type) ; idx += 1) {
	    emit_struct_cobject_dependencies_(ivl_type_prop_type(struct_type, idx));
      }

      name = ivl_type_name(struct_type);
      if (!name)
	    name = "";

      directive = ivl_type_is_tagged_union(struct_type)
	    ? ".class/union/tagged"
	    : ivl_type_is_union(struct_type)
	    ? ".class/union" : ".class/struct";
      fprintf(vvp_out, "C%p  %s \"%s\" [%d]\n",
	      struct_type, directive,
	      name, ivl_type_properties(struct_type));
      for (idx = 0 ; idx < ivl_type_properties(struct_type) ; idx += 1) {
	    ivl_type_t ptype = ivl_type_prop_type(struct_type, idx);
	    int qual = ivl_type_prop_qual(struct_type, idx);
	    const char*rand_prefix = (qual & 16) ? "rc" : (qual & 8) ? "r" : "";
	    char qualifier_prefix[32];
	    snprintf(qualifier_prefix, sizeof qualifier_prefix, "q%x:%s",
		     runtime_property_qualifier_(ptype, (unsigned)qual), rand_prefix);
	    fprintf(vvp_out, " %3d: \"%s\", ", idx, ivl_type_prop_name(struct_type, idx));
	      /* An unpacked struct property has no separate index record, so
		 its outermost associative layer must carry its own index
		 width and signedness in the layout (IEEE 1800-2023 21.2.1.6). */
	    show_prop_type(ptype, qualifier_prefix, 1);
	    note_property_vartype(struct_type, idx);
	    if (is_unpacked_array_property_type(ptype)) {
		  unsigned dim;
		  for (dim = 0 ; dim < ivl_type_packed_dimensions(ptype) ; dim += 1) {
			fprintf(vvp_out, " [%d:%d]",
				ivl_type_packed_msb(ptype,dim),
				ivl_type_packed_lsb(ptype,dim));
		  }
	    }
	    fprintf(vvp_out, "\n");
      }
      fprintf(vvp_out, " ;\n");
}

static void emit_struct_cobject_dependencies_(ivl_type_t ptype)
{
      ivl_type_t base_ptype = ptype;
      if (is_unpacked_array_property_type(ptype))
	    base_ptype = ivl_type_element(ptype);

      if (!base_ptype)
	    return;

      if (ivl_type_base(base_ptype) == IVL_VT_NO_TYPE
	  && ivl_type_properties(base_ptype) > 0) {
	    emit_struct_cobject_definition_(base_ptype);
      }
}

static void emit_class_dependencies_(ivl_type_t classtype)
{
      int idx;

      for (idx = 0 ; idx < (int)ivl_type_interface_count(classtype) ; idx += 1)
	    ensure_class_type_emitted(ivl_type_interface(classtype, idx));

      for (idx = 0 ; idx < ivl_type_properties(classtype) ; idx += 1) {
	    ivl_type_t ptype = ivl_type_prop_type(classtype, idx);
	    if (is_unpacked_array_property_type(ptype))
		  ptype = ivl_type_element(ptype);
	    if (ptype && ivl_type_base(ptype) == IVL_VT_CLASS)
		  ensure_class_type_emitted(ptype);
      }
}

static void show_prop_type_vector(ivl_type_t ptype, const char*rand_prefix)
{
      ivl_variable_type_t data_type = ivl_type_base(ptype);
      unsigned packed_width = ivl_type_packed_width(ptype);
      if (packed_width == 0)
	    packed_width = 1;

      const char*signed_flag = ivl_type_signed(ptype)? "s" : "";
      char code = data_type==IVL_VT_BOOL? 'b' : 'L';

      if (packed_width == 1) {
	    fprintf(vvp_out, "\"%s%s%c1\"", rand_prefix, signed_flag, code);

      } else {
	    fprintf(vvp_out, "\"%s%s%c%d\"", rand_prefix, signed_flag, code,
		    packed_width);
      }
}

/* Keep an enum property's finite declaration domain alongside its ordinary
 * packed-vector storage code. The vvp reader strips e{...}: before selecting
 * the storage implementation, while randomize() uses the retained values so
 * a sparse enum never receives an unnamed encoding. ivl_enum_bits is LSB
 * first, matching vvp_vector4_t bit indexes directly. */
/* Emit the e{LSB-first-values=names}: literal set of an enum. */
static void show_enum_domain_(ivl_enumtype_t enumtype)
{
      unsigned idx;
      unsigned emitted = 0;

      fputs("e{", vvp_out);
      for (idx = 0 ; idx < ivl_enum_names(enumtype) ; idx += 1) {
	    const char*bits = ivl_enum_bits(enumtype, idx);
	    if (!bits)
		  continue;
	    if (emitted)
		  fputc(',', vvp_out);
	    fputs(bits, vvp_out);
	    fprintf(vvp_out, "=%s", ivl_enum_name(enumtype, idx));
	    emitted += 1;
      }
      fputs("}:", vvp_out);
}

static void show_prop_type_enum(ivl_enumtype_t enumtype,
				const char*rand_prefix)
{
      const char*rp = rand_prefix ? rand_prefix : "";
      const char*signed_flag = ivl_enum_signed(enumtype) ? "s" : "";
      char code = ivl_enum_type(enumtype) == IVL_VT_BOOL ? 'b' : 'L';

      fprintf(vvp_out, "\"%s", rp);
      show_enum_domain_(enumtype);
      fprintf(vvp_out, "%s%c%u\"", signed_flag, code,
	      ivl_enum_width(enumtype));
}

/* The enumeration of a container's leaves: its elements, or the elements
   of its elements when it is a container of dynamic arrays or queues. */
static ivl_enumtype_t container_leaf_enum_(ivl_type_t type)
{
      ivl_type_t element = ivl_type_element(type);
      ivl_enumtype_t element_enum = element ? ivl_type_enum(element) : 0;
      if (!element_enum && element && ivl_type_element(element))
	    element_enum = ivl_type_enum(ivl_type_element(element));
      return element_enum;
}

static void show_queue_type_(const char*rand_prefix,
			     const char*code, ivl_type_t type,
			     int class_property)
{
      ivl_enumtype_t element_enum = container_leaf_enum_(type);
      fprintf(vvp_out, "\"%s", rand_prefix ? rand_prefix : "");
	/* A container of enums keeps its leaves' literal set so that
	 * randomize() chooses only declared values (IEEE 1800-2017 18.4). */
      if (element_enum)
	    show_enum_domain_(element_enum);
      fputs(code, vvp_out);
      if (code[0] == 'D' || code[0] == 'Q') {
	    ivl_type_t elem = ivl_type_element(type);
	    ivl_variable_type_t base = elem ? ivl_type_base(elem) : IVL_VT_NO_TYPE;
	    if (elem && !type_is_fixed_uarray_property_(elem)
		&& !ivl_type_is_chandle(elem)
		&& (base == IVL_VT_BOOL || base == IVL_VT_LOGIC)) {
		  /* The storage code alone lacks the declared state domain
		   * (and, for queues, the width) of the element. */
		  fprintf(vvp_out, "~%c%u", base == IVL_VT_BOOL ? 'b' : 'v',
			  ivl_type_packed_width(elem));
	    }
      }
      if (code[0] == 'M' && packed_struct_container_leaf_(type))
	    emit_assoc_index_type_(type);
      emit_container_layout_suffix_(type, class_property);
      fputc('"', vvp_out);
}

static void show_prop_type_queue(ivl_type_t ptype, const char*rand_prefix,
				 int class_property)
{
      ivl_type_t element_type = ivl_type_element(ptype);
      int assoc_compat = ivl_type_queue_assoc_compat(ptype);
      const char*rp = rand_prefix ? rand_prefix : "";

      if (!element_type) {
	    show_queue_type_(rp, assoc_compat ? "Mo" : "Qo", ptype, class_property);
	    return;
      }

      if (type_is_fixed_uarray_property_(element_type)) {
	    show_queue_type_(rp, assoc_compat ? "Mo" : "Qo", ptype, class_property);
	    return;
      }

      switch (ivl_type_base(element_type)) {
	  case IVL_VT_REAL:
	    if (ivl_type_is_shortreal(element_type))
	      show_queue_type_(rp, assoc_compat ? "Mf" : "Qf", ptype, class_property);
	    else
	      show_queue_type_(rp, assoc_compat ? "Mr" : "Qr", ptype, class_property);
	    break;
	  case IVL_VT_STRING:
	    show_queue_type_(rp, assoc_compat ? "MS" : "QS", ptype, class_property);
	    break;
	  case IVL_VT_BOOL:
	  case IVL_VT_LOGIC:
	    if (assoc_compat) {
		  char code[32];
		  snprintf(code, sizeof code, "Mv%u",
			   ivl_type_packed_width(element_type));
		  show_queue_type_(rp, code, ptype, class_property);
	    } else {
		  show_queue_type_(rp, "Qv", ptype, 0);
	    }
	    break;
	  case IVL_VT_CLASS:
	  case IVL_VT_DARRAY:
	  case IVL_VT_QUEUE:
	  case IVL_VT_NO_TYPE:
	  case IVL_VT_VOID:
	    show_queue_type_(rp, assoc_compat ? "Mo" : "Qo", ptype, class_property);
	    break;
	  default:
	    show_queue_type_(rp, assoc_compat ? "Mo" : "Qo", ptype, class_property);
	    break;
      }
}

/*
 * Keep dynamic-array declarations distinct from generic object handles in
 * the .class metadata. Both use object storage at runtime, but VPI needs the
 * declaration kind even while the dynamic array is null or empty.
 *
 * D{r,S,o,v<width>,sv<width>} mirrors the queue/associative-array element
 * tags while retaining integral width and signedness.
 */
static void show_prop_type_darray(ivl_type_t ptype, const char*rand_prefix)
{
      ivl_type_t element_type = ivl_type_element(ptype);
      const char*rp = rand_prefix ? rand_prefix : "";
      const char*code = "Do";

      if (!element_type) {
	    /* Keep the generic object element code. */
      } else switch (ivl_type_base(element_type)) {
	  case IVL_VT_REAL:
	    code = ivl_type_is_shortreal(element_type) ? "Df" : "Dr";
	    break;
	  case IVL_VT_STRING:
	    code = "DS";
	    break;
	  case IVL_VT_BOOL:
	  case IVL_VT_LOGIC: {
	    char dynamic_code[48];
	    snprintf(dynamic_code, sizeof dynamic_code, "D%sv%u",
		     ivl_type_signed(element_type) ? "s" : "",
		     ivl_type_packed_width(element_type));
	    show_queue_type_(rp, dynamic_code, ptype, 0);
	    return;
	  }
	  default:
	    break;
      }
	/* A dynamic array of dynamic arrays or queues of enums keeps the
	   leaves' literal set too (18.4). */
      if (container_leaf_enum_(ptype)) {
	    show_queue_type_(rp, code, ptype, 0);
	    return;
      }
      fprintf(vvp_out, "\"%s%s", rp, code);
      emit_container_layout_suffix_(ptype, 0);
      fputc('"', vvp_out);
}

static void show_prop_type(ivl_type_t ptype, const char*rand_prefix,
			   int class_property)
{
      ivl_type_t base_ptype = ptype;
      if (is_unpacked_array_property_type(ptype)) {
	    base_ptype = ivl_type_element(ptype);
      }

      ivl_enumtype_t enumtype = ivl_type_enum(base_ptype);
      if (enumtype) {
	    show_prop_type_enum(enumtype, rand_prefix);
	    return;
      }

      ivl_variable_type_t data_type = ivl_type_base(base_ptype);
      unsigned packed_dimensions = ivl_type_packed_dimensions(base_ptype);

      switch (data_type) {
	  case IVL_VT_VOID:
	    fprintf(vvp_out, "\"%sV\"", rand_prefix ? rand_prefix : "");
	    break;
	  case IVL_VT_NO_TYPE:
	      /* An unpacked-struct property must retain its rand/randc
	       * qualifier in the runtime metadata just like every other
	       * property kind below -- omitting it here silently dropped
	       * `rand`/`randc` on unpacked-struct properties entirely
	       * (class_type::property_is_rand() would always read false),
	       * which is why %randomize never touched them (IEEE 1800-2017
	       * 18.4). */
	    if (base_ptype && ivl_type_properties(base_ptype) > 0)
		  fprintf(vvp_out, "\"%soc:C%p\"", rand_prefix ? rand_prefix : "", base_ptype);
	    else
		  fprintf(vvp_out, "\"%so\"", rand_prefix ? rand_prefix : "");
	    break;
	  case IVL_VT_REAL:
	    fprintf(vvp_out, "\"%sr\"", rand_prefix ? rand_prefix : "");
	    break;
	  case IVL_VT_STRING:
	    fprintf(vvp_out, "\"%sS\"", rand_prefix ? rand_prefix : "");
	    break;
	  case IVL_VT_QUEUE:
	    show_prop_type_queue(base_ptype, rand_prefix, class_property);
	    break;
	  case IVL_VT_BOOL:
	  case IVL_VT_LOGIC:
	    show_prop_type_vector(base_ptype, rand_prefix);
	    break;
	  case IVL_VT_DARRAY:
	    show_prop_type_darray(base_ptype, rand_prefix);
	    break;
	  case IVL_VT_CLASS: {
	      /* A rand class-handle property must retain its qualifier in
	       * the runtime metadata, just like containers and vectors. Keep
	       * its declared class too, so a base-typed VPI view does not
	       * expose a derived hidden member from the live object. A virtual
	       * interface also carries its resolved interface name and modport
	       * so a concrete class typespec can describe the declaration before
	       * any object exists (IEEE 1800-2017/2023 37.30, 37.32). */
	    char vif_metadata[1024];
	    vif_metadata[0] = 0;
	    if (ivl_type_is_interface(base_ptype)) {
		  const char*defname = ivl_type_interface_defname(base_ptype);
		  const char*modport = ivl_type_interface_modport(base_ptype);
		  /* The interface class of a class property can lack the
		   * elaborated definition identity; its declared name is still the
		   * interface type name. */
		  if (!defname || !*defname) defname = ivl_type_name(base_ptype);
		  if (defname && *defname)
			snprintf(vif_metadata, sizeof vif_metadata, "vif:%s|%s|",
				  defname, modport ? modport : "");
		  else
			snprintf(vif_metadata, sizeof vif_metadata, "vif:");
	    }
	    fprintf(vvp_out, "\"%s%soh:C%p\"", rand_prefix ? rand_prefix : "",
		    vif_metadata, base_ptype);
	    if (packed_dimensions > 0) {
		  unsigned idx;
		  fprintf(vvp_out, " ");
		  for (idx = 0 ; idx < packed_dimensions ; idx += 1) {
			fprintf(vvp_out, "[%d:%d]",
				ivl_type_packed_msb(ptype,idx),
				ivl_type_packed_lsb(ptype,idx));
		  }
	    }
	    break;
	  }
	  default:
	    fprintf(stderr, "ERROR: Unknown property type: %d\n", data_type);
	    fprintf(stderr, "  Type name: %s\n",
		    base_ptype ? ivl_type_name(base_ptype) : "<null>");
	    fprintf(vvp_out, "\"<ERROR-no-type>\"");
	    assert(0);
	    break;
      }
}

void draw_class_in_scope(ivl_type_t classtype)
{
      int idx;
      struct emitted_class_s*emitted_class = 0;
      const char*dispatch_prefix = ivl_type_method_prefix(classtype);
      ivl_type_t super_type = ivl_type_super(classtype);
      const char*super_dispatch_prefix = ivl_type_method_prefix(super_type);

      if (classtype && ivl_type_base(classtype) == IVL_VT_NO_TYPE) {
	    if (emitted_struct_cobject_(classtype))
		  return;
	    mark_struct_cobject_emitted_(classtype);
      }

      if (classtype && ivl_type_base(classtype) == IVL_VT_CLASS) {
	    emitted_class = find_emitted_class_(classtype);
	    if (emitted_class)
		  return;
	    emitted_class = mark_class_emitting_(classtype);
	    emit_class_dependencies_(classtype);
      }

      for (idx = 0 ; idx < ivl_type_properties(classtype) ; idx += 1) {
	    emit_struct_cobject_dependencies_(ivl_type_prop_type(classtype, idx));
      }

      if (classtype && ivl_type_base(classtype) == IVL_VT_NO_TYPE) {
	      /* A synthetic struct cobject: the /struct marker drives the
	         runtime element-copy policy (structs copy by value inside
	         containers; real class handles stay shared). Struct types
	         reached as property dependencies get the marker from
	         emit_struct_cobject_definition_; this is the same form for
	         struct types emitted by the scope walk. */
	    const char*name = ivl_type_name(classtype);
	    const char*directive = ivl_type_is_tagged_union(classtype)
		  ? ".class/union/tagged"
		  : ivl_type_is_union(classtype)
		  ? ".class/union" : ".class/struct";
	    fprintf(vvp_out, "C%p  %s \"%s\" [%d]\n",
		    classtype, directive, name ? name : "",
		    ivl_type_properties(classtype));
      } else if (dispatch_prefix && *dispatch_prefix
          && super_dispatch_prefix && *super_dispatch_prefix) {
	    fprintf(vvp_out, "C%p  .class \"%s\" \"%s\" \"%s\" [%d]\n",
		    classtype, ivl_type_name(classtype), dispatch_prefix,
		    super_dispatch_prefix, ivl_type_properties(classtype));
      } else if (dispatch_prefix && *dispatch_prefix) {
	    fprintf(vvp_out, "C%p  .class \"%s\" \"%s\" [%d]\n",
		    classtype, ivl_type_name(classtype), dispatch_prefix,
		    ivl_type_properties(classtype));
      } else {
	    fprintf(vvp_out, "C%p  .class \"%s\" [%d]\n",
		    classtype, ivl_type_name(classtype), ivl_type_properties(classtype));
      }

      for (idx = 0 ; idx < ivl_type_properties(classtype) ; idx += 1) {
	    ivl_type_t ptype = ivl_type_prop_type(classtype,idx);
	    int qual = ivl_type_prop_qual(classtype, idx);
	    const char*rand_prefix = (qual & 16) ? "rc" : (qual & 8) ? "r" : "";
	    char qualifier_prefix[32];
	    snprintf(qualifier_prefix, sizeof qualifier_prefix, "q%x:%s",
		     runtime_property_qualifier_(ptype, (unsigned)qual), rand_prefix);
	    fprintf(vvp_out, " %3d: \"%s\", ", idx, ivl_type_prop_name(classtype,idx));
	      /* Every property record spells out its own container layout:
		 an unpacked struct has no separate index record, so its
		 outermost associative layer must carry the index type too. */
	    show_prop_type(ptype, qualifier_prefix, 1);
	    note_property_vartype(classtype, idx);
	    /* Keep the complete source qualifier in the runtime class
	       definition. The q<hex>: prefix wraps the historical type string,
	       whose rand/randc prefix remains for backwards compatibility. This
	       avoids changing the .class grammar while carrying static, access,
	       and const bits to the runtime. */
	    if (is_unpacked_array_property_type(ptype)) {
		  unsigned dim;
		  for (dim = 0 ; dim < ivl_type_packed_dimensions(ptype) ; dim += 1) {
			fprintf(vvp_out, " [%d:%d]",
				ivl_type_packed_msb(ptype,dim),
				ivl_type_packed_lsb(ptype,dim));
		  }
	    }
	    fprintf(vvp_out, "\n");

	      /* A static property is backed by the signal in its declaring
	         class scope. Export that exact absolute-pid binding; inherited
	         and hidden properties must never be recovered by name in the
	         derived class. Scalar variables use their word label, while a
	         fixed unpacked array is addressed by its .array label. */
	    if (qual & 1) {
		  ivl_signal_t storage = ivl_type_prop_signal(classtype, idx);
		  assert(storage);
		  fprintf(vvp_out, " .static_prop %d v%p%s\n", idx, storage,
			  ivl_signal_dimensions(storage) ? "" : "_0");
	    }
      }

      for (idx = 0 ; idx < (int)ivl_type_interface_count(classtype) ; idx += 1) {
	    ivl_type_t interface_type = ivl_type_interface(classtype, idx);
	    const char*interface_prefix = ivl_type_method_prefix(interface_type);
	    assert(interface_prefix && *interface_prefix);
	    fprintf(vvp_out, " .implements \"%s\"\n", interface_prefix);
      }

      {
	    int nc = ivl_type_constraints(classtype);
	    for (idx = 0 ; idx < nc ; idx += 1) {
		  fprintf(vvp_out, " .constraint \"%s\" \"%s\" %d\n",
			  ivl_type_constraint_name(classtype, idx),
			  ivl_type_constraint_ir(classtype, idx),
			  ivl_type_constraint_static(classtype, idx));
	    }
      }

      {
	    int nc = ivl_type_constraint_state_calls(classtype);
	    for (idx = 0; idx < nc; ++idx) {
		  const char*scope_name =
			ivl_type_constraint_state_call_scope_name(classtype, idx);
		  const char*dot = strrchr(scope_name, '.');
		  fprintf(vvp_out, " .constraint_call %d \"%s\" \"%s\" %u %u\n",
			ivl_type_constraint_state_call_constraint(classtype, idx),
			vvp_mangle_id(scope_name), dot ? dot + 1 : scope_name,
			ivl_type_constraint_state_call_width(classtype, idx),
			ivl_type_constraint_state_call_virtual(classtype, idx));
                  unsigned ndeps = ivl_type_constraint_state_call_deps(classtype, idx);
                  for (unsigned dep = 0; dep < ndeps; ++dep) {
		 fprintf(vvp_out, " .constraint_dep %u %u %u\n",
		       ivl_type_constraint_state_call_dep_kind(classtype, idx, dep),
		       ivl_type_constraint_state_call_dep(classtype, idx, dep),
		       ivl_type_constraint_state_call_dep_leaf(classtype, idx, dep));
                  }
	    }
      }

      {
	    int nr = ivl_type_covgrp_wide_ranges(classtype);
	    for (idx = 0 ; idx < nr ; idx += 1) {
		  unsigned width = ivl_type_covgrp_wide_range_width(classtype, idx);
		  fprintf(vvp_out, " .covgrp_wide_range %u %u", idx, width);
		  for (unsigned word = 0 ; word < 4 ; word += 1)
			fprintf(vvp_out, " %" PRIu64,
				ivl_type_covgrp_wide_range_low(classtype, idx, word));
		  for (unsigned word = 0 ; word < 4 ; word += 1)
			fprintf(vvp_out, " %" PRIu64,
				ivl_type_covgrp_wide_range_high(classtype, idx, word));
		  fprintf(vvp_out, "\n");
	    }
      }

      {
	      /* Full record form. The trailing transition/guard fields keep
		 old VVP streams readable while carrying compact repetition state.
		 (vvp also still parses the older 4/5-operand forms.) */
	    int nb = ivl_type_covgrp_bins(classtype);
	    for (idx = 0 ; idx < nb ; idx += 1) {
		  fprintf(vvp_out, " .covgrp_bin %u %u %" PRIu64 " %" PRIu64
			  " %u %u %u %u %" PRIu64 " %" PRIu64
			  " %u %u %u %" PRIu64 " %u\n",
			  ivl_type_covgrp_bin_cp(classtype, idx),
			  ivl_type_covgrp_bin_prop(classtype, idx),
			  ivl_type_covgrp_bin_lo(classtype, idx),
			  ivl_type_covgrp_bin_hi(classtype, idx),
			  ivl_type_covgrp_bin_kind(classtype, idx),
			  ivl_type_covgrp_bin_tuple(classtype, idx),
			  ivl_type_covgrp_bin_item(classtype, idx),
			  ivl_type_covgrp_bin_trans_repeat(classtype, idx),
			  ivl_type_covgrp_bin_trans_min(classtype, idx),
			  ivl_type_covgrp_bin_trans_max(classtype, idx),
			  ivl_type_covgrp_bin_trans_alt(classtype, idx),
			  ivl_type_covgrp_bin_trans_alt_count(classtype, idx),
			  ivl_type_covgrp_bin_trans_family(classtype, idx),
			  ivl_type_covgrp_bin_trans_base(classtype, idx),
			  ivl_type_covgrp_bin_guard(classtype, idx));
	    }
	    int nd = ivl_type_covgrp_dyn_bins(classtype);
	    for (idx = 0 ; idx < nd ; idx += 1) {
		  unsigned kind = ivl_type_covgrp_dyn_bin_kind(classtype, idx);
		  if ((kind & 7) == 4) {
			fprintf(vvp_out,
			  " .covgrp_dyn_trans %u %u %u %u %" PRIu64
			  " \"%s\" \"%s\" \"%s\" \"%c%u\" %u %u %u %u"
			  " %" PRIu64 " %" PRIu64 "\n",
			  ivl_type_covgrp_dyn_bin_cp(classtype, idx),
			  ivl_type_covgrp_dyn_bin_item(classtype, idx), kind,
			  ivl_type_covgrp_dyn_bin_family(classtype, idx),
			  ivl_type_covgrp_dyn_bin_array_size(classtype, idx),
			  ivl_type_covgrp_dyn_bin_name(classtype, idx),
			  ivl_type_covgrp_dyn_bin_lo_ir(classtype, idx),
			  ivl_type_covgrp_dyn_bin_hi_ir(classtype, idx),
			  ivl_type_covgrp_dyn_bin_value_signed(classtype, idx) ? 's' : 'u',
			  ivl_type_covgrp_dyn_bin_value_width(classtype, idx),
			  ivl_type_covgrp_dyn_bin_guard(classtype, idx),
			  ivl_type_covgrp_dyn_bin_trans_seq(classtype, idx),
			  ivl_type_covgrp_dyn_bin_trans_term(classtype, idx),
			  ivl_type_covgrp_dyn_bin_trans_repeat(classtype, idx),
			  ivl_type_covgrp_dyn_bin_trans_min(classtype, idx),
			  ivl_type_covgrp_dyn_bin_trans_max(classtype, idx));
		  } else {
			fprintf(vvp_out,
			  " .covgrp_dyn_bin %u %u %u %u %" PRIu64
			  " \"%s\" \"%s\" \"%s\" \"%c%u\" %u\n",
			  ivl_type_covgrp_dyn_bin_cp(classtype, idx),
			  ivl_type_covgrp_dyn_bin_item(classtype, idx), kind,
			  ivl_type_covgrp_dyn_bin_family(classtype, idx),
			  ivl_type_covgrp_dyn_bin_array_size(classtype, idx),
			  ivl_type_covgrp_dyn_bin_name(classtype, idx),
			  ivl_type_covgrp_dyn_bin_lo_ir(classtype, idx),
			  ivl_type_covgrp_dyn_bin_hi_ir(classtype, idx),
			  ivl_type_covgrp_dyn_bin_value_signed(classtype, idx) ? 's' : 'u',
			  ivl_type_covgrp_dyn_bin_value_width(classtype, idx),
			  ivl_type_covgrp_dyn_bin_guard(classtype, idx));
		  }
	    }
    int nx = ivl_type_covgrp_crosses(classtype);
	    for (idx = 0 ; idx < nx ; idx += 1) {
		  fprintf(vvp_out, " .covgrp_cross %u %u %u %u\n",
			  ivl_type_covgrp_cross_family(classtype, idx),
			  ivl_type_covgrp_cross_item(classtype, idx),
			  ivl_type_covgrp_cross_n_dims(classtype, idx),
			  ivl_type_covgrp_cross_retain_auto(classtype, idx));
	    }
	    int nt = ivl_type_covgrp_cross_terms(classtype);
	    for (idx = 0 ; idx < nt ; idx += 1) {
		  fprintf(vvp_out, " .covgrp_cross_term %u %u %u %u %u %u\n",
			  ivl_type_covgrp_cross_term_family(classtype, idx),
			  ivl_type_covgrp_cross_term_dim(classtype, idx),
			  ivl_type_covgrp_cross_term_index(classtype, idx),
			  ivl_type_covgrp_cross_term_kind(classtype, idx),
			  ivl_type_covgrp_cross_term_source_id(classtype, idx),
			  ivl_type_covgrp_cross_term_source_aux(classtype, idx));
	    }
	    int nxb = ivl_type_covgrp_cross_bins(classtype);
	    for (idx = 0 ; idx < nxb ; idx += 1) {
		  fprintf(vvp_out, " .covgrp_cross_bin %u %u %u %u \"%s\" \"%s\"\n",
			  ivl_type_covgrp_cross_bin_family(classtype, idx),
			  ivl_type_covgrp_cross_bin_kind(classtype, idx),
			  ivl_type_covgrp_cross_bin_target(classtype, idx),
			  ivl_type_covgrp_cross_bin_guard(classtype, idx),
			  vvp_mangle_name(
				ivl_type_covgrp_cross_bin_name(classtype, idx)),
			  ivl_type_covgrp_cross_bin_select_ir(classtype, idx));
	    }
      /* Additive tagged record; no ambiguity with class property rows. */
      if (ivl_type_covgrp_weight_prop(classtype) >= 0) {
      fprintf(vvp_out, " .covgrp_options %u %u %d %u %d\n",
            ivl_type_covgrp_merge_instances(classtype),
            ivl_type_covgrp_weight(classtype),
            ivl_type_covgrp_weight_prop(classtype) + 1,
            ivl_type_covgrp_get_inst_coverage(classtype),
            ivl_type_covgrp_get_inst_coverage_prop(classtype) + 1);
      }
      if (ivl_type_covgrp_per_instance_prop(classtype) >= 0) {
      fprintf(vvp_out, " .covgrp_per_instance %u %d\n",
            ivl_type_covgrp_per_instance(classtype),
            ivl_type_covgrp_per_instance_prop(classtype) + 1);
      }
      if (ivl_type_covgrp_goal_prop(classtype) >= 0
	  || ivl_type_covgrp_comment_prop(classtype) >= 0
	  || ivl_type_covgrp_name_prop(classtype) >= 0)
	    fprintf(vvp_out, " .covgrp_option_values %d %u %d %d \"%s\" \"%s\"\n",
		  ivl_type_covgrp_goal_prop(classtype) + 1,
		  ivl_type_covgrp_goal(classtype),
		  ivl_type_covgrp_comment_prop(classtype) + 1,
		  ivl_type_covgrp_name_prop(classtype) + 1,
		  vvp_mangle_name(covgrp_comment_metadata(
			ivl_type_covgrp_type_comment(classtype),
			ivl_type_covgrp_comment(classtype))),
		  vvp_mangle_name(ivl_type_covgrp_name(classtype)));
      fprintf(vvp_out, " .covgrp_type_weight %u\n",
            ivl_type_covgrp_type_weight(classtype));
	    int ni = ivl_type_covgrp_items(classtype);
	    for (idx = 0 ; idx < ni ; idx += 1) {
		    /* M12-7: the strings carry the coverpoint/cross label and
		       declaration-time weight IR. */
		  fprintf(vvp_out,
			  " .covgrp_item %u %u %u \"%s\" \"%s\" %d\n",
			  ivl_type_covgrp_item_at_least(classtype, idx),
			  ivl_type_covgrp_item_weight(classtype, idx),
			  ivl_type_covgrp_item_is_cross(classtype, idx),
			  ivl_type_covgrp_item_name(classtype, idx),
			  ivl_type_covgrp_item_weight_ir(classtype, idx),
			  ivl_type_covgrp_item_guardsrc(classtype, idx) + 1);
                  fprintf(vvp_out, " .covgrp_item_type_weight %u %u\n", idx,
                          ivl_type_covgrp_item_type_weight(classtype, idx));
	    int type_weight_prop =
		  ivl_type_covgrp_item_type_weight_prop(classtype, idx);
	    if (type_weight_prop >= 0)
		  fprintf(vvp_out, " .covgrp_item_type_weight_prop %u %d\n",
			  idx, type_weight_prop + 1);
		    /* Keep mutable option-property metadata in a separate tagged
		       record. Appending bare numbers to .covgrp_item is ambiguous
		       with the numeric line that begins the next class property. */
		  fprintf(vvp_out, " .covgrp_item_options %u %d %d\n", idx,
			  ivl_type_covgrp_item_at_least_prop(classtype, idx) + 1,
			  ivl_type_covgrp_item_weight_prop(classtype, idx) + 1);
	    const char*at_least_ir = ivl_type_covgrp_item_at_least_ir(classtype, idx);
	    const char*auto_bin_max_ir = ivl_type_covgrp_item_auto_bin_max_ir(classtype, idx);
	    int auto_bin_max_prop = ivl_type_covgrp_item_auto_bin_max_prop(classtype, idx);
	    if (auto_bin_max_prop >= 0 || (at_least_ir && at_least_ir[0])
		|| (auto_bin_max_ir && auto_bin_max_ir[0]))
		  fprintf(vvp_out,
			  " .covgrp_item_option_irs %u %d \"%s\" \"%s\"\n",
			  idx, auto_bin_max_prop + 1,
			  at_least_ir, auto_bin_max_ir);
          fprintf(vvp_out,
                  " .covgrp_item_option_values %u %d %u %d %u \"%s\"\n", idx,
                  ivl_type_covgrp_item_goal_prop(classtype, idx) + 1,
                  ivl_type_covgrp_item_goal(classtype, idx),
                  ivl_type_covgrp_item_comment_prop(classtype, idx) + 1,
                  ivl_type_covgrp_item_cross_num_print_missing(classtype, idx),
                  vvp_mangle_name(
                        covgrp_comment_metadata(
			      ivl_type_covgrp_item_type_comment(classtype, idx),
			      ivl_type_covgrp_item_comment(classtype, idx))));
	  fprintf(vvp_out, " .covgrp_item_guard %u %u\n", idx,
		  ivl_type_covgrp_item_has_guard(classtype, idx));
	    }
	      /* M11-3: event-driven sampling metadata — the hidden
		 parent-handle property plus per-coverpoint parent
		 source/guard property indexes. */
	      /* Property indexes are emitted biased by +1 (0 = none)
		 because the vvp lexer only accepts unsigned numbers. */
	    int pprop = ivl_type_covgrp_parent_prop(classtype);
	    if (pprop >= 0) {
		  fprintf(vvp_out, " .covgrp_parent %d\n", pprop);
		  int eprop = ivl_type_covgrp_event_prop(classtype);
		  if (eprop >= 0)
			fprintf(vvp_out, " .covgrp_event %d %d\n", eprop + 1,
				ivl_type_covgrp_event_edge(classtype));
		  int ncp = ivl_type_covgrp_ncoverpoints(classtype);
		  for (idx = 0 ; idx < ncp ; idx += 1) {
			fprintf(vvp_out, " .covgrp_src %d %d\n",
				ivl_type_covgrp_srcprop(classtype, idx) + 1,
				ivl_type_covgrp_guardsrc(classtype, idx) + 1);
		  }
		  for (idx = 0 ; idx < ncp ; idx += 1) {
		  const char*sample_ir = ivl_type_covgrp_sample_ir(classtype, idx);
		  if (sample_ir && *sample_ir)
			fprintf(vvp_out, " .covgrp_src_expr %u \"%s\"\n",
				idx, sample_ir);
		  }
		  int ngitems = ivl_type_covgrp_items(classtype);
		  for (idx = 0 ; idx < ngitems ; idx += 1) {
		  const char*guard_ir = ivl_type_covgrp_sample_ir(classtype,
								ncp + idx);
		  if (guard_ir && *guard_ir)
			fprintf(vvp_out, " .covgrp_src_expr %u \"%s\"\n",
				(unsigned)(ncp + idx), guard_ir);
		  }
		  int ngbin = 0;
		  for (idx = 0 ; idx < nb ; idx += 1) {
		  int gi = ivl_type_covgrp_bin_guard(classtype, idx);
		  if (gi >= ngbin) ngbin = gi + 1;
		  }
		  for (idx = 0 ; idx < nd ; idx += 1) {
		  int gi = ivl_type_covgrp_dyn_bin_guard(classtype, idx);
		  if (gi >= ngbin) ngbin = gi + 1;
		  }
		  for (idx = 0 ; idx < nxb ; idx += 1) {
		  int gi = ivl_type_covgrp_cross_bin_guard(classtype, idx);
		  if (gi >= ngbin) ngbin = gi + 1;
		  }
		  for (idx = 0 ; idx < ngbin ; idx += 1) {
		  const char*guard_ir = ivl_type_covgrp_sample_ir(classtype,
								ncp + ngitems + idx);
		  if (guard_ir && *guard_ir)
			fprintf(vvp_out, " .covgrp_src_expr %u \"%s\"\n",
				(unsigned)(ncp + ngitems + idx), guard_ir);
		  }
	    }
      }

      fprintf(vvp_out, " ;\n");
      if (emitted_class) {
	    emitted_class->state = CLASS_EMITTED;
	    /* Some specializations have only a typespec scope. Link the
	       runtime record only when that record is actually emitted. */
	    ivl_scope_t typespec = ivl_type_class_typespec_scope(classtype);
	    if (typespec)
		  fprintf(vvp_out, "C%p .class/runtime S_%p;\n",
			  classtype, typespec);
      }
}
