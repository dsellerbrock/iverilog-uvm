%option prefix="yy"
%option never-interactive
%option nounput

%{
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

# include  "parse_misc.h"
# include  "compile.h"
# include  "parse.h"
# include  <cstring>
# include  <cassert>
# include  "ivl_alloc.h"

# define YY_NO_INPUT

/*
 * For literal strings, the compiler replaces all non-printable characters
 * with 3 digit octal escapes. But it can include null characters in the
 * string, so we cannot process those escapes yet. For identifiers, the
 * compiler only escapes the " and \ characters. So these are the only
 * escape sequences we need to handle here.
 */
static char*strdup_and_demangle(char const *src)
{
      char*dst = new char [strlen(src)+1];
      char*dup = dst;

      while (*src) {
	    char next_char = *src++;
	    if (next_char == '\\') {
		  switch (*src) {
		      case '\"':
		      case '\\':
			next_char = *src++;
			break;
		      default:
			break;
		  }
	    }
	    *dst++ = next_char;
      }
      *dst = 0;

      return dup;
}

inline uint64_t strtouint64(const char*str, char**endptr, int base)
{
      if (sizeof(unsigned long) >= sizeof(uint64_t))
	    return strtoul(str, endptr, base);
      else
	    return strtoull(str, endptr, base);
}

%}

%%

  /* These are some special header/footer keywords. */
^":ivl_version" { return K_ivl_version; }
^":ivl_systemverilog" { return K_ivl_systemverilog; }
^":ivl_coverage_design" { return K_ivl_coverage_design; }
^":ivl_delay_selection" { return K_ivl_delay_selection; }
^":vpi_module" { return K_vpi_module; }
^":vpi_time_precision" { return K_vpi_time_precision; }
^":export_dpi" { return K_export_dpi; }
^":file_names" { return K_file_names; }


  /* A label is any non-blank text that appears left justified. */
^[.$_a-zA-Z\\][.$_a-zA-Z\\0-9<>/]* {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_LABEL; }

  /* String tokens are parsed here. Return as the token value the
     contents of the string without the enclosing quotes. */
\"([^\"\\]|\\.)*\" {
      yytext[strlen(yytext)-1] = 0;
      yylval.text = strdup_and_demangle(yytext+1);
      assert(yylval.text);
      return T_STRING; }

  /* Binary vector tokens are parsed here. The result of this is a
     string of binary 4-values in the yylval.vect.text string. This is
     preceded by an 's' if the vector is signed. */
[1-9][0-9]*("'b"|"'sb")[01xz]+ {
      yylval.vect.idx = strtoul(yytext, 0, 10);
      yylval.vect.text = static_cast<char*>(malloc(yylval.vect.idx + 2));
      char*dest = yylval.vect.text;

      const char*bits = strchr(yytext, '\'');
      assert(bits);
      bits += 1;

      if (*bits == 's') {
	    *dest++ = 's';
	    bits += 1;
      }

      assert(*bits == 'b');
      bits += 1;
      unsigned pad = 0;
      if (strlen(bits) < yylval.vect.idx)
	    pad = yylval.vect.idx - strlen(bits);

      memset(dest, '0', pad);
      for (unsigned idx = pad ;  idx < yylval.vect.idx ;  idx += 1)
	    dest[idx] = bits[idx-pad];

      dest[yylval.vect.idx] = 0;
      return T_VECTOR; }


  /* These are some keywords that are recognized. */
