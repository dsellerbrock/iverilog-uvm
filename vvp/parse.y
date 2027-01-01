
%{
/*
 * Copyright (c) 2001-2025 Stephen Williams (steve@icarus.com)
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
# include  "codes.h"
# include  "vpi_priv.h"
# include  "vvp_vpi_callback.h"
# include  "delay.h"
# include  "vvp_island.h"
# include  <list>
# include  <vector>
# include  <cstdio>
# include  <cstdlib>
# include  <cassert>
# include  <climits>
# include  "ivl_alloc.h"
# include  "version_base.h"
# include  <cstring>

using namespace std;

/*
 * These are bits in the lexor.
 */
extern FILE*yyin;

vector <const char*> file_names;

/*
 * Local variables.
 */

/*
 * When parsing a modpath list, this is the processed destination that
 * the source items will attach themselves to.
 */
static struct __vpiModPath*modpath_dst = 0;
  /* The .tchk record whose terms and limits are being parsed. */
static struct __vpiTchk*tchk_cur = 0;
  /* The expression strings of the .pathexpr being parsed. */
static std::vector<char*> pathexpr_strings;
static vpiHandle force_release_statement = 0;

static bool is_force_release_opcode(const char* name)
{
      static const char*const names[] = {
	    "%force/vec4", "%force/vec4/a", "%force/vec4/off",
	    "%force/vec4/off/d", "%force/wr", "%release/net",
	    "%release/net/off", "%release/reg", "%release/reg/a",
	    "%release/reg/off", "%release/wr", "%cassign/vec4",
	    "%cassign/vec4/off", "%cassign/wr", "%deassign",
	    "%deassign/wr", 0
      };
      for (unsigned idx = 0; names[idx]; idx += 1)
	    if (strcmp(name, names[idx]) == 0) return true;
      return false;
}
%}

%union {
      char*text;
      char **table;
      uint64_t numb;
      bool flag;

      comp_operands_t opa;

      struct symb_s  symb;
      struct symbv_s symbv;

      struct numbv_s numbv;
      struct delay_operand_s delay_operand;
      struct delay_expr_operand_s delay_expr_operand;

      struct enum_name_s enum_name;
      std::list<struct enum_name_s>*enum_namev;
      std::vector<std::pair<int,int> >*ranges;
      class_member_ranges*member_ranges;
	std::vector<uint64_t>*numvec;

      struct symb_s vect;

      struct argv_s argv;
      vpiHandle vpi;

      vvp_delay_t*cdelay;

      int      vpi_enum;
};

%token K_A K_APV K_CPS K_CPV K_CPR K_PE K_PS K_PC
%token K_PACKED_VARTYPE
%token K_ARITH_ABS K_ARITH_DIV K_ARITH_DIV_R K_ARITH_DIV_S K_ARITH_MOD
%token K_ARITH_MOD_R K_ARITH_MOD_S
%token K_ARITH_MULT K_ARITH_MULT_R K_ARITH_SUB K_ARITH_SUB_R
%token K_ARITH_SUM K_ARITH_SUM_R K_ARITH_POW K_ARITH_POW_R K_ARITH_POW_S K_ARITH_POW_SU
%token K_ARRAY K_ARRAY_2U K_ARRAY_2S K_ARRAY_I K_ARRAY_OBJ K_ARRAY_VIF K_ARRAY_R K_ARRAY_R32 K_ARRAY_S K_ARRAY_STR K_ARRAY_PORT
%token K_CAST_INT K_CAST_REAL K_CAST_REAL_S K_CAST_REAL32 K_CAST_REAL32_S K_CAST_2
%token K_CLASS K_CLASS_STRUCT K_CLASS_UNION K_CLASS_UNION_TAGGED K_IMPLEMENTS K_STATIC_PROP K_CONSTRAINT_DEF K_CONSTRAINT_CALL K_CONSTRAINT_DEP K_COVGRP_BIN K_COVGRP_WIDE_RANGE K_COVGRP_DYN_BIN K_COVGRP_DYN_TRANS K_COVGRP_CROSS K_COVGRP_CROSS_TERM K_COVGRP_CROSS_BIN K_COVGRP_ITEM K_COVGRP_OPTIONS K_COVGRP_OPTION_VALUES K_COVGRP_PER_INSTANCE K_COVGRP_TYPE_WEIGHT K_COVGRP_ITEM_TYPE_WEIGHT K_COVGRP_ITEM_TYPE_WEIGHT_PROP K_COVGRP_ITEM_OPTIONS K_COVGRP_ITEM_OPTION_VALUES K_COVGRP_ITEM_OPTION_IRS K_COVGRP_ITEM_GUARD K_COVGRP_PARENT K_COVGRP_EVENT K_COVGRP_SRC K_COVGRP_SRC_EXPR K_MODPORT
%token K_CMP_EEQ K_CMP_EQ K_CMP_EQX K_CMP_EQZ K_CMP_WEQ K_CMP_WNE
%token K_CMP_EQ_R K_CMP_NEE K_CMP_NE K_CMP_NE_R
%token K_CMP_GE K_CMP_GE_R K_CMP_GE_S K_CMP_GT K_CMP_GT_R K_CMP_GT_S
%token K_CONCAT K_CONCAT8 K_DEBUG K_DELAY K_DELAY_VECTOR K_DELAY_WHOLE K_DELAY_MEMBER K_DELAY_EXPR
%token K_DFF_N K_DFF_N_ACLR
%token K_DFF_N_ACLR_ASET K_DFF_N_ASET K_DFF_N_ASET_ACLR
%token K_DFF_P K_DFF_P_ACLR K_DFF_P_ACLR_ASET K_DFF_P_ASET K_DFF_P_ASET_ACLR
%token K_ENUM2 K_ENUM2_S K_ENUM4 K_ENUM4_S K_ENUM_BASE K_EVENT K_EVENT_OR K_EVENT_ORDER
%token K_EXPORT K_EXTEND_S K_SAMPLE K_REACTIVE K_FUNCTOR K_IMPORT K_ISLAND K_LATCH K_MODPATH K_TCHK
%token K_PATHEXPR K_PARAM_STORAGE
%token K_MODPATH_CONN
%token K_ATTRIBUTE
%token K_VPI_ATTRIBUTE
%token K_PARAM_TYPE
%token K_PARAM_VARTYPE
%token K_INTERCONNECT_VARTYPE
%token K_VIF_PROXY K_STRUCT_LEAF K_EVENT_VALID
%token K_NET K_NET_S K_NET_R K_NET_2S K_NET_2U
%token K_NET8 K_NET8_2S K_NET8_2U K_NET8_S
%token K_VPI_INST_ARRAY
%token K_VPI_INST_ARRAY_RANK
%token K_PARAM_STR K_PARAM_L K_PARAM_REAL K_PARAM_ASSIGN_STR K_PARAM_ASSIGN_L K_PARAM_ASSIGN_REAL K_PART K_PART_EVENT K_PART_EVENT_DIRECT K_PART_PV K_PACKED_DIMS K_VARTYPE
%token K_PART_FORCE
%token K_VPI_EXPR K_VPI_CONTASSIGN K_VPI_ALIAS_STMT K_VPI_PARAM_EXPR K_VPI_DEFPARAM K_VPI_PORT_CONN
%token K_VPI_ALIAS_EXPR K_VPI_ALIAS_ACCESS K_VPI_ALIAS_SOURCE
%token K_VPI_FORCE_CONN K_VPI_FORCE_OPERAND
%token K_VPI_PLA_OUTPUT
%token K_VPI_PLA_INPUT
%token K_PART_V K_PART_V_S K_PORT K_PORT_INFO K_PORT_INFO_EVCD K_PV K_REDUCE_AND K_REDUCE_OR K_REDUCE_XOR
%token K_ISLAND_PORT_EVCD K_EVCD_SOURCE K_EVCD_PORT
%token K_REDUCE_NAND K_REDUCE_NOR K_REDUCE_XNOR K_REPEAT
%token K_RESOLV K_RTRAN K_RTRANIF0 K_RTRANIF1 K_TRIREG
%token K_SCOPE K_STMT_AT K_STMT_CALL K_STMT_BODY K_STMT_NODE K_STMT_EXPECT K_STMT_EXPECT_SPEC K_STMT_COV_OWNER K_STMT_COV_POINT K_STMT_COV_AT K_SFUNC K_SFUNC_E K_SHIFTL K_SHIFTR K_SHIFTRS
%token K_VPI_STMT_FOR_SCOPE
%token K_SCOPE_BINDING
%token K_SCOPE_DEFKEY
%token K_TOGGLE_COVERAGE_UNAVAILABLE
%token K_VPI_3041_CONDITION
%token K_VPI_3042_OPERAND
%token K_VPI_3047_REPEAT
%token K_VPI_NBA_REPEAT
%token K_CLASS_DEFN K_CLASS_TYPESPEC K_CLASS_RUNTIME
%token K_CLASS_MEMBER
%token K_CLASS_CONSTRAINT K_CLASS_METHOD
%token K_CLASS_EXTENDS K_CLASS_BASE K_CLASS_CTOR K_CLASS_PARAM
%token K_IODECL
%token K_SUBSTITUTE K_SUBSTITUTE_V
%token K_THREAD K_TIMESCALE K_TRAN K_TRAN_PHYSICAL K_TRANIF0 K_TRANIF1 K_TRANVP
%token K_SWITCH_USER
%token K_UFUNC_REAL K_UFUNC_VEC4 K_UFUNC_E
%token K_UFUNC_RESOLV_REAL K_UFUNC_RESOLV_VEC2 K_UFUNC_RESOLV_VEC4
%token K_UDP K_UDP_C K_UDP_S K_UDP_DELAY
%token K_VAR K_VAR_COBJECT K_VAR_VIF K_VAR_VIF_MODPORT K_VAR_DARRAY K_VAR_MIXED
%token K_VAR_QUEUE
%token K_VAR_S K_VAR_STR K_VAR_I K_VAR_R K_VAR_R32 K_VAR_2S K_VAR_2U K_VAR_TIME K_REF K_REF_R K_REF_STR K_REF_2S
%token K_vpi_call K_vpi_call_w K_vpi_call_i K_vpi_call_observed
%token K_vpi_func K_vpi_func_r K_vpi_func_s
%token K_vpi_func_ref K_vpi_func_ref_r K_vpi_func_ref_s
%token K_ivl_version K_ivl_systemverilog K_ivl_delay_selection
%token K_ivl_coverage_design
%token K_vpi_module K_vpi_time_precision K_file_names K_file_line
%token K_NETTYPE_DECL
%token K_VPI_PROCESS
%token K_VPI_PROPERTY_DECL
%token K_VPI_PROPERTY_FORMAL_DECL
%token K_VPI_PROPERTY_FORMAL_TYPE
%token K_VPI_PROPERTY_FORMAL_EXPR
%token K_VPI_PROPERTY_FORMAL_EVENT
%token K_VPI_PROP_INST
%token K_VPI_CLOCKING_DECL
%token K_VPI_CLOCKING_PROPS
%token K_VPI_CLOCKING_EVENT
%token K_VPI_CLOCKING_PROPERTY_DECL
%token K_VPI_CLOCKING_PROPERTY_FORMAL_EXPR
%token K_VPI_CLOCKING_PROPERTY_FORMAL_EVENT
%token K_VPI_CLOCKING_PROP_INST
%token K_VPI_CLOCKING_SEQ_INST
%token K_VPI_CLOCKING_IO_DECL
%token K_TYPEDEF
%token K_VPI_IMPORT
%token K_VPI_SEQ_DECL
%token K_VPI_SEQ_FORMAL_DECL
%token K_VPI_SEQ_FORMAL_TYPE
%token K_VPI_SEQ_FORMAL_EXPR
%token K_VPI_SEQ_FORMAL_EVENT
%token K_VPI_SEQ_INST
%token K_FSM_STATE
%token K_vpi_source_location
%token K_vpi_charge_strength
%token K_vpi_net_type
%token K_VPI_UNPACKED_STRUCT_NET K_VPI_UNPACKED_STRUCT_MEMBER
%token K_vpi_interconnect
%token K_vpi_primitive K_vpi_primterm
%token K_export_dpi
%token K_PORT_INPUT K_PORT_OUTPUT K_PORT_INOUT K_PORT_MIXED K_PORT_NODIR

%token <text> T_INSTR
%token <text> T_LABEL
%token <numb> T_NUMBER
%token <text> T_STRING
%token <text> T_SYMBOL
%token <vect> T_VECTOR

%type <flag>  local_flag
%type <flag>  signed_opt
%type <flag>  reduce_signed_xz_opt
%type <numb> storage_flag array_storage_flag shift_flags_opt decl_init_opt
%type <vpi_enum> port_type
%type <numb>  signed_t_number
%type <ranges> dimension dimensions dimensions_opt
%type <member_ranges> class_member_dimensions
%destructor { delete $$; } <member_ranges>
%type <numvec> covgrp_bin_tail
%type <numb> covgrp_guard_opt
%type <symb>  symbol symbol_opt
%type <symbv> symbols symbols_net
%type <numbv> numbers
%type <numvec> delay_member_path
%type <delay_operand> delay_operand
%type <delay_expr_operand> delay_expr_operand delay_expr_decay_opt
%type <text> label_opt
%type <text> tran_desc_opt
%type <flag> switch_user_opt
%type <text> modpath_condition_text_opt
%type <opa>  operand operands operands_opt
%type <table> udp_table

%type <argv> argument_opt argument_list alias_arguments
%type <vpi>  argument constant_argument symbol_access
%type <cdelay> delay

%type <enum_name> enum_type_name
%type <enum_namev> enum_type_names enum_type_names_opt

%destructor { delete $$; } covgrp_bin_tail delay_member_path
%destructor { free($$.signal); delete $$.path; } delay_operand
%destructor { free($$.label); } delay_expr_operand delay_expr_decay_opt

%%

source_file : header_lines_opt program footer_lines;

header_lines_opt : header_lines | ;


header_lines
	: header_line
	| header_lines header_line
	;

header_line
	: K_ivl_version T_STRING ';'
		{ verify_version($2, NULL); }
	| K_ivl_version T_STRING T_STRING ';'
		{ verify_version($2, $3); }
	| K_ivl_systemverilog ';'
		{ compile_systemverilog_mode(); }
	| K_ivl_coverage_design T_STRING ';'
		{ if (!compile_coverage_design($2)) {
			yyerror("invalid coverage design signature");
			compile_errors += 1;
		  }
		  free($2); }
	| K_ivl_delay_selection T_STRING ';'
		{ set_delay_selection($2); }
	| K_vpi_module T_STRING ';'
		{ compile_load_vpi_module($2); }
	| K_vpi_time_precision '+' T_NUMBER ';'
		{ compile_vpi_time_precision($3); }
	| K_vpi_time_precision '-' T_NUMBER ';'
		{ compile_vpi_time_precision(-$3); }
	;

footer_lines
	: K_file_names T_NUMBER ';' { file_names.reserve($2); }
	  name_strings
	;

