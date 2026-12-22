/*
 * Copyright (c) 2010-2011 Stephen Williams (steve@icarus.com)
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
# include  "ivl_alloc.h"
# include  <stdlib.h>
# include  <string.h>
# include  <assert.h>
# include  <inttypes.h>

// HERE: This still needs work! Fall back to <width>'b format for
//       very large constants. We also should pass the file and
//       line number information for the enum type and the MSB and
//       LSB should be used instead of the width.
/*
 * If it fits we always print this as a uint64_t the run time will turn
 * it back into a signed value when needed.
 */
static void draw_enum2_value(ivl_enumtype_t enumtype, unsigned idx)
{
      uint64_t val, mask;
      const char*bits = ivl_enum_bits(enumtype, idx);
      const char*bit;
      unsigned len = strlen(bits);

// HERE: If this doesn't fit then write it as a enum4 and modify the run
//       time to deal with the conversion.
      if (len > sizeof(uint64_t)*8) {
	    fprintf(vvp_out, "%u'b", ivl_enum_width(enumtype));
	    for (bit = bits+len ; bit > bits ; bit -= 1)
		  fputc(bit[-1], vvp_out);
	    return;
      }
      val = 0;
      for (bit = bits, mask = 1 ; *bit != 0 ; bit += 1, mask <<= 1) {
	    if (*bit == '1')
		  val |= mask;
      }

      fprintf(vvp_out, "%" PRIu64, val);
}

static void draw_enum4_value(ivl_enumtype_t enumtype, unsigned idx)
{
      const char*bits = ivl_enum_bits(enumtype, idx);
      const char*bit;

      fprintf(vvp_out, "%u'b", ivl_enum_width(enumtype));

      for (bit = bits+strlen(bits) ; bit > bits ; bit -= 1)
	    fputc(bit[-1], vvp_out);

}

static ivl_enumtype_t*drawn_enums = 0;
static unsigned ndrawn_enums = 0;

int enumeration_is_drawn(ivl_enumtype_t enumtype)
{
      unsigned idx;
      for (idx = 0 ; idx < ndrawn_enums ; idx += 1)
	    if (drawn_enums[idx] == enumtype) return 1;
      return 0;
}

void draw_enumeration_in_scope(ivl_enumtype_t enumtype)
{
      if (enumeration_is_drawn(enumtype)) return;
      unsigned idx;
      unsigned emitted = 0;
      unsigned incomplete = 0;
      unsigned name_count = ivl_enum_names(enumtype);
      const char*dtype = ivl_enum_type(enumtype)==IVL_VT_BOOL? "2" : "4";
      const char*stype = ivl_enum_signed(enumtype) ? "/s" : "";

      fprintf(vvp_out, "enum%p .enum%s%s (%u)\n", enumtype, dtype, stype,
                       ivl_enum_width(enumtype));
      drawn_enums = realloc(drawn_enums, (ndrawn_enums+1) * sizeof(ivl_enumtype_t));
      drawn_enums[ndrawn_enums++] = enumtype;

      for (idx = 0 ; idx < name_count ; idx += 1) {
	    const char*name = ivl_enum_name(enumtype, idx);
	    const char*bits = ivl_enum_bits(enumtype, idx);
	      /* The core deliberately leaves a slot empty when an enum
	       * literal failed to elaborate. A target must not pass that
	       * null metadata to strlen/%s: doing so turns an earlier
	       * recoverable diagnostic into a compiler crash. Omit the
	       * incomplete literal and keep emitting every valid one. */
	    if (!name || !bits) {
		  fprintf(stderr, "vvp.tgt warning: incomplete enumeration "
			  "literal %u omitted from generated code.\n", idx);
		  incomplete += 1;
		  continue;
	    }

	    if (emitted) fputs(",\n", vvp_out);
	    fprintf(vvp_out, "   \"%s\" ", name);

	    switch (ivl_enum_type(enumtype)) {
		case IVL_VT_BOOL:
		  draw_enum2_value(enumtype, idx);
		  break;
		case IVL_VT_LOGIC:
		  draw_enum4_value(enumtype, idx);
		  break;
		default:
		  assert(0);
	    }

	    emitted += 1;
      }

      fprintf(vvp_out, "\n ;\n");
      ivl_type_t base = ivl_enum_base_type(enumtype);
      int base_code = base ? (int)ivl_type_typedef_vpi_type(base) : 0;
      if (!base_code)
	    base_code = ivl_enum_type(enumtype) == IVL_VT_BOOL
		  ? vpiBitVar : vpiReg;
      fprintf(vvp_out, "enum%p .enum_base %d;\n", enumtype, base_code);

	/* An incomplete type is never a successful output. Keep the emitted
	 * program syntactically readable for diagnostics, but make target
	 * generation fail loudly instead of producing an exit-0 image whose
	 * enum reflection is silently wrong. */
      if (incomplete)
	    vvp_errors += 1;
}