".abs"          { return K_ARITH_ABS; }
".arith/div"    { return K_ARITH_DIV; }
".arith/div.r"  { return K_ARITH_DIV_R; }
".arith/div.s"  { return K_ARITH_DIV_S; }
".arith/mod"    { return K_ARITH_MOD; }
".arith/mod.r"  { return K_ARITH_MOD_R; }
".arith/mod.s"  { return K_ARITH_MOD_S; }
".arith/mult"   { return K_ARITH_MULT; }
".arith/mult.r" { return K_ARITH_MULT_R; }
".arith/pow"    { return K_ARITH_POW; }
".arith/pow.r"  { return K_ARITH_POW_R; }
".arith/pow.s"  { return K_ARITH_POW_S; }
".arith/pow.s.u" { return K_ARITH_POW_SU; }
".arith/sub"    { return K_ARITH_SUB; }
".arith/sub.r"  { return K_ARITH_SUB_R; }
".arith/sum"    { return K_ARITH_SUM; }
".arith/sum.r"  { return K_ARITH_SUM_R; }
".array"        { return K_ARRAY; }
".attribute"    { return K_ATTRIBUTE; }
".vpi_attribute" { return K_VPI_ATTRIBUTE; }
".array/2s"     { return K_ARRAY_2S; }
".array/2u"     { return K_ARRAY_2U; }
".array/i"      { return K_ARRAY_I; }
".array/obj"    { return K_ARRAY_OBJ; }
".array/vif"    { return K_ARRAY_VIF; }
".array/real"   { return K_ARRAY_R; }
".array/real32" { return K_ARRAY_R32; }
".array/s"      { return K_ARRAY_S; }
".array/str"    { return K_ARRAY_STR; }
".array/port"   { return K_ARRAY_PORT; }
".cast/2"       { return K_CAST_2; }
".cast/int"     { return K_CAST_INT; }
".cast/real"    { return K_CAST_REAL; }
".cast/real.s"  { return K_CAST_REAL_S; }
".cast/real32"  { return K_CAST_REAL32; }
".cast/real32.s" { return K_CAST_REAL32_S; }
".class"        { return K_CLASS; }
".class/defn"   { return K_CLASS_DEFN; }
".class/constraint" { return K_CLASS_CONSTRAINT; }
".class/method" { return K_CLASS_METHOD; }
".class/member" { return K_CLASS_MEMBER; }
".class/typespec" { return K_CLASS_TYPESPEC; }
".class/runtime"  { return K_CLASS_RUNTIME; }
".class/extends"  { return K_CLASS_EXTENDS; }
".class/base"     { return K_CLASS_BASE; }
".class/ctor"     { return K_CLASS_CTOR; }
".class/param"    { return K_CLASS_PARAM; }
".class/union/tagged" { return K_CLASS_UNION_TAGGED; }
".class/union" { return K_CLASS_UNION; }
".class/struct" { return K_CLASS_STRUCT; }
".implements"   { return K_IMPLEMENTS; }
".static_prop"  { return K_STATIC_PROP; }
".vpi_source_location" { return K_vpi_source_location; }
".vpi_charge_strength" { return K_vpi_charge_strength; }
".vpi_net_type" { return K_vpi_net_type; }
".vpi_unpacked_struct_net" { return K_VPI_UNPACKED_STRUCT_NET; }
".vpi_unpacked_struct_member" { return K_VPI_UNPACKED_STRUCT_MEMBER; }
".vpi_interconnect" { return K_vpi_interconnect; }
".vpi_primitive" { return K_vpi_primitive; }
".vpi_primterm" { return K_vpi_primterm; }
".constraint"   { return K_CONSTRAINT_DEF; }
".constraint_call" { return K_CONSTRAINT_CALL; }
".constraint_dep" { return K_CONSTRAINT_DEP; }
".covgrp_bin"   { return K_COVGRP_BIN; }
".covgrp_wide_range" { return K_COVGRP_WIDE_RANGE; }
".covgrp_dyn_bin" { return K_COVGRP_DYN_BIN; }
".covgrp_dyn_trans" { return K_COVGRP_DYN_TRANS; }
".covgrp_cross" { return K_COVGRP_CROSS; }
".covgrp_cross_term" { return K_COVGRP_CROSS_TERM; }
".covgrp_cross_bin" { return K_COVGRP_CROSS_BIN; }
".covgrp_item"  { return K_COVGRP_ITEM; }
".covgrp_options" { return K_COVGRP_OPTIONS; }
".covgrp_option_values" { return K_COVGRP_OPTION_VALUES; }
".covgrp_per_instance" { return K_COVGRP_PER_INSTANCE; }
".covgrp_type_weight" { return K_COVGRP_TYPE_WEIGHT; }
".covgrp_item_type_weight" { return K_COVGRP_ITEM_TYPE_WEIGHT; }
".covgrp_item_type_weight_prop" { return K_COVGRP_ITEM_TYPE_WEIGHT_PROP; }
".covgrp_item_options" { return K_COVGRP_ITEM_OPTIONS; }
".covgrp_item_option_values" { return K_COVGRP_ITEM_OPTION_VALUES; }
".covgrp_item_option_irs" { return K_COVGRP_ITEM_OPTION_IRS; }
".covgrp_item_guard" { return K_COVGRP_ITEM_GUARD; }
".covgrp_parent" { return K_COVGRP_PARENT; }
".covgrp_event" { return K_COVGRP_EVENT; }
".covgrp_src"   { return K_COVGRP_SRC; }
".covgrp_src_expr" { return K_COVGRP_SRC_EXPR; }
".modport"      { return K_MODPORT; }
".nettype_decl" { return K_NETTYPE_DECL; }
".vpi_process"   { return K_VPI_PROCESS; }
".vpi_property_decl" { return K_VPI_PROPERTY_DECL; }
".vpi_property_formal_decl" { return K_VPI_PROPERTY_FORMAL_DECL; }
".vpi_property_formal_type" { return K_VPI_PROPERTY_FORMAL_TYPE; }
".vpi_property_formal_expr" { return K_VPI_PROPERTY_FORMAL_EXPR; }
".vpi_property_formal_event" { return K_VPI_PROPERTY_FORMAL_EVENT; }
".vpi_prop_inst" { return K_VPI_PROP_INST; }
".vpi_clocking_decl" { return K_VPI_CLOCKING_DECL; }
".vpi_clocking_props" { return K_VPI_CLOCKING_PROPS; }
".vpi_clocking_event" { return K_VPI_CLOCKING_EVENT; }
".vpi_clocking_property_decl" { return K_VPI_CLOCKING_PROPERTY_DECL; }
".vpi_clocking_property_formal_expr" { return K_VPI_CLOCKING_PROPERTY_FORMAL_EXPR; }
".vpi_clocking_property_formal_event" { return K_VPI_CLOCKING_PROPERTY_FORMAL_EVENT; }
".vpi_clocking_prop_inst" { return K_VPI_CLOCKING_PROP_INST; }
".vpi_clocking_seq_inst" { return K_VPI_CLOCKING_SEQ_INST; }
".vpi_clocking_io_decl" { return K_VPI_CLOCKING_IO_DECL; }
".typedef" { return K_TYPEDEF; }
".vpi_import" { return K_VPI_IMPORT; }
".vpi_seq_decl" { return K_VPI_SEQ_DECL; }
".vpi_seq_formal_decl" { return K_VPI_SEQ_FORMAL_DECL; }
".vpi_seq_formal_type" { return K_VPI_SEQ_FORMAL_TYPE; }
".vpi_seq_formal_expr" { return K_VPI_SEQ_FORMAL_EXPR; }
".vpi_seq_formal_event" { return K_VPI_SEQ_FORMAL_EVENT; }
".vpi_seq_inst" { return K_VPI_SEQ_INST; }
".cmp/eeq"      { return K_CMP_EEQ; }
".cmp/eqx"      { return K_CMP_EQX; }
".cmp/eqz"      { return K_CMP_EQZ; }
".cmp/eq"       { return K_CMP_EQ; }
".cmp/eq.r"     { return K_CMP_EQ_R; }
".cmp/nee"      { return K_CMP_NEE; }
".cmp/ne"       { return K_CMP_NE; }
".cmp/ne.r"     { return K_CMP_NE_R; }
".cmp/ge"       { return K_CMP_GE; }
".cmp/ge.r"     { return K_CMP_GE_R; }
".cmp/ge.s"     { return K_CMP_GE_S; }
".cmp/gt"       { return K_CMP_GT; }
".cmp/gt.r"     { return K_CMP_GT_R; }
".cmp/gt.s"     { return K_CMP_GT_S; }
".cmp/weq"      { return K_CMP_WEQ; }
".cmp/wne"      { return K_CMP_WNE; }
".concat"       { return K_CONCAT; }
".concat8"      { return K_CONCAT8; }
".delay/w"      { return K_DELAY_WHOLE; }
".delay/v"      { return K_DELAY_VECTOR; }
".delay/e"      { return K_DELAY_EXPR; }
".delay/member" { return K_DELAY_MEMBER; }
".delay"        { return K_DELAY; }
".dff/n"        { return K_DFF_N; }
".dff/n/aclr"   { return K_DFF_N_ACLR; }
".dff/n/aclr/aset" { return K_DFF_N_ACLR_ASET; }
".dff/n/aset"   { return K_DFF_N_ASET; }
".dff/n/aset/aclr" { return K_DFF_N_ASET_ACLR; }
".dff/p"        { return K_DFF_P; }
".dff/p/aclr"   { return K_DFF_P_ACLR; }
".dff/p/aclr/aset" { return K_DFF_P_ACLR_ASET; }
".dff/p/aset"   { return K_DFF_P_ASET; }
".dff/p/aset/aclr" { return K_DFF_P_ASET_ACLR; }
".enum2"        { return K_ENUM2; }
".enum2/s"      { return K_ENUM2_S; }
".enum4"        { return K_ENUM4; }
".enum4/s"      { return K_ENUM4_S; }
".enum_base"    { return K_ENUM_BASE; }
".event"        { return K_EVENT; }
".event/or"     { return K_EVENT_OR; }
".event/order"  { return K_EVENT_ORDER; }
".export"       { return K_EXPORT; }
".extend/s"     { return K_EXTEND_S; }
".sample"       { return K_SAMPLE; }
".reactive"     { return K_REACTIVE; }
".functor"      { return K_FUNCTOR; }
".vifproxy"     { return K_VIF_PROXY; }
".struct/leaf"  { return K_STRUCT_LEAF; }
".eventvalid"   { return K_EVENT_VALID; }
".import"       { return K_IMPORT; }
".island"       { return K_ISLAND; }
".latch"        { return K_LATCH; }
".modpath"      { return K_MODPATH; }
".modpath_conn" { return K_MODPATH_CONN; }
".tchk"         { return K_TCHK; }
".pathexpr"     { return K_PATHEXPR; }
".param/storage" { return K_PARAM_STORAGE; }
".net"          { return K_NET; }
".net/2s"       { return K_NET_2S; }
".net/2u"       { return K_NET_2U; }
".net8"         { return K_NET8; }
".net8/2s"      { return K_NET8_2S; }
".net8/2u"      { return K_NET8_2U; }
".net8/s"       { return K_NET8_S; }
".net/real"     { return K_NET_R; }
".net/s"        { return K_NET_S; }
".param/assign/l"    { return K_PARAM_ASSIGN_L; }
".param/assign/str"  { return K_PARAM_ASSIGN_STR; }
".param/assign/real" { return K_PARAM_ASSIGN_REAL; }
".param/l"      { return K_PARAM_L; }
".param/str"    { return K_PARAM_STR; }
".param/real"   { return K_PARAM_REAL; }
".param/type"   { return K_PARAM_TYPE; }
".part"         { return K_PART; }
".part/event/direct" { return K_PART_EVENT_DIRECT; }
".part/event"   { return K_PART_EVENT; }
".part/force"   { return K_PART_FORCE; }
".part/pv"      { return K_PART_PV; }
".packed_dims"  { return K_PACKED_DIMS; }
".vartype"  { return K_VARTYPE; }
".vartype/packed" { return K_PACKED_VARTYPE; }
".interconnect_vartype" { return K_INTERCONNECT_VARTYPE; }
".vpi_param_vartype" { return K_PARAM_VARTYPE; }
".part/v"       { return K_PART_V; }
".part/v.s"     { return K_PART_V_S; }
".port"         { return K_PORT; }
".port_info/evcd" { return K_PORT_INFO_EVCD; }
".port/evcd"    { return K_ISLAND_PORT_EVCD; }
".evcd/source"  { return K_EVCD_SOURCE; }
".evcd/port"    { return K_EVCD_PORT; }
".port_info"    { return K_PORT_INFO; }
".vpi_inst_array_rank" { return K_VPI_INST_ARRAY_RANK; }
".vpi_inst_array" { return K_VPI_INST_ARRAY; }
".vpi_expr"     { return K_VPI_EXPR; }
".vpi_pla_output" { return K_VPI_PLA_OUTPUT; }
".vpi_pla_input" { return K_VPI_PLA_INPUT; }
".vpi_contassign" { return K_VPI_CONTASSIGN; }
".vpi_alias_stmt" { return K_VPI_ALIAS_STMT; }
".vpi_alias_expr" { return K_VPI_ALIAS_EXPR; }
".vpi_alias_access" { return K_VPI_ALIAS_ACCESS; }
".vpi_alias_source" { return K_VPI_ALIAS_SOURCE; }
".fsm/state"      { return K_FSM_STATE; }
".vpi_param_expr" { return K_VPI_PARAM_EXPR; }
".vpi_defparam" { return K_VPI_DEFPARAM; }
".vpi_port_conn" { return K_VPI_PORT_CONN; }
".vpi_force_conn" { return K_VPI_FORCE_CONN; }
".vpi_force_operand" { return K_VPI_FORCE_OPERAND; }
".reduce/and"   { return K_REDUCE_AND; }
".reduce/or"    { return K_REDUCE_OR; }
".reduce/xor"   { return K_REDUCE_XOR; }
".reduce/nand"  { return K_REDUCE_NAND; }
".reduce/nor"   { return K_REDUCE_NOR; }
".reduce/xnor"  { return K_REDUCE_XNOR; }
".repeat"       { return K_REPEAT; }
".resolv"       { return K_RESOLV; }
".trireg"       { return K_TRIREG; }
".var/mixed"    { return K_VAR_MIXED; }
".rtran"        { return K_RTRAN; }
".rtranif0"     { return K_RTRANIF0; }
".rtranif1"     { return K_RTRANIF1; }
".scope"        { return K_SCOPE; }
".scope/binding" { return K_SCOPE_BINDING; }
".scope/defkey" { return K_SCOPE_DEFKEY; }
".toggle_coverage_unavailable" { return K_TOGGLE_COVERAGE_UNAVAILABLE; }
.iodecl         { return K_IODECL; }
".stmt_node"    { return K_STMT_NODE; }
".stmt_expect"  { return K_STMT_EXPECT; }
".stmt_expect_spec" { return K_STMT_EXPECT_SPEC; }
".stmt_at"      { return K_STMT_AT; }
".stmt_call"    { return K_STMT_CALL; }
".stmt_body"    { return K_STMT_BODY; }
".vpi_stmt_for_scope" { return K_VPI_STMT_FOR_SCOPE; }
".stmt_cov_owner" { return K_STMT_COV_OWNER; }
".stmt_cov_point" { return K_STMT_COV_POINT; }
".stmt_cov_at"    { return K_STMT_COV_AT; }
".vpi_3041_condition" { return K_VPI_3041_CONDITION; }
".vpi_3042_operand" { return K_VPI_3042_OPERAND; }
".vpi_3047_repeat" { return K_VPI_3047_REPEAT; }
".vpi_nba_repeat" { return K_VPI_NBA_REPEAT; }
".sfunc"        { return K_SFUNC; }
".sfunc/e"      { return K_SFUNC_E; }
".shift/l"      { return K_SHIFTL; }
".shift/r"      { return K_SHIFTR; }
".shift/rs"     { return K_SHIFTRS; }
".substitute/v" { return K_SUBSTITUTE_V; }
".substitute"   { return K_SUBSTITUTE; }
".thread"       { return K_THREAD; }
".timescale"    { return K_TIMESCALE; }
".tran"         { return K_TRAN; }
".tran/physical" { return K_TRAN_PHYSICAL; }
".tranif0"      { return K_TRANIF0; }
".tranif1"      { return K_TRANIF1; }
".tranvp"       { return K_TRANVP; }
".user"         { return K_SWITCH_USER; }
".ufunc/real"   { return K_UFUNC_REAL; }
".ufunc/vec4"   { return K_UFUNC_VEC4; }
".ufunc/e"      { return K_UFUNC_E; }
".ufunc/resolv/real" { return K_UFUNC_RESOLV_REAL; }
".ufunc/resolv/vec2" { return K_UFUNC_RESOLV_VEC2; }
".ufunc/resolv/vec4" { return K_UFUNC_RESOLV_VEC4; }
".var"          { return K_VAR; }
".var/time"    { return K_VAR_TIME; }
".var/cobj"     { return K_VAR_COBJECT; }
".var/vif"      { return K_VAR_VIF; }
".var/vif/mp"   { return K_VAR_VIF_MODPORT; }
".var/darray"   { return K_VAR_DARRAY; }
".var/queue"    { return K_VAR_QUEUE; }
".var/real"     { return K_VAR_R; }
".var/real32"   { return K_VAR_R32; }
".var/s"        { return K_VAR_S; }
".var/str"      { return K_VAR_STR; }
".var/i"        { return K_VAR_I; /* integer */ }
".var/2s"       { return K_VAR_2S; /* byte/shortint/int/longint signed */ }
".var/2u"       { return K_VAR_2U; /* byte/shortint/int/longint unsigned */ }
".ref"          { return K_REF; /* subroutine `ref' formal (13.5.2) */ }
".ref/real"     { return K_REF_R; /* ... whose underlying type is real */ }
".ref/str"      { return K_REF_STR; /* ... whose underlying type is string */ }
".ref/2s"       { return K_REF_2S; /* ... whose underlying type is 2-state */ }
".udp"          { return K_UDP; }
".udp/d"        { return K_UDP_DELAY; }
".udp/c"(omb)?  { return K_UDP_C; }
".udp/s"(equ)?  { return K_UDP_S; }
"-debug"        { return K_DEBUG; }

  /* instructions start with a % character. The compiler decides what
     kind of instruction this really is. The few exceptions (that have
     exceptional parameter requirements) are listed first. */