name_strings
	: T_STRING ';'
		{ file_names.push_back($1); }
	| name_strings T_STRING ';'
		{ file_names.push_back($2); }
	;

  /* A program is simply a list of statements. No other structure. */
program
	: statement
	| program statement
	;


  /* A statement can be any of the following. In all cases, the
     statement is terminated by a semi-colon. In general, a statement
     has a label, an opcode of some source, and operands. The
     structure of the operands depends on the opcode. */

statement

  /* Functor statements define functors. The functor must have a
     label and a type name, and may have operands. The functor may
     also have a delay specification and output strengths. */

	/* DPI export (IEEE 1800-2017 35.5): register an exported SV
	   subroutine. Operands: exported C name, TD_ thread-definition
	   label, return signature letter, argument signature string,
	   return-net label ("" for void/task), and a space-separated list
	   of argument-net labels. */
	: K_PACKED_DIMS T_SYMBOL ',' T_STRING ';'
		{ compile_packed_dims($2, $4); }
	| K_FSM_STATE T_SYMBOL ',' T_NUMBER ',' T_STRING ';'
		{ compile_fsm_state($2, $4, $6); }

	/* The enum or packed struct/union type of a signal, for VPI
	   (vpiTypespec). Operands: signal label and type string. */
	| K_VARTYPE T_SYMBOL ',' T_STRING ';'
		{ compile_vartype($2, $4); }
	| K_VARTYPE T_SYMBOL ',' T_NUMBER ',' T_STRING ';'
		{ compile_property_vartype($2, $4, $6); }
	| K_PACKED_VARTYPE T_SYMBOL ',' T_STRING ';'
		{ compile_packed_vartype($2, $4); }
	| K_PARAM_VARTYPE T_SYMBOL ',' T_STRING ';'
		{ compile_param_vartype($2, $4); }
	| K_INTERCONNECT_VARTYPE T_SYMBOL ',' T_NUMBER ',' T_STRING ';'
		{ compile_interconnect_vartype($2, $4, $6); }

	| K_export_dpi T_STRING T_STRING T_STRING T_STRING T_STRING T_STRING ';'
		{ compile_export_dpi($2, $3, $4, $5, $6, $7); }

        | T_LABEL K_VIF_PROXY T_SYMBOL ',' T_NUMBER ',' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ';'
                { compile_vif_proxy($1, $3, $5, $7, $9, $11, $13, 0, nullptr); }
        | T_LABEL K_VIF_PROXY T_SYMBOL ',' T_NUMBER ',' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' numbers ';'
                { compile_vif_proxy($1, $3, $5, $7, $9, $11, $13, $15.cnt, $15.nvec); }
        | T_LABEL K_STRUCT_LEAF T_SYMBOL ',' T_SYMBOL ',' T_NUMBER ',' numbers ';'
                { compile_struct_leaf($1, $3, $5, $7, $9.cnt, $9.nvec); }
        | T_LABEL K_STRUCT_LEAF T_SYMBOL ',' T_NUMBER ',' T_SYMBOL ',' T_NUMBER ',' numbers ';'
                { compile_struct_leaf($1, $3, $7, $9, $11.cnt, $11.nvec, true, $5); }
        | K_EVENT_VALID T_SYMBOL ',' T_SYMBOL ';'
                { compile_event_valid($2, $4); }

	| T_LABEL K_FUNCTOR T_SYMBOL T_NUMBER ',' symbols ';'
		{ compile_functor($1, $3, $4, 6, 6, $6.cnt, $6.vect); }

	| T_LABEL K_FUNCTOR T_SYMBOL T_NUMBER
	          '[' T_NUMBER T_NUMBER ']' ',' symbols ';'
		{ unsigned str0 = $6;
		  unsigned str1 = $7;
		  compile_functor($1, $3, $4, str0, str1,
				  $10.cnt, $10.vect);
		}


  /* UDP statements define or instantiate UDPs.  Definitions take a
     label (UDP type id) a name (string), the number of inputs, and
     for sequential UDPs the initial value. */

	| T_LABEL K_UDP_S T_STRING ',' T_NUMBER ',' T_NUMBER ',' udp_table ';'
		{ compile_udp_def(1, $1, $3, $5, $7, $9); }

	| T_LABEL K_UDP_C T_STRING ',' T_NUMBER ',' udp_table ';'
		{ compile_udp_def(0, $1, $3, $5, 0, $7); }

	| T_LABEL K_UDP T_SYMBOL ',' symbols ';'
		{ compile_udp_functor($1, $3, $5.cnt, $5.vect); }

	| T_LABEL K_UDP_DELAY T_SYMBOL ',' symbols ';'
		{ compile_udp_functor($1, $3, $5.cnt, $5.vect, true); }


  /* Memory.  Definition, port, initialization */

        | T_LABEL K_ARRAY T_STRING ',' signed_t_number signed_t_number ',' signed_t_number signed_t_number ';'
                { compile_var_array($1, $3, $5, $6, $8, $9, 0, 0); }

        | T_LABEL K_ARRAY array_storage_flag T_STRING ',' signed_t_number signed_t_number ',' signed_t_number signed_t_number ';'
                { compile_var_array($1, $4, $6, $7, $9, $10, 0, $3); }

        | T_LABEL K_ARRAY_2U storage_flag T_STRING ',' signed_t_number signed_t_number ',' signed_t_number signed_t_number ';'
                { compile_var2_array($1, $4, $6, $7, $9, $10, false, $3); }
        | T_LABEL K_ARRAY_2S storage_flag T_STRING ',' signed_t_number signed_t_number ',' signed_t_number signed_t_number ';'
                { compile_var2_array($1, $4, $6, $7, $9, $10, true, $3); }

        | T_LABEL K_ARRAY_I storage_flag T_STRING ',' signed_t_number signed_t_number ',' signed_t_number signed_t_number ';'
                { compile_var_array($1, $4, $6, $7, $9, $10, 2, $3); }

        | T_LABEL K_ARRAY_R storage_flag T_STRING ',' signed_t_number signed_t_number ';'
                { compile_real_array($1, $4, $6, $7, $3); }

        | T_LABEL K_ARRAY_R32 storage_flag T_STRING ',' signed_t_number signed_t_number ';'
                { compile_real_array($1, $4, $6, $7, $3, true); }

        | T_LABEL K_ARRAY_S storage_flag T_STRING ',' signed_t_number signed_t_number ',' signed_t_number signed_t_number ';'
                { compile_var_array($1, $4, $6, $7, $9, $10, 1, $3); }

        | T_LABEL K_ARRAY_STR storage_flag T_STRING ',' signed_t_number signed_t_number ';'
                { compile_string_array($1, $4, $6, $7, $3); }

        | T_LABEL K_ARRAY_OBJ storage_flag T_STRING ',' signed_t_number signed_t_number ';'
                { compile_object_array($1, $4, $6, $7, $3); }

        | T_LABEL K_ARRAY_VIF storage_flag T_STRING ',' signed_t_number signed_t_number ';'
                { compile_object_array($1, $4, $6, $7, $3, 0, 0, true); }

        | T_LABEL K_ARRAY_OBJ storage_flag T_STRING ',' signed_t_number signed_t_number ',' T_SYMBOL ';'
                { compile_object_array($1, $4, $6, $7, $3, $9); }

        | T_LABEL K_ARRAY_OBJ storage_flag T_STRING ',' signed_t_number signed_t_number ',' T_STRING ';'
		{
		      char*container_type = $9 ? strdup($9) : 0;
		      delete[] $9;
		      compile_object_array($1, $4, $6, $7, $3, 0,
				   container_type);
		}

        | T_LABEL K_ARRAY_OBJ storage_flag T_STRING ',' signed_t_number signed_t_number ',' T_STRING ',' T_SYMBOL ';'
		{
		      char*container_type = $9 ? strdup($9) : 0;
		      delete[] $9;
		      compile_object_array($1, $4, $6, $7, $3, $11,
				   container_type);
		}

        | T_LABEL K_ARRAY T_STRING ',' signed_t_number signed_t_number ';'
                { compile_net_array($1, $3, $5, $6, 0); }

        | T_LABEL K_ARRAY array_storage_flag T_STRING ',' signed_t_number signed_t_number ';'
                { compile_net_array($1, $4, $6, $7, $3); }

        | T_LABEL K_ARRAY_PORT T_SYMBOL ',' T_SYMBOL ';'
		{ compile_array_port($1, $3, $5); }

        | T_LABEL K_ARRAY_PORT T_SYMBOL ',' T_NUMBER ';'
		{ compile_array_port($1, $3, $5); }

	| T_LABEL K_ARRAY_PORT T_SYMBOL ',' T_SYMBOL ',' T_SYMBOL ',' T_SYMBOL ',' T_SYMBOL ',' T_NUMBER ';'
		{ compile_array_port($1, $3, $5, $7, $9, $11, $13); }

        | T_LABEL K_ARRAY T_STRING ',' T_SYMBOL ';'
                { compile_array_alias($1, $3, $5); }

 /* The .ufunc functors are for implementing user defined functions, or
     other thread code that is automatically invoked if any of the
     bits in the symbols list change. */

  | T_LABEL K_UFUNC_REAL T_SYMBOL ',' T_NUMBER ',' T_SYMBOL ';'
      { compile_ufunc_real($1, $3, $5, 0, 0, 0, 0, $7, strdup("E_0x0")); }
  | T_LABEL K_UFUNC_REAL T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ';'
      { compile_ufunc_real($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, 0); }

  | T_LABEL K_UFUNC_VEC4 T_SYMBOL ',' T_NUMBER ',' T_SYMBOL ';'
      { compile_ufunc_vec4($1, $3, $5, 0, 0, 0, 0, $7, strdup("E_0x0")); }
  | T_LABEL K_UFUNC_VEC4 T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ';'
      { compile_ufunc_vec4($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, 0); }

  | T_LABEL K_UFUNC_E T_SYMBOL ',' T_NUMBER ',' T_SYMBOL ',' symbols '(' symbols ')' T_SYMBOL ';'
      { compile_ufunc_vec4($1, $3, $5, $9.cnt, $9.vect, $11.cnt, $11.vect, $13, $7); }

  /* A user-defined nettype resolver receives all driver symbols in one
     dynamic-array formal. Unlike ordinary .ufunc, the two lists therefore
     intentionally have different cardinalities. */
  | T_LABEL K_UFUNC_RESOLV_REAL T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ';'
      { compile_ufunc_resolver_real($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, 0, 0); }
  | T_LABEL K_UFUNC_RESOLV_VEC2 T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ';'
      { compile_ufunc_resolver_vec4($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, true, 0, 0); }
  | T_LABEL K_UFUNC_RESOLV_VEC4 T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ';'
      { compile_ufunc_resolver_vec4($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, false, 0, 0); }

  /* A union resolver (IEEE 1800 4.9.5 across the enabled switches of a
     tran island) carries the island label and the island endpoint port
     labels after the resolver symbol. */
  | T_LABEL K_UFUNC_RESOLV_REAL T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ',' symbols ';'
      { compile_ufunc_resolver_real($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, $13.cnt, $13.vect); }
  | T_LABEL K_UFUNC_RESOLV_VEC2 T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ',' symbols ';'
      { compile_ufunc_resolver_vec4($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, true, $13.cnt, $13.vect); }
  | T_LABEL K_UFUNC_RESOLV_VEC4 T_SYMBOL ',' T_NUMBER ',' symbols '(' symbols ')' T_SYMBOL ',' symbols ';'
      { compile_ufunc_resolver_vec4($1, $3, $5, $7.cnt, $7.vect, $9.cnt, $9.vect, $11, false, $13.cnt, $13.vect); }

  /* Resolver statements are very much like functors. They are
     compiled to functors of a different mode. */

	| T_LABEL K_RESOLV T_SYMBOL ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_resolver($1, $3, obj.cnt, obj.vect);
		}

  /* The charge storage of a trireg net:
       <label> .trireg <width>, <charge>, <mode>, <decay>, <rise>, <fall>,
               <symbols> ;
     <charge> is the strength (1 small, 2 medium, 4 large). <mode> bit 0:
     <decay> is the charge decay time; bit 1: the decay time comes from
     a net, the symbol after the input; bit 2: the last symbol is the
     tran island port of the net. Constant <rise> and <fall> delays are
     applied inside the charge storage. The first symbol is the resolved
     drivers of the net. */

	| T_LABEL K_TRIREG T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $15;
		  compile_trireg($1, $3, $5, $7, $9, $11, $13, obj.cnt, obj.vect);
		}

	| T_LABEL K_VAR_MIXED T_NUMBER ',' T_NUMBER ',' T_STRING ',' symbol ';'
		{ compile_mixed_var($1, $3, $5, $7, $9.text); }

  /* Part select statements take a single netlist input, and numbers
     that define the part to be selected out of the input. */

	| T_LABEL K_PART T_SYMBOL ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_part_select($1, $3, $5, $7); }

	| T_LABEL K_PART_EVENT T_SYMBOL ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_part_select($1, $3, $5, $7, true); }

	| T_LABEL K_PART_EVENT_DIRECT T_SYMBOL ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_part_select($1, $3, $5, $7, true, false, true); }

	| T_LABEL K_PART_FORCE T_SYMBOL ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_part_select($1, $3, $5, $7, false, true); }

	| T_LABEL K_PART_PV T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_part_select_pv($1, $3, $5, $7, $9); }

	| T_LABEL K_PART_V T_SYMBOL ',' T_SYMBOL ',' T_NUMBER ';'
		{ compile_part_select_var($1, $3, $5, $7, false); }
	| T_LABEL K_PART_V_S T_SYMBOL ',' T_SYMBOL ',' T_NUMBER ';'
		{ compile_part_select_var($1, $3, $5, $7, true); }

  /* Concatenations */

  | T_LABEL K_CONCAT '[' T_NUMBER T_NUMBER T_NUMBER T_NUMBER ']' ','
    symbols ';'
      { compile_concat($1, $4, $5, $6, $7, $10.cnt, $10.vect); }

  | T_LABEL K_CONCAT8 '[' T_NUMBER T_NUMBER T_NUMBER T_NUMBER ']' ','
    symbols ';'
      { compile_concat8($1, $4, $5, $6, $7, $10.cnt, $10.vect); }

  /* Substitutions (similar to concatenations) */
  | T_LABEL K_SUBSTITUTE T_NUMBER ',' T_NUMBER T_NUMBER ',' symbols ';'
      { compile_substitute($1, $3, $5, $6, $8.cnt, $8.vect); }
  | T_LABEL K_SUBSTITUTE_V T_NUMBER ',' T_NUMBER T_NUMBER ',' symbols ';'
      { compile_substitute_var($1, $3, $5, $6, $8.cnt, $8.vect); }

  /* The ABS statement is a special arithmetic node that takes 1
     input. Re-use the symbols rule. */

        | T_LABEL K_ARITH_ABS symbols ';'
		{ struct symbv_s obj = $3;
		  compile_arith_abs($1, obj.cnt, obj.vect);
		}

  | T_LABEL K_CAST_INT T_NUMBER ',' symbols ';'
      { struct symbv_s obj = $5;
	compile_arith_cast_int($1, $3, obj.cnt, obj.vect);
      }

  | T_LABEL K_CAST_REAL symbols ';'
      { struct symbv_s obj = $3;
	compile_arith_cast_real($1, false, false, obj.cnt, obj.vect);
      }

  | T_LABEL K_CAST_REAL_S symbols ';'
      { struct symbv_s obj = $3;
	compile_arith_cast_real($1, true, false, obj.cnt, obj.vect);
      }

  | T_LABEL K_CAST_REAL32 symbols ';'
      { struct symbv_s obj = $3;
	compile_arith_cast_real($1, false, true, obj.cnt, obj.vect);
      }

  | T_LABEL K_CAST_REAL32_S symbols ';'
      { struct symbv_s obj = $3;
	compile_arith_cast_real($1, true, true, obj.cnt, obj.vect);
      }

  | T_LABEL K_CAST_2 T_NUMBER ',' symbols ';'
      { struct symbv_s obj = $5;
	compile_arith_cast_vec2($1, $3, obj.cnt, obj.vect);
      }

  /* Arithmetic statements generate functor arrays of a given width
     that take like size input vectors. */

	| T_LABEL K_ARITH_DIV T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_div($1, $3, false, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_DIV_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_div_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_DIV_S T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_div($1, $3, true, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_MOD T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_mod($1, $3, false, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_MOD_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_mod_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_MOD_S T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_mod($1, $3, true, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_MULT T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_mult($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_MULT_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_mult_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_POW T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_pow($1, $3, false, false, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_POW_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_pow_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_POW_S T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_pow($1, $3, true, true, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_POW_SU T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_pow($1, $3, true, false, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_SUB T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_sub($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_SUB_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_sub_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_SUM T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_sum($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_ARITH_SUM_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_arith_sum_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_EEQ T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_eeq($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_NEE T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_nee($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_EQ T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_eq($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_EQX T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_eqx($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_EQZ T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_eqz($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_EQ_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_eq_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_NE T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_ne($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_NE_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_ne_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_GE T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_ge($1, $3, false, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_GE_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_ge_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_GE_S T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_ge($1, $3, true, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_GT T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_gt($1, $3, false, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_GT_R T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_gt_r($1, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_GT_S T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_gt($1, $3, true, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_WEQ T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_weq($1, $3, obj.cnt, obj.vect);
		}

	| T_LABEL K_CMP_WNE T_NUMBER ',' symbols ';'
		{ struct symbv_s obj = $5;
		  compile_cmp_wne($1, $3, obj.cnt, obj.vect);
		}

  /* Delay nodes take a set of numbers or a set of inputs. The delay
     node takes two form, one with an array of constants and a single
     input, and another with an array of inputs. */

 | T_LABEL K_DELAY T_NUMBER delay symbol ';'
    { compile_delay($1, $3, $4, $5); }
 | T_LABEL K_DELAY T_NUMBER symbols ';'
    { struct symbv_s obj = $4;
      compile_delay($1, $3, obj.cnt, obj.vect, false);
    }
 | T_LABEL K_DELAY T_NUMBER symbols ',' T_NUMBER ';'
    { struct symbv_s obj = $4;
      if ($6 != 0) {
	    yyerror(".delay dynamic decay flag must be zero");
	    compile_errors += 1;
      }
      compile_delay($1, $3, obj.cnt, obj.vect, true);
    }
 | T_LABEL K_DELAY_VECTOR T_NUMBER delay symbol ';'
    { compile_delay($1, $3, $4, $5, true); }
 | T_LABEL K_DELAY_VECTOR T_NUMBER symbols ';'
    { struct symbv_s obj = $4;
      compile_delay($1, $3, obj.cnt, obj.vect, false, true);
    }
 | T_LABEL K_DELAY_VECTOR T_NUMBER symbols ',' T_NUMBER ';'
    { struct symbv_s obj = $4;
      if ($6 != 0) {
	    yyerror(".delay/v dynamic decay flag must be zero");
	    compile_errors += 1;
      }
      compile_delay($1, $3, obj.cnt, obj.vect, true, true);
    }
 | T_LABEL K_DELAY_WHOLE T_NUMBER delay symbol ';'
    { compile_delay($1, $3, $4, $5, false, true); }
 | T_LABEL K_DELAY_WHOLE T_NUMBER symbols ';'
    { struct symbv_s obj = $4;
      compile_delay($1, $3, obj.cnt, obj.vect, false, false, true);
    }
 | T_LABEL K_DELAY_WHOLE T_NUMBER symbols ',' T_NUMBER ';'
    { struct symbv_s obj = $4;
      if ($6 != 0) {
	    yyerror(".delay/w dynamic decay flag must be zero");
	    compile_errors += 1;
      }
      compile_delay($1, $3, obj.cnt, obj.vect, true, false, true);
    }
 | T_LABEL K_DELAY_MEMBER T_NUMBER ',' T_NUMBER ',' symbol ','
			   delay_operand ',' delay_operand ',' delay_operand ';'
    { struct delay_operand_s operands[] = {$9, $11, $13};
      compile_member_delay($1, $3, $5, $7.text, operands);
    }
 | T_LABEL K_DELAY_EXPR T_NUMBER T_NUMBER symbol ',' delay_expr_operand ','
     delay_expr_operand delay_expr_decay_opt ';'
    { struct delay_expr_operand_s operands[] = {$7, $9, $10};
      compile_delay_expr($1, $3, $4, $5, operands);
    }

 | T_LABEL K_MODPATH T_NUMBER symbol symbol ','
    { modpath_dst = compile_modpath($1, $3, 0, $4, $5); }
   modpath_src_list ';'
    { modpath_dst = 0; }
 | T_LABEL K_MODPATH T_NUMBER T_NUMBER symbol symbol ','
    { modpath_dst = compile_modpath($1, $3, $4, $5, $6); }
   modpath_src_list ';'
    { modpath_dst = 0; }
 | K_MODPATH_CONN T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ','
                  T_SYMBOL ',' T_NUMBER ';'
    { compile_modpath_conn($2, $4, $6, $8, $10, $12); }

  /* .pathexpr <modpath>, <source index>, <n> "<rpn>"... ; and
     P_<p> .param/storage <variable> ; (SDF LABEL, IEEE 1800 32.4.3) */
 | K_PATHEXPR T_SYMBOL ',' T_NUMBER ',' T_NUMBER pathexpr_string_list ';'
    { compile_pathexpr($2, $4, pathexpr_strings);
      pathexpr_strings.clear(); }
 | T_LABEL K_PARAM_STORAGE T_SYMBOL ';'
    { compile_param_storage($1, $3); }
 | K_VPI_ATTRIBUTE T_SYMBOL ',' T_STRING T_NUMBER T_NUMBER T_NUMBER ',' T_STRING ';'
    { compile_vpi_attribute($2, $4, $5, $6, $7, nullptr, false, $9); }
 | K_VPI_ATTRIBUTE T_SYMBOL ',' T_STRING T_NUMBER T_NUMBER T_NUMBER ',' T_SYMBOL signed_opt T_SYMBOL ';'
    { compile_vpi_attribute($2, $4, $5, $6, $7, $9, $10, $11); }
 | K_ATTRIBUTE T_SYMBOL ',' T_STRING T_NUMBER T_NUMBER ',' T_STRING ';'
    { compile_decl_attribute($2, $4, $5, $6, nullptr, false, $8); }
 | K_ATTRIBUTE T_SYMBOL ',' T_STRING T_NUMBER T_NUMBER ',' T_SYMBOL signed_opt T_SYMBOL ';'
    { compile_decl_attribute($2, $4, $5, $6, $8, $9, $10); }

  /* .tchk <type> <file> <line>, <ref term>, <data term>,
     <n> {<limit var> <value>}, <notifier> ; */
 | T_LABEL K_TCHK T_NUMBER T_NUMBER T_NUMBER ','
    { tchk_cur = compile_tchk($1, $3, $4, $5); }
   tchk_term ',' tchk_term ',' T_NUMBER tchk_limits ',' tchk_notifier ';'
    { tchk_cur = 0; }

  /* DFF nodes have an output and take up to 4 inputs. */

  | T_LABEL K_DFF_N T_NUMBER symbol ',' symbol ',' symbol ';'
      { compile_dff($1, $3, true, $4, $6, $8); }

  | T_LABEL K_DFF_P T_NUMBER symbol ',' symbol ',' symbol ';'
      { compile_dff($1, $3, false, $4, $6, $8); }

  | T_LABEL K_DFF_N_ACLR T_NUMBER symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aclr($1, $3, true, $4, $6, $8, $10); }

  | T_LABEL K_DFF_P_ACLR T_NUMBER symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aclr($1, $3, false, $4, $6, $8, $10); }

  | T_LABEL K_DFF_N_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aset($1, $3, true, $4, $6, $8, $10, 0); }

  | T_LABEL K_DFF_P_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aset($1, $3, false, $4, $6, $8, $10, 0); }

  | T_LABEL K_DFF_N_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' T_SYMBOL ';'
      { compile_dff_aset($1, $3, true, $4, $6, $8, $10, $12); }

  | T_LABEL K_DFF_P_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' T_SYMBOL ';'
      { compile_dff_aset($1, $3, false, $4, $6, $8, $10, $12); }

  | T_LABEL K_DFF_N_ACLR_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aclr_aset($1, $3, true, false,
			      $4, $6, $8, $10, $12, 0); }

  | T_LABEL K_DFF_P_ACLR_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aclr_aset($1, $3, false, false,
			      $4, $6, $8, $10, $12, 0); }

  | T_LABEL K_DFF_N_ASET_ACLR T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aclr_aset($1, $3, true, true,
			      $4, $6, $8, $10, $12, 0); }

  | T_LABEL K_DFF_P_ASET_ACLR T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ';'
      { compile_dff_aclr_aset($1, $3, false, true,
			      $4, $6, $8, $10, $12, 0); }

  | T_LABEL K_DFF_N_ACLR_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ',' T_SYMBOL ';'
      { compile_dff_aclr_aset($1, $3, true, false,
			      $4, $6, $8, $10, $12, $14); }

  | T_LABEL K_DFF_P_ACLR_ASET T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ',' T_SYMBOL ';'
      { compile_dff_aclr_aset($1, $3, false, false,
			      $4, $6, $8, $10, $12, $14); }

  | T_LABEL K_DFF_N_ASET_ACLR T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ',' T_SYMBOL ';'
      { compile_dff_aclr_aset($1, $3, true, true,
			      $4, $6, $8, $10, $12, $14); }

  | T_LABEL K_DFF_P_ASET_ACLR T_NUMBER symbol ',' symbol ',' symbol ',' symbol ',' symbol ',' T_SYMBOL ';'
      { compile_dff_aclr_aset($1, $3, false, true,
			      $4, $6, $8, $10, $12, $14); }

  /* LATCH nodes have an output and take 2 inputs. */

  | T_LABEL K_LATCH T_NUMBER symbol ',' symbol ';'
      { compile_latch($1, $3, $4, $6); }

  /* The various reduction operator nodes take a single input. */

        | T_LABEL K_REDUCE_AND symbol reduce_signed_xz_opt ';'
                { compile_reduce_and($1, $3, $4); }

        | T_LABEL K_REDUCE_OR symbol reduce_signed_xz_opt ';'
                { compile_reduce_or($1, $3, $4); }

        | T_LABEL K_REDUCE_XOR symbol reduce_signed_xz_opt ';'
                { compile_reduce_xor($1, $3, $4); }

        | T_LABEL K_REDUCE_NAND symbol reduce_signed_xz_opt ';'
                { compile_reduce_nand($1, $3, $4); }

        | T_LABEL K_REDUCE_NOR symbol reduce_signed_xz_opt ';'
                { compile_reduce_nor($1, $3, $4); }

        | T_LABEL K_REDUCE_XNOR symbol reduce_signed_xz_opt ';'
                { compile_reduce_xnor($1, $3, $4); }

        | T_LABEL K_REPEAT T_NUMBER ',' T_NUMBER ',' symbol ';'
                { compile_repeat($1, $3, $5, $7); }

  /* The extend nodes take a width and a symbol. */

        | T_LABEL K_EXTEND_S T_NUMBER ',' symbol ';'
                { compile_extend_signed($1, $3, $5); }

        | T_LABEL K_SAMPLE symbol ';'
                { compile_sample($1, $3); }

        | T_LABEL K_REACTIVE symbol ';'
                { compile_reactive($1, $3); }

  /* System function call */
        | T_LABEL K_SFUNC T_NUMBER T_NUMBER T_STRING ','
          T_STRING ',' symbols ';'
                { compile_sfunc($1, $5, $7, $3, $4, $9.cnt, $9.vect, 0); }

        | T_LABEL K_SFUNC_E T_NUMBER T_NUMBER T_STRING ',' T_SYMBOL ','
          T_STRING ',' symbols ';'
                { compile_sfunc($1, $5, $9, $3, $4, $11.cnt, $11.vect, $7); }

  /* System function call - no arguments */
        | T_LABEL K_SFUNC T_NUMBER T_NUMBER T_STRING ','
          T_STRING ';'
                { compile_sfunc($1, $5, $7, $3, $4, 0, 0, 0); }

        | T_LABEL K_SFUNC_E T_NUMBER T_NUMBER T_STRING ',' T_SYMBOL ','
          T_STRING ';'
                { compile_sfunc($1, $5, $9, $3, $4, 0, 0, $7); }

  /* Shift nodes. */

	| T_LABEL K_SHIFTL T_NUMBER ',' shift_flags_opt symbols ';'
		{ struct symbv_s obj = $6;
		  compile_shift($1, $3, false, false, $5, obj.cnt, obj.vect);
		}

	| T_LABEL K_SHIFTR T_NUMBER ',' shift_flags_opt symbols ';'
		{ struct symbv_s obj = $6;
		  compile_shift($1, $3, true, false, $5, obj.cnt, obj.vect);
		}

	| T_LABEL K_SHIFTRS T_NUMBER ',' shift_flags_opt symbols ';'
		{ struct symbv_s obj = $6;
		  compile_shift($1, $3, true, true, $5, obj.cnt, obj.vect);
		}


  /* Event statements take a label, a type (the first T_SYMBOL) and a
     list of inputs. If the type is instead a string, then we have a
     named event instead. */

	| T_LABEL K_EVENT T_SYMBOL ',' symbols ';'
                { compile_event($1, $3, $5.cnt, $5.vect); }

  /* A lazily evaluated system task/function argument node (IEEE 1800-2023
     37.42 detail 7): vpiType, vpiOpType, vpiSize, value kind, evaluation
     code label, vpiDecompile text, then the vpiOperand handles. */
	| T_LABEL K_VPI_EXPR T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_STRING ','
	  T_SYMBOL ',' T_STRING argument_opt ';'
		{ compile_vpi_expr($1, $3, $5, $7, $9, $11, $13,
				   $14.argc, $14.argv); }

	| T_LABEL K_VPI_PLA_OUTPUT T_NUMBER ',' T_SYMBOL ';'
		{ compile_vpi_pla_output($1, $3, $5); }
	| T_LABEL K_VPI_PLA_INPUT T_NUMBER ',' T_SYMBOL ',' T_STRING ',' T_STRING ';'
		{ compile_vpi_pla_input($1, $3, $5, $7, $9); }

  /* A continuous assignment object (IEEE 1800-2023 37.47): flags (1 net
     declaration assignment, 2 has an l-value handle), vpiStrength0,
     vpiStrength1, file index, vpiLineNo, driver functor label ("" for
     none), then the l-value handle (if any) and the r-value handle. */
	| T_LABEL K_VPI_CONTASSIGN T_NUMBER ',' T_NUMBER ',' T_NUMBER ','
	  T_NUMBER ',' T_NUMBER ',' T_STRING argument_opt ';'
		{ compile_vpi_contassign($1, $3, $5, $7, $9, $11, $13,
					 $14.argc, $14.argv); }

  /* A net alias statement (IEEE 1800-2017 37.74, 2023 37.76): file index,
     vpiLineNo, then the ordered whole-net operand labels; the final
     operand is the common RHS for each preceding LHS. */
	| T_LABEL K_VPI_ALIAS_STMT T_NUMBER ',' T_NUMBER ',' symbols ';'
		{ compile_vpi_alias_stmt($1, $3, $5, $7.cnt, $7.vect); }

	| T_LABEL K_VPI_ALIAS_EXPR T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_STRING ','
	  T_SYMBOL ',' T_STRING ',' alias_arguments ';'
		{ compile_vpi_alias_expr($1, $3, $5, $7, $9, $11, $13, $15); }

	| T_LABEL K_VPI_ALIAS_ACCESS T_SYMBOL ',' signed_t_number ';'
		{ compile_vpi_alias_index($1, $3, $5); }

	| T_LABEL K_VPI_ALIAS_ACCESS T_SYMBOL ',' signed_t_number ','
	  T_NUMBER ',' T_STRING ';'
		{ compile_vpi_alias_index($1, $3, $5, $7, $9); }

	| T_LABEL K_VPI_ALIAS_ACCESS T_SYMBOL ',' T_STRING ',' T_NUMBER ','
	  T_NUMBER ',' T_NUMBER dimensions_opt ';'
		{ compile_vpi_alias_member($1, $3, $5, $7, $9, $11, $12); }

	| T_LABEL K_VPI_ALIAS_SOURCE T_SYMBOL ',' T_STRING ',' T_NUMBER ','
	  T_NUMBER ';'
		{ compile_vpi_alias_source($1, $3, $5, $7, $9); }

  /* The default expression of a value parameter (IEEE 1800-2023 37.28
     detail 3), when it is not simply the parameter's value. */
	| K_VPI_PARAM_EXPR T_SYMBOL argument_opt ';'
		{ compile_vpi_param_expr($2, $3.argc, $3.argv); }

  /* An instance array of the current scope (IEEE 1800-2023 37.11): its
     name, the number of connections, then its left and right bounds, its
     elements in left-to-right order and its connections, as handles. */
	| K_VPI_INST_ARRAY T_STRING ',' T_NUMBER argument_opt ';'
		{ compile_vpi_inst_array($2, $4, $5.argc, $5.argv); }

	| K_VPI_INST_ARRAY_RANK T_STRING ',' T_NUMBER ',' T_NUMBER argument_opt ';'
		{ compile_vpi_inst_array_rank($2, $4, $6, $7.argc, $7.argv); }

  /* A def param object of the current scope (37.28): the parameter it
     assigns, file index, line, then the r-value handle. */
	| K_VPI_DEFPARAM T_SYMBOL ',' T_NUMBER ',' T_NUMBER argument_opt ';'
		{ compile_vpi_defparam($2, $4, $6, $7.argc, $7.argv); }

  /* The connections of port <index> of the current module instance
     (IEEE 1800-2023 37.14): flags (1 has the actual, vpiHighConn), then
     the actual's handle. */
	| K_VPI_PORT_CONN T_NUMBER ',' T_NUMBER argument_opt ';'
		{ compile_vpi_port_conn($2, $4, $5.argc, $5.argv); }

  /* What a force, release, assign or deassign statement drives and reads
     (IEEE 1800-2023 37.16, 37.21): its identity label, its statement node
     id (0 for none), the number of l-value handles, then those handles and
     the r-value handle (none for release and deassign). */
	| K_VPI_FORCE_CONN T_SYMBOL ',' T_NUMBER ',' T_NUMBER argument_opt ';'
		{ compile_vpi_force_conn($2, $4, $6, $7.argc, $7.argv); }

	/* One node of a force/release LHS operand tree: node id, parent id
	   (0 for root), statement node id, kind (0 concat, 1 leaf), statement
	   identity label, then the leaf handle for a leaf node. */
	| K_VPI_FORCE_OPERAND T_NUMBER ',' T_NUMBER ',' T_NUMBER ','
	  T_NUMBER ',' T_SYMBOL argument_opt ';'
		{ compile_vpi_force_operand($2, $4, $6, $8, $10,
					     $11.argc, $11.argv); }

	| T_LABEL K_EVENT K_DEBUG T_SYMBOL ',' symbols ';'
                { compile_event($1, $4, $6.cnt, $6.vect); }

	| T_LABEL K_EVENT storage_flag T_STRING ';'
		{ compile_named_event($1, $4, $3); }

	| T_LABEL K_EVENT storage_flag T_STRING ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_named_event_array($1, $4, $3, $6, $8, $10, $12); }

	| T_LABEL K_EVENT_OR symbols ';'
                { compile_event($1, 0, $3.cnt, $3.vect); }

	| T_LABEL K_EVENT_ORDER symbols ';'
		{ compile_event_order($1, $3.cnt, $3.vect); }

	| T_LABEL K_EVENT_ORDER T_NUMBER ';'
		{ compile_event_order_dynamic($1, $3); }


  /* Instructions may have a label, and have zero or more
     operands. The meaning of and restrictions on the operands depends
     on the specific instruction. */

	| label_opt T_INSTR operands_opt ';'
		{ vvp_code_t code = codespace_next();
		  bool carry_statement = force_release_statement
		      && is_force_release_opcode($2);
		  compile_code($1, $2, $3);
		  if (carry_statement)
			vpip_note_force_statement(code, force_release_statement);
		}

	| T_LABEL ';'
		{ compile_codelabel($1); }

	| T_LABEL K_vpi_source_location T_NUMBER T_NUMBER ';'
		{ compile_vpi_source_location($1, $3, $4); }

	| T_LABEL K_vpi_net_type T_NUMBER ';'
		{ compile_vpi_net_type((yyvsp[-3].text), (yyvsp[-1].numb)); }
	| T_LABEL K_VPI_UNPACKED_STRUCT_NET T_STRING ',' T_NUMBER ';'
		{ compile_unpacked_struct_net($1, $3, $5); }
	| T_LABEL K_VPI_UNPACKED_STRUCT_MEMBER T_NUMBER T_STRING ',' T_SYMBOL ';'
		{ compile_unpacked_struct_net_member($1, $3, $4, $6); }
	| T_LABEL K_vpi_charge_strength T_NUMBER ';'
		{ compile_vpi_charge_strength($1, $3); }

	| T_LABEL K_vpi_interconnect ';'
		{ compile_vpi_interconnect($1, 0); }

	| T_LABEL K_vpi_interconnect T_NUMBER ';'
		{ compile_vpi_interconnect($1, $3); }

	| T_LABEL K_vpi_primitive T_STRING ',' T_NUMBER ',' T_NUMBER ','
	  T_NUMBER ',' T_NUMBER ',' T_STRING ';'
		{ compile_vpi_primitive($1, $3, $5, $7, $9, $11, $13); }

	| T_LABEL K_vpi_primterm T_NUMBER ',' T_NUMBER ',' T_NUMBER ','
	  T_STRING ';'
		{ compile_vpi_primitive_term($1, $3, $5, $7, $9); }
	| T_LABEL K_vpi_primterm T_NUMBER ',' T_NUMBER ',' T_NUMBER ','
	  T_STRING ',' T_SYMBOL ',' T_NUMBER ';'
		{ compile_vpi_primitive_term($1, $3, $5, $7, $9, $11, $13); }

  /* %file_line statements are instructions that have unusual operand
     requirements so are handled by their own rules. */
	| label_opt K_file_line T_NUMBER T_NUMBER T_STRING ';'
		{ int stmt_type = vpip_force_statement_type($5);
		  if (stmt_type) {
			if (!$1) {
			      yyerror("force/release statement identity requires a label");
			      compile_errors += 1;
			} else {
			      force_release_statement = vpip_build_force_statement(
				    stmt_type, $3, $4);
			      compile_vpi_symbol($1, force_release_statement);
			      free($1);
			}
			delete[] $5;
		  } else if (strcmp($5, "End force/release statement") == 0) {
			force_release_statement = 0;
			if ($1) free($1);
			delete[] $5;
		  } else compile_file_line($1, $3, $4, $5);
		}

	| label_opt K_file_line T_NUMBER T_NUMBER T_NUMBER ';'
		{ assert($5 == 0);
		  compile_file_line($1, $3, $4, 0); }

  /* %vpi_call statements are instructions that have unusual operand
     requirements so are handled by their own rules. The %vpi_func
     statement is a variant of %vpi_call that includes a thread vector
     after the name, and is used for function calls. */

  /* This version does not allow a function to be called as a task. */
  | label_opt K_vpi_call T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_call($1, $5, true, false, $3, $4,
			 $6.argc, $6.argv, $8, $9, $10, $11); }

  /* The same call with the optional per-argument display roles
     (IEEE 1800-2017/2023 21.2.1) after the stack counts. */
  | label_opt K_vpi_call T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING '}' ';'
      { compile_vpi_call($1, $5, true, false, $3, $4,
			 $6.argc, $6.argv, $8, $9, $10, $11, 0, $12); }

  /* This version allows a function to be called as a task, but prints a
   * warning message. */
  | label_opt K_vpi_call_w T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_call($1, $5, false, true, $3, $4,
			 $6.argc, $6.argv, $8, $9, $10, $11); }

  | label_opt K_vpi_call_w T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING '}' ';'
      { compile_vpi_call($1, $5, false, true, $3, $4,
			 $6.argc, $6.argv, $8, $9, $10, $11, 0, $12); }

  | label_opt K_vpi_call_observed T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_call($1, $5, false, true, $3, $4,
			 $6.argc, $6.argv, $8, $9, $10, $11, true); }

  | label_opt K_vpi_call_observed T_NUMBER T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { if ($3 != 32 && $3 != 64 && $3 != 128) {
	      fprintf(stderr, "vvp: invalid violation report type %llu\n",
		      (unsigned long long)$3);
	      compile_errors += 1;
	}
	compile_vpi_call($1, $6, false, true, $4, $5,
			 $7.argc, $7.argv, $9, $10, $11, $12, $3); }

  /* This version allows a function to be called as a task and does not
   * print a message. */
  | label_opt K_vpi_call_i T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_call($1, $5, false, false, $3, $4,
			 $6.argc, $6.argv, $8, $9, $10, $11); }

  | label_opt K_vpi_call_i T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING '}' ';'
      { compile_vpi_call($1, $5, false, false, $3, $4,
			 $6.argc, $6.argv, $8, $9, $10, $11, 0, $12); }

  | label_opt K_vpi_func T_NUMBER T_NUMBER T_STRING T_NUMBER
    argument_opt  '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_func_call($1, $5, -vpiVectorVal, $6, $3, $4,
			      $7.argc, $7.argv, $9, $10, $11, $12); }

  | label_opt K_vpi_func_r T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_func_call($1, $5, -vpiRealVal, 0, $3, $4,
			      $6.argc, $6.argv, $8, $9, $10, $11); }

  | label_opt K_vpi_func_s T_NUMBER T_NUMBER T_STRING
    argument_opt '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_func_call($1, $5, -vpiStringVal, 0, $3, $4,
			      $6.argc, $6.argv, $8, $9, $10, $11); }

  | K_vpi_func_ref T_SYMBOL '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_func_ref($2, 'v', $4, $5, $6, $7); }

  | K_vpi_func_ref_r T_SYMBOL '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_func_ref($2, 'r', $4, $5, $6, $7); }

  | K_vpi_func_ref_s T_SYMBOL '{' T_NUMBER T_NUMBER T_NUMBER T_NUMBER '}' ';'
      { compile_vpi_func_ref($2, 's', $4, $5, $6, $7); }

  /* Scope statements come in two forms. There are the scope
     declaration and the scope recall. The declarations create the
     scope, with their association with a parent. The label of the
     scope declaration is associated with the new scope.

     The symbol is module, function task, fork or begin. It is the
     general class of the scope.

     The strings are the instance name and type name of the
     module. For example, if it is instance U of module foo, the
     instance name is "U" and the type name is "foo".

     The final symbol is the label of the parent scope. If there is no
     parent scope, then this is a root scope. */

	| T_LABEL K_SCOPE T_SYMBOL ',' T_STRING T_STRING T_NUMBER T_NUMBER ';'
		{ compile_scope_decl($1, $3, $5, $6, 0, $7, $8, $7, $8, 0); }

	| T_LABEL K_SCOPE T_SYMBOL ',' T_STRING T_STRING T_NUMBER T_NUMBER ','
	  T_NUMBER T_NUMBER T_NUMBER ',' T_SYMBOL ';'
		{ compile_scope_decl($1, $3, $5, $6, $14, $7, $8, $10, $11, $12); }

  /* Scope recall has no label of its own, but refers by label to a
     declared scope. */

	|         K_SCOPE T_SYMBOL ';'
		{ compile_scope_recall($2); }

	| K_SCOPE_BINDING T_STRING T_STRING ';'
		{ compile_scope_binding($2, $3); }

	| K_SCOPE_DEFKEY T_STRING ';'
		{ compile_scope_defkey($2); }

	| K_TOGGLE_COVERAGE_UNAVAILABLE ';'
		{
		      if (auto*scope = vpip_peek_current_scope()) {
			    scope->toggle_coverage_unavailable = true;
		      } else {
			    yyerror("toggle coverage declaration outside a scope");
			    compile_errors += 1;
		      }
		}

	| T_LABEL K_CLASS_DEFN T_NUMBER ';'
		{ compile_vpi_class_defn($1, $3); }

	| K_CLASS_CONSTRAINT T_STRING T_NUMBER T_NUMBER T_NUMBER ';'
		{ compile_vpi_class_constraint($2, $3, $4, $5); }

	| K_CLASS_METHOD T_STRING T_NUMBER T_NUMBER ';'
		{ compile_vpi_class_method($2, $3, $4); }

	| K_CLASS_MEMBER T_STRING signed_t_number T_NUMBER T_NUMBER T_NUMBER
	                 T_NUMBER T_NUMBER class_member_dimensions ';'
		{ compile_vpi_class_member($2, $3, $4, $5, $6, $7, $8, 0, 0, $9); }

	| K_CLASS_MEMBER T_STRING signed_t_number T_NUMBER T_NUMBER T_NUMBER
	                 T_NUMBER T_NUMBER T_SYMBOL T_NUMBER class_member_dimensions ';'
		{ compile_vpi_class_member($2, $3, $4, $5, $6, $7, $8, $9, $10, $11); }

	| K_CLASS_TYPESPEC T_SYMBOL T_NUMBER ';'
		{ compile_vpi_class_typespec($2, $3); }

	| T_LABEL K_CLASS_RUNTIME T_SYMBOL ';'
		{ compile_vpi_class_runtime($1, $3); }

	| K_CLASS_EXTENDS T_SYMBOL T_STRING ';'
		{ compile_vpi_class_extends($2, $3); }

	| K_CLASS_EXTENDS '-' T_STRING ';'
		{ compile_vpi_class_extends(nullptr, $3); }

	| K_CLASS_BASE T_SYMBOL ';'
		{ compile_vpi_class_base($2, nullptr); }

	| K_CLASS_BASE T_SYMBOL T_STRING ';'
		{ compile_vpi_class_base($2, $3); }

	| K_CLASS_CTOR T_SYMBOL argument_opt ';'
		{ compile_vpi_class_ctor($2, $3.argc, $3.argv); }

	| K_CLASS_PARAM T_SYMBOL T_NUMBER argument_opt ';'
		{ compile_vpi_class_param($2, $3, $4.argc, $4.argv); }

	|         K_IODECL T_NUMBER T_STRING T_SYMBOL ';'
		{ compile_io_decl($2, $3, $4); }

	| K_STMT_NODE T_NUMBER T_NUMBER T_NUMBER T_STRING ';'
		{ compile_stmt_node($2, $3, $4, $5, -1); }

	| K_STMT_NODE T_NUMBER T_NUMBER T_NUMBER T_STRING T_NUMBER ';'
		{ compile_stmt_node($2, $3, $4, $5, $6); }

	| K_STMT_EXPECT T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING ';'
		{ compile_stmt_expect($2, $3, $4, $5, $6); }

	| K_STMT_EXPECT_SPEC T_NUMBER ',' T_SYMBOL ',' T_SYMBOL ';'
		{ compile_stmt_expect_spec($2, $4, $6); }

	| K_STMT_AT T_NUMBER ';'
		{ compile_stmt_at($2); }

	| K_STMT_CALL T_NUMBER ';'
		{ compile_stmt_call($2); }

	| K_STMT_BODY T_NUMBER T_NUMBER ';'
		{ compile_vpi_stmt_body($2, $3); }

	| K_VPI_STMT_FOR_SCOPE T_SYMBOL ',' T_NUMBER ';'
		{ compile_vpi_stmt_for_scope($2, $4); }

	| K_STMT_COV_OWNER T_NUMBER ';'
		{ compile_stmt_cov_owner($2); }

	| K_STMT_COV_POINT T_NUMBER ';'
		{ compile_stmt_cov_point($2); }

	| K_STMT_COV_AT T_NUMBER ';'
		{ compile_stmt_cov_at($2); }

	| K_VPI_3041_CONDITION T_NUMBER ',' T_SYMBOL ';'
		{ compile_vpi_3041_condition($2, $4, nullptr); }

	| K_VPI_3041_CONDITION T_NUMBER ',' argument ';'
		{ compile_vpi_3041_condition($2, nullptr, $4); }

	| K_VPI_3042_OPERAND T_NUMBER ',' T_NUMBER ',' T_SYMBOL ';'
		{ compile_vpi_3042_operand($2, $4, $6, nullptr); }

	| K_VPI_3042_OPERAND T_NUMBER ',' T_NUMBER ',' argument ';'
		{ compile_vpi_3042_operand($2, $4, nullptr, $6); }

	| K_VPI_3047_REPEAT T_NUMBER ',' T_SYMBOL ';'
		{ compile_vpi_3047_repeat($2, $4, nullptr); }

	| K_VPI_3047_REPEAT T_NUMBER ',' argument ';'
		{ compile_vpi_3047_repeat($2, nullptr, $4); }

  /* An explicit NBA repeat: assignment ID, both source locations, and
     the count expression when it has a VPI representation. */
	| K_VPI_NBA_REPEAT T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_vpi_nba_repeat($2, $4, $6, $8, $10, nullptr, nullptr); }

	| K_VPI_NBA_REPEAT T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_SYMBOL ';'
		{ compile_vpi_nba_repeat($2, $4, $6, $8, $10, $12, nullptr); }

	| K_VPI_NBA_REPEAT T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' argument ';'
		{ compile_vpi_nba_repeat($2, $4, $6, $8, $10, nullptr, $12); }


  /* Port information for scopes... currently this is just meta-data for VPI queries */

	| K_PORT_INFO T_NUMBER port_type T_NUMBER T_NUMBER T_STRING T_SYMBOL ';'
		{ compile_port_info( $2 /* port_index */, $3, $5 /* vpi_port_type */,
		                     $4 /* width */, $6 /*&name */, $7 /* buffer */ ); }

	| K_PORT_INFO T_NUMBER port_type T_NUMBER T_NUMBER T_STRING ';'
		{ compile_port_info( $2 /* port_index */, $3, $5 /* vpi_port_type */,
		                     $4 /* width */, $6 /*&name */, nullptr /* buffer */ ); }

	| K_PORT_INFO T_NUMBER port_type T_NUMBER T_STRING T_SYMBOL ';'
		{ compile_port_info( $2 /* port_index */, $3, 44, $4 /* width */,
		                     $5 /*&name */, $6 /* buffer */ ); }

	| K_PORT_INFO T_NUMBER port_type T_NUMBER T_STRING ';'
		{ compile_port_info( $2 /* port_index */, $3, 44, $4 /* width */,
		                     $5 /*&name */, nullptr /* buffer */ ); }

	| K_PORT_INFO_EVCD T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING T_STRING ';'
		{ compile_port_info_evcd($2, $3, $4, $5, $6, $7,
		                         0, 0, 0, nullptr, 0, 0, nullptr); }

	| K_PORT_INFO_EVCD T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING T_STRING
	  T_NUMBER T_NUMBER T_NUMBER T_SYMBOL T_NUMBER T_NUMBER T_SYMBOL ';'
		{ compile_port_info_evcd($2, $3, $4, $5, $6, $7,
		                         $8, $9, $10, $11, $12, $13, $14); }

  /* M12-6: the .modport directive carries optional "port" direction
     pairs after the modport name. */
	|         K_MODPORT T_STRING
		{ compile_modport_decl($2); }
	  modport_ports_opt ';'

	|         K_NETTYPE_DECL T_STRING T_STRING T_STRING ';'
		{ compile_nettype_decl($2, $3, $4); }

	|         K_VPI_PROCESS T_NUMBER ',' T_NUMBER ';'
		{ compile_vpi_process($2, $4, 0, false); }
	|         K_VPI_PROCESS T_NUMBER ',' T_NUMBER ',' T_NUMBER ';'
		{ compile_vpi_process($2, $4, $6, true); }
	|         K_VPI_PROPERTY_DECL T_STRING ';'
		{ compile_property_decl($2); }
	|         T_LABEL K_VPI_PROPERTY_DECL T_STRING ';'
		{ compile_property_decl_label($1, $3); }
	|         T_LABEL K_VPI_PROP_INST T_SYMBOL ';'
		{ compile_prop_inst($1, $3); }
	|         K_VPI_PROPERTY_FORMAL_DECL T_STRING T_NUMBER ';'
		{ compile_property_formal_decl($2, $3); }
	|         K_VPI_PROPERTY_FORMAL_TYPE T_NUMBER T_STRING ';'
		{ compile_property_formal_type($2, $3); }
	|         K_VPI_PROPERTY_FORMAL_EXPR T_NUMBER ',' T_NUMBER argument_opt ';'
		{ compile_property_formal_expr($2, $4, $5.argc, $5.argv); }
	|         K_VPI_PROPERTY_FORMAL_EVENT T_NUMBER ',' T_NUMBER ',' T_SYMBOL ';'
		{ compile_property_formal_event($2, $4, $6); }
	|         T_LABEL K_VPI_CLOCKING_DECL T_NUMBER T_STRING ';'
		{ compile_clocking_decl($1, $3, $4); }
	|         K_VPI_CLOCKING_DECL T_NUMBER T_STRING ';'
		{ compile_clocking_decl(0, $2, $3); }
	|         K_VPI_CLOCKING_PROPS T_NUMBER T_NUMBER ';'
		{ compile_clocking_props($2, $3); }
	|         K_VPI_CLOCKING_EVENT T_SYMBOL argument_opt ';'
		{ compile_clocking_event($2, $3.argc, $3.argv); }
	|         K_VPI_CLOCKING_PROPERTY_DECL T_STRING ';'
		{ compile_clocking_property_decl($2); }
	|         T_LABEL K_VPI_CLOCKING_PROPERTY_DECL T_STRING ';'
		{ compile_clocking_property_decl_label($1, $3); }
	|         T_LABEL K_VPI_CLOCKING_PROPERTY_FORMAL_EXPR T_NUMBER argument_opt ';'
		{ compile_clocking_property_formal_expr($1, $3, $4.argc, $4.argv); }
	|         T_LABEL K_VPI_CLOCKING_PROPERTY_FORMAL_EVENT T_NUMBER ',' T_SYMBOL ';'
		{ compile_clocking_property_formal_event($1, $3, $5); }
	|         T_LABEL K_VPI_CLOCKING_PROP_INST T_SYMBOL ';'
		{ compile_clocking_prop_inst($1, $3); }
	|         T_LABEL K_VPI_CLOCKING_SEQ_INST T_SYMBOL ';'
		{ compile_clocking_seq_inst($1, $3); }
	|         K_VPI_CLOCKING_IO_DECL T_NUMBER T_STRING T_STRING ';'
		{ compile_clocking_io_decl($2, $3, $4); }
	|         T_LABEL K_VPI_CLOCKING_IO_DECL T_NUMBER T_STRING T_STRING ';'
		{ compile_clocking_io_decl_label($1, $3, $4, $5, 0); }
	|         T_LABEL K_VPI_CLOCKING_IO_DECL T_NUMBER T_STRING T_STRING T_SYMBOL ';'
		{ compile_clocking_io_decl_label($1, $3, $4, $5, $6); }

	|         K_TYPEDEF T_STRING T_NUMBER T_STRING T_STRING ';'
		{ compile_typedef($2, $3, $4, $5); }

	|         K_VPI_IMPORT T_STRING T_STRING ';'
		{ compile_vpi_import($2, $3); }

	|         K_VPI_SEQ_DECL T_STRING ';'
		{ compile_seq_decl($2, 0); }
	|         T_LABEL K_VPI_SEQ_DECL T_STRING ';'
		{ compile_seq_decl_label($1, $3); }
	|         K_VPI_SEQ_DECL T_STRING T_SYMBOL ';'
		{ compile_seq_decl($2, $3); }
	|         T_LABEL K_VPI_SEQ_INST T_SYMBOL ';'
		{ compile_seq_inst($1, $3); }
	|         K_VPI_SEQ_FORMAL_DECL T_STRING T_NUMBER ';'
		{ compile_seq_formal_decl($2, $3); }
	|         K_VPI_SEQ_FORMAL_TYPE T_NUMBER T_STRING ';'
		{ compile_seq_formal_type($2, $3); }
	|         K_VPI_SEQ_FORMAL_EXPR T_NUMBER ',' T_NUMBER argument_opt ';'
		{ compile_seq_formal_expr($2, $4, $5.argc, $5.argv); }
	|         K_VPI_SEQ_FORMAL_EVENT T_NUMBER ',' T_NUMBER ',' T_SYMBOL ';'
		{ compile_seq_formal_event($2, $4, $6); }

	|         K_TIMESCALE T_NUMBER T_NUMBER';'
		{ compile_timescale($2, $3); }
	|         K_TIMESCALE '-' T_NUMBER T_NUMBER';'
		{ compile_timescale(-$3, $4); }
	|         K_TIMESCALE T_NUMBER '-' T_NUMBER';'
		{ compile_timescale($2, -$4); }
	|         K_TIMESCALE '-' T_NUMBER '-' T_NUMBER';'
		{ compile_timescale(-$3, -$5); }

  /* Thread statements declare a thread with its starting address. The
     starting address must already be defined. The .thread statement
     may also take an optional flag word. */

	|         K_THREAD T_SYMBOL ';'
		{ compile_thread($2, 0, 0, 0); }

	|         K_THREAD T_SYMBOL ',' T_SYMBOL ';'
		{ compile_thread($2, $4, 0, 0); }

	|         K_THREAD T_SYMBOL ',' T_SYMBOL ',' T_SYMBOL ';'
		{ compile_thread($2, $4, $6, 0); }

	|         K_THREAD T_SYMBOL ',' T_SYMBOL ',' T_SYMBOL ',' T_SYMBOL ';'
		{ compile_thread($2, $4, $6, $8); }

  /* Var statements declare a bit of a variable. This also implicitly
     creates a functor with the same name that acts as the output of
     the variable in the netlist. */

  | T_LABEL K_VAR local_flag storage_flag T_STRING ',' signed_t_number signed_t_number decl_init_opt ';'
      { compile_variable($1, $5, $7, $8, vpiLogicVar, false, $3, $4, $9); }

  | T_LABEL K_VAR_S local_flag storage_flag T_STRING ',' signed_t_number signed_t_number decl_init_opt ';'
      { compile_variable($1, $5, $7, $8, vpiLogicVar, true, $3, $4, $9); }

  | T_LABEL K_VAR_I local_flag storage_flag T_STRING ',' T_NUMBER T_NUMBER ';'
      { compile_variable($1, $5, $7, $8, vpiIntegerVar, true, $3, $4); }

  | T_LABEL K_VAR_TIME local_flag storage_flag T_STRING ',' signed_t_number signed_t_number ';'
      { compile_variable($1, $5, $7, $8, vpiTimeVar, false, $3, $4); }

  | T_LABEL K_VAR_2S local_flag storage_flag T_STRING ',' signed_t_number signed_t_number ';'
      { compile_variable($1, $5, $7, $8, vpiIntVar, true, $3, $4); }

  | T_LABEL K_VAR_2U local_flag storage_flag T_STRING ',' signed_t_number signed_t_number ';'
      { compile_variable($1, $5, $7, $8, vpiIntVar, false, $3, $4); }

  /* A `ref' subroutine formal (IEEE 1800-2017 13.5.2). It declares a
     name, not storage: %ref/bind points it at the caller's variable
     and every access is forwarded there. */
  | T_LABEL K_REF local_flag T_STRING ',' signed_t_number signed_t_number ';'
      { compile_ref_variable($1, $4, $6, $7, $3); }

  | T_LABEL K_REF_2S local_flag T_STRING ',' signed_t_number signed_t_number ';'
      { compile_ref_variable_2state($1, $4, $6, $7, $3); }

  /* The same, for a `ref' formal whose underlying type is real (R25
     stretch) -- msb/lsb are dummy fields here, unused by a real formal,
     kept only so the file-format shape matches K_REF's. */
  | T_LABEL K_REF_R local_flag T_STRING ',' signed_t_number signed_t_number ';'
      { (void)$6; (void)$7; compile_ref_variable_real($1, $4, $3); }

  | T_LABEL K_REF_STR local_flag T_STRING ',' signed_t_number signed_t_number ';'
      { (void)$6; (void)$7; compile_ref_variable_string($1, $4, $3); }

  | T_LABEL K_VAR_R storage_flag T_STRING ',' signed_t_number signed_t_number ';'
      { compile_var_real($1, $4, $3, 0); }

  /* Phase 63b/B1 (real impl): tgt-vvp emits the local_flag prefix
     (`*`) on synthetic iter NetNets for non-vector types (real/str/
     queue/cobj/darray); accept it here so the produced bytecode
     parses.  The flag is consumed but not used for anything beyond
     scope-dump suppression. */
  | T_LABEL K_VAR_R local_flag storage_flag T_STRING ',' signed_t_number signed_t_number ';'
      { (void)$3; compile_var_real($1, $5, $4, 0); }

  /* IEEE 1800 §6.12/§6.12.2: scalar shortreal variables are stored
     at binary32 precision; the .var/real32 record marks them. */
  | T_LABEL K_VAR_R32 storage_flag T_STRING ',' signed_t_number signed_t_number ';'
      { compile_var_real($1, $4, $3, 1); }

  | T_LABEL K_VAR_R32 local_flag storage_flag T_STRING ',' signed_t_number signed_t_number ';'
      { (void)$3; compile_var_real($1, $5, $4, 1); }

  | T_LABEL K_VAR_STR storage_flag T_STRING ';'
      { compile_var_string($1, $4, $3); }
  | T_LABEL K_VAR_STR local_flag storage_flag T_STRING ';'
      { (void)$3; compile_var_string($1, $5, $4); }

  | T_LABEL K_VAR_DARRAY storage_flag T_STRING ',' T_NUMBER signed_opt ';'
      { compile_var_darray($1, $4, $6, $3, $7); }
  | T_LABEL K_VAR_DARRAY local_flag storage_flag T_STRING ',' T_NUMBER signed_opt ';'
      { (void)$3; compile_var_darray($1, $5, $7, $4, $8); }

  /* New darray images carry their complete recursive Q/D/A declaration
     layout in a strict string suffix; the loader also accepts legacy D#N. */
  | T_LABEL K_VAR_DARRAY storage_flag T_STRING ',' T_NUMBER signed_opt ',' T_STRING ';'
      {
            char*container_type = $9 ? strdup($9) : 0;
            delete[] $9;
            compile_var_darray($1, $4, $6, $3, $7, 0, container_type);
      }
  | T_LABEL K_VAR_DARRAY local_flag storage_flag T_STRING ',' T_NUMBER signed_opt ',' T_STRING ';'
      {
            char*container_type = $10 ? strdup($10) : 0;
            delete[] $10;
            (void)$3;
            compile_var_darray($1, $5, $7, $4, $8, 0, container_type);
      }

  /* .var/darray with a trailing element class-type symbol: a dynamic array
     of an object-backed unpacked struct records its element type so nil
     elements can be lazily default-constructed on member access. */
  | T_LABEL K_VAR_DARRAY storage_flag T_STRING ',' T_NUMBER signed_opt ',' T_SYMBOL ';'
      { compile_var_darray($1, $4, $6, $3, $7, $9); }
  | T_LABEL K_VAR_DARRAY local_flag storage_flag T_STRING ',' T_NUMBER signed_opt ',' T_SYMBOL ';'
      { (void)$3; compile_var_darray($1, $5, $7, $4, $8, $10); }
  | T_LABEL K_VAR_DARRAY storage_flag T_STRING ',' T_NUMBER signed_opt ',' T_STRING ',' T_SYMBOL ';'
      {
            char*container_type = $9 ? strdup($9) : 0;
            delete[] $9;
            compile_var_darray($1, $4, $6, $3, $7, $11, container_type);
      }
  | T_LABEL K_VAR_DARRAY local_flag storage_flag T_STRING ',' T_NUMBER signed_opt ',' T_STRING ',' T_SYMBOL ';'
      {
            char*container_type = $10 ? strdup($10) : 0;
            delete[] $10;
            (void)$3;
            compile_var_darray($1, $5, $7, $4, $8, $12, container_type);
      }

  | T_LABEL K_VAR_QUEUE storage_flag T_STRING  ',' T_NUMBER signed_opt ';'
      { compile_var_queue($1, $4, $6, 0, $3, $7); }
  | T_LABEL K_VAR_QUEUE local_flag storage_flag T_STRING  ',' T_NUMBER signed_opt ';'
      { (void)$3; compile_var_queue($1, $5, $7, 0, $4, $8); }

  | T_LABEL K_VAR_QUEUE storage_flag T_STRING  ',' T_NUMBER signed_opt ',' T_STRING ';'
      {
            char*queue_type = $9 ? strdup($9) : 0;
            delete[] $9;
            compile_var_queue($1, $4, $6, queue_type, $3, $7);
      }
  | T_LABEL K_VAR_QUEUE local_flag storage_flag T_STRING  ',' T_NUMBER signed_opt ',' T_STRING ';'
      {
            char*queue_type = $10 ? strdup($10) : 0;
            delete[] $10;
            (void)$3;
            compile_var_queue($1, $5, $7, queue_type, $4, $8);
      }

  /* .var/queue with a trailing element class-type symbol: an object-backed
     unpacked-struct element records its element type so an absent element can
     be lazily default-constructed on member access (see .var/darray). */
  | T_LABEL K_VAR_QUEUE storage_flag T_STRING  ',' T_NUMBER signed_opt ',' T_STRING ',' T_SYMBOL ';'
      {
            char*queue_type = $9 ? strdup($9) : 0;
            delete[] $9;
            compile_var_queue($1, $4, $6, queue_type, $3, $7, $11);
      }
  | T_LABEL K_VAR_QUEUE local_flag storage_flag T_STRING  ',' T_NUMBER signed_opt ',' T_STRING ',' T_SYMBOL ';'
      {
            char*queue_type = $10 ? strdup($10) : 0;
            delete[] $10;
            (void)$3;
            compile_var_queue($1, $5, $7, queue_type, $4, $8, $12);
      }

  | T_LABEL K_VAR_COBJECT storage_flag T_STRING ';'
      { compile_var_cobject($1, $4, 0, $3); }
  | T_LABEL K_VAR_COBJECT local_flag storage_flag T_STRING ';'
      { compile_var_cobject($1, $5, 0, $4, false, false, $3); }

  | T_LABEL K_VAR_COBJECT storage_flag T_STRING ',' T_SYMBOL ';'
      { compile_var_cobject($1, $4, $6, $3); }
  | T_LABEL K_VAR_COBJECT local_flag storage_flag T_STRING ',' T_SYMBOL ';'
      { compile_var_cobject($1, $5, $7, $4, false, false, $3); }

  | T_LABEL K_VAR_VIF local_flag storage_flag T_STRING ';'
      { (void)$3; compile_var_cobject($1, $5, 0, $4, true); }
  | T_LABEL K_VAR_VIF local_flag storage_flag T_STRING ',' T_SYMBOL ';'
      { (void)$3; compile_var_cobject($1, $5, $7, $4, true); }
  | T_LABEL K_VAR_VIF_MODPORT local_flag storage_flag T_STRING ';'
      { (void)$3; compile_var_cobject($1, $5, 0, $4, true, true); }
  | T_LABEL K_VAR_VIF_MODPORT local_flag storage_flag T_STRING ',' T_SYMBOL ';'
      { (void)$3; compile_var_cobject($1, $5, $7, $4, true, true); }

  /* Net statements are similar to .var statements, except that they
     declare nets, and they have an input list. */

  | T_LABEL K_NET local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, vpiLogicVar, false, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET_S local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, vpiLogicVar, true, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET_2U local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, vpiIntVar, false, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET_2S local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, vpiIntVar, true, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET8 local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, -vpiLogicVar, false, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET8_2U local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, -vpiIntVar, false, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET8_S local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, -vpiLogicVar, true, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET8_2S local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net($1, $4, $6, $7, -vpiIntVar, true, $3, $9.cnt, $9.vect); }

  | T_LABEL K_NET_R local_flag T_STRING ',' signed_t_number signed_t_number
    ',' symbols_net ';'
      { compile_net_real($1, $4, $6, $7, $3, $9.cnt, $9.vect); }

  /* Arrayed versions of net directives. */

  | T_LABEL K_NET T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, vpiLogicVar, false, $9.cnt, $9.vect); }

  | T_LABEL K_NET_S T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, vpiLogicVar, true, $9.cnt, $9.vect); }

  | T_LABEL K_NET_2U T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, vpiIntVar, false, $9.cnt, $9.vect); }

  | T_LABEL K_NET_2S T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, vpiIntVar, true, $9.cnt, $9.vect); }

  | T_LABEL K_NET8 T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, -vpiLogicVar, false, $9.cnt, $9.vect); }

  | T_LABEL K_NET8_S T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, -vpiLogicVar, true, $9.cnt, $9.vect); }

  | T_LABEL K_NET8_2U T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, -vpiIntVar, false, $9.cnt, $9.vect); }

  | T_LABEL K_NET8_2S T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw($1, $3, $4, $6, $7, -vpiIntVar, true, $9.cnt, $9.vect); }

  | T_LABEL K_NET_R T_SYMBOL T_NUMBER ',' signed_t_number signed_t_number ','
    symbols_net ';'
      { compile_netw_real($1, $3, $4, $6, $7, $9.cnt, $9.vect); }

  /* Parameter statements come in a few simple forms. The most basic
     is the string parameter. */

	| T_LABEL K_PARAM_STR T_STRING T_NUMBER T_NUMBER T_NUMBER',' T_STRING ';'
		{ compile_param_string($1, $3, $8, $4, $5, $6); }

	| T_LABEL K_PARAM_TYPE T_STRING T_NUMBER T_NUMBER T_NUMBER',' T_STRING ';'
		{ compile_type_param($1, $3, $8, $4, $5, $6); }

	| T_LABEL K_PARAM_L T_STRING T_NUMBER T_NUMBER T_NUMBER',' T_SYMBOL ';'
		{ compile_param_logic($1, $3, $8, false, $4, $5, $6); }

	| T_LABEL K_PARAM_L T_STRING T_NUMBER T_NUMBER T_NUMBER',' '+' T_SYMBOL ';'
		{ compile_param_logic($1, $3, $9, true, $4, $5, $6 ); }

	| T_LABEL K_PARAM_REAL T_STRING T_NUMBER T_NUMBER T_NUMBER',' T_SYMBOL ';'
		{ compile_param_real($1, $3, $8, $4, $5, $6); }

	| T_LABEL K_PARAM_ASSIGN_L T_SYMBOL ';'
		{ compile_param_assign_logic($1, $3, false); }

	| T_LABEL K_PARAM_ASSIGN_L '+' T_SYMBOL ';'
		{ compile_param_assign_logic($1, $4, true); }

	| T_LABEL K_PARAM_ASSIGN_STR T_STRING ';'
		{ compile_param_assign_string($1, $3); }

	| T_LABEL K_PARAM_ASSIGN_REAL T_SYMBOL ';'
		{ compile_param_assign_real($1, $3); }

  /* Islands */

  | T_LABEL K_ISLAND T_SYMBOL ';'
      { compile_island($1, $3); }

  | T_LABEL K_PORT T_SYMBOL ',' T_SYMBOL ';'
      { compile_island_port($1, $3, $5); }

  | T_LABEL K_ISLAND_PORT_EVCD T_SYMBOL ',' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ';'
      { compile_island_port_evcd($1, $3, $5, $7, $9, $11, nullptr); }

  | T_LABEL K_ISLAND_PORT_EVCD T_SYMBOL ',' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_SYMBOL ';'
      { compile_island_port_evcd($1, $3, $5, $7, $9, $11, $13); }

  | K_EVCD_SOURCE T_SYMBOL ',' T_NUMBER ',' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ';'
      { compile_evcd_source($2, $4, $6, $8, $10); }

  | K_EVCD_PORT T_NUMBER ',' T_NUMBER ',' T_SYMBOL ';'
      { compile_evcd_component($2, $4, $6); }

  | T_LABEL K_IMPORT T_SYMBOL ',' T_SYMBOL ';'
      { compile_island_import($1, $3, $5); }

  | T_LABEL K_EXPORT T_SYMBOL ';'
      { compile_island_export($1, $3); }

  | K_RTRAN T_SYMBOL ',' T_SYMBOL T_SYMBOL tran_desc_opt ';'
      { compile_island_tranif(0, $2, $4, $5, 0, 1, $6); }

  | K_RTRANIF0 T_SYMBOL ',' T_SYMBOL T_SYMBOL ',' T_SYMBOL switch_user_opt tran_desc_opt ';'
      { compile_island_tranif(0, $2, $4, $5, $7, 1, $9, false, $8); }

  | K_RTRANIF1 T_SYMBOL ',' T_SYMBOL T_SYMBOL ',' T_SYMBOL switch_user_opt tran_desc_opt ';'
      { compile_island_tranif(1, $2, $4, $5, $7, 1, $9, false, $8); }

  | K_TRAN T_SYMBOL ',' T_SYMBOL T_SYMBOL tran_desc_opt ';'
      { compile_island_tranif(0, $2, $4, $5, 0, 0, $6); }

  | K_TRAN_PHYSICAL T_SYMBOL ',' T_SYMBOL T_SYMBOL tran_desc_opt ';'
      { compile_island_tranif(0, $2, $4, $5, 0, 0, $6, true); }

  | K_TRANIF0 T_SYMBOL ',' T_SYMBOL T_SYMBOL ',' T_SYMBOL switch_user_opt tran_desc_opt ';'
      { compile_island_tranif(0, $2, $4, $5, $7, 0, $9, false, $8); }

  | K_TRANIF1 T_SYMBOL ',' T_SYMBOL T_SYMBOL ',' T_SYMBOL switch_user_opt tran_desc_opt ';'
      { compile_island_tranif(1, $2, $4, $5, $7, 0, $9, false, $8); }

  | K_TRANVP T_NUMBER T_NUMBER T_NUMBER ',' T_SYMBOL ',' T_SYMBOL T_SYMBOL ';'
      {
	    if ($2 > UINT_MAX || $3 > UINT_MAX || $4 > UINT_MAX) {
		  yyerror("invalid tranvp island, endpoint or range");
		  compile_errors += 1;
		  free($6);
		  free($8);
		  free($9);
	    } else {
		  compile_island_tranvp($6, $8, $9, $2, $3, $4);
	    }
      }

  /* Other statements */

  | T_LABEL K_CLASS T_STRING '[' T_NUMBER ']'
      { compile_class_start($1, $3, 0, 0, $5); }
    class_properties_opt ';'
      { compile_class_done(); }

  /* A synthetic class definition for an unpacked STRUCT type. The
     marker matters for VALUE SEMANTICS: a struct-typed object copies
     by value wherever it is stored, while a class object copies as a
     handle. */
  | T_LABEL K_CLASS_STRUCT T_STRING '[' T_NUMBER ']'
      { compile_class_start($1, $3, 0, 0, $5);
        compile_class_mark_struct(); }
    class_properties_opt ';'
      { compile_class_done(); }

  | T_LABEL K_CLASS_UNION T_STRING '[' T_NUMBER ']'
      { compile_class_start($1, $3, 0, 0, $5);
        compile_class_mark_union(false); }
    class_properties_opt ';'
      { compile_class_done(); }

  | T_LABEL K_CLASS_UNION_TAGGED T_STRING '[' T_NUMBER ']'
      { compile_class_start($1, $3, 0, 0, $5);
        compile_class_mark_union(true); }
    class_properties_opt ';'
      { compile_class_done(); }

  | T_LABEL K_CLASS T_STRING T_STRING '[' T_NUMBER ']'
      { compile_class_start($1, $3, $4, 0, $6); }
    class_properties_opt ';'
      { compile_class_done(); }

  | T_LABEL K_CLASS T_STRING T_STRING T_STRING '[' T_NUMBER ']'
      { compile_class_start($1, $3, $4, $5, $7); }
    class_properties_opt ';'
      { compile_class_done(); }

  | enum_type
      { ; }

  /* Oh and by the way, empty statements are OK as well. */

  | ';'
  ;

class_properties_opt
  : class_properties
  |
  ;

class_properties
  : class_properties class_property
  | class_property
  ;

class_property
  : T_NUMBER ':' T_STRING ',' T_STRING dimensions_opt
      { compile_class_property($1, $3, $5, $6); }
  | K_COVGRP_WIDE_RANGE T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER
	  { std::vector<uint64_t> words = {$4, $5, $6, $7, $8, $9, $10, $11};
	    compile_class_covgrp_wide_range($2, $3, words); }
  | K_IMPLEMENTS T_STRING
      { compile_class_interface($2); }
  | K_STATIC_PROP T_NUMBER T_SYMBOL
      { compile_class_static_property($2, $3); }
  | K_CONSTRAINT_DEF T_STRING T_STRING T_NUMBER
	      { compile_class_constraint($2, $3, $4); }
  | K_CONSTRAINT_DEF T_STRING T_STRING
	      { compile_class_constraint($2, $3, 0); }
  | K_CONSTRAINT_DEP T_NUMBER T_NUMBER T_NUMBER
	{ compile_class_constraint_dep($2, $3, $4); }
  | K_CONSTRAINT_CALL T_NUMBER T_STRING T_STRING T_NUMBER T_NUMBER
      { compile_class_constraint_call($2, $3, $4, $5, $6); }
  | K_COVGRP_BIN T_NUMBER T_NUMBER T_NUMBER T_NUMBER covgrp_bin_tail
      { const std::vector<uint64_t>&v = *$6;
	if (v.empty())
	      compile_class_covgrp_bin($2, $3, $4, $5);
	else if (v.size() == 1)
	      compile_class_covgrp_bin($2, $3, $4, $5, v[0]);
	else if (v.size() == 3)
	      compile_class_covgrp_bin($2, $3, $4, $5,
				       v[0], v[1], v[2]);
	else if (v.size() == 11)
	      compile_class_covgrp_bin($2, $3, $4, $5,
		v[0], v[1], v[2], v[3], v[4], v[5], v[6],
		v[7], v[8], v[9], v[10]);
	else
	      yyerror("invalid .covgrp_bin metadata field count");
	delete $6;
      }
  | K_COVGRP_DYN_BIN T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING T_STRING covgrp_guard_opt
      { compile_class_covgrp_dyn_bin($2, $3, $4, $5, $6, $7, $8, $9, $10); }
  | K_COVGRP_DYN_BIN T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING T_STRING T_STRING covgrp_guard_opt
      { compile_class_covgrp_dyn_bin($2, $3, $4, $5, $6, $7, $8, $9,
				     $11, $10); }
  | K_COVGRP_DYN_TRANS T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING T_STRING T_STRING T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER
      { compile_class_covgrp_dyn_bin($2, $3, $4, $5, $6, $7, $8, $9,
				     $11, $10, $12, $13, $14, $15, $16); }
  | K_COVGRP_CROSS T_NUMBER T_NUMBER T_NUMBER T_NUMBER
      { compile_class_covgrp_cross($2, $3, $4, $5); }
  | K_COVGRP_CROSS_TERM T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER
      { compile_class_covgrp_cross_term($2, $3, $4, $5, $6, $7); }
  | K_COVGRP_CROSS_BIN T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING
	      { compile_class_covgrp_cross_bin($2, $3, $4, 4294967295ULL,
						$5, $6); }
  | K_COVGRP_CROSS_BIN T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING
	      { compile_class_covgrp_cross_bin($2, $3, $4, $5, $6, $7); }
  | K_COVGRP_ITEM T_NUMBER T_NUMBER T_NUMBER
      { compile_class_covgrp_item($2, $3, $4); }
  | K_COVGRP_ITEM T_NUMBER T_NUMBER T_NUMBER T_STRING
      { compile_class_covgrp_item($2, $3, $4, $5); }
  | K_COVGRP_ITEM T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING
      { compile_class_covgrp_item($2, $3, $4, $5, $6); }
  | K_COVGRP_ITEM T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING T_NUMBER
      { compile_class_covgrp_item($2, $3, $4, $5, $6, $7); }
  | K_COVGRP_OPTIONS T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER
      { compile_class_covgrp_options($2, $3, $4, $5, $6); }
  | K_COVGRP_OPTION_VALUES T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING T_STRING
      { compile_class_covgrp_option_values($2, $3, $4, $5, $6, $7); }
  | K_COVGRP_PER_INSTANCE T_NUMBER T_NUMBER
      { compile_class_covgrp_per_instance($2, $3); }
  | K_COVGRP_TYPE_WEIGHT T_NUMBER
      { compile_class_covgrp_type_weight($2); }
  | K_COVGRP_ITEM_TYPE_WEIGHT T_NUMBER T_NUMBER
      { compile_class_covgrp_item_type_weight($2, $3); }
  | K_COVGRP_ITEM_TYPE_WEIGHT_PROP T_NUMBER T_NUMBER
      { compile_class_covgrp_item_type_weight_prop($2, $3); }
  | K_COVGRP_ITEM_OPTIONS T_NUMBER T_NUMBER T_NUMBER
      { compile_class_covgrp_item_options($2, $3, $4); }
  | K_COVGRP_ITEM_OPTION_IRS T_NUMBER T_NUMBER T_STRING T_STRING
      { compile_class_covgrp_item_option_irs($2, $3, $4, $5); }
  | K_COVGRP_ITEM_OPTION_VALUES T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING
      { compile_class_covgrp_item_option_values($2, $3, $4, $5, 0, $6); }
  | K_COVGRP_ITEM_OPTION_VALUES T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_NUMBER T_STRING
      { compile_class_covgrp_item_option_values($2, $3, $4, $5, $6, $7); }
  | K_COVGRP_ITEM_GUARD T_NUMBER T_NUMBER
      { compile_class_covgrp_item_guard($2, $3); }
  | K_COVGRP_PARENT T_NUMBER
      { compile_class_covgrp_parent($2); }
  | K_COVGRP_EVENT T_NUMBER
      { compile_class_covgrp_event($2); }
  | K_COVGRP_EVENT T_NUMBER T_NUMBER
      { compile_class_covgrp_event($2, $3); }
  | K_COVGRP_SRC T_NUMBER T_NUMBER
      { compile_class_covgrp_src($2, $3); }
  | K_COVGRP_SRC_EXPR T_NUMBER T_STRING
      { compile_class_covgrp_sample_ir($2, $3); }
  ;