"%vpi_call"   { return K_vpi_call; }
"%vpi_call/w" { return K_vpi_call_w; }
"%vpi_call/observed" { return K_vpi_call_observed; }
"%vpi_call/i" { return K_vpi_call_i; }
"%vpi_func"   { return K_vpi_func; }
"%vpi_func/r" { return K_vpi_func_r; }
"%vpi_func/s" { return K_vpi_func_s; }
"%vpi_func_ref"   { return K_vpi_func_ref; }
"%vpi_func_ref/r" { return K_vpi_func_ref_r; }
"%vpi_func_ref/s" { return K_vpi_func_ref_s; }
"%file_line"  { return K_file_line; }

  /* Handle the specialized variable access functions. */

"&A" { return K_A; }
"&APV" { return K_APV; }
"&CPS" { return K_CPS; }
"&CPV" { return K_CPV; }
"&CPR" { return K_CPR; }
"&PS" { return K_PS; }
"&PC" { return K_PC; }
"&PE" { return K_PE; }
"&PV" { return K_PV; }

"%"[.$_/a-zA-Z0-9]+ {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_INSTR; }

[0-9][0-9]* {
      yylval.numb = strtouint64(yytext, 0, 0);
      return T_NUMBER; }

"0x"[0-9a-fA-F]+ {
      yylval.numb = strtouint64(yytext, 0, 0);
      return T_NUMBER; }

  /* Handle some specialized constant/literals as symbols. */