covgrp_bin_tail
  : { $$ = new std::vector<uint64_t>(); }
  | covgrp_bin_tail T_NUMBER
      { /* Retain one sentinel beyond the largest valid record. A malformed
           raw VVP line can contain arbitrarily many numeric fields; keeping
           all of them before diagnosing the field count would make loader
           memory proportional to the external metadata. */
	if ($1->size() < 12) $1->push_back($2);
	$$ = $1; }
  ;

covgrp_guard_opt
  : { $$ = 0xFFFFFFFFu; }
  | T_NUMBER { $$ = $1; }
  ;

/*
 * The syntax for dimensions allows the code generator to give the
 * accurate dimensions for the property. Preserve the ranges: fixed
 * array properties are stored inline, and whole-property open-array
 * arguments need both the nesting and declared bounds at runtime.
 */
dimensions_opt
  : dimensions
      { $$ = $1; }
  |   { $$ = 0; }
  ;

dimensions
  : dimensions dimension
      {
	    $1->insert($1->end(), $2->begin(), $2->end());
	    delete $2;
	    $$ = $1;
      }
  | dimension
      { $$ = $1; }
  ;

dimension
  : '[' signed_t_number ':' signed_t_number ']'
      {
	    $$ = new vector<pair<int,int> >;
	    $$->push_back(pair<int,int>((int)(int64_t)$2,
					(int)(int64_t)$4));
      }
  ;

class_member_dimensions
  : { $$ = new class_member_ranges; }
  | class_member_dimensions dimension
      {
	    $$ = $1;
	    $$->push_back({false, $2->front().first, $2->front().second});
	    delete $2;
      }
  | class_member_dimensions '[' ']'
      {
	    $$ = $1;
	    $$->push_back({true, 0, 0});
      }
  ;

  /* Enumeration types */
enum_type
  : T_LABEL K_ENUM2 '(' T_NUMBER ')' enum_type_names_opt ';'
      { compile_enum2_type($1, $4, false, $6); }
  | T_LABEL K_ENUM2_S '(' T_NUMBER ')' enum_type_names_opt ';'
      { compile_enum2_type($1, $4, true, $6); }
  | T_LABEL K_ENUM4 '(' T_NUMBER ')' enum_type_names_opt ';'
      { compile_enum4_type($1, $4, false, $6); }
  | T_LABEL K_ENUM4_S '(' T_NUMBER ')' enum_type_names_opt ';'
      { compile_enum4_type($1, $4, true, $6); }
  | T_LABEL K_ENUM_BASE T_NUMBER ';'
      { compile_enum_base_type($1, $3); }
  ;

enum_type_names_opt
  : enum_type_names
      { $$ = $1; }
  |
      { $$ = new list<struct enum_name_s>; }
  ;