[Cc]"4<"[01xz]*">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

[Cc]"8<"[01234567xz]*">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

[Cc]"r<m"[a-f0-9]*"g"[a-f0-9]*">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

"S<"[0-9]*",str>" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

"S<"[0-9]*",obj>" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

"S<"[0-9]*",obj,"[^>]+">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

"S<"[0-9]*",vec4,"[us][0-9]+">" |
"S<"[0-9]+",vec4,"[us][0-9]+","[.$_a-zA-Z][.$_a-zA-Z0-9/]*">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

"T<"[0-9]*","[0-9]*","[us]">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

"W<"[0-9]*","[r]">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

  /* CM<signal,member>: the named declared member of an object variable,
     resolved by the VPI label resolver to a class-member handle. */
"CM<"[^,>]*","[.$_a-zA-Z][.$_a-zA-Z0-9_$]*">" {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }

 "/INPUT"  { return K_PORT_INPUT; }
 "/OUTPUT" { return K_PORT_OUTPUT; }
 "/INOUT"  { return K_PORT_INOUT; }
 "/MIXED"  { return K_PORT_MIXED; }
 "/NODIR"  { return K_PORT_NODIR; }

  /* Symbols are pretty much what is left. They are used to refer to
     labels so the rule must match a string that a label would match. */
[.$_a-zA-Z\\]([.$_a-zA-Z\\0-9/]|(\\.))* {
      yylval.text = strdup(yytext);
      assert(yylval.text);
      return T_SYMBOL; }


  /* Accept the common assembler style comments, treat them as white
     space. Of course, also skip white space. The semi-colon is
     special, though, in that it is also a statement terminator. */
";".* { return ';'; }
"#".* { ; }

[ \t\b\r] { ; }

\n { yyline += 1; }

. { return yytext[0]; }

%%

int yywrap(void)
{
      return -1;
}

/*
 * Modern version of flex (>=2.5.9) can clean up the scanner data.
 */
void destroy_lexor()
{
# ifdef FLEX_SCANNER
#   if YY_FLEX_MAJOR_VERSION >= 2 && YY_FLEX_MINOR_VERSION >= 5
#     if YY_FLEX_MINOR_VERSION > 5 || defined(YY_FLEX_SUBMINOR_VERSION) && YY_FLEX_SUBMINOR_VERSION >= 9
    yylex_destroy();
#     endif
#   endif
# endif
}