enum_type_names
  : enum_type_name
      { list<struct enum_name_s>*tmp = new list<struct enum_name_s>;
	tmp->push_back($1);
	$$ = tmp;
      }
  | enum_type_names ',' enum_type_name
      { list<struct enum_name_s>*tmp = $1;
	tmp->push_back($3);
	$$ = tmp;
      }
  ;

enum_type_name
  : T_STRING T_NUMBER
      { $$.text = $1; $$.val2 = $2; $$.val4 = 0; }
  | T_STRING T_VECTOR
      { $$.text = $1; $$.val2 = 0; $$.val4 = $2.text; }
  ;

local_flag
  : '*' { $$ = true; }
  |     { $$ = false; }
  ;

storage_flag
  : '!' { $$ = -1; }
  | '^' { $$ = 1; }
  |     { $$ = 0; }
  ;

/* An '@' after a four-state variable's bounds marks a variable whose
   declaration has an initializer. The target uses this to keep the
   time-zero delivery in the initialization-event region. */
decl_init_opt
  : '@' { $$ = 1; }
  |     { $$ = 0; }
  ;

/* Plain .array also has the historical alias form
     .array "name", source_symbol;
   so an empty lifetime nonterminal before T_STRING makes the parser commit
   to that alias after seeing the comma and reject ordinary four-state array
   declarations whose next token is a number. Keep the unmarked legacy
   productions above and use this nonempty form only for new lifetime-marked
   records. */
array_storage_flag
  : '!' { $$ = -1; }
  | '^' { $$ = 1; }
  ;

  /* Optional element-signedness marker on .var/darray and .var/queue
     declarations. A trailing '+' means the (integral) element type is
     signed; absence means unsigned, so older assembly stays valid. */
signed_opt
  : '+' { $$ = true; }
  |     { $$ = false; }
  ;

reduce_signed_xz_opt
  : ',' T_NUMBER
      {
	    if ($2 > 1) {
		  yyerror("invalid .reduce signed X/Z flag (expected 0 or 1)");
		  compile_errors += 1;
	    }
	    $$ = $2 == 1;
      }
  |     { $$ = false; }
  ;

shift_flags_opt
  : T_NUMBER ',' { $$ = $1; }
  |              { $$ = 0; }
  ;

  /* There are a few places where the label is optional. This rule
     returns the label value if present, or 0 if not. */

label_opt
	: T_LABEL { $$ = $1; }
	|         { $$ = 0; }
	;

  /* The optional source description of a .tran/.tranif switch, used in
     run-time diagnostics (a network that never settles, #3472). */

tran_desc_opt
	: ',' T_STRING { $$ = $2; }
	|              { $$ = 0; }
	;

  /* The optional ".user" flag of a conditional switch: the switch
     connects a user-defined nettype, so an X/Z control turns it off
     (IEEE 1800 4.9.5) instead of injecting X into both nets. */

switch_user_opt
	: K_SWITCH_USER { $$ = 1; }
	|               { $$ = 0; }
	;

operands_opt
	: operands { $$ = $1; }
	|          { $$ = 0; }
	;

operands
	: operands ',' operand
		{ comp_operands_t opa = $1;
		  assert(opa->argc < 3);
		  assert($3->argc == 1);
		  opa->argv[opa->argc] = $3->argv[0];
		  opa->argc += 1;
		  free($3);
		  $$ =  opa;
		}
	| operand
		{ $$ = $1; }
	;

operand
  : symbol
      { comp_operands_t opa = static_cast<comp_operands_t>
                                         (calloc(1, sizeof(struct comp_operands_s)));
	opa->argc = 1;
	opa->argv[0].ltype = L_SYMB;
	opa->argv[0].symb = $1;
	$$ = opa;
      }
  | T_NUMBER
      { comp_operands_t opa = static_cast<comp_operands_t>
                                         (calloc(1, sizeof(struct comp_operands_s)));
	opa->argc = 1;
	opa->argv[0].ltype = L_NUMB;
	opa->argv[0].numb = $1;
	$$ = opa;
      }
  | T_STRING
      { comp_operands_t opa = static_cast<comp_operands_t>
                                         (calloc(1, sizeof(struct comp_operands_s)));
	opa->argc = 1;
	opa->argv[0].ltype = L_STRING;
	opa->argv[0].text = $1;
	$$ = opa;
      }
  ;


  /* The argument_list is a list of vpiHandle objects that can be
     passed to a %vpi_call statement (and hence built into a
     vpiCallSysTask handle). We build up an arbitrary sized list with
     the struct argv_s type.

     Each argument of the call is represented as a vpiHandle
     object.  If the argument is a symbol, the symbol name will be
     kept, until the argument_list is complete.  Then, all symbol
     lookups will be attempted.  Postponed lookups will point into the
     resulting $$->argv.
     If it is some other supported object, the necessary
     vpiHandle object is created to support it. */

argument_opt
	: ',' argument_list
		{
		  argv_sym_lookup(&$2);
		  $$ = $2;
		}
	| /* empty */
		{ struct argv_s tmp;
		  argv_init(&tmp);
		  $$ = tmp;
		}
	;

argument_list
  : argument
      { struct argv_s tmp;
	argv_init(&tmp);
	argv_add(&tmp, $1);
	$$ = tmp;
      }
  | argument_list ',' argument
      { struct argv_s tmp = $1;
	argv_add(&tmp, $3);
	$$ = tmp;
      }
  | T_SYMBOL
      { struct argv_s tmp;
	argv_init(&tmp);
	argv_sym_add(&tmp, $1);
	$$ = tmp;
      }
  | argument_list ',' T_SYMBOL
      { struct argv_s tmp = $1;
	argv_sym_add(&tmp, $3);
	$$ = tmp;
      }
  ;

  /* Alias operands can only be expression labels or literal bounds. */
alias_arguments
  : T_SYMBOL
      { argv_init(&$$); argv_sym_add(&$$, $1); }
  | alias_arguments ',' T_SYMBOL
      { $$ = $1; argv_sym_add(&$$, $3); }
  | alias_arguments ',' T_VECTOR
      { $$ = $1; argv_add(&$$, vpip_make_binary_const($3.idx, $3.text));
        free($3.text); }
  ;

argument
  : constant_argument { $$ = $1; }
  | symbol_access { $$ = $1; }
  ;

constant_argument
  : T_STRING
      { $$ = vpip_make_string_const($1); }
  | T_VECTOR
      { $$ = vpip_make_binary_const($1.idx, $1.text);
	free($1.text);
      }
  ;

symbol_access
  : K_A '<' T_SYMBOL ',' T_NUMBER '>'
      { $$ = vpip_make_vthr_A($3, $5); }
  | K_A '<' T_SYMBOL ',' T_SYMBOL '>'
      { $$ = vpip_make_vthr_A($3, $5); }
  | K_A '<' T_SYMBOL ',' symbol_access '>'
      { $$ = vpip_make_vthr_A($3, $5); }
  | K_PV '<' T_SYMBOL ',' T_NUMBER ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, $5, $7); }
  | K_PV '<' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, $5, $7, $9 != 0); }
  | K_PV '<' T_SYMBOL ',' '-' T_NUMBER ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, -$6, $8); }
  | K_PV '<' T_SYMBOL ',' '-' T_NUMBER ',' T_NUMBER ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, -$6, $8, $10 != 0); }
  | K_PV '<' T_SYMBOL ',' T_SYMBOL ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, $5, $7); }
  | K_PV '<' T_SYMBOL ',' T_SYMBOL ',' T_NUMBER ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, $5, $7, $9 != 0); }
  | K_PV '<' T_SYMBOL ',' symbol_access ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, $5, $7); }
  | K_PV '<' T_SYMBOL ',' symbol_access ',' T_NUMBER ',' T_NUMBER '>'
      { $$ = vpip_make_PV($3, $5, $7, $9 != 0); }
  | K_APV '<' T_SYMBOL ',' T_NUMBER '>'
      { $$ = vpip_make_vthr_DW($3, $5); }
  | K_APV '<' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER '>'
      { $$ = vpip_make_vthr_APV($3, $5, $7, $9); }
  | K_PS '<' symbol_access ',' T_SYMBOL '>'
      { $$ = $3; vpip_bind_part_typespec($$, $5); }
  | K_PC '<' T_VECTOR ',' T_SYMBOL '>'
      { $$ = vpip_make_binary_const($3.idx, $3.text, $5); free($3.text); }
  | K_CPS '<' T_SYMBOL ',' numbers '>'
      /* L33: numbers is 1 index for a direct property (obj.s) and more
         for a nested chain (obj.inner.s -> [inner_idx, s_idx]); see the
         vpip_make_cobject_property_string_var doc comment. */
      { $$ = vpip_make_cobject_property_string_var($3, $5.cnt, $5.nvec); }
  | K_CPS '<' T_SYMBOL ',' numbers ',' T_SYMBOL '>'
      /* #2745: an element of a string-array property; the trailing handle
         (a vec4 stack reference) holds the element index. */
      { $$ = vpip_make_cobject_property_string_elem($3, $5.cnt, $5.nvec, $7); }
  | K_CPV '<' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' numbers '>'
      /* L34: chain (numbers) moved to the END, after width/signed --
         unlike K_CPS above, K_CPV has two trailing fixed fields, and a
         number-list positioned before them would be genuinely LALR(1)
         ambiguous (the parser can't decide whether the next T_NUMBER
         continues the chain or starts the fixed fields). numbers
         followed only by '>' is unambiguous, same as K_CPS. */
      { $$ = vpip_make_cobject_property_vec_var($3, $5, $7, $9.cnt, $9.nvec); }
  | K_CPV '<' T_SYMBOL ',' T_NUMBER ',' T_NUMBER ',' numbers ',' T_SYMBOL '>'
      /* #2475: an element of a fixed-array property; the trailing handle
         (a vec4 stack reference) holds the element index. */
      { $$ = vpip_make_cobject_property_vec_elem($3, $5, $7, $9.cnt, $9.nvec, $11); }
  | K_CPR '<' T_SYMBOL ',' numbers '>'
      /* L35: real class property handle (mirrors K_CPS). */
      { $$ = vpip_make_cobject_property_real_var($3, $5.cnt, $5.nvec); }
  | K_CPR '<' T_SYMBOL ',' numbers ',' T_SYMBOL '>'
      /* #2745-style element of a real-array property; trailing handle holds index. */
      { $$ = vpip_make_cobject_property_real_elem($3, $5.cnt, $5.nvec, $7); }
  | K_PE '<' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER ',' T_NUMBER '>'
      /* Object and index stack depths, VPI scalar type and width, flags
         (signed, two-state, signed index, queue, bare queue), capacity. */
      {
	    $$ = vpip_make_positional_element($3, $5, $7, $9, $11, $13);
	    if (!$$) {
		  yyerror("invalid positional VPI element argument");
		  compile_errors += 1;
		  YYERROR;
	    }
      }
  ;

  /* functor operands can only be a list of symbols. */
symbols
	: symbol
		{ struct symbv_s obj;
		  symbv_init(&obj);
		  symbv_add(&obj, $1);
		  $$ = obj;
		}
	| symbols ',' symbol
		{ struct symbv_s obj = $1;
		  symbv_add(&obj, $3);
		  $$ = obj;
		}
	;


delay_operand
	: T_NUMBER
		{ $$ = {nullptr, nullptr, $1, false}; }
	| symbol T_NUMBER
		{ $$ = {$1.text, nullptr, $2, false}; }
	| symbol '[' delay_member_path ']' T_NUMBER
		{ $$ = {$1.text, $3, $5, false}; }
	| '-'
		{ $$ = {nullptr, nullptr, 0, true}; }
	;

delay_member_path
	: T_NUMBER
		{ $$ = new std::vector<uint64_t>{$1}; }
	| delay_member_path ',' T_NUMBER
		{ $$ = $1; $$->push_back($3); }
	;

delay_expr_operand
	: T_NUMBER
		{ $$ = {nullptr, $1, 't'}; }
	| T_STRING symbol
		{ $$ = {$2.text, 0, $1[0] && !$1[1] ? $1[0] : '?'};
		  free($1);
		}
	;

delay_expr_decay_opt
	: %empty
		{ $$ = {nullptr, 0, 0}; }
	| ',' delay_expr_operand
		{ $$ = $2; }
	;

numbers
	: T_NUMBER
		{ struct numbv_s obj;
		  numbv_init(&obj);
		  numbv_add(&obj, $1);
		  $$ = obj;
		}
	| numbers ',' T_NUMBER
		{ struct numbv_s obj = $1;
		  numbv_add(&obj, $3);
		  $$ = obj;
		}
	;


symbols_net
	: symbol_opt
		{ struct symbv_s obj;
		  symbv_init(&obj);
		  symbv_add(&obj, $1);
		  $$ = obj;
		}
	| symbols_net ',' symbol_opt
		{ struct symbv_s obj = $1;
		  symbv_add(&obj, $3);
		  $$ = obj;
		}
	;

  /* In some cases, simple pointer arithmetic is allowed. In
     particular, functor vectors can be indexed with the [] syntax,
     with values from 0 up. */

symbol
	: T_SYMBOL
		{ $$.text = $1;
		  $$.idx = 0;
		}
	;

symbol_opt
	: symbol
		{ $$ = $1; }
	|
		{ $$.text = 0;
		  $$.idx = 0;
		}
	;

  /* This rule is invoked within the rule for a modpath statement. The
     beginning of that run has already created the modpath dst object
     and saved it in the modpath_dst variable. The modpath_src rule,
     then simply needs to attach the items it creates. */
modpath_src_list
        : modpath_src_item
        | modpath_src_list ',' modpath_src_item
        ;

modpath_src_item
        : modpath_src modpath_pulse_opt
        | modpath_src '[' T_NUMBER T_NUMBER T_NUMBER T_NUMBER ']'
            { compile_modpath_src_part(modpath_dst, $3, $4, $5, $6); }
          modpath_pulse_opt
        ;

  /* IEEE 1800 30.7.1 PATHPULSE$ reject and error limits. */
modpath_pulse_opt
        : /* empty */
        | '/' T_NUMBER T_NUMBER
            { compile_modpath_src_pulse(modpath_dst, $2, $3); }
        ;

port_type
        : K_PORT_INPUT { $$ = vpiInput; }
        | K_PORT_OUTPUT { $$ = vpiOutput; }
        | K_PORT_INOUT  { $$ = vpiInout; }
        | K_PORT_MIXED  { $$ = vpiMixedIO; }
        | K_PORT_NODIR  { $$ = vpiNoDirection; }
        ;

  /* M12-6: optional "port" direction pairs on a .modport directive,
     appended to the modport declared by the enclosing statement. */
modport_ports_opt
        : /* empty */
        | modport_ports_opt T_STRING T_NUMBER
                { compile_modport_port($2, $3); }
        ;

pathexpr_string_list
        : T_STRING { pathexpr_strings.push_back($1); }
        | pathexpr_string_list T_STRING { pathexpr_strings.push_back($2); }
        ;

tchk_term
        : T_SYMBOL T_NUMBER signed_t_number T_NUMBER
                { compile_tchk_term(tchk_cur, $1, $2 != 0, $3, $4, 0, 0); }
        | T_SYMBOL T_NUMBER signed_t_number T_NUMBER '?' T_SYMBOL T_STRING
                { compile_tchk_term(tchk_cur, $1, $2 != 0, $3, $4, $6, $7); }
        | T_SYMBOL T_NUMBER signed_t_number T_NUMBER '?' T_NUMBER T_STRING
                { compile_tchk_term(tchk_cur, $1, $2 != 0, $3, $4, 0, $7); }
        | T_NUMBER T_NUMBER T_NUMBER T_NUMBER
                { compile_tchk_term(tchk_cur, 0, false, 0, 0, 0, 0); }
        ;

tchk_limits
        : /* empty */
        | tchk_limits T_SYMBOL T_SYMBOL
                { compile_tchk_limit(tchk_cur, $2, $3, 0); }
        | tchk_limits T_SYMBOL T_SYMBOL '/' T_SYMBOL
                { compile_tchk_limit(tchk_cur, $2, $3, $5); }
        ;

tchk_notifier
        : T_SYMBOL { compile_tchk_notifier(tchk_cur, $1); }
        | T_NUMBER
        ;

modpath_condition_text_opt
        : /* empty */ { $$ = 0; }
        | T_STRING { $$ = $1; }
        ;

modpath_src
  : symbol '(' numbers ')' symbol
      { compile_modpath_src(modpath_dst, 0, $1, $3, 0, $5, false); }
  | symbol '(' numbers '?' ')' symbol
      { compile_modpath_src(modpath_dst, 0, $1, $3, 0, $6, true); }
  | symbol '(' numbers '?' symbol modpath_condition_text_opt ')' symbol
      { compile_modpath_src(modpath_dst, 0, $1, $3, $5, $8, $6);
	if ($6) free($6); }
  | symbol '+' '(' numbers ')' symbol
      { compile_modpath_src(modpath_dst, '+', $1, $4, 0, $6, false); }
  | symbol '+' '(' numbers '?' ')' symbol
      { compile_modpath_src(modpath_dst, '+', $1, $4, 0, $7, true); }
  | symbol '+' '(' numbers '?' symbol modpath_condition_text_opt ')' symbol
      { compile_modpath_src(modpath_dst, '+', $1, $4, $6, $9, $7);
	if ($7) free($7); }
  | symbol '-' '(' numbers ')' symbol
      { compile_modpath_src(modpath_dst, '-', $1, $4, 0, $6, false); }
  | symbol '-' '(' numbers '?' ')' symbol
      { compile_modpath_src(modpath_dst, '-', $1, $4, 0, $7, true); }
  | symbol '-' '(' numbers '?' symbol modpath_condition_text_opt ')' symbol
      { compile_modpath_src(modpath_dst, '-', $1, $4, $6, $9, $7);
	if ($7) free($7); }
  | symbol '*' '(' numbers ')' symbol
      { compile_modpath_src(modpath_dst, '*', $1, $4, 0, $6, false); }
  | symbol '*' '(' numbers '?' symbol modpath_condition_text_opt ')' symbol
      { compile_modpath_src(modpath_dst, '*', $1, $4, $6, $9, $7);
	if ($7) free($7); }
  ;

udp_table
	: T_STRING
		{ $$ = compile_udp_table(0x0, $1); }
	| udp_table ',' T_STRING
		{ $$ = compile_udp_table($1,  $3); }
	;

signed_t_number
	: T_NUMBER     { $$ = $1; }
	| '-' T_NUMBER { $$ = -$2; }
	;

delay
	: '(' T_NUMBER ')'
		{ $$ = new vvp_delay_t($2, $2); }
	| '(' T_NUMBER ',' T_NUMBER ')'
		{ $$ = new vvp_delay_t($2, $4); }
	| '(' T_NUMBER ',' T_NUMBER ',' T_NUMBER ')'
		{ $$ = new vvp_delay_t($2, $4, $6); }
	;

%%

int compile_design(const char*path)
{
      yypath = path;
      yyline = 1;
      yyin = fopen(path, "r");
      if (yyin == 0) {
	    fprintf(stderr, "%s: Unable to open input file.\n", path);
	    return -1;
      }

      int rc = yyparse();
      fclose(yyin);
      if (rc == 0)
	    compile_link_island_resolvers();
      return rc;
}
