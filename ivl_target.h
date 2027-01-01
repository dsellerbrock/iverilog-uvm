#ifndef IVL_ivl_target_H
#define IVL_ivl_target_H
/*
 * Copyright (c) 2000-2021 Stephen Williams (steve@icarus.com)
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

# include  <inttypes.h>
# include  <stddef.h>
# include  <stdbool.h>

/* Re the _CLASS define: clang++ wants this to be class to match the
 * definition, but clang (the C) compiler needs it to be a struct
 * since class is not defined in C. They are effectively both pointers
 * to an object so everything works out. */

#ifdef __cplusplus
#define _BEGIN_DECL extern "C" {
#define _END_DECL }
#define _CLASS class
#else
#define _BEGIN_DECL
#define _END_DECL
#define _CLASS struct
#endif

#ifndef __GNUC__
# define __attribute__(x)
#endif

#if defined(__cplusplus) && defined(_MSC_VER)
# define ENUM_UNSIGNED_INT : unsigned int
#else
# define ENUM_UNSIGNED_INT
#endif

_BEGIN_DECL

/*
 * This header file describes the API for the loadable target
 * module. The main program can load these modules and access the
 * functions within the loaded module to implement the backend
 * behavior.
 *
 * The interface is divided into two parts: the entry points within
 * the core that are called by the module, and the entry points in
 * the module that are called by the core. It is the latter that
 * causes the module to be invoked in the first place, but most of the
 * interesting information about the design is accessed through the
 * various access functions that the modules calls into the core.
 */


/*
 * In order to grab onto data in the design, the core passes cookies
 * to the various functions of the module. These cookies can in turn
 * be passed to access functions in the core to get more detailed
 * information.
 *
 * The following typedefs list the various cookies that may be passed
 * around.
 *
 * ivl_array_t
 *    This object represents an array that can be a memory or a net
 *    array. (They are the same from the perspective of ivl_target.h.)
 *
 * ivl_branch_t
 *    this object represents an analog branch.
 *
 * ivl_design_t
 *    This object represents the entire elaborated design. Various
 *    global properties and methods are available from this.
 *
 * ivl_event_t
 *    This object represents an event node. An event node stands for
 *    named events written explicitly in the Verilog, and net events
 *    that are implicit when @ statements are used.
 *
 * ivl_expr_t
 *    This object represents a node of an expression. If the
 *    expression has sub-expressions, they can be accessed from
 *    various method described below. The ivl_expr_type method in
 *    particular gets the type of the node in the form of an
 *    ivl_expr_type_t enumeration value.
 *
 *    Objects of this type represent expressions in processes.
 *    Structural expressions are instead treated as logic gates.
 *
 * ivl_island_t
 *    Certain types of objects may belong to islands. The island that
 *    they belong to is represented by the ivl_island_t cookie. To
 *    know if objects belong to the same island, it is sufficient to
 *    compare island cookies. If a==b, then island a is the same as
 *    island b.
 *
 * ivl_lpm_t
 *    This object is the base class for all the various LPM type
 *    device nodes. This object carries a few base properties
 *    (including a type) including a handle to the specific type.
 *
 * ivl_net_logic_t
 *    This object represents various built in logic devices. In fact,
 *    this includes just about every directional device that has a
 *    single output, including logic gates and nmos, pmos and cmos
 *    devices. There is also the occasional Icarus Verilog creation.
 *    What is common about these devices is that they are
 *    bitwise. That is, when fed a vector, they produce a vector
 *    result where each bit of the output is made only from the same
 *    bits in the vector inputs.
 *
 * ivl_nexus_t
 *    Structural links within an elaborated design are connected
 *    together at each bit. The connection point is a nexus, so pins
 *    of devices refer to an ivl_nexus_t. Furthermore, from a nexus
 *    there are backward references to all the device pins that point
 *    to it.
 *
 * ivl_parameter_t
 *    Scopes have zero or more parameter objects that represent
 *    parameters that the source defined. The parameter has a value
 *    that is fully elaborated, with defparams and other parameter
 *    overrides taken care of.
 *
 * ivl_process_t
 *    A Verilog process is represented by one of these. A process may
 *    be an "initial" or an "always" process. These come from initial
 *    or always statements from the Verilog source.
 *
 * ivl_scope_t
 *    Elaborated scopes within a design are represented by this
 *    type. Objects of this type also act as containers for scoped
 *    objects such as signals.
 *
 * ivl_statement_t
 *    Statements within processes are represented by one of these. The
 *    ivl_process_t object holds one of these, but a statement may in
 *    turn contain other statements.
 *
 * ivl_switch_t
 *    Switches are the tran/tranif devices in the design.
 *
 * -- A Note About Bit Sets --
 * Some objects hold a value as an array of bits. In these cases there
 * is some method that retrieves the width of the value and another
 * that returns a "char*". The latter is a pointer to the least
 * significant bit value. Bit values are represented by the characters
 * '0', '1', 'x' and 'z'. Strengths are stored elsewhere.
 *
 * -- A Note About Names --
 * The names of objects are complete, hierarchical names. That is,
 * they include the instance name of the module that contains them.
 *
 * basenames are the name of the object without the containing
 * scope. These names are unique within a scope, but not necessarily
 * throughout the design.
 */
typedef struct ivl_array_s    *ivl_array_t;
typedef struct ivl_branch_s   *ivl_branch_t;
typedef struct ivl_delaypath_s*ivl_delaypath_t;
typedef struct ivl_design_s   *ivl_design_t;
typedef _CLASS ivl_discipline_s*ivl_discipline_t;
typedef const _CLASS netenum_t*ivl_enumtype_t;
typedef struct ivl_event_s    *ivl_event_t;
typedef struct ivl_expr_s     *ivl_expr_t;
typedef struct ivl_island_s   *ivl_island_t;
typedef struct ivl_lpm_s      *ivl_lpm_t;
typedef struct ivl_lval_s     *ivl_lval_t;
typedef struct ivl_force_lhs_s*ivl_force_lhs_t;

/* IEEE 1800 streaming `with [array_range_expression]' selector carried on
 * one assignment l-value.  NONE is the ordinary unbounded stream operand;
 * INDEX, RANGE, UP and DOWN correspond to [i], [l:r], [b+:w] and [b-:w]. */
typedef enum ivl_stream_range_e {
      IVL_STREAM_RANGE_NONE = 0,
      IVL_STREAM_RANGE_INDEX,
      IVL_STREAM_RANGE_RANGE,
      IVL_STREAM_RANGE_UP,
      IVL_STREAM_RANGE_DOWN
} ivl_stream_range_t;
typedef struct ivl_net_const_s*ivl_net_const_t;
typedef struct ivl_net_logic_s*ivl_net_logic_t;
typedef struct ivl_nettype_s*ivl_nettype_t;
typedef struct ivl_udp_s      *ivl_udp_t;
typedef _CLASS ivl_nature_s   *ivl_nature_t;
typedef struct ivl_net_probe_s*ivl_net_probe_t;
typedef struct ivl_nexus_s    *ivl_nexus_t;
typedef struct ivl_nexus_ptr_s*ivl_nexus_ptr_t;
typedef struct ivl_parameter_s*ivl_parameter_t;
typedef struct ivl_process_s  *ivl_process_t;
typedef struct ivl_scope_s    *ivl_scope_t;
typedef struct ivl_signal_s   *ivl_signal_t;
typedef struct ivl_port_info_s*ivl_port_info_t;
typedef struct ivl_switch_s   *ivl_switch_t;
typedef struct ivl_contassign_s*ivl_contassign_t;
typedef struct ivl_alias_stmt_s*ivl_alias_stmt_t;
typedef const struct ivl_alias_operand_s*ivl_alias_operand_t;

/* Selectors of a source-level net alias operand. FIRST is the declared
   index, the declared left bound/base for a range, or the packed offset for
   a member. SECOND is the declared right bound for a part select, the width
   for an indexed part select, or the declared width for a member. MEMBER and
   MEMBER_TYPE describe member selectors. */
typedef enum ivl_alias_select_type_e {
      IVL_ALIAS_INDEX = 0,
      IVL_ALIAS_PART = 1,
      IVL_ALIAS_INDEXED_UP = 2,
      IVL_ALIAS_INDEXED_DOWN = 3,
      IVL_ALIAS_MEMBER = 4,
      IVL_ALIAS_UNPACKED_MEMBER = 5
} ivl_alias_select_type_t;

typedef const _CLASS ivl_type_s*ivl_type_t;

typedef struct ivl_alias_select_s {
      ivl_alias_select_type_t type;
      long first;
      long second;
      const char* member;
      ivl_type_t member_type;
} ivl_alias_select_t;
typedef struct ivl_defparam_s*ivl_defparam_t;
typedef struct ivl_tchk_s     *ivl_tchk_t;
typedef struct ivl_memory_s   *ivl_memory_t; //XXXX __attribute__((deprecated));
typedef struct ivl_statement_s*ivl_statement_t;

/*
 * These are types that are defined as enumerations. These have
 * explicit values so that the binary API is a bit more resilient to
 * changes and additions to the enumerations.
 */

typedef enum ivl_dis_domain_e {
      IVL_DIS_NONE       = 0,
      IVL_DIS_DISCRETE   = 1,
      IVL_DIS_CONTINUOUS = 2
} ivl_dis_domain_t;

typedef enum ivl_drive_e ENUM_UNSIGNED_INT {
      IVL_DR_HiZ    = 0,
      IVL_DR_SMALL  = 1,
      IVL_DR_MEDIUM = 2,
      IVL_DR_WEAK   = 3,
      IVL_DR_LARGE  = 4,
      IVL_DR_PULL   = 5,
      IVL_DR_STRONG = 6,
      IVL_DR_SUPPLY = 7
} ivl_drive_t;

/* This is the type of an ivl_expr_t object. The explicit numbers
   allow additions to the enumeration without causing values to shift
   and incompatibilities to be introduced. */
typedef enum ivl_expr_type_e {
      IVL_EX_NONE = 0,
      IVL_EX_ARRAY = 18,
      IVL_EX_BACCESS= 19,
      IVL_EX_BINARY = 2,
      IVL_EX_CONCAT = 3,
      IVL_EX_DELAY = 20,
      IVL_EX_ENUMTYPE = 21,
      IVL_EX_EVENT  = 17,
      IVL_EX_MEMORY = 4,
      IVL_EX_NEW    = 23,
      IVL_EX_NULL   = 22,
      IVL_EX_NUMBER = 5,
      IVL_EX_ARRAY_PATTERN  = 26,
      IVL_EX_ARRAY_SLICE = 27,
      IVL_EX_UNION_TAG = 28,
      IVL_EX_SEQUENCE = 29,
      IVL_EX_PROPERTY_REF = 30,
      IVL_EX_PROPERTY = 24,
      IVL_EX_REALNUM  = 16,
      IVL_EX_SCOPE  = 6,
      IVL_EX_SELECT = 7,
      IVL_EX_SFUNC  = 8,
      IVL_EX_SHALLOWCOPY = 25,
      IVL_EX_SIGNAL = 9,
      IVL_EX_STRING = 10,
      IVL_EX_TERNARY = 11,
      IVL_EX_UFUNC = 12,
      IVL_EX_ULONG = 13,
      IVL_EX_UNARY = 14
} ivl_expr_type_t;

typedef enum ivl_select_type_e ENUM_UNSIGNED_INT {
      IVL_SEL_OTHER = 0,
      IVL_SEL_IDX_UP = 1,
      IVL_SEL_IDX_DOWN = 2
} ivl_select_type_t;

/* This is the type code for an ivl_net_logic_t object. */
typedef enum ivl_logic_e {
      IVL_LO_NONE   =  0,
      IVL_LO_AND    =  1,
      IVL_LO_BUF    =  2,
      IVL_LO_BUFIF0 =  3,
      IVL_LO_BUFIF1 =  4,
      IVL_LO_BUFT   = 24, /* transparent bufz. (NOT "tri-state") */
      IVL_LO_BUFZ   =  5,
      IVL_LO_CMOS   = 22,
      IVL_LO_EQUIV  = 25,
      IVL_LO_IMPL   = 26,
      IVL_LO_NAND   =  6,
      IVL_LO_NMOS   =  7,
      IVL_LO_NOR    =  8,
      IVL_LO_NOT    =  9,
      IVL_LO_NOTIF0 = 10,
      IVL_LO_NOTIF1 = 11,
      IVL_LO_OR     = 12,
      IVL_LO_PMOS   = 17,
      IVL_LO_PULLDOWN  = 13,
      IVL_LO_PULLUP = 14,
      IVL_LO_RCMOS  = 23,
      IVL_LO_RNMOS  = 15,
      IVL_LO_RPMOS  = 16,
      IVL_LO_TRIREG = 27, /* charge storage of a trireg net */
      IVL_LO_XNOR   = 18,
      IVL_LO_XOR    = 19,
      IVL_LO_UDP    = 21
} ivl_logic_t;

/* This is the type of a ivl_switch_t object */
typedef enum ivl_switch_type_e {
      IVL_SW_TRAN     = 0,
      IVL_SW_TRANIF0  = 1,
      IVL_SW_TRANIF1  = 2,
      IVL_SW_RTRAN    = 3,
      IVL_SW_RTRANIF0 = 4,
      IVL_SW_RTRANIF1 = 5,
      IVL_SW_TRAN_VP  = 6
} ivl_switch_type_t;

/* This is the type of an LPM object. */
typedef enum ivl_lpm_type_e {
      IVL_LPM_ABS    = 32,
      IVL_LPM_ADD    =  0,
      IVL_LPM_ARRAY  = 30,
      IVL_LPM_CAST_INT  = 34,
      IVL_LPM_CAST_INT2 = 35,
      IVL_LPM_CAST_REAL = 33,
      IVL_LPM_CAST_REAL32 = 44,
      IVL_LPM_CONCAT = 16,
      IVL_LPM_CONCATZ = 36, /* Transparent concat */
      IVL_LPM_CMP_EEQ= 18, /* Case EQ (===) */
      IVL_LPM_CMP_EQX= 37, /* Wildcard EQ (casex) */
      IVL_LPM_CMP_EQZ= 38, /* casez EQ */
      IVL_LPM_CMP_WEQ= 41,
      IVL_LPM_CMP_WNE= 42,
      IVL_LPM_CMP_EQ = 10,
      IVL_LPM_CMP_GE =  1,
      IVL_LPM_CMP_GT =  2,
      IVL_LPM_CMP_NE = 11,
      IVL_LPM_CMP_NEE= 19, /* Case NE (!==) */
      IVL_LPM_DIVIDE = 12,
      IVL_LPM_FF     =  3,
      IVL_LPM_LATCH  = 40,
      IVL_LPM_MOD    = 13,
      IVL_LPM_MULT   =  4,
      IVL_LPM_MUX    =  5,
      /* IVL_LPM_PART_BI= 28, / obsolete */
      IVL_LPM_PART_VP= 15, /* part select: vector to part */
      IVL_LPM_PART_PV= 17, /* part select: part written to vector */
      IVL_LPM_POW    = 31,
      IVL_LPM_RE_AND = 20,
      IVL_LPM_RE_NAND= 21,
      IVL_LPM_RE_NOR = 22,
      IVL_LPM_RE_OR  = 23,
      IVL_LPM_RE_XNOR= 24,
      IVL_LPM_RE_XOR = 25,
      IVL_LPM_REPEAT = 26,
      IVL_LPM_SFUNC  = 29,
      IVL_LPM_SHIFTL =  6,
      IVL_LPM_SHIFTR =  7,
      IVL_LPM_SIGN_EXT=27,
      IVL_LPM_SUB    =  8,
      IVL_LPM_SUBSTITUTE=39,
      /* IVL_LPM_RAM =  9, / obsolete */
      IVL_LPM_UFUNC  = 14,
      IVL_LPM_VIF_PROXY = 43
} ivl_lpm_type_t;

/* The path edge type is the edge type used to select a specific
   delay. */
typedef enum ivl_path_edge_e {
      IVL_PE_01 = 0, IVL_PE_10, IVL_PE_0z,
      IVL_PE_z1,     IVL_PE_1z, IVL_PE_z0,
      IVL_PE_0x,     IVL_PE_x1, IVL_PE_1x,
      IVL_PE_x0,     IVL_PE_xz, IVL_PE_zx,
      IVL_PE_COUNT
} ivl_path_edge_t;

/* Processes are initial, always, or final blocks with a statement. This is
   the type of the ivl_process_t object. */
typedef enum ivl_process_type_e ENUM_UNSIGNED_INT {
      IVL_PR_INITIAL      = 0,
      IVL_PR_ALWAYS       = 1,
      IVL_PR_ALWAYS_COMB  = 3,
      IVL_PR_ALWAYS_FF    = 4,
      IVL_PR_ALWAYS_LATCH = 5,
      IVL_PR_FINAL        = 2,
      IVL_PR_NONE         = 6
} ivl_process_type_t;

/* These are the sorts of reasons a scope may come to be. These types
   are properties of ivl_scope_t objects. */
typedef enum ivl_scope_type_e {
      IVL_SCT_MODULE  = 0,
      IVL_SCT_FUNCTION= 1,
      IVL_SCT_TASK    = 2,
      IVL_SCT_BEGIN   = 3,
      IVL_SCT_FORK    = 4,
      IVL_SCT_GENERATE= 5,
      IVL_SCT_PACKAGE = 6,
      IVL_SCT_CLASS   = 7
} ivl_scope_type_t;

/* Signals (ivl_signal_t) that are ports into the scope that contains
   them have a port type. Otherwise, they are port IVL_SIP_NONE. */
typedef enum OUT {
      IVL_SIP_NONE  = 0,
      IVL_SIP_INPUT = 1,
      IVL_SIP_OUTPUT= 2,
      IVL_SIP_INOUT = 3,
	/* A subroutine `ref' formal (IEEE 1800-2017 13.5.2). Unlike the
	   three above it is not a copy: the formal is another name for
	   the actual, so a target must bind it rather than copy in and
	   out. A target that does not know this port kind can treat it
	   as IVL_SIP_INOUT, which is what it meant before. */
      IVL_SIP_REF   = 4
} ivl_signal_port_t;

/* This is the type code for an ivl_signal_t object. Implicit types
   are resolved by the core compiler, and integers are converted into
   signed registers. */
typedef enum ivl_signal_type_e {
      IVL_SIT_NONE = 0,
      IVL_SIT_REG  = 1,
      IVL_SIT_TRI  = 4,
      IVL_SIT_TRI0 = 5,
      IVL_SIT_TRI1 = 6,
      IVL_SIT_TRIAND = 7,
      IVL_SIT_TRIOR  = 8,
      IVL_SIT_UWIRE  = 9
} ivl_signal_type_t;

/* This is the type code for ivl_statement_t objects. */
typedef enum ivl_statement_type_e {
      IVL_ST_NONE    = 0,
      IVL_ST_NOOP    = 1,
      IVL_ST_ALLOC   = 25,
      IVL_ST_ASSIGN    = 2,
      IVL_ST_ASSIGN_NB = 3,
      IVL_ST_BLOCK   = 4,
      IVL_ST_BREAK   = 32,
      IVL_ST_CASE    = 5,
      IVL_ST_CASER   = 24, /* Case statement with real expressions. */
      IVL_ST_CASEX   = 6,
      IVL_ST_CASEZ   = 7,
      IVL_ST_CASSIGN = 8,
      IVL_ST_CONDIT  = 9,
      IVL_ST_CONTINUE= 33,
      IVL_ST_CONTRIB = 27,
      IVL_ST_DEASSIGN = 10,
      IVL_ST_DELAY   = 11,
      IVL_ST_DELAYX  = 12,
      IVL_ST_DISABLE = 13,
      IVL_ST_DO_WHILE = 30,
      IVL_ST_FORLOOP = 34,
      IVL_ST_FORCE   = 14,
      IVL_ST_FOREVER = 15,
      IVL_ST_FORK    = 16,
      IVL_ST_FORK_JOIN_ANY  = 28,
      IVL_ST_FORK_JOIN_NONE = 29,
      IVL_ST_FREE    = 26,
      IVL_ST_NB_TRIGGER = 31,
      IVL_ST_RELEASE = 17,
      IVL_ST_REPEAT  = 18,
      IVL_ST_STASK   = 19,
      IVL_ST_TRIGGER = 20,
      IVL_ST_UTASK   = 21,
      IVL_ST_WAIT    = 22,
      IVL_ST_WHILE   = 23,
	/* Per-instance class event operations (IEEE 1800-2017 15.5).
	   These carry an object-handle expression plus a per-class event
	   slot instead of a static ivl_event_t. */
      IVL_ST_TRIGGER_OBJ    = 35,
      IVL_ST_NB_TRIGGER_OBJ = 36,
      IVL_ST_WAIT_OBJ       = 37,
	/* Named-event array element operations (IEEE 1800-2017 6.20).
	   These carry a run-time index expression plus the array's
	   design-global base slot instead of a static ivl_event_t. */
      IVL_ST_TRIGGER_ARR    = 38,
      IVL_ST_NB_TRIGGER_ARR = 39,
      IVL_ST_WAIT_ARR       = 40,
      IVL_ST_WAIT_ORDER     = 41
} ivl_statement_type_t;

/* Randsequence flow control is independent of the nearest procedural loop.
 * Carry that distinction through the target API so a production `return'
 * cannot accidentally return from its containing task/function, and a
 * randsequence `break' cannot stop only an intervening repeat production. */
typedef enum ivl_flow_control_e {
      IVL_FLOW_LOOP_BREAK = 0,
      IVL_FLOW_RANDSEQ_BREAK,
      IVL_FLOW_RANDSEQ_RETURN
} ivl_flow_control_t;

/* Anonymous lowering blocks establish the two randsequence flow targets
 * without manufacturing a user-visible named scope. */
typedef enum ivl_randsequence_block_e {
      IVL_RANDSEQ_BLOCK_NONE = 0,
      IVL_RANDSEQ_BLOCK_ROOT,
      IVL_RANDSEQ_BLOCK_PRODUCTION
} ivl_randsequence_block_t;

/* Case statements can be tagged as unique/unique0/priority. */
typedef enum ivl_case_quality_t {
      IVL_CASE_QUALITY_BASIC    = 0,  /* no quality flags */
      IVL_CASE_QUALITY_UNIQUE   = 1,
      IVL_CASE_QUALITY_UNIQUE0  = 2,
      IVL_CASE_QUALITY_PRIORITY = 3
} ivl_case_quality_t;

/* SystemVerilog allows a system function to be called as a task. */
typedef enum ivl_sfunc_as_task_e {
      IVL_SFUNC_AS_TASK_ERROR   = 0,
      IVL_SFUNC_AS_TASK_WARNING = 1,
      IVL_SFUNC_AS_TASK_IGNORE  = 2
} ivl_sfunc_as_task_t;

/* This is the type of a variable, and also used as the type for an
   expression. */
typedef enum ivl_variable_type_e ENUM_UNSIGNED_INT {
      IVL_VT_VOID    = 0,  /* Not used */
      IVL_VT_NO_TYPE = 1,  /* Place holder for missing/unknown type. */
      IVL_VT_REAL    = 2,
      IVL_VT_BOOL    = 3,
      IVL_VT_LOGIC   = 4,
      IVL_VT_STRING  = 5,
      IVL_VT_DARRAY  = 6,  /* Array (esp. dynamic array) */
      IVL_VT_CLASS   = 7,  /* SystemVerilog class instances */
      IVL_VT_QUEUE   = 8,  /* SystemVerilog queue instances */
      IVL_VT_VECTOR = IVL_VT_LOGIC /* For compatibility */
} ivl_variable_type_t;

typedef enum ivl_lifetime_e ENUM_UNSIGNED_INT {
      IVL_VLT_INHERITED = 0,
      IVL_VLT_STATIC = 1,
      IVL_VLT_AUTOMATIC = 2
} ivl_lifetime_t;

/* This is the type of the function to apply to a process. */
typedef int (*ivl_process_f)(ivl_process_t net, void*cd);

/* This is the type of a function to apply to a scope. The ivl_scope_t
   parameter is the scope, and the cd parameter is client data that
   the user passes to the scanner. */
typedef int (ivl_scope_f)(ivl_scope_t net, void*cd);

/* Attributes, which can be attached to various object types, have
   this form. */
typedef enum ivl_attribute_type_e {
      IVL_ATT_VOID = 0,
      IVL_ATT_STR,
      IVL_ATT_NUM
} ivl_attribute_type_t;

struct ivl_attribute_s {
      const char*key;
      ivl_attribute_type_t type;
      union val_ {
	    const char*str;
	    long num;
      } val;
};
typedef const struct ivl_attribute_s*ivl_attribute_t;

/* Source attributes on variable declarations. The expression carries the
   full constant value. The integral kind selects its natural VPI format. */
typedef enum ivl_decl_attr_kind_e {
      IVL_DECL_ATTR_VECTOR,
      IVL_DECL_ATTR_SCALAR,
      IVL_DECL_ATTR_INTEGER,
      IVL_DECL_ATTR_TIME
} ivl_decl_attr_kind_t;

struct ivl_decl_attr_s {
      const char*name;
      const char*file;
      unsigned lineno;
      ivl_expr_t value;
      ivl_decl_attr_kind_t integral_kind;
      // 1 for a definition-site attribute, 0 for an instance-site one.
      unsigned origin;
};

/* BRANCH
 * Branches are analog constructs, a pair of terminals that is used in
 * branch access functions. Terminal-1 is the reference node (The
 * "ground") for the purposes of the access function that accesses it.
 *
 * SEMANTIC NOTES
 * All the branches in an island are connected by terminals or by
 * expressions. The island is the connection of branches that must be
 * solved together.
 */
  /* extern ivl_scope_t ivl_branch_scope(ivl_branch_t obj); */
extern ivl_nexus_t ivl_branch_terminal(ivl_branch_t obj, int idx);
extern ivl_island_t ivl_branch_island(ivl_branch_t obj);

/* DELAYPATH
 * Delaypath objects represent delay paths called out by a specify
 * block in the Verilog source file. The destination signal references
 * the path object, which in turn points to the source for the path.
 *
 * ivl_path_scope
 *    This returns the scope of the delay path. This scope corresponds
 *    to the scope of the specify-block that led to this path.
 *
 * ivl_path_source
 *    This returns the nexus that is the source end of the delay
 *    path. Transitions on the source are the start of the delay time
 *    for this path.
 *
 * ivl_path_condit
 *    This returns the nexus that tracks the condition for the
 *    delay. If the delay path is unconditional, this returns nil.
 * ivl_path_condition_text
 *    This returns the source expression for a conditional delay path,
 *    or nil when the path has no condition expression.
 * ivl_path_is_condit
 *    Is this a conditional structure? Needed for ifnone.
 *
 * ivl_path_is_parallel
 *    This returns true if the path is a parallel connection and
 *    false if the path is a full connection.
 *
 * ivl_path_source_posedge
 * ivl_path_source_negedge
 *    These functions return true if the source is edge sensitive.
 */
extern ivl_scope_t ivl_path_scope(ivl_delaypath_t obj);
extern ivl_nexus_t ivl_path_source(ivl_delaypath_t obj);
extern uint64_t ivl_path_delay(ivl_delaypath_t obj, ivl_path_edge_t pt);
extern ivl_nexus_t ivl_path_condit(ivl_delaypath_t obj);
extern const char* ivl_path_condition_text(ivl_delaypath_t obj);
extern int ivl_path_is_condit(ivl_delaypath_t obj);

extern int ivl_path_is_parallel(ivl_delaypath_t obj);
  /* A path to a bit/part select of its output (IEEE 1800 30.4.2)
     covers the canonical bits [dst_base, dst_base+dst_width), and a
     path from a select of its source is triggered by the bits
     [src_base, src_base+src_width) of the source. A width of 0 means
     the whole vector. */
extern unsigned ivl_path_dst_base(ivl_delaypath_t obj);
extern unsigned ivl_path_dst_width(ivl_delaypath_t obj);
extern unsigned ivl_path_src_base(ivl_delaypath_t obj);
extern unsigned ivl_path_src_width(ivl_delaypath_t obj);
  /* The PATHPULSE$ reject and error limits of the path (IEEE 1800
     30.7.1), scaled like the path delays. Returns 0 when the path has
     no PATHPULSE$ specparam. */
extern int ivl_path_pulse_limits(ivl_delaypath_t obj, uint64_t*reject,
				 uint64_t*error);

extern int ivl_path_source_posedge(ivl_delaypath_t obj);
extern int ivl_path_source_negedge(ivl_delaypath_t obj);

/* DESIGN
 * When handed a design (ivl_design_t) there are a few things that you
 * can do with it. The Verilog program has one design that carries the
 * entire program. Use the design methods to iterate over the elements
 * of the design.
 *
 * ivl_design_delay_sel
 *    Returns the tool delay selection: "MINIMUM", "TYPICAL" or "MAXIMUM"?
 *
 * ivl_design_flag
 *    This function returns the string value of a named flag. Flags
 *    come from the "-pkey=value" options to the iverilog command and
 *    are stored in a map for this function. Given the key, this
 *    function returns the value.
 *
 *    The special key "-o" is the argument to the -o flag of the
 *    command line (or the default if the -o flag is not used) and is
 *    generally how the target learns the name of the output file.
 *
 * ivl_design_process
 *    This function scans the processes (threads) in the design. It
 *    calls the user supplied function on each of the processes until
 *    one of the functors returns non-0 or all the processes are
 *    scanned. This function will return 0, or the non-zero value that
 *    was returned from the last scanned process.
 *
 * ivl_design_root (ANACHRONISM)
 *    A design has a root named scope that is an instance of the top
 *    level module in the design. This is a hook for naming the
 *    design, or for starting the scope scan.
 *
 * ivl_design_roots
 *    A design has some number of root scopes. These are the starting
 *    points for structural elaboration. This function returns to the
 *    caller a pointer to an ivl_scope_t array, and the size of the
 *    array.
 *
 * ivl_design_time_precision
 *    A design as a time precision. This is the size in seconds (a
 *    signed power of 10) of a simulation tick.
 */

extern const char* ivl_design_delay_sel(ivl_design_t des);
extern const char* ivl_design_flag(ivl_design_t des, const char*key);
extern int         ivl_design_process(ivl_design_t des,
				      ivl_process_f fun, void*cd);
extern ivl_scope_t ivl_design_root(ivl_design_t des);
extern void        ivl_design_roots(ivl_design_t des,
				    ivl_scope_t **scopes,
				    unsigned int *nscopes);
extern int         ivl_design_time_precision(ivl_design_t des);

extern unsigned        ivl_design_consts(ivl_design_t des);
extern ivl_net_const_t ivl_design_const(ivl_design_t, unsigned idx);

extern unsigned         ivl_design_disciplines(ivl_design_t des);
extern ivl_discipline_t ivl_design_discipline(ivl_design_t des, unsigned idx);

/* LITERAL CONSTANTS
 * Literal constants are nodes with no input and a single constant
 * output. The form of the output depends on the type of the node.
 * The output is an array of 4-value bits, using a single char
 * value for each bit. The bits of the vector are in canonical (lsb
 * first) order for the width of the constant.
 *
 * ivl_const_type
 *    The is the type of the node.
 *
 * ivl_const_bits
 *    This returns a pointer to an array of constant characters,
 *    each byte a '0', '1', 'x' or 'z'. The array is *not* nul
 *    terminated. This value is only value if ivl_const_type is
 *    IVL_VT_LOGIC or IVL_VT_BOOL. It returns nil otherwise.
 *
 * ivl_const_nex
 *    Return the ivl_nexus_t of the output for the constant.
 *
 * ivl_const_basename
 *    Return the constant's structural driver name within its scope.
 *
 * ivl_const_scope
 *    Return the scope this constant was defined in.

 * ivl_const_signed
 *    Return true (!0) if the constant is a signed value, 0 otherwise.
 *
 * ivl_const_width
 *    Return the width, in logical bits, of the constant.
 *
 * ivl_const_delay
 *    T0 delay for a transition (0, 1 and Z).
 *
 * SEMANTIC NOTES
 *
 * The const_type of the literal constant must match the
 * ivl_signal_data_type if the signals that share the nexus of this
 * node. The compiler makes sure it is so, converting constant values
 * as needed.
 *
 * - IVL_VT_LOGIC
 *
 * - IVL_VT_REAL
 * Real valued constants have a width of 1. The value emitted to the
 * output is ivl_const_real.
 */
extern ivl_variable_type_t ivl_const_type(ivl_net_const_t net);
extern const char* ivl_const_basename(ivl_net_const_t net);
extern const char* ivl_const_bits(ivl_net_const_t net);
extern ivl_expr_t  ivl_const_delay(ivl_net_const_t net, unsigned transition);
extern ivl_nexus_t ivl_const_nex(ivl_net_const_t net);
extern ivl_scope_t ivl_const_scope(ivl_net_const_t net);
extern int         ivl_const_signed(ivl_net_const_t net);
extern unsigned    ivl_const_width(ivl_net_const_t net);
/* Constant operand created for an event expression; initialize before waiters. */
extern int         ivl_const_event_synchronous(ivl_net_const_t net);
extern double      ivl_const_real(ivl_net_const_t net);

extern const char* ivl_const_file(ivl_net_const_t net);
extern unsigned ivl_const_lineno(ivl_net_const_t net);

/* extern ivl_nexus_t ivl_const_pin(ivl_net_const_t net, unsigned idx); */
/* extern unsigned    ivl_const_pins(ivl_net_const_t net); */

/* DISCIPLINES
 *
 * Disciplines are Verilog-AMS construct. A discipline is a collection
 * of attributes that can be attached to a signal.
 *
 * FUNCTION SUMMARY
 *
 * ivl_discipline_name
 *    This is the name of the discipline in the Verilog-AMS source.
 *
 * ivl_discipline_domain
 *    This is the domain: continuous or discrete.
 *
 * SEMANTIC NOTES
 *
 * The discipline domain will not be IVL_DIS_NONE. The "none" domain
 * is a place-holder internally for incomplete parsing, and is also
 * available for code generators to use.
 */
extern const char*ivl_discipline_name(ivl_discipline_t net);
extern ivl_dis_domain_t ivl_discipline_domain(ivl_discipline_t net);
extern ivl_nature_t ivl_discipline_potential(ivl_discipline_t net);
extern ivl_nature_t ivl_discipline_flow(ivl_discipline_t net);

extern const char* ivl_nature_name(ivl_nature_t net);

/* ENUMERATIONS
 *
 * Enumerations are a collections of symbolic names and vector
 * values. The enumeration has a base type, and a list of names and
 * values.
 *
 * FUNCTION SUMMARY
 *
 * ivl_enum_names
 *    This is the number of enumeration names in the enum type.
 *
 * ivl_enum_name
 *    Get the string name for an item in the enumeration
 *
 * ivl_enum_bits
 *    Get the bits (lsb first) of the enumeration value. The width
 *    of the enumeration should match the length of this string. Every
 *    name also has bits that make up the value.
 *
 * ivl_enum_signed
 *    Is the base type for the enum signed?
 *
 * ivl_enum_type
 *    Get the data-type for the base type that the enum uses. This
 *    will be either IVL_VT_BOOL or IVL_VT_LOGIC
 *
 * ivl_enum_width
 *    Return the bit width of the base type for this enum type.
 *
 * SEMANTIC NOTES
 */
extern unsigned ivl_enum_names(ivl_enumtype_t net);
extern const char*ivl_enum_name(ivl_enumtype_t net, unsigned idx);
extern const char*ivl_enum_bits(ivl_enumtype_t net, unsigned idx);
extern int ivl_enum_signed(ivl_enumtype_t net);
extern ivl_variable_type_t ivl_enum_type(ivl_enumtype_t net);
/* Return the declared base type of an enumeration. */
extern ivl_type_t ivl_enum_base_type(ivl_enumtype_t net);
extern unsigned ivl_enum_width(ivl_enumtype_t net);

extern const char*ivl_enum_file(ivl_enumtype_t net);
extern unsigned ivl_enum_lineno(ivl_enumtype_t net);

/* EVENTS
 *
 * Events are a unification of named events and implicit events
 * generated by the @ statements.
 *
 * FUNCTION SUMMARY
 *
 * ivl_event_name (Obsolete)
 * ivl_event_basename
 *    Return the name of the event. The basename is the name within
 *    the scope, as declared by the user or generated by elaboration.
 *
 * ivl_event_lifetime
 *    Return the declaration's explicit lifetime override. An unqualified
 *    event reports IVL_VLT_INHERITED; the target combines that with the
 *    enclosing scope lifetime when selecting storage.
 *
 * ivl_event_scope
 *    All events exist within a scope.
 *
 * SEMANTICS NOTES
 *
 * Named events (i.e. event objects declared by the Verilog
 * declaration "event foo") are recognized by the fact that they have
 * no edge sources. The name of the event as given in the Verilog
 * source is available from the ivl_event_basename function.
 *
 * Named events are referenced in trigger statements.
 *
 * Named events have file and line number information.
 *
 * Edge events are created implicitly by the @(...) Verilog syntax to
 * watch for the correct type of edge for the functor being
 * watched. The nodes to watch are collected into groups based on the
 * type of edge to be watched for on that node. For example, nodes to
 * be watched for positive edges are accessed via the ivl_event_npos
 * and ivl_event_pos functions.
 */
extern const char* ivl_event_name(ivl_event_t net);
extern const char* ivl_event_basename(ivl_event_t net);
extern ivl_scope_t ivl_event_scope(ivl_event_t net);
extern ivl_lifetime_t ivl_event_lifetime(ivl_event_t net);
/* True for a source-declared class event. An event retained solely for
   declaration queries also sets *declaration_only. */
extern int ivl_event_class_declaration(ivl_event_t net, int*declaration_only);

  /* A named-event array's group event (IEEE 1800-2017 6.20, e.g.
     `event arr[3];`) -- each element is its own independent named
     event, keyed by a design-global base slot plus a run-time index
     (see IVL_ST_TRIGGER_ARR etc.). ivl_event_array_base()/_count() are
     only meaningful when ivl_event_is_array() is true. */
extern unsigned    ivl_event_is_array(ivl_event_t net);
extern unsigned    ivl_event_array_base(ivl_event_t net);
extern unsigned    ivl_event_array_count(ivl_event_t net);
extern long        ivl_event_array_msb(ivl_event_t net);
extern long        ivl_event_array_lsb(ivl_event_t net);

extern unsigned    ivl_event_nany(ivl_event_t net);
extern ivl_nexus_t ivl_event_any(ivl_event_t net, unsigned idx);
/* True when an ANYEDGE input represents the value of an object handle
   itself. Such an input triggers only when the handle identity changes, not
   when the same object is re-delivered to notify property sensitivities. */
extern int         ivl_event_any_is_obj_handle_change(ivl_event_t net,
                                                       unsigned idx);

extern unsigned    ivl_event_nedg(ivl_event_t net);
extern ivl_nexus_t ivl_event_edg(ivl_event_t net, unsigned idx);

extern unsigned    ivl_event_nneg(ivl_event_t net);
extern ivl_nexus_t ivl_event_neg(ivl_event_t net, unsigned idx);

extern unsigned    ivl_event_npos(ivl_event_t net);
extern ivl_nexus_t ivl_event_pos(ivl_event_t net, unsigned idx);

/* Virtual interface edge support: @(posedge/negedge/edge vif.signal) */
extern int         ivl_event_is_vif_posedge(ivl_event_t net);
extern int         ivl_event_is_vif_negedge(ivl_event_t net);
extern int         ivl_event_is_vif_anyedge(ivl_event_t net);
extern unsigned    ivl_event_vif_N(ivl_event_t net);
extern unsigned    ivl_event_vif_M(ivl_event_t net);
extern unsigned    ivl_event_vif_member_word(ivl_event_t net); /* UINT_MAX = no unpacked word */
extern unsigned    ivl_event_vif_pre_N(ivl_event_t net); /* UINT_MAX = 2-level, else extra prop idx */
extern unsigned    ivl_event_vif_path_count(ivl_event_t net);
extern unsigned    ivl_event_vif_path_index(ivl_event_t net, unsigned idx);
extern unsigned    ivl_event_vif_root_pin(ivl_event_t net);
extern ivl_expr_t  ivl_event_vif_object_expr(ivl_event_t net);
extern ivl_nexus_t ivl_event_vif_validity(ivl_event_t net);
extern int         ivl_event_is_obj_mutation(ivl_event_t net);
extern unsigned    ivl_event_obj_N(ivl_event_t net); /* UINT_MAX = root object */
extern unsigned    ivl_event_obj_pre_N(ivl_event_t net);
extern unsigned    ivl_event_obj_mutation_count(ivl_event_t net);
extern unsigned    ivl_event_obj_mutation_N(ivl_event_t net, unsigned idx);
extern unsigned    ivl_event_obj_mutation_pre_N(ivl_event_t net, unsigned idx);
extern unsigned    ivl_event_obj_mutation_root_pin(ivl_event_t net, unsigned idx);
extern unsigned    ivl_event_obj_mutation_property_N(ivl_event_t net, unsigned idx);
extern unsigned    ivl_event_obj_mutation_property_word(ivl_event_t net, unsigned idx);
extern ivl_expr_t  ivl_event_obj_mutation_property_word_expr(ivl_event_t net, unsigned idx);
extern unsigned    ivl_event_obj_mutation_property_bit(ivl_event_t net, unsigned idx);
extern ivl_expr_t  ivl_event_obj_mutation_property_bit_expr(ivl_event_t net, unsigned idx);
extern ivl_expr_t  ivl_event_obj_mutation_owner_expr(ivl_event_t net, unsigned idx);
extern ivl_expr_t  ivl_event_observer_expr(ivl_event_t net);
extern unsigned    ivl_event_observer_edge(ivl_event_t net);

extern const char*ivl_event_file(ivl_event_t net);
extern unsigned ivl_event_lineno(ivl_event_t net);


/* EXPRESSIONS
 *
 * These methods operate on expression objects from the
 * design. Expressions mainly exist in behavioral code. The
 * ivl_expr_type() function returns the type of the expression node,
 * and the remaining functions access value bits of the expression.
 *
 * ivl_expr_signed
 *    This method returns true (!= 0) if the expression node
 *    represents a signed expression. It is possible for sub-
 *    expressions to be unsigned even if a node is signed, but the
 *    IVL core figures all this out for you. At any rate, this method
 *    can be applied to any expression node.
 *
 * ivl_expr_sized
 *    This method returns false (0) if the expression node does not
 *    have a defined size. This is unusual, but may happen for
 *    constant expressions.
 *
 * ivl_expr_type
 *    Get the type of the expression node. Every expression node has a
 *    type, which can affect how some of the other expression methods
 *    operate on the node
 *
 * ivl_expr_value
 *    Get the data type of the expression node. This uses the variable
 *    type enum to express the type of the expression node.
 *
 * ivl_expr_net_type
 *    This is used in some cases to carry more advanced type
 *    descriptions. Over the long run, all type information will be
 *    moved into the ivl_type_t type description method.
 *
 * ivl_expr_width
 *    This method returns the bit width of the expression at this
 *    node. It can be applied to any expression node, and returns the
 *    *output* width of the expression node.
 *
 * ivl_expr_parameter
 *    This function returns the ivl_parameter_t object that represents
 *    this object, or 0 (nil) if it is not a parameter value. This
 *    function allows the code generator to detect the case where the
 *    expression is a parameter. This will normally only return a
 *    non-nil value for constants.
 *
 * ivl_expr_opcode
 *    IVL_EX_BINARY and IVL_EX_UNARY expression nodes include an
 *    opcode from this table:
 *              &   -- AND
 *              A   -- NAND (~&)
 *              X   -- XNOR (~^)
 *              *   -- Multiply
 *
 * SEMANTIC NOTES
 *
 * - IVL_EX_ARRAY
 * This expression type is a special case of the IVL_EX_SIGNAL where
 * the target is an array (ivl_signal_t with an array_count) but there
 * is no index expression. This is used only in the special situation
 * where the array is passed to a system task/function. The function
 * ivl_expr_signal returns the ivl_signal_t of the array object, and
 * from that all the properties of the array can be determined.
 *
 * - IVL_EX_ARRAY_SLICE
 * This expression is a constant slice of a one-dimensional fixed unpacked
 * array signal. ivl_expr_signal() identifies the complete backing signal;
 * ivl_expr_array_slice_base() and ivl_expr_array_slice_count() identify the
 * selected words in its canonical increasing-index storage. The left/right
 * accessors preserve the selected source range and its direction for
 * left-to-right value marshalling and DPI open-array bounds.
 *
 * - IVL_EX_BINARY
 *
 * - IVL_EX_PROPERTY
 * This expression represents the property select from a class
 * type, for example "foo.property" where "foo" is a class handle and
 * "property" is the name of one of the properties of the class. The
 * ivl_expr_signal function returns the ivl_signal_t for "foo" and the
 * data_type for the signal will be IVL_VT_CLASS.
 *
 * For nested property expressions (e.g. "foo.bar.property"), the
 * ivl_expr_signal function returns null, and the ivl_expr_oper2
 * function returns the base expression (e.g. the property expression
 * for "foo.bar") from which this property is accessed.
 *
 * The ivl_signal_net_type(sig) for the "foo" signal will be a class
 * type and from there you can get access to the type information.
 *
 * Elaboration reduces the properties of a class to a vector numbered
 * from 0 to the number of properties. The ivl_expr_property_idx()
 * function gets the index of the selected property into the property
 * table. That number can be passed to ivl_type_prop_*() functions to
 * get details about the property.
 *
 * If the property is an array, then the ivl_expr_oper1() function
 * returns the canonical expression for accessing the element of the
 * property.
 *
 * - IVL_EX_UNION_TAG
 * This expression returns the active member index of an unpacked
 * tagged-union value. The ivl_expr_oper1() function returns that value
 * expression.
 *
 * - IVL_EX_NEW
 * This expression takes one or two operands. The first operand,
 * returned by ivl_expr_oper1() is the number of elements to create
 * for the dynamic array. The second operand, if present, is returned
 * by the ivl_expr_oper2() function. If this returns a non-nil
 * expression, it is the initial value to be written to the elements
 * of the array. If the expression is an IVL_EX_ARRAY_PATTERN, then
 * this is the very special case of a list of values to be written to
 * array elements.
 *
 * - IVL_EX_SELECT
 * This expression takes two operands, oper1 is the expression to
 * select from, and oper2 is the selection base. The ivl_expr_width
 * value is the width of the bit/part select. The ivl_expr_oper1 value
 * is the base of a vector. The compiler has already figured out any
 * conversion from signal units to vector units, so the result of
 * ivl_expr_oper1 should range from 0 to ivl_expr_width().
 *
 * This expression is also used to implement string substrings. If the
 * sub-expression (oper1) is IVL_VT_STRING, then the base expression
 * (oper2) is a character address, with 0 the first address of the
 * string, 1 the second, and so on. This is OPPOSITE how a part select
 * of a string cast to a vector works, to be aware. The size of the
 * expression is an even multiple of 8, and is 8 times the number of
 * characters to pick.
 *
 * - IVL_EX_SIGNAL
 * This expression references a signal vector. The ivl_expr_signal
 * function gets a handle for the signal that is referenced. The
 * signal may be an array (see the ivl_signal_array_count function)
 * that is addressed by the expression returned by the ivl_expr_oper1
 * function. This expression returns a *canonical* address. The core
 * compiler already corrected the expression to account for index
 * bases.
 *
 * The ivl_expr_width function returns the vector width of the signal
 * word. The ivl_expr_value returns the data type of the word.
 *
 * Bit and part selects are not done here. The IVL_EX_SELECT
 * expression does bit/part selects on the word read from the signal.
 *
 * - IVL_EX_STRING
 * This expression refers to a string constant. The ivl_expr_string
 * function returns a pointer to the first byte of the string. The
 * compiler has translated it to a "vvp escaped string" which has
 * quoting and escapes eliminated. The string may contain octal
 * escapes (\<oct>) so that the string text returned by
 * ivl_expr_string will only contain graphical characters. It is up to
 * the target to change the escaped \NNN to the proper byte value when
 * using this string. No other escape sequences will appear in the
 * string. Quote (") and slash (\) characters will be delivered in
 * \NNN form.
 */

extern ivl_expr_type_t ivl_expr_type(ivl_expr_t net);
extern ivl_type_t ivl_expr_net_type(ivl_expr_t net);
extern ivl_variable_type_t ivl_expr_value(ivl_expr_t net);
extern const char*ivl_expr_file(ivl_expr_t net);
extern unsigned ivl_expr_lineno(ivl_expr_t net);

  /* IVL_EX_ARRAY_SLICE */
extern long          ivl_expr_array_slice_base(ivl_expr_t net);
extern unsigned long ivl_expr_array_slice_count(ivl_expr_t net);
extern long          ivl_expr_array_slice_left(ivl_expr_t net);
extern long          ivl_expr_array_slice_right(ivl_expr_t net);

  /* IVL_EX_NUMBER */
extern const char* ivl_expr_bits(ivl_expr_t net);
  /* IVL_EX_BACCESS */
extern ivl_branch_t ivl_expr_branch(ivl_expr_t net);
  /* IVL_EX_UFUNC */
extern ivl_scope_t ivl_expr_def(ivl_expr_t net);
  /* IVL_EX_UFUNC */
extern unsigned ivl_expr_is_super_call(ivl_expr_t net);
  /* IVL_EX_DELAY */
extern uint64_t ivl_expr_delay_val(ivl_expr_t net);
  /* IVL_EX_REALNUM */
extern double ivl_expr_dvalue(ivl_expr_t net);
  /* IVL_EX_ENUMTYPE */
extern ivl_enumtype_t ivl_expr_enumtype(ivl_expr_t net);
  /* IVL_EX_ARRAY_SLICE IVL_EX_PROPERTY IVL_EX_SIGNAL IVL_EX_SFUNC
     IVL_EX_VARIABLE */
extern const char* ivl_expr_name(ivl_expr_t net);
  /* IVL_EX_SFUNC: stable identity of the elaborated source occurrence. */
extern uint64_t ivl_expr_sfunc_source_id(ivl_expr_t net);
  /* IVL_EX_BACCESS */
extern ivl_nature_t ivl_expr_nature(ivl_expr_t net);
  /* IVL_EX_BINARY IVL_EX_UNARY */
extern char        ivl_expr_opcode(ivl_expr_t net);
/* True for ++/-- of an explicit packed part-select with a 2-state destination. */
extern unsigned    ivl_expr_two_state_part_incdec(ivl_expr_t net);
  /* IVL_EX_BINARY  IVL_EX_UNARY, IVL_EX_MEMORY IVL_EX_NEW IVL_EX_TERNARY
     IVL_EX_UNION_TAG */
extern ivl_expr_t  ivl_expr_oper1(ivl_expr_t net);
  /* IVL_EX_BINARY IVL_EX_NEW IVL_EX_PROPERTY IVL_EX_TERNARY */
extern ivl_expr_t  ivl_expr_oper2(ivl_expr_t net);
  /* IVL_EX_TERNARY */
extern ivl_expr_t  ivl_expr_oper3(ivl_expr_t net);
  /* and expression */
extern ivl_parameter_t ivl_expr_parameter(ivl_expr_t net);
  /* IVL_EX_ARRAY_PATTERN IVL_EX_CONCAT IVL_EX_UFUNC */
extern ivl_expr_t  ivl_expr_parm(ivl_expr_t net, unsigned idx);
  /* IVL_EX_ARRAY_PATTERN IVL_EX_CONCAT IVL_EX_SFUNC IVL_EX_UFUNC */
extern unsigned    ivl_expr_parms(ivl_expr_t net);
  /* IVL_EX_SFUNC: optional compiler-known ref-output destination. */
extern ivl_lval_t  ivl_expr_ref_lval(ivl_expr_t net);
extern ivl_lval_t  ivl_expr_ref_lval2(ivl_expr_t net);
extern ivl_lval_t  ivl_expr_ref_lval_at(ivl_expr_t net, unsigned idx);
extern unsigned    ivl_expr_ref_lval_count(ivl_expr_t net);
  /* IVL_EX_SFUNC: exact concrete virtual-interface function candidates. */
extern ivl_scope_t ivl_expr_vif_method(ivl_expr_t net, unsigned idx);
extern unsigned    ivl_expr_vif_methods(ivl_expr_t net);
extern int         ivl_expr_vif_parm_is_default(ivl_expr_t net,
                                                unsigned idx);
  /* IVL_EX_ARRAY_PATTERN: selected unpacked-union member, or -1. */
extern int         ivl_expr_union_active_member(ivl_expr_t net);
  /* IVL_EX_ARRAY_PATTERN: optional conditional dispatch.  The condition is
     null for an ordinary pattern; when present, true_pattern and
     false_pattern are plain patterns for known conditions and the pattern's
     own items are the ambiguous X/Z merge. */
extern ivl_expr_t  ivl_expr_condition(ivl_expr_t net);
extern ivl_expr_t  ivl_expr_true_pattern(ivl_expr_t net);
extern ivl_expr_t  ivl_expr_false_pattern(ivl_expr_t net);
  /* Source-order operand index for an IVL_EX_ARRAY_PATTERN operand. */
extern unsigned    ivl_expr_array_pattern_order(ivl_expr_t net, unsigned idx);
  /* IVL_EX_CONCAT */
extern unsigned    ivl_expr_repeat(ivl_expr_t net);
  /* IVL_EX_SELECT */
extern ivl_select_type_t ivl_expr_sel_type(ivl_expr_t net);
  /* Source selector before canonical normalization, or nil. kind is 1 for
     a bit-select index and 2 for an indexed part-select base. */
extern ivl_expr_t ivl_expr_select_source(ivl_expr_t net);
extern unsigned char ivl_expr_select_source_kind(ivl_expr_t net);
  /* True when this padding select is an explicit source cast. */
extern int ivl_expr_explicit_cast(ivl_expr_t net);
  /* True when the explicit cast is a signed/unsigned sign cast. */
extern int ivl_expr_sign_cast(ivl_expr_t net);
  /* IVL_EX_EVENT */
extern ivl_event_t ivl_expr_event(ivl_expr_t net);
    /* IVL_EX_SEQUENCE: the declaration scope and declaration index of a
     named sequence reference used as a sequence formal default. */
  extern ivl_scope_t ivl_expr_sequence_scope(ivl_expr_t net);
  extern unsigned ivl_expr_sequence_index(ivl_expr_t net);
  /* IVL_EX_PROPERTY_REF: the declaration scope and declaration index of a
     named property reference used as a property formal default. */
  extern ivl_scope_t ivl_expr_property_ref_scope(ivl_expr_t net);
  extern unsigned ivl_expr_property_ref_index(ivl_expr_t net);
  /* IVL_EX_PROPERTY */
extern int ivl_expr_property_idx(ivl_expr_t net);
  /* IVL_EX_SCOPE */
extern ivl_scope_t ivl_expr_scope(ivl_expr_t net);
  /* IVL_EX_SCOPE of an interface port binding: members redirected to a
     module-local shadow signal (a module path destination, 25.6). */
extern unsigned ivl_expr_vif_binds(ivl_expr_t net);
extern ivl_signal_t ivl_expr_vif_bind(ivl_expr_t net, unsigned idx,
				      unsigned*pid);
  /* IVL_EX_ARRAY_SLICE IVL_EX_PROPERTY IVL_EX_SIGNAL */
extern ivl_signal_t ivl_expr_signal(ivl_expr_t net);
  /* any expression */
extern int         ivl_expr_signed(ivl_expr_t net);
  /* any expression */
extern int         ivl_expr_sized(ivl_expr_t net);
  /* IVL_EX_STRING */
extern const char* ivl_expr_string(ivl_expr_t net);
  /* IVL_EX_ULONG */
extern unsigned long ivl_expr_uvalue(ivl_expr_t net);
  /* any expression */
extern unsigned    ivl_expr_width(ivl_expr_t net);

extern const char* ivl_file_table_item(unsigned  idx);
extern unsigned ivl_file_table_index(const char *);
extern unsigned ivl_file_table_size(void);


/* ISLAND
 *
 * ivl_island_flag_set
 * ivl_island_flag_test
 *    Allow the user to test or set a boolean flag associated with the
 *    island.
 */
extern int ivl_island_flag_set(ivl_island_t net, unsigned flag, int value);
extern int ivl_island_flag_test(ivl_island_t net, unsigned flag);

extern const char* ivl_logic_file(ivl_net_logic_t net);
extern unsigned ivl_logic_lineno(ivl_net_logic_t net);

/* LOGIC
 * These types and functions support manipulation of logic gates. The
 * ivl_logic_t enumeration identifies the various kinds of gates that
 * the ivl_net_logic_t can represent. The various functions then
 * provide access to the bits of information for a given logic device.
 *
 * The ivl_net_logic_t nodes are bit-slice devices. That means that
 * the device may have width (and therefore processes vectors) but
 * each bit slice of the width is independent.
 *
 * ivl_logic_type
 *    This method returns the type of logic gate that the node
 *    represents. The logic type implies the meaning of the various pins.
 *
 * ivl_logic_name (obsolete)
 *    This method returns the complete name of the logic gate. Every
 *    gate has a complete name (that includes the scope) even if the
 *    Verilog source doesn't include one. The compiler will choose one
 *    if necessary.
 *
 * ivl_logic_basename
 *    This is the name of the gate without the scope part.
 *
 * ivl_logic_scope
 *    This is the scope that directly contains the logic device.
 *
 * ivl_logic_pins
 * ivl_logic_pin
 *    Return the nexus for the pin. If two pins are connected
 *    together, then these values are the same. Use the nexus
 *    functions to find other pins that are connected to this nexus.
 *
 * ivl_logic_width
 *    This returns the width of the logic array. This does not affect
 *    the number of pins, but implies the width of the vector at each
 *    pin.
 *
 * ivl_logic_delay
 *    Logic devices have a delay for each transition (0, 1 and Z).
 * ivl_logic_delay_is_per_bit
 *    True when a vector delay is applied independently to each bit. This is
 *    used for vector net declaration delays, as distinct from a delayed
 *    continuous assignment to a complete vector.
 * ivl_logic_delay_is_whole_vector
 *    True when a continuous-assignment delay selects one rise/fall/turn-off
 *    delay from the complete vector value (IEEE 1800-2023 10.3.3).
 *
 * ivl_logic_attr (obsolete)
 *    Return the value of a specific attribute, given the key name as
 *    a string. If the key is not defined, then return 0 (null).
 *
 * ivl_logic_attr_cnt
 * ivl_logic_attr_val
 *    These support iterating over logic attributes. The _cnt method
 *    returns the number of attributes attached to the gate, and the
 *    ivl_logic_attr_val returns the value of the attribute.
 *
 * SEMANTIC NOTES
 * The ivl_logic_width applies to all the pins of a logic device. If a
 * logic device has width, that means that it is actually an array of
 * logic devices that each process a bit slice of the
 * inputs/output. That implies that the widths of all the inputs and
 * the output must be identical.
 *
 * The ivl_logic_width  and ivl_logic_pins are *not* related. A logic
 * device has a number of pins that is the number of inputs to a logic
 * array of identical gates, and the ivl_logic_width, is the width of
 * the vector into each input pin and out of the output pin.
 *
 * The output pin is pin-0. The ivl_logic_driveX functions return the
 * drive strengths for the output pin-0, and match the drive values
 * stored in the ivl_nexus_ptr_t object for the pin.
 *
 * Logic devices have a logic propagation delay. The delay can be any
 * expression, although the most common expression is an IVL_EX_NUMBER
 * for a number value. The expression already includes scaling for the
 * containing module, so the delay value is always taken to be in
 * simulation clock ticks.
 *
 * If the delay is present, then ivl_logic_delay returns a non-nil
 * object. If any of the three delays is present, then all three are
 * present, even if they are all the same. The compiler will translate
 * shorthands into a complete set of delay expressions.
 *
 * The ivl_logic_delay expression will always be an IVL_EX_NUMBER, an
 * IVL_EX_ULONG, or an IVL_EX_SIGNAL. These expressions can easily be
 * used in structural contexts. The compiler will take care of
 * elaborating more complex expressions to nets.
 *
 * - IVL_LO_PULLUP/IVL_LO_PULLDOWN
 * These devices are grouped as logic devices with zero inputs because
 * the outputs have the same characteristics as other logic
 * devices. They are special only in that they have zero inputs, and
 * their drivers typically have strength other than strong.
 *
 * - IVL_LO_TRIREG
 * The charge storage of a trireg net (IEEE 1800-2023 6.6.4). It has one
 * pin, on the nexus of the net, and it is not a driver. The drive
 * strength of that pin (ivl_nexus_ptr_drive0) is the charge size:
 * IVL_DR_SMALL, IVL_DR_MEDIUM or IVL_DR_LARGE. ivl_logic_delay 0 and 1
 * are the rise and fall delays of the net declaration, and 2 is the
 * charge decay time (28.16.2), nil when the charge never decays. The
 * signal itself is a plain IVL_SIT_TRI.
 *
 * - IVL_LO_UDP
 * User defined primitives (UDPs) are like any other logic devices, in
 * that they are bit-slice devices. If they have a width, then they
 * are repeated to accommodate that width, and that implies that the
 * output and all the inputs must have the same width.
 *
 * The IVL_LO_UDP represents instantiations of UDP devices. The
 * ivl_udp_t describes the implementation.
 */

extern const char* ivl_logic_name(ivl_net_logic_t net);
extern const char* ivl_logic_basename(ivl_net_logic_t net);
extern ivl_scope_t ivl_logic_scope(ivl_net_logic_t net);
extern ivl_logic_t ivl_logic_type(ivl_net_logic_t net);
extern ivl_nexus_t ivl_logic_pin(ivl_net_logic_t net, unsigned pin);
extern unsigned    ivl_logic_pins(ivl_net_logic_t net);
extern ivl_udp_t   ivl_logic_udp(ivl_net_logic_t net);
extern ivl_expr_t  ivl_logic_delay(ivl_net_logic_t net, unsigned transition);
extern unsigned    ivl_logic_delay_is_per_bit(ivl_net_logic_t net);
extern unsigned    ivl_logic_delay_is_whole_vector(ivl_net_logic_t net);
/* Nonzero for the BUFZ of an undelayed explicit assignment from a whole
   packed two-state variable (IEEE 1800-2017/2023 4.9.1, 9.4.2). */
extern unsigned    ivl_logic_active_preload(ivl_net_logic_t net);
extern ivl_drive_t ivl_logic_drive0(ivl_net_logic_t net);
extern ivl_drive_t ivl_logic_drive1(ivl_net_logic_t net);
extern unsigned    ivl_logic_width(ivl_net_logic_t net);
extern unsigned    ivl_logic_event_synchronous(ivl_net_logic_t net);
/* Bit i marks a signed four-state operand on input pin i+1. */
extern unsigned    ivl_logic_signed_xz_mask(ivl_net_logic_t net);
extern unsigned    ivl_logic_is_cassign(ivl_net_logic_t net);
extern unsigned    ivl_logic_port_buffer(ivl_net_logic_t net);
extern unsigned    ivl_logic_reactive_output(ivl_net_logic_t net);

  /* DEPRECATED */
extern const char* ivl_logic_attr(ivl_net_logic_t net, const char*key);

extern unsigned        ivl_logic_attr_cnt(ivl_net_logic_t net);
extern ivl_attribute_t ivl_logic_attr_val(ivl_net_logic_t net, unsigned idx);

/* UDP
 * These methods allow access to the ivl_udp_t definition of a UDP.
 * The UDP definition is accessed through the ivl_logic_udp method of
 * an ivl_net_logic_t object.
 *
 * ivl_udp_name
 *    This returns the name of the definition of the primitive.
 *
 * ivl_udp_nin
 *    This is the number of inputs for the UDP definition.
 *
 * ivl_udp_rows
 * ivl_udp_row
 *    These methods give access to the rows that define the table of
 *    the primitive.
 *
 * SEMANTIC NOTES
 *
 * - Combinational primitives
 * These devices have no edge dependencies, and have no table entry
 * for the current input value. These have ivl_udp_sequ return 0
 * (false) and the length of each row is the number of inputs plus 1.
 * The first N characters correspond to the N inputs of the
 * device. The next character, the last character, is the output for
 * that row.
 *
 * - Sequential primitives
 * These devices allow edge transitions, and the rows are 1+N+1
 * characters long. The first character is the current output, the
 * next N characters the current input and the last character is the
 * new output.
 *
 * The ivl_udp_init value is only valid if the device is
 * sequential. It is the initial value for the output of the storage
 * element.
 */

extern int         ivl_udp_sequ(ivl_udp_t net);
extern unsigned    ivl_udp_nin(ivl_udp_t net);
extern char        ivl_udp_init(ivl_udp_t net);
extern const char* ivl_udp_row(ivl_udp_t net, unsigned idx);
extern unsigned    ivl_udp_rows(ivl_udp_t net);
extern const char* ivl_udp_name(ivl_udp_t net);
extern const char* ivl_udp_file(ivl_udp_t net);
extern unsigned    ivl_udp_lineno(ivl_udp_t net);
extern const char* ivl_udp_port(ivl_udp_t net, unsigned idx);

extern const char* ivl_lpm_file(ivl_lpm_t net);
extern unsigned    ivl_lpm_lineno(ivl_lpm_t net);

/* LPM
 * These functions support access to the properties of LPM
 * devices. LPM devices are a variety of devices that handle more
 * complex structural semantics. They are based on EIA LPM standard
 * devices, but vary to suite the technical situation.
 *
 * These are the functions that apply to all LPM devices:
 *
 * ivl_lpm_name (Obsolete)
 * ivl_lpm_basename
 *    Return the name of the device. The name is the name of the
 *    device with the scope part, and the basename is without the scope.
 *
 * ivl_lpm_delay
 *    LPM devices have a delay for each transition (0, 1 and Z).
 *
 * ivl_lpm_scope
 *    LPM devices exist within a scope. Return the scope that contains
 *    this device.
 *
 * ivl_lpm_type
 *    Return the ivl_lpm_type_t of the specific LPM device.
 *
 * ivl_lpm_width
 *    Return the width of the LPM device. What this means depends on
 *    the LPM type, but it generally has to do with the width of the
 *    output data path.
 *
 *
 * These functions apply to a subset of the LPM devices, or may have
 * varying meaning depending on the device:
 *
 * ivl_lpm_base
 *    The IVL_LPM_PART objects use this value as the base (first bit)
 *    of the part select. The ivl_lpm_width is the size of the part.
 *
 * ivl_lpm_data
 *    Return the input data nexus for device types that have input
 *    vectors. The "idx" parameter selects which data input is selected.
 *
 * ivl_lpm_datab (ANACHRONISM)
 *    This is the same as ivl_lpm_data(net,1), in other words the
 *    second data input. Use the ivl_lpm_data method instead.
 *
 * ivl_lpm_q
 *    Return the output data nexus for device types that have a single
 *    output vector. This is most devices, it turns out.
 *
 * ivl_lpm_selects
 *    This is the size of the select input for a LPM_MUX device, or the
 *    address bus width of an LPM_RAM.
 *
 * ivl_lpm_signed
 *    Arithmetic LPM devices may be signed or unsigned if there is a
 *    distinction. For some devices this gives the signedness of the
 *    output, but not all devices.
 *
 * ivl_lpm_size
 *    In addition to a width, some devices have a size. The size is
 *    often the number of inputs per out, i.e., the number of inputs
 *    per bit for a MUX.
 *
 * ivl_lpm_trigger
 *    SFUNC and UFUNC devices may have a trigger that forces the
 *    function output to be re-evaluated.
 *
 * SEMANTIC NOTES
 *
 * - Concatenation (IVL_LPM_CONCAT)
 * These devices take vectors in and combine them to form a single
 * output the width specified by ivl_lpm_width.
 *
 * The ivl_lpm_q nexus is the output from the concatenation.
 *
 * The ivl_lpm_data function returns the connections for the inputs to
 * the concatenation. The ivl_lpm_size function returns the number of
 * inputs help by the device.
 *
 * - Divide (IVL_LPM_DIVIDE)
 * The divide operators take two inputs and generate an output. The
 * ivl_lpm_width returns the width of the result. The width of the
 * inputs are their own.
 *
 * - Multiply (IVL_LPM_MULT)
 * The multiply takes two inputs and generates an output. Unlike other
 * arithmetic nodes, the width only refers to the output. The inputs
 * have independent widths, to reflect the arithmetic truth that the
 * width of a general multiply is the sum of the widths of the
 * inputs. In fact, the compiler doesn't assure that the widths of the
 * inputs add up to the width of the output, but the possibility
 * exists. It is *not* an error for the sum of the input widths to be
 * more than the width of the output, although the possibility of
 * overflow exists at run time.
 *
 * The inputs are always treated as unsigned. If the expression is
 * supposed to be signed, elaboration will generate the necessary sign
 * extension, so the target need not (must not) consider signedness.
 *
 * - Power (IVL_LPM_POW)
 * The power takes two inputs and generates an output. Unlike other
 * arithmetic nodes, the width only refers to the output. The inputs
 * have independent widths, to reflect the arithmetic truth that the
 * width of a general power is the XXXX of the widths of the
 * inputs.
 *
 * Power may be signed. This indicates the type of the exponent. The
 * base will always be treated as unsigned. The compiler must ensure
 * the width of the base is equal to the width of the output to
 * obtain the correct result when the base is really a signed value.
 *
 * - Part Select (IVL_LPM_PART_VP and IVL_LPM_PART_PV)
 * There are two part select devices, one that extracts a part from a
 * vector, and another that writes a part of a vector. The _VP is
 * Vector-to-Part, and _PV is Part-to-Vector. The _VP form is meant to
 * model part/bin selects in r-value expressions, where the _PV from
 * is meant to model part selects in l-value nets.
 *
 * In both cases, ivl_lpm_data(0) is the input pin, and ivl_lpm_q is the
 * output. In the case of the _VP device, the vector is input and the
 * part is the output. In the case of the _PV device, the part is the
 * input and the vector is the output.
 *
 * If the base of the part select is non-constant, then
 * ivl_lpm_data(1) is non-nil and is the select, or base, address of
 * the part. If this pin is nil, then the constant base is used
 * instead.
 *
 * Also in both cases, the width of the device is the width of the
 * part. In the _VP case, this is obvious as the output nexus has the
 * part width. In the _PV case, this is a little less obvious, but
 * still correct. The output being written to the wider vector is
 * indeed the width of the part, even though it is written to a wider
 * gate. The target will need to handle this case specially.
 *
 * - Substitute (IVL_LPM_SUBSTITUTE)
 * This device copies ivl_lpm_data(0) to the full-width output, replacing
 * a part with ivl_lpm_data(1). If ivl_lpm_data(2) is nil, ivl_lpm_base()
 * is the constant canonical base. Otherwise data(2) is the run-time base
 * and ivl_lpm_signed() gives its signedness. An X/Z or wholly out-of-range
 * run-time base leaves data(0) unchanged; a partially overlapping part is
 * clipped to the output vector.
 *
 * - Bi-directional Part Select (IVL_LPM_PART_BI)
 * This is not exactly a part select but a bi-directional partial link
 * of two nexa with different widths. This is used to implement tran
 * devices and inout ports in certain cases. The device width is the
 * width of the part. The ivl_lpm_q is the part end, and the
 * ivl_lpm_data(0) is the non-part end.
 *
 * - Comparisons (IVL_LPM_CMP_GT/GE/EQ/NE/EEQ/NEE/EQX/EQZ)
 * These devices have two inputs, available by the ivl_lpm_data()
 * function, and one output available by the ivl_lpm_q function. The
 * output width is always 1, but the ivl_lpm_width() returns the width
 * of the inputs. Both inputs must have the same width.
 *
 * The CMP_GE and CMP_GT nodes may also be signed or unsigned, with
 * the obvious implications. The widths are matched by the compiler
 * (so the target need not worry about sign extension) but when doing
 * magnitude compare, the signedness does matter. In any case, the
 * result of the compare is always unsigned.
 *
 * The EQX and EQZ nodes are wildcard compares, where xz bits (EQX) or
 * z bits (EQZ) in the data(1) operand are treated as wildcards. no
 * bits in the data(0) operand are wild. This matches the
 * SystemVerilog convention for the ==? operator.
 *
 * - Mux Device (IVL_LPM_MUX)
 * The MUX device has a q output, a select input, and a number of data
 * inputs. The ivl_lpm_q output and the ivl_lpm_data inputs all have
 * the width from the ivl_lpm_width() method. The Select input, from
 * ivl_lpm_select, has the width ivl_lpm_selects().
 *
 * The ivl_lpm_data() method returns the inputs of the MUX device. The
 * ivl_lpm_size() method returns the number of data inputs there
 * are. All the data inputs have the same width, the width of the
 * ivl_lpm_q output. The type of the device is divined from the
 * inputs and the Q. All the types must be exactly the same.
 *
 * - D-FlipFlop (IVL_LPM_FF)
 * This device is an edge sensitive register. The ivl_lpm_q output and
 * single ivl_lpm_data input are the same width, ivl_lpm_width. This
 * device carries a vector like other LPM devices.
 *
 * - Latch (IVL_LPM_LATCH)
 * This device is an asynchronous latch. The ivl_lpm_q output and
 * single ivl_lpm_data input are the same width, ivl_lpm_width. This
 * device carries a vector like other LPM devices.
 *
 * - Array port (IVL_LPM_ARRAY)
 * These are structural ports into a memory device. They represent
 * address/data ports of a memory device that the context can hook to
 * for read or write. Read devices have an ivl_lpm_q output port that
 * is the data being read.
 *
 * The ivl_lpm_array function returns the ivl_signal_t for the unpacked
 * array that the port accesses. The ivl_lpm_width for the port matches
 * the packed word width of that signal.
 *
 * Read or write, the ivl_lpm_select nexus is the address. The
 * ivl_lpm_selects function returns the vector width of the
 * address. The range of the address is always from 0 to the memory
 * size-1 -- the canonical form. It is up to the compiler to generate
 * offsets to correct for a range declaration.
 *
 * Read ports use ivl_lpm_q as the data output and have no clock. A
 * synchronous write port has a null ivl_lpm_q, uses ivl_lpm_data(0) as
 * the input, ivl_lpm_clk as its edge clock, and ivl_lpm_enable as its
 * scalar write enable. ivl_lpm_negedge selects the active edge. In
 * either case the data vector width matches the packed array word.
 *
 * - Reduction operators (IVL_LPM_RE_*)
 * These devices have one input, a vector, and generate a single bit
 * result. The width from the ivl_lpm_width is the width of the input
 * vector.
 *
 * - Repeat Node (IVL_LPM_REPEAT)
 * This node takes as input a single vector, and outputs a single
 * vector. The ivl_lpm_width if this node is the width of the *output*
 * vector. The ivl_lpm_size() returns the number of times the input is
 * repeated to get the desired width. The ivl core assures that the
 * input vector is exactly ivl_lpm_width() / ivl_lpm_size() bits.
 *
 * - Sign Extend (IVL_LPM_SIGN_EXT)
 * This node takes a single input and generates a single output. The
 * input must be signed, and the output will be a vector sign extended
 * to the desired width. The ivl_lpm_width() value is the output
 * width, the input will be whatever it wants to be.
 *
 * - Shifts (IVL_LPM_SHIFTL/SHIFTR)
 * This node takes two inputs, a vector and a shift distance. The
 * ivl_lpm_data(0) nexus is the vector input, and the ivl_lpm_data(1)
 * the shift distance. The vector input is the same width as the
 * output, but the distance has its own width.
 *
 * The ivl_lpm_signed() flag means for IVL_LPM_SHIFTR that the right
 * shift is *signed*. For SHIFTL, then signed-ness is meaningless.
 * For either direction, ivl_lpm_shift_signed_xz() requires an all-X
 * result if any vector input bit is X/Z. ivl_lpm_shift_coalesce()
 * requests concat-style delivery for fixed in-range zero-fill shifts.
 *
 * - System function call (IVL_LPM_SFUNC)
 * This device represents a netlist call to a system function. The
 * inputs to the device are passed to a system function, and the
 * result is sent via the output. The ivl_lpm_q function returns the
 * output nexus.
 *
 * The ivl_lpm_size function returns the number of arguments, and the
 * ivl_lpm_data(net,N) returns the nexa for the argument.
 *
 * The ivl_lpm_string(net) function returns the name of the system
 * function (i.e. "$display") that was found in the source code. The
 * compiler does little checking of that name.
 *
 * The ivl_lpm_trigger function retrieves the trigger event that
 * indicates when the system function needs to be re-evaluated. If
 * there is no trigger event, the system function only needs to be
 * re-evaluated when a change is detected on its input ports.
 *
 * - User Function Call (IVL_LPM_UFUNC)
 * This device is special as it represents a call to a user defined
 * function (behavioral code) within a netlist. The inputs to the
 * function are connected to the net, as is the output.
 *
 * The function definition is associated with a scope, and the
 * ivl_lpm_define function returns the scope that is that definition.
 * See the ivl_scope_* functions for how to get at the actual
 * definition.
 *
 * As with many LPM nodes, the ivl_lpm_q function returns the nexus
 * for the signal function return value. The width of this nexus must
 * exactly match the width of the device from ivl_lpm_width.
 *
 * The ivl_lpm_data function retrieves the nexa for all the input
 * ports. The ivl_lpm_size function returns the number of inputs for
 * the device, and the ivl_lpm_data() function index argument selects
 * the port to retrieve. Each port is sized independently.
 *
 * The ivl_lpm_trigger function retrieves the trigger event that
 * indicates when the user function needs to be re-evaluated. If
 * there is no trigger event, the user function only needs to be
 * re-evaluated when a change is detected on its input ports.
 */

extern const char*    ivl_lpm_name(ivl_lpm_t net); /* (Obsolete) */
extern const char*    ivl_lpm_basename(ivl_lpm_t net);
extern ivl_expr_t     ivl_lpm_delay(ivl_lpm_t net, unsigned transition);
extern ivl_scope_t    ivl_lpm_scope(ivl_lpm_t net);
extern int            ivl_lpm_signed(ivl_lpm_t net);
extern ivl_lpm_type_t ivl_lpm_type(ivl_lpm_t net);
extern unsigned       ivl_lpm_width(ivl_lpm_t net);
extern unsigned       ivl_lpm_event_synchronous(ivl_lpm_t net);
  /* True for a fixed packed-select part that is the root of an event
     expression and must publish every NBA update. */
extern int            ivl_lpm_part_event_direct(ivl_lpm_t net);
  /* True for reductions that yield X if any operand bit is X/Z. */
extern int            ivl_lpm_reduce_signed_xz(ivl_lpm_t net);
extern int            ivl_lpm_shift_signed_xz(ivl_lpm_t net);
extern int            ivl_lpm_shift_coalesce(ivl_lpm_t net);
extern ivl_event_t    ivl_lpm_trigger(ivl_lpm_t net);

  /* IVL_LPM_FF */
extern ivl_nexus_t ivl_lpm_async_clr(ivl_lpm_t net);
extern ivl_nexus_t ivl_lpm_async_set(ivl_lpm_t net);
  /* When both asynchronous controls are present, return nonzero if
     async set has priority over async clear. */
extern unsigned    ivl_lpm_async_set_priority(ivl_lpm_t net);
extern ivl_expr_t  ivl_lpm_aset_value(ivl_lpm_t net);
extern ivl_nexus_t ivl_lpm_sync_clr(ivl_lpm_t net);
extern ivl_nexus_t ivl_lpm_sync_set(ivl_lpm_t net);
extern ivl_expr_t  ivl_lpm_sset_value(ivl_lpm_t net);
  /* IVL_LPM_ARRAY */
extern ivl_signal_t ivl_lpm_array(ivl_lpm_t net);
  /* IVL_LPM_PART IVL_LPM_SUBSTITUTE */
extern unsigned ivl_lpm_base(ivl_lpm_t net);
  /* IVL_LPM_FF IVL_LPM_ARRAY (write port) */
extern unsigned    ivl_lpm_negedge(ivl_lpm_t net);
extern ivl_nexus_t ivl_lpm_clk(ivl_lpm_t net);
  /* IVL_LPM_UFUNC */
extern ivl_scope_t  ivl_lpm_define(ivl_lpm_t net);
  /* IVL_LPM_FF IVL_LPM_LATCH IVL_LPM_ARRAY (write port) */
extern ivl_nexus_t ivl_lpm_enable(ivl_lpm_t net);
  /* IVL_LPM_ADD IVL_LPM_CONCAT IVL_LPM_FF IVL_LPM_PART IVL_LPM_MULT
     IVL_LPM_MUX IVL_LPM_POW IVL_LPM_SHIFTL IVL_LPM_SHIFTR IVL_LPM_SUB
     IVL_LPM_UFUNC IVL_LPM_SUBSTITUTE IVL_LPM_LATCH
     IVL_LPM_ARRAY (write port) */
extern ivl_nexus_t ivl_lpm_data(ivl_lpm_t net, unsigned idx);
  /* IVL_LPM_ADD IVL_LPM_MULT IVL_LPM_POW IVL_LPM_SUB IVL_LPM_CMP_EQ
     IVL_LPM_CMP_EEQ IVL_LPM_CMP_EQX IVL_LPM_CMP_EQZ IVL_LPM_CMP_NEE */
extern ivl_nexus_t ivl_lpm_datab(ivl_lpm_t net, unsigned idx);
  /* IVL_LPM_ADD IVL_LPM_FF IVL_LPM_MULT IVL_LPM_PART IVL_LPM_POW
     IVL_LPM_SUB IVL_LPM_UFUNC IVL_LPM_CMP_EEQ IVL_LPM_CMP_EQX
     IVL_LPM_CMP_EQZ IVL_LPM_CMP_NEE IVL_LPM_SUBSTITUTE IVL_LPM_LATCH */
extern ivl_nexus_t ivl_lpm_q(ivl_lpm_t net);
extern ivl_drive_t ivl_lpm_drive0(ivl_lpm_t net);
extern ivl_drive_t ivl_lpm_drive1(ivl_lpm_t net);
  /* IVL_LPM_MUX */
extern unsigned ivl_lpm_selects(ivl_lpm_t net);
  /* IVL_LPM_MUX */
extern ivl_nexus_t ivl_lpm_select(ivl_lpm_t net);
  /* IVL_LPM_CONCAT IVL_LPM_MUX IVL_LPM_REPEAT IVL_LPM_UFUNC */
extern unsigned ivl_lpm_size(ivl_lpm_t net);
  /* IVL_LPM_SFUNC */
extern const char*ivl_lpm_string(ivl_lpm_t net);
  /* IVL_LPM_VIF_PROXY */
extern unsigned ivl_lpm_vif_root_word(ivl_lpm_t net);
extern ivl_nexus_t ivl_lpm_vif_validity(ivl_lpm_t net);
extern unsigned ivl_lpm_vif_member(ivl_lpm_t net);
extern unsigned ivl_lpm_vif_word(ivl_lpm_t net);
extern unsigned ivl_lpm_vif_path_count(ivl_lpm_t net);
extern unsigned ivl_lpm_vif_path(ivl_lpm_t net, unsigned idx);
/* IVL_VT_NO_TYPE for a virtual-interface proxy, otherwise the struct leaf type. */
extern ivl_variable_type_t ivl_lpm_vif_struct_leaf_type(ivl_lpm_t net);

/* LVAL
 * The l-values of assignments are concatenation of ivl_lval_t
 * objects. Each lvi_lval_t object is an assignment to a var or a
 * memory, through a bit select, part select or word select.
 *
 * Var lvals are things like assignments to a part select or a bit
 * select. Assignment to the whole variable is a special case of a
 * part select, as is a bit select with a constant expression.
 *
 * ivl_lval_width
 *    The width of a vector that this lval can receive. This accounts
 *    for the local part selecting I might to in the lval object, as
 *    well as the target object width.
 *
 * ivl_lval_mux (* obsolete *)
 *
 * ivl_lval_nest
 *    If the l-value is an object more complex than a variable, then
 *    this returns the nested l-value (and ivl_lval_sig==0).
 *
 * ivl_lval_sig
 *    If the l-value is a variable, this method returns the signal
 *    object that is the target of the assign.
 *
 * ivl_lval_part_off
 *    The part select of the signal is based here. This is the
 *    canonical index of bit-0 of the part select. The return value is
 *    an ivl_expr_t. If the return value is nil, then take the offset
 *    as zero. Otherwise, evaluate the expression to get the offset.
 *
 * ivl_lval_idx
 *    If the l-value is a memory, this method returns an
 *    ivl_expr_t that represents the index expression.  Otherwise, it
 *    returns 0.
 *
 * ivl_lval_is_array_slice
 *    True only when ivl_lval_idx is the canonical base of an unpacked-array
 *    slice rather than an ordinary indexed element. The l-value's exact type
 *    is the selected fixed array (or the queue type for q[lo:$]).
 *
 * ivl_lval_is_queue_slice
 *    True only for an explicitly written queue suffix-slice l-value
 *    q[lo:$]. In that case ivl_lval_idx is the lower-bound expression
 *    and the l-value retains the complete queue type. This bit separates
 *    the slice from the ordinary indexed-element l-value q[lo].
 *
 * ivl_lval_property_idx
 *    If the l-value is a class object, this is the name of a property
 *    to select from the object. If this property is not present (<0)
 *    then the l-value represents the class object itself.
 *
 * SEMANTIC NOTES
 * The ivl_lval_width is not necessarily the same as the width of the
 * signal or memory word it represents. It is the width of the vector
 * it receives and assigns. This may be less than the width of the
 * signal (or even 1) if only a part of the l-value signal is to be
 * assigned.
 *
 * The ivl_lval_part_off is the canonical base of a part or
 * bit select.
 *
 * - Array words
 * If the l-value is an array, then ivl_lval_idx function will return
 * an expression that calculates the address of the array word. If
 * the referenced signal has more than one word, this expression must
 * be present. If the signal has exactly one word (it is not an array)
 * then the ivl_lval_idx expression must *not* be present.
 *
 * For array words, the ivl_lval_width is the width of the word.
 *
 * - Arrayed properties
 * If the l-value is a class property, then the ivl_lval_idx function
 * will return an expression if the property is in fact arrayed. The
 * expression is the canonical index for elements in the property.
 */

extern unsigned    ivl_lval_width(ivl_lval_t net);

/* Exact type of one l-value member. Unlike the assignment-wide type, this
 * remains available for members of a concatenation. */
extern ivl_type_t   ivl_lval_net_type(ivl_lval_t net);
extern ivl_expr_t  ivl_lval_mux(ivl_lval_t net) __attribute__((deprecated)); /* XXXX Obsolete? */
extern ivl_expr_t  ivl_lval_idx(ivl_lval_t net);
extern int         ivl_lval_is_array_slice(ivl_lval_t net);
extern int         ivl_lval_is_queue_slice(ivl_lval_t net);
extern ivl_expr_t  ivl_lval_part_off(ivl_lval_t net);
/* Source-facing selector expression for the assignment operand: the
 * resolved variable, array element or bit/part select at source
 * coordinates. Target code uses it to describe LHS operands with the
 * same selector construction as RHS expressions. */
extern ivl_expr_t  ivl_lval_source_expr(ivl_lval_t net);
/* A nonzero carrier width bounds an indexed packed part select to one
 * statically selected packed element. part_off remains an absolute canonical
 * bit offset in the complete signal; carrier_off is absolute as well. */
extern uint64_t ivl_lval_part_carrier_off(ivl_lval_t net);
extern unsigned ivl_lval_part_carrier_width(ivl_lval_t net);
extern ivl_expr_t ivl_lval_dynamic_part_carrier(ivl_lval_t net);
extern ivl_select_type_t ivl_lval_sel_type(ivl_lval_t net);
extern ivl_stream_range_t ivl_lval_stream_range(ivl_lval_t net);
extern ivl_expr_t ivl_lval_stream_range_first(ivl_lval_t net);
extern ivl_expr_t ivl_lval_stream_range_second(ivl_lval_t net);
extern int ivl_lval_property_idx(ivl_lval_t net);
extern ivl_signal_t ivl_lval_sig(ivl_lval_t net);
extern ivl_lval_t  ivl_lval_nest(ivl_lval_t net);

/* The source-order concatenation grouping of a force or release LHS.
 * A concatenation node has no l-value and ordered children; a leaf has
 * one l-value and no children. Returns null for a non-concatenation LHS. */
extern ivl_force_lhs_t ivl_stmt_force_lhs(ivl_statement_t net);
extern ivl_lval_t ivl_force_lhs_lval(ivl_force_lhs_t net);
extern unsigned ivl_force_lhs_children(ivl_force_lhs_t net);
extern ivl_force_lhs_t ivl_force_lhs_child(ivl_force_lhs_t net, unsigned idx);


/* NEXUS
 * connections of signals and nodes is handled by single-bit
 * nexus. These functions manage the ivl_nexus_t object. They also
 * manage the ivl_nexus_ptr_t objects that are closely related to the
 * nexus.
 *
 * ivl_nexus_name
 *    Each nexus is given a name, typically derived from the signals
 *    connected to it, but completely made up if need be. The name of
 *    every nexus is unique.
 *
 * ivl_nexus_ptrs
 *    This function returns the number of pointers that are held by
 *    the nexus. It should always return at least 1. The pointer
 *    proper is accessed by index.
 *
 * ivl_nexus_ptr
 *    Return a nexus pointer given the nexus and an index.
 *
 * ivl_nexus_set_private
 * ivl_nexus_get_private
 *    The target module often needs to associate data with a nexus for
 *    later use when the nexus is encountered associated with a
 *    device. These methods allow the code generator to store to or
 *    retrieve from a nexus a void* of private data. This pointer is
 *    guaranteed to be 0 before the target module is invoked.
 *
 * Once an ivl_nexus_ptr_t is selected by the ivl_nexus_ptr method,
 * the properties of the pointer can be accessed by the following
 * methods:
 *
 * ivl_nexus_ptr_pin
 *    This returns the pin number of the device where this nexus
 *    points. It is the bit within the signal or logic device that is
 *    connected to the nexus.
 *
 *    If the target is an LPM device, then this value is zero, and it
 *    is up to the application to find the pin that refers to this
 *    nexus. The problem is that LPM devices do not have a pinout per
 *    se, the pins all have specific names.
 *
 * ivl_nexus_ptr_con
 *    If this is a pointer to a magic constant device, then this
 *    returns the net_const object.
 *
 * ivl_nexus_ptr_drive0
 * ivl_nexus_ptr_drive1
 *    These are the 0 and 1 strength values for the devices. For most
 *    devices, these values are fixed by the description in the
 *    original source, with the default as IVL_DR_STRONG. For pins
 *    that are input only, drive0 and drive1 are both IVL_DR_HiZ.
 *
 *    The strength of strength-aware devices (such as nmos devices)
 *    does not really matter, as long as the output is not
 *    IVL_DR_HiZ. Testing for HiZ drivers is how code generators
 *    detect inputs.
 *
 * ivl_nexus_ptr_log
 *    If the target object is an ivl_net_logic_t, this method returns
 *    the object. Otherwise, this method returns 0.
 *
 * ivl_nexus_ptr_lpm
 *    If the target object is an ivl_lpm_t, this method returns the
 *    object. Otherwise, this method returns 0.
 *
 * ivl_nexus_ptr_sig
 *    If the target object is an ivl_signal_t, this method returns the
 *    object. If the target is not a signal, this method returns 0.
 *
 * SEMANTIC NOTES
 * All the device pins that connect to a nexus have the same
 * type. That means, for example, that vector pins have the same
 * width. The compiler will insure this is so.
 */

extern const char*     ivl_nexus_name(ivl_nexus_t net) __attribute__((deprecated));
extern unsigned        ivl_nexus_ptrs(ivl_nexus_t net);
extern ivl_nexus_ptr_t ivl_nexus_ptr(ivl_nexus_t net, unsigned idx);

extern void  ivl_nexus_set_private(ivl_nexus_t net, void*data);
extern void* ivl_nexus_get_private(ivl_nexus_t net);


extern ivl_drive_t  ivl_nexus_ptr_drive0(ivl_nexus_ptr_t net);
extern ivl_drive_t  ivl_nexus_ptr_drive1(ivl_nexus_ptr_t net);
extern unsigned     ivl_nexus_ptr_pin(ivl_nexus_ptr_t net);
extern ivl_branch_t ivl_nexus_ptr_branch(ivl_nexus_ptr_t net);
extern ivl_net_const_t ivl_nexus_ptr_con(ivl_nexus_ptr_t net);
extern ivl_net_logic_t ivl_nexus_ptr_log(ivl_nexus_ptr_t net);
extern ivl_lpm_t    ivl_nexus_ptr_lpm(ivl_nexus_ptr_t net);
extern ivl_switch_t ivl_nexus_ptr_switch(ivl_nexus_ptr_t net);
extern ivl_signal_t ivl_nexus_ptr_sig(ivl_nexus_ptr_t net);

/* PARAMETER
 * Parameters are named constants associated with a scope. The user
 * may set in the Verilog source the value of parameters, and that
 * leads to ivl_parameter_t objects contained in the ivl_scope_t
 * objects.
 *
 * Parameters are essentially named constants. These constant values
 * can be accessed by looking at the scope (using ivl_scope_param) or
 * they can be discovered when they are used, via the
 * ivl_expr_parameter function. The fact that a constant has a name
 * (i.e. is a parameter) does not otherwise impose on the value or
 * interpretation of the constant expression so far as ivl_target is
 * concerned. The target may need this information, or may choose to
 * completely ignore it.
 *
 * ivl_parameter_basename
 *    return the name of the parameter.
 *
 * ivl_parameter_scope
 *    Return the scope of the parameter. The parameter name is only
 *    unique within its scope.
 *
 * ivl_parameter_expr
 *    Return the value of the parameter. This should be a simple
 *    constant expression, an IVL_EX_STRING or IVL_EX_NUMBER.
 *
 * ivl_parameter_assign_expr
 *    Return the separately elaborated RHS of an explicit value parameter
 *    assignment, or NULL if the parameter was not explicitly assigned.
 *
 * ivl_parameter_default_expr
 *    The declaration's default expression, elaborated in the declaring
 *    scope without folding (IEEE 1800-2023 37.28 detail 3). NULL when
 *    the default is the plain constant the parameter's value already
 *    is, or when it cannot be described.
 *
 * ivl_parameter_msb
 * ivl_parameter_lsb
 *    Returns the MSB and LSB for the parameter. For a parameter without
 *    a range the value is zero based and the width of the expression is
 *    used to determine the MSB.
 *
 * ivl_parameter_width
 *    return |MSB - LSB| + 1
 *
 * ivl_parameter_signed
 *    Returns if the parameter was declared to be signed.
 *
 * ivl_parameter_local
 *    Return whether parameter was local (localparam, implicit genvar etc)
 *    or not.
 *
 * ivl_parameter_is_type
 *    Return whether the parameter is a type parameter or not.
 *
 * ivl_parameter_file
 * ivl_parameter_lineno
 *    Returns the file and line where this parameter is defined
 */
extern const char* ivl_parameter_basename(ivl_parameter_t net);
extern ivl_scope_t ivl_parameter_scope(ivl_parameter_t net);
extern ivl_expr_t  ivl_parameter_expr(ivl_parameter_t net);
extern ivl_expr_t  ivl_parameter_assign_expr(ivl_parameter_t net);
extern ivl_expr_t  ivl_parameter_default_expr(ivl_parameter_t net);
extern int         ivl_parameter_msb(ivl_parameter_t net);
extern int         ivl_parameter_lsb(ivl_parameter_t net);
extern unsigned    ivl_parameter_width(ivl_parameter_t net);
extern int         ivl_parameter_signed(ivl_parameter_t net);
extern int         ivl_parameter_local(ivl_parameter_t net);
extern int         ivl_parameter_is_type(ivl_parameter_t net);
/* Return the effective data type of a type parameter, or NULL for a value
 * parameter. */
extern ivl_type_t  ivl_parameter_type(ivl_parameter_t net);
/* Return the declared data type of a parameter, or NULL for an associative
 * parameter. */
extern ivl_type_t  ivl_parameter_declared_type(ivl_parameter_t net);
/* Typedef aliases on a value parameter's declared type, outermost first
   (IEEE 1800-2017 37.23 detail 1, 2023 37.25 detail 1). */
extern unsigned    ivl_parameter_typedef_aliases(ivl_parameter_t net);
extern const char* ivl_parameter_typedef_alias(ivl_parameter_t net,
						unsigned idx);
extern const char* ivl_parameter_file(ivl_parameter_t net);
extern unsigned    ivl_parameter_lineno(ivl_parameter_t net);


/* SCOPE
 * Scopes of various sort have these properties. Use these methods to
 * access them. Scopes come to exist in the elaborated design
 * generally when a module is instantiated, though they also come from
 * named blocks, tasks and functions.
 *
 * - module instances (IVL_SCT_MODULE)
 *    A module instance scope may contain events, logic gates, lpm
 *    nodes, signals, and possibly children. The children are further
 *    instances, or function/task scopes. Module instances do *not*
 *    contain a definition.
 *
 * - function scopes (IVL_SCT_FUNCTION)
 *    These scopes represent functions. A function may not be a root,
 *    so it is contained within a module instance scope. A function is
 *    required to have a definition (in the form of a statement) and a
 *    signal (IVL_SIG_REG) that is its return value.
 *
 *    A single function scope is created each time the module with the
 *    definition is instantiated.
 *
 *
 * - task scopes (IVL_SCT_TASK)
 *    [...]
 *
 * ivl_scope_attr_cnt
 * ivl_scope_attr_val
 *    A scope may have attributes attached to it. These functions
 *    allow the target to access the attributes values.
 *
 * ivl_scope_children
 *    A scope may in turn contain other scopes. This method iterates
 *    through all the child scopes of a given scope. If the function
 *    returns any value other than 0, the iteration stops and the
 *    method returns that value. Otherwise, iteration continues until
 *    the children run out.
 *
 *    If the scope has no children, this method will return 0 and
 *    otherwise do nothing.
 *
 * ivl_scope_childs
 * ivl_scope_child
 *    This is an alternative way of getting at the childs scopes of a
 *    given scope.
 *
 * ivl_scope_def
 *    Task definition scopes carry a task definition, in the form of
 *    a statement. This method accesses that definition. The
 *    ivl_scope_def function must return a statement for scopes that
 *    are type FUNCTION or TASK, and must return nil otherwise.
 *
 * ivl_scope_def_file
 * ivl_scope_def_lineno
 *    Returns the file and line where this scope is defined.
 *
 * ivl_scope_enumerate
 * ivl_scope_enumerates
 *    Scopes have 0 or more enumeration types in them.
 *
 * ivl_scope_event
 * ivl_scope_events
 *    Scopes have 0 or more event objects in them.
 *
 * ivl_scope_file
 * ivl_scope_lineno
 *    Returns the instantiation file and line for this scope.
 *
 * ivl_scope_func_type
 * ivl_scope_func_signed
 * ivl_scope_func_width
 *
 *    If the scope is a function, these function can be used to get
 *    the type of the return value.
 *
 * ivl_scope_is_auto
 *    Is the task or function declared to be automatic?
 *
 * ivl_scope_is_disable_target
 *    Does any disable statement in the design target this scope? The
 *    break, continue and return flow controls count, since they are
 *    lowered to disables.
 *
 * ivl_scope_is_cell
 *    Is the module defined to be a cell?
 *
 * ivl_scope_var
 * ivl_scope_vars
 *    REMOVED
 *
 * ivl_scope_log
 * ivl_scope_logs
 *    Scopes have 0 or more logic devices in them. A logic device is
 *    represented by ivl_logic_t.
 *
 * ivl_scope_lpm
 * ivl_scope_lpms
 *    Scopes have 0 or more LPM devices in them. These functions access
 *    those devices.
 *
 * ivl_scope_name
 * ivl_scope_basename
 *    Every scope has a hierarchical name. This name is also a prefix
 *    of all the names of objects contained within the scope. The
 *    ivl_scope_basename is the name of the scope without the included
 *    hierarchy.
 *
 * ivl_scope_param
 * ivl_scope_params
 *    A scope has zero or more named parameters. These parameters have
 *    a name and an expression value.
 *
 * ivl_scope_parent
 *    If this is a non-root scope, then the parent is the scope that
 *    contains this scope. Otherwise, the parent is nil.
 *
 * ivl_scope_port
 * ivl_scope_ports
 *    Scopes that are functions or tasks have ports defined by
 *    signals. These methods access the ports by name.
 *
 *    If this scope represents a function, then the ports list
 *    includes the return value, as port 0. The remaining ports are
 *    the input ports in order.
 *
 * ivl_scope_sig
 * ivl_scope_sigs
 *    Scopes have 0 or more signals in them. These signals are
 *    anything that can become and ivl_signal_t, include synthetic
 *    signals generated by the compiler.
 *
 * ivl_scope_time_precision
 *    Scopes have their own intrinsic time precision, typically from
 *    the timescale compiler directive. This method returns the
 *    precision as a signed power of 10 value.
 *
 * ivl_scope_time_units
 *    Scopes have their own intrinsic time units, typically from the
 *    timescale compiler directive. This method returns the units as a
 *    signed power of 10 value.
 *
 * ivl_scope_type
 * ivl_scope_tname
 *    Scopes have a type and a type name. For example, if a scope is
 *    an instance of module foo, its type is IVL_SCT_MODULE and its
 *    type name is "foo". This is different from the instance name
 *    returned by ivl_scope_name above.
 */

/*
 * ivl_scope_property_decl_count
 * ivl_scope_property_decl_name
 *    Concurrent property declarations owned by this scope (IEEE 1800-2017
 *    37.49, 1800-2023 37.51), in declaration order. Exposed to VPI as
 *    vpiPropertyDecl objects.
 */
extern unsigned        ivl_scope_property_decl_count(ivl_scope_t net);
extern const char*     ivl_scope_property_decl_name(ivl_scope_t net,
						       unsigned idx);
extern unsigned        ivl_scope_property_decl_formal_count(ivl_scope_t net,
							  unsigned idx);
extern const char*     ivl_scope_property_decl_formal_name(ivl_scope_t net,
							 unsigned idx,
							 unsigned formal_idx);
extern int             ivl_scope_property_decl_formal_direction(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx);
  /* Formal kind: 0 untyped, 1 data type, 2 property, 3 sequence, 4 event. */
extern int             ivl_scope_property_decl_formal_kind(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx);
extern ivl_type_t      ivl_scope_property_decl_formal_type(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx);
  /* Declared default expression of an ordinary property formal, in the
     declaring scope (IEEE 1800-2017 37.49 / 2023 37.51, 16.8). */
extern ivl_expr_t      ivl_scope_property_decl_formal_default_expr(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx);
  /* Event-expression default of a property formal: source-ordered terms. */
  extern unsigned ivl_scope_property_decl_formal_event_count(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx);
  extern int ivl_scope_property_decl_formal_event_edge(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx,
							      unsigned term_idx);
  extern int ivl_scope_property_decl_formal_event_named(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx,
							      unsigned term_idx);
  extern ivl_expr_t ivl_scope_property_decl_formal_event_expr(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx,
							      unsigned term_idx);
  extern ivl_expr_t ivl_scope_property_decl_formal_event_guard(
							      ivl_scope_t net,
							      unsigned idx,
							      unsigned formal_idx,
							      unsigned term_idx);

/*
 * ivl_scope_clocking_decl_count
 * ivl_scope_clocking_decl_name
 * ivl_scope_clocking_decl_named
 *    Clocking block declarations owned by this scope (IEEE 1800-2017 14.3,
 *    37.46; 1800-2023 37.48), in declaration order, exposed to VPI as
 *    vpiClockingBlock objects. An unnamed declaration has no public name
 *    (ivl_scope_clocking_decl_name returns 0) but is still counted.
 */
extern unsigned        ivl_scope_clocking_decl_count(ivl_scope_t net);
extern const char*     ivl_scope_clocking_decl_name(ivl_scope_t net,
						      unsigned idx);
extern int             ivl_scope_clocking_decl_named(ivl_scope_t net,
						     unsigned idx);

/*
 * Clocking input/output declarations owned by a clocking block, in
 * declaration order. direction is 1 (input), 2 (output), or 3 (inout),
 * matching the VPI vpiDirection values. expr is the referenced signal
 * path when it is a simple identifier, or null for other expressions.
 */
extern unsigned        ivl_scope_clocking_decl_io_count(ivl_scope_t net,
						       unsigned cb_idx);
extern const char*     ivl_scope_clocking_decl_io_name(ivl_scope_t net,
						      unsigned cb_idx,
						      unsigned io_idx);
extern int             ivl_scope_clocking_decl_io_direction(ivl_scope_t net,
							 unsigned cb_idx,
							 unsigned io_idx);
extern const char*     ivl_scope_clocking_decl_io_expr(ivl_scope_t net,
							unsigned cb_idx, unsigned io_idx);
/* Elaborated mapping expression for an explicit clocking declaration
   assignment (IEEE 1800-2017/2023 14.3-14.5, 37.46/37.48). */
extern ivl_expr_t      ivl_scope_clocking_decl_io_expr_node(ivl_scope_t net,
							unsigned cb_idx, unsigned io_idx);
extern int             ivl_scope_clocking_decl_input_edge(ivl_scope_t net,
							unsigned cb_idx);
extern int             ivl_scope_clocking_decl_output_edge(ivl_scope_t net,
							 unsigned cb_idx);
extern unsigned        ivl_scope_clocking_decl_property_count(ivl_scope_t net,
							  unsigned cb_idx);
extern const char*     ivl_scope_clocking_decl_property_name(ivl_scope_t net,
							unsigned cb_idx,
							unsigned prop_idx);
extern unsigned        ivl_scope_clocking_property_decl_index(ivl_scope_t net,
							 unsigned cb_idx,
							 unsigned prop_idx);
extern unsigned        ivl_scope_clocking_decl_sequence_count(ivl_scope_t net,
							  unsigned cb_idx);
extern const char*     ivl_scope_clocking_decl_sequence_name(ivl_scope_t net,
							 unsigned cb_idx,
							 unsigned seq_idx);
/* The source event control of a clocking block (IEEE 1800-2017 14.3/14.10
   and 37.46, 1800-2023 37.48). Terms are in source order; edge is 0 for a
   value-change term, 1 for posedge, 2 for negedge, and 3 for explicit edge.
   A named event has named != 0 and expr is its IVL_EX_EVENT expression. */
extern unsigned        ivl_scope_clocking_decl_event_count(ivl_scope_t net,
							   unsigned cb_idx);
extern int             ivl_scope_clocking_decl_event_edge(ivl_scope_t net,
							  unsigned cb_idx,
							  unsigned term_idx);
extern int             ivl_scope_clocking_decl_event_named(ivl_scope_t net,
							   unsigned cb_idx,
							   unsigned term_idx);
extern ivl_expr_t      ivl_scope_clocking_decl_event_expr(ivl_scope_t net,
							  unsigned cb_idx,
							  unsigned term_idx);
extern ivl_expr_t      ivl_scope_clocking_decl_event_guard(ivl_scope_t net,
							   unsigned cb_idx,
							   unsigned term_idx);

extern unsigned        ivl_scope_attr_cnt(ivl_scope_t net);
extern ivl_attribute_t ivl_scope_attr_val(ivl_scope_t net, unsigned idx);
/* Typed definition attribute of a module scope, or null past the end
   (IEEE 1800-2017 37.81, 2023 37.83). */
extern const struct ivl_decl_attr_s* ivl_scope_decl_attr(ivl_scope_t net,
							 unsigned idx);

extern int          ivl_scope_children(ivl_scope_t net,
				       ivl_scope_f func, void*cd);

extern ivl_statement_t ivl_scope_def(ivl_scope_t net);
extern const char* ivl_scope_def_file(ivl_scope_t net);
extern unsigned ivl_scope_def_lineno(ivl_scope_t net);

extern size_t      ivl_scope_childs(ivl_scope_t net);
extern ivl_scope_t ivl_scope_child(ivl_scope_t net, size_t idx);
extern unsigned   ivl_scope_classes(ivl_scope_t net);
extern ivl_type_t ivl_scope_class(ivl_scope_t net, unsigned idx);
/* The lexical declaration of a class scope and its declared virtual flag.
   Class typespec scopes are the concrete types that can have a runtime
   class record. A generic declaration has a definition scope only. */
extern ivl_scope_t ivl_scope_class_declaration(ivl_scope_t net, int*concrete);
extern int ivl_scope_class_virtual(ivl_scope_t net);
/* Source-order constraint declarations owned by the class definition. */
extern unsigned ivl_scope_class_constraints(ivl_scope_t net);
extern const char*ivl_scope_class_constraint(ivl_scope_t net, unsigned idx,
					     int*is_static, int*is_pure,
					     int*is_external);
/* Declared class methods in source order, including prototypes that have
   no executable scope in the emitted design (IEEE 1800-2017 37.29). */
extern unsigned ivl_scope_class_methods(ivl_scope_t net);
extern const char*ivl_scope_class_method_name(ivl_scope_t net, unsigned idx);
extern int ivl_scope_class_method_is_task(ivl_scope_t net, unsigned idx);
extern int ivl_scope_class_method_is_static(ivl_scope_t net, unsigned idx);
/* The ordinary superclass, excluding interface-class relations. */
extern ivl_type_t ivl_scope_class_base(ivl_scope_t net);
extern int ivl_type_class_builtin(ivl_type_t net);
extern ivl_scope_t ivl_scope_class_base_declaration(ivl_scope_t net);
extern const char*ivl_scope_class_base_name(ivl_scope_t net);
extern unsigned ivl_scope_class_base_params(ivl_scope_t net);
extern ivl_parameter_t ivl_scope_class_base_param(ivl_scope_t net, unsigned idx,
						  ivl_expr_t*rhs, int*by_name);
/* The declaration whose constructor this scope implements, and the
   constructor-chain actuals in source order. */
extern ivl_scope_t ivl_scope_class_chain(ivl_scope_t net);
extern unsigned ivl_scope_class_chain_argc(ivl_scope_t net);
extern ivl_expr_t ivl_scope_class_chain_arg(ivl_scope_t net, unsigned idx);
extern unsigned ivl_scope_class_properties(ivl_scope_t net);
/* Get a source declaration by ordinal. Return its index in *layout. */
extern int ivl_scope_class_property(ivl_scope_t net, unsigned ordinal,
				    ivl_type_t*layout, const char**name, int*qual);
extern ivl_scope_t ivl_type_class_typespec_scope(ivl_type_t net);
/* Lexical class declaration scope, including non-concrete specializations. */
extern ivl_scope_t ivl_type_class_decl_scope(ivl_type_t net);
extern unsigned       ivl_scope_enumerates(ivl_scope_t net);
extern ivl_enumtype_t ivl_scope_enumerate(ivl_scope_t net, unsigned idx);
/* Explicit user typedef declarations owned by this lexical scope. */
extern unsigned       ivl_scope_typedefs(ivl_scope_t net);
extern const char*    ivl_scope_typedef_name(ivl_scope_t net, unsigned idx);
extern ivl_type_t     ivl_scope_typedef_type(ivl_scope_t net, unsigned idx);
/* Package objects referenced through imports in this lexical scope. */
extern unsigned       ivl_scope_imports(ivl_scope_t net);
extern const char*    ivl_scope_import_name(ivl_scope_t net, unsigned idx);
extern const char*    ivl_scope_import_package(ivl_scope_t net, unsigned idx);
extern unsigned       ivl_scope_nettypes(ivl_scope_t net);
extern ivl_nettype_t   ivl_scope_nettype(ivl_scope_t net, unsigned idx);
extern const char*     ivl_nettype_name(ivl_nettype_t nettype);
extern const char*     ivl_nettype_alias(ivl_nettype_t nettype);
extern const char*     ivl_nettype_with(ivl_nettype_t nettype);
extern unsigned     ivl_scope_events(ivl_scope_t net);
extern ivl_event_t  ivl_scope_event(ivl_scope_t net, unsigned idx);
extern const char* ivl_scope_file(ivl_scope_t net);
extern unsigned ivl_scope_is_auto(ivl_scope_t net);
extern unsigned ivl_scope_is_disable_target(ivl_scope_t net);
  /* Does this automatic scope own an activation frame, or is it
     collapsed into the enclosing frame? (Meaningful only when
     ivl_scope_is_auto is true.) */
extern unsigned ivl_scope_auto_frame(ivl_scope_t net);
  /* Return true if the scope is (or is inside) a program block
     (IEEE 1800-2017 clause 24); program processes schedule in the
     Reactive region set. */
extern unsigned ivl_scope_program(ivl_scope_t net);
/* M12: interface scopes and their modport names (VPI object model). */
extern unsigned ivl_scope_is_interface(ivl_scope_t net);
extern unsigned ivl_scope_modports(ivl_scope_t net);
extern const char* ivl_scope_modport_name(ivl_scope_t net, unsigned idx);
  /* Sequence declarations owned directly by this scope, in declaration
     order (IEEE 1800-2017 37.51 / 2023 37.53 VPI identity). */
extern unsigned ivl_scope_sequence_decls(ivl_scope_t net);
extern const char* ivl_scope_sequence_decl_name(ivl_scope_t net, unsigned idx);
  /* Sequence declaration formals in declaration order (VPI
     vpiSeqFormalDecl; IEEE 1800-2017 37.51 / 2023 37.53). */
extern unsigned ivl_scope_sequence_decl_formal_count(ivl_scope_t net,
						     unsigned idx);
extern const char* ivl_scope_sequence_decl_formal_name(ivl_scope_t net,
							unsigned idx,
							unsigned formal_idx);
  /* Formal kind: 0 untyped, 1 data type, 2 sequence, 3 event. */
extern int ivl_scope_sequence_decl_formal_kind(ivl_scope_t net,
						unsigned idx,
						unsigned formal_idx);
extern ivl_type_t ivl_scope_sequence_decl_formal_type(ivl_scope_t net,
							unsigned idx,
							unsigned formal_idx);
  /* True for local input formals; ordinary formals have no direction. */
extern unsigned ivl_scope_sequence_decl_formal_local_input(ivl_scope_t net,
							unsigned idx,
							unsigned formal_idx);
  /* Declared default expression of an ordinary sequence formal, in the
     declaring scope (IEEE 1800-2017 37.51 / 2023 37.53, 16.8). */
extern ivl_expr_t ivl_scope_sequence_decl_formal_default_expr(ivl_scope_t net,
								unsigned idx,
								unsigned formal_idx);
  /* Event-expression default of a sequence formal: source-ordered terms. */
  extern unsigned ivl_scope_sequence_decl_formal_event_count(
								ivl_scope_t net,
								unsigned idx,
								unsigned formal_idx);
  extern int ivl_scope_sequence_decl_formal_event_edge(
								ivl_scope_t net,
								unsigned idx,
								unsigned formal_idx,
								unsigned term_idx);
  extern int ivl_scope_sequence_decl_formal_event_named(
								ivl_scope_t net,
								unsigned idx,
								unsigned formal_idx,
								unsigned term_idx);
  extern ivl_expr_t ivl_scope_sequence_decl_formal_event_expr(
								ivl_scope_t net,
								unsigned idx,
								unsigned formal_idx,
								unsigned term_idx);
  extern ivl_expr_t ivl_scope_sequence_decl_formal_event_guard(
								ivl_scope_t net,
								unsigned idx,
								unsigned formal_idx,
								unsigned term_idx);
  /* M12-6: modport port lists — VPI direction codes (vpiInput=1,
     vpiOutput=2, vpiInout=3, vpiNoDirection=5 for ref/import). */
extern unsigned ivl_scope_modport_ports(ivl_scope_t net, unsigned idx);
extern const char* ivl_scope_modport_port_name(ivl_scope_t net,
                                               unsigned idx, unsigned pidx);
extern int ivl_scope_modport_port_dir(ivl_scope_t net,
                                      unsigned idx, unsigned pidx);
extern unsigned ivl_scope_is_cell(ivl_scope_t net);
extern unsigned ivl_scope_lineno(ivl_scope_t net);
/* True for a module instance with no unsupported source statements. */
extern int ivl_scope_stmt_coverage(ivl_scope_t net);
extern unsigned     ivl_scope_logs(ivl_scope_t net);
extern ivl_net_logic_t ivl_scope_log(ivl_scope_t net, unsigned idx);
extern unsigned     ivl_scope_lpms(ivl_scope_t net);
extern ivl_lpm_t    ivl_scope_lpm(ivl_scope_t, unsigned idx);
extern const char*  ivl_scope_name(ivl_scope_t net);
extern const char*  ivl_scope_basename(ivl_scope_t net);
/* True for a loop-generate element, even if its name contains brackets. */
extern int ivl_scope_generate_array_member(ivl_scope_t net);
extern unsigned     ivl_scope_params(ivl_scope_t net);
extern ivl_parameter_t ivl_scope_param(ivl_scope_t net, unsigned idx);
extern ivl_scope_t  ivl_scope_parent(ivl_scope_t net);

extern unsigned ivl_scope_mod_module_ports(ivl_scope_t net);
extern const char *ivl_scope_mod_module_port_name(ivl_scope_t net, unsigned idx );
  /* The actual connected to port IDX of this module instance, elaborated
     in the parent scope (vpiHighConn, IEEE 1800-2023 37.14), or NULL
     when the port is unconnected or the actual cannot be described. */
extern ivl_expr_t ivl_scope_mod_module_port_highconn(ivl_scope_t net, unsigned idx);
  /* For an interface port IDX of this module instance, the interface
     instance it is bound to, and in *MODPORT the modport it selects (nil
     for none); NULL for any other port (IEEE 1800-2023 37.14, 37.15). */
extern ivl_scope_t ivl_scope_mod_module_port_iface(ivl_scope_t net, unsigned idx,
						   const char**modport);
  /* The formal of port IDX when it is a port expression (a select or a
     concatenation, IEEE 1800-2023 23.2.2.1) rather than a plain name,
     elaborated in this scope (vpiLowConn, 37.14); NULL otherwise. */
extern ivl_expr_t ivl_scope_mod_module_port_lowconn(ivl_scope_t net, unsigned idx);
  /* The instance arrays declared in this scope (IEEE 1800-2023 37.11):
     their count; the name and declared bounds of array IDX; its elements
     in left-to-right order (|right - left| + 1 of them); and its
     array-level actuals in port order (none unless all of them could be
     described). */
extern unsigned ivl_scope_inst_arrays(ivl_scope_t net);
extern const char* ivl_scope_inst_array_name(ivl_scope_t net, unsigned idx,
					     long*left, long*right);
extern unsigned ivl_scope_inst_array_rank(ivl_scope_t net, unsigned idx);
extern unsigned ivl_scope_inst_array_count(ivl_scope_t net, unsigned idx);
extern void ivl_scope_inst_array_range(ivl_scope_t net, unsigned idx,
					unsigned range, long*left, long*right);
extern ivl_scope_t ivl_scope_inst_array_element(ivl_scope_t net, unsigned idx,
						unsigned elem);
extern unsigned ivl_scope_inst_array_conns(ivl_scope_t net, unsigned idx);
extern ivl_expr_t ivl_scope_inst_array_conn(ivl_scope_t net, unsigned idx,
					    unsigned conn);
extern ivl_signal_port_t ivl_scope_mod_module_port_type(ivl_scope_t net, unsigned idx );
extern int ivl_scope_mod_module_port_vpi_type(ivl_scope_t net, unsigned idx );
extern unsigned ivl_scope_mod_module_port_width(ivl_scope_t net, unsigned idx );
extern ivl_net_logic_t ivl_scope_mod_module_port_buffer(ivl_scope_t net, unsigned idx );

extern unsigned     ivl_scope_ports(ivl_scope_t net);
extern ivl_signal_t ivl_scope_port(ivl_scope_t net, unsigned idx);
extern ivl_nexus_t  ivl_scope_mod_port(ivl_scope_t net, unsigned idx);
extern unsigned     ivl_scope_sigs(ivl_scope_t net);
extern ivl_signal_t ivl_scope_sig(ivl_scope_t net, unsigned idx);
/* Timing checks (IEEE 1800-2023 37.40) of a module scope, emitted only
 * with -gspecify. ivl_tchk_type is the Annex K vpiTchkType code. Term 0 is
 * the reference event and term 1 the data event; a one-signal check
 * ($width, $period) has no data term signal. ivl_tchk_term_bit returns 1
 * and the declared index when a term is a constant bit select. A term
 * edge is an Annex K vpiEdge mask (0: no edge).
 * Each limit is a hidden real variable the synthesized checker reads,
 * with its elaborated value in scope time units. */
/* When the design calls $sdf_annotate, a path delay that uses an
 * annotatable specparam keeps its expressions (one per declared delay) in
 * reverse Polish tokens: 'c' a constant (value), 's' the specparam's
 * run-time storage signal (sig), or an operator '+', '-', '*', '/', 'n'
 * (negation). ivl_path_delay_exprs is 0 for plain constant delays. */
extern unsigned ivl_path_delay_exprs(ivl_delaypath_t net);
extern unsigned ivl_path_delay_expr_tokens(ivl_delaypath_t net, unsigned expr);
extern int ivl_path_delay_expr_token(ivl_delaypath_t net, unsigned expr,
				     unsigned idx, double*value,
				     ivl_signal_t*sig);

extern unsigned     ivl_scope_tchks(ivl_scope_t net);
extern ivl_tchk_t   ivl_scope_tchk(ivl_scope_t net, unsigned idx);
extern int          ivl_tchk_type(ivl_tchk_t net);
extern const char*  ivl_tchk_file(ivl_tchk_t net);
extern unsigned     ivl_tchk_lineno(ivl_tchk_t net);
extern ivl_signal_t ivl_tchk_term_sig(ivl_tchk_t net, unsigned term);
extern int          ivl_tchk_term_bit(ivl_tchk_t net, unsigned term, long*bit);
extern unsigned     ivl_tchk_term_edge(ivl_tchk_t net, unsigned term);
extern ivl_signal_t ivl_tchk_term_condit(ivl_tchk_t net, unsigned term);
extern const char*  ivl_tchk_term_condition_text(ivl_tchk_t net, unsigned term);
extern unsigned     ivl_tchk_limits(ivl_tchk_t net);
extern ivl_signal_t ivl_tchk_limit_sig(ivl_tchk_t net, unsigned idx);
extern double       ivl_tchk_limit(ivl_tchk_t net, unsigned idx);
  /* With -gneg-tchk (IEEE 1800 31.9) the checker uses limit + shift,
     clamped at 0; the shift is 0 otherwise. */
extern double       ivl_tchk_limit_shift(ivl_tchk_t net, unsigned idx);
extern ivl_signal_t ivl_tchk_notifier(ivl_tchk_t net);

/* CONTINUOUS ASSIGNMENTS (IEEE 1800-2023 37.47)
 *
 * ivl_scope_contassigns
 * ivl_scope_contassign
 *    The continuous assignments elaborated in a scope. They are kept
 *    only so that targets can expose them as objects; the structural
 *    netlist already carries their behavior.
 *
 * ivl_contassign_lval
 *    The l-value read as an expression, or nil when the l-value is not
 *    a whole net.
 *
 * ivl_contassign_rval
 *    The r-value expression, at the width of the l-value.
 *
 * ivl_contassign_driver
 *    The basename of the logic device or LPM in the same scope that
 *    drives the l-value, or nil when there is none (a constant).
 *
 * ivl_contassign_drive0
 * ivl_contassign_drive1
 *    The drive strengths of the assignment.
 *
 * ivl_contassign_net_decl
 *    True for a net declaration assignment.
 */
extern unsigned         ivl_scope_contassigns(ivl_scope_t net);
/* An explicit FSM and its space-separated, MSB-first state encodings. */
extern unsigned         ivl_scope_fsm_states(ivl_scope_t net);
extern const char*      ivl_scope_fsm_state(ivl_scope_t net, unsigned idx,
                                           ivl_signal_t*signal, int*has_initializer);
extern ivl_contassign_t ivl_scope_contassign(ivl_scope_t net, unsigned idx);
extern ivl_expr_t       ivl_contassign_lval(ivl_contassign_t net);
extern ivl_expr_t       ivl_contassign_rval(ivl_contassign_t net);
extern const char*      ivl_contassign_driver(ivl_contassign_t net);
extern ivl_drive_t      ivl_contassign_drive0(ivl_contassign_t net);
extern ivl_drive_t      ivl_contassign_drive1(ivl_contassign_t net);
extern int              ivl_contassign_net_decl(ivl_contassign_t net);
  /* The delay expressions of the assignment as written (rise, fall,
     decay), for vpiDelay (IEEE 1800-2023 37.47); none when there are no
     delays or one of them cannot be described. */
extern unsigned         ivl_contassign_delays(ivl_contassign_t net);
extern ivl_expr_t       ivl_contassign_delay(ivl_contassign_t net, unsigned idx);
extern const char*      ivl_contassign_file(ivl_contassign_t net);
extern unsigned         ivl_contassign_lineno(ivl_contassign_t net);

/* NET ALIAS STATEMENTS (IEEE 1800-2017 37.74, 2023 37.76)
 *
 * ivl_scope_alias_stmts
 * ivl_scope_alias_stmt
 *    Whole-net alias statements of a scope, with the ordered declared
 *    operands as written; the final operand is the common RHS.
 *
 * ivl_alias_stmt_operands
 * ivl_alias_stmt_operand
 *    The ordered net operands. The signal is the declared base net.
 *
 * ivl_alias_stmt_operand_expr
 *    The value expression of an operand: the selected value for constant
 *    index/range/array-word selections, or the whole net.
 *
 * ivl_alias_stmt_operand_selects
 * ivl_alias_stmt_operand_select
 *    The member, constant index and range selectors in source order.
 *
 * ivl_alias_stmt_operand_parent
 *    For a built-in unpacked struct member leaf, the declared aggregate
 *    name that owns the source-facing member handle; null otherwise.
 *
 * ivl_alias_stmt_operand_handle
 * ivl_alias_operand_expr
 * ivl_alias_operand_signal
 * ivl_alias_operand_is_pattern
 * ivl_alias_operand_selects
 * ivl_alias_operand_select
 * ivl_alias_operand_parent
 * ivl_alias_operand_children
 * ivl_alias_operand_child
 *    The recursive source operand tree. A concatenation or positional
 *    assignment pattern owns its ordered child operands and exposes its
 *    value expression as a concat; leaves carry their declared base net,
 *    selectors and optional unpacked aggregate name.
 *
 * ivl_alias_stmt_file
 * ivl_alias_stmt_lineno
 *    The source location of the alias statement.
 */
extern unsigned          ivl_scope_alias_stmts(ivl_scope_t net);
extern ivl_alias_stmt_t  ivl_scope_alias_stmt(ivl_scope_t net, unsigned idx);
extern unsigned          ivl_alias_stmt_operands(ivl_alias_stmt_t net);
extern ivl_signal_t      ivl_alias_stmt_operand(ivl_alias_stmt_t net, unsigned idx);
extern ivl_expr_t        ivl_alias_stmt_operand_expr(ivl_alias_stmt_t net, unsigned idx);
extern unsigned          ivl_alias_stmt_operand_selects(ivl_alias_stmt_t net, unsigned idx);
extern ivl_alias_select_t ivl_alias_stmt_operand_select(ivl_alias_stmt_t net,
						       unsigned idx, unsigned sel);
extern const char*       ivl_alias_stmt_operand_parent(ivl_alias_stmt_t net,
						       unsigned idx);
extern ivl_alias_operand_t ivl_alias_stmt_operand_handle(ivl_alias_stmt_t net,
							 unsigned idx);
extern ivl_expr_t        ivl_alias_operand_expr(ivl_alias_operand_t operand);
extern ivl_signal_t      ivl_alias_operand_signal(ivl_alias_operand_t operand);
extern int               ivl_alias_operand_is_pattern(ivl_alias_operand_t operand);
extern unsigned          ivl_alias_operand_selects(ivl_alias_operand_t operand);
extern ivl_alias_select_t ivl_alias_operand_select(ivl_alias_operand_t operand,
						   unsigned sel);
extern const char*       ivl_alias_operand_parent(ivl_alias_operand_t operand);
extern unsigned          ivl_alias_operand_children(ivl_alias_operand_t operand);
extern ivl_alias_operand_t ivl_alias_operand_child(ivl_alias_operand_t operand,
						   unsigned idx);
extern const char*       ivl_alias_stmt_file(ivl_alias_stmt_t net);
extern unsigned          ivl_alias_stmt_lineno(ivl_alias_stmt_t net);

/* DEFPARAMS (IEEE 1800-2023 37.28)
 *
 * ivl_scope_defparams
 * ivl_scope_defparam
 *    The defparam statements of a scope, once resolved: each names the
 *    parameter it assigns (ivl_defparam_parameter) and the r-value as
 *    elaborated in this scope (ivl_defparam_rhs).
 */
extern unsigned        ivl_scope_defparams(ivl_scope_t net);
extern ivl_defparam_t  ivl_scope_defparam(ivl_scope_t net, unsigned idx);
extern ivl_parameter_t ivl_defparam_parameter(ivl_defparam_t net);
extern ivl_expr_t      ivl_defparam_rhs(ivl_defparam_t net);
extern const char*     ivl_defparam_file(ivl_defparam_t net);
extern unsigned        ivl_defparam_lineno(ivl_defparam_t net);

extern unsigned     ivl_scope_switches(ivl_scope_t net);
extern ivl_switch_t ivl_scope_switch(ivl_scope_t net, unsigned idx);
extern ivl_scope_type_t ivl_scope_type(ivl_scope_t net);
extern const char*  ivl_scope_tname(ivl_scope_t net);
/* Module library and qualified controlling config, or NULL if absent. */
extern const char*  ivl_scope_library(ivl_scope_t net);
extern const char*  ivl_scope_config(ivl_scope_t net);
/* Lexical coverage key if it differs from the module type name, or NULL. */
extern const char*  ivl_scope_module_definition_key(ivl_scope_t net);
extern int          ivl_scope_time_precision(ivl_scope_t net);
extern int          ivl_scope_time_units(ivl_scope_t net);

extern ivl_variable_type_t ivl_scope_func_type(ivl_scope_t net);
extern int ivl_scope_func_signed(ivl_scope_t net);
extern unsigned ivl_scope_func_width(ivl_scope_t net);
extern int ivl_scope_is_dpi_import(ivl_scope_t net);
extern const char*ivl_scope_dpi_c_name(ivl_scope_t net);
/* The DPI qualifier returned by ivl_scope_dpi_cstr(). */
#define IVL_DPI 1
#define IVL_DPI_C 2
extern int ivl_scope_dpi_pure(ivl_scope_t net);
extern int ivl_scope_dpi_context(ivl_scope_t net);
extern int ivl_scope_dpi_cstr(ivl_scope_t net);
/* DPI export (IEEE 1800-2017 35.5): a normal SV subroutine additionally
   made callable from C under ivl_scope_dpi_export_c_name(). */
extern int ivl_scope_is_dpi_export(ivl_scope_t net);
extern const char*ivl_scope_dpi_export_c_name(ivl_scope_t net);
extern int ivl_scope_is_virtual_method(ivl_scope_t net);

/* SIGNALS
 * Signals are named things in the Verilog source, like wires and
 * regs, and also named things that are created as temporaries during
 * certain elaboration or optimization steps. A signal may also be a
 * port of a module or task.
 *
 * Signals have a name (obviously) and types. A signal may also be
 * signed or unsigned.
 *
 * ivl_signal_nex
 *    This is the nexus of the signal. This is used for managing
 *    connections to the rest of the net. There is exactly one pin for
 *    each word of a signal. Each word may in turn be a vector. The
 *    word address is the zero-based index for the word. It is up to
 *    the context to translate different bases to the canonical address.
 *
 * ivl_signal_array_base
 * ivl_signal_array_count
 * ivl_signal_array_addr_swapped
 *    The signal may be arrayed. If so, the array_count is >1. Each
 *    word of the array has its own nexus. The array_base is the
 *    address in the Verilog source for the canonical zero word. This
 *    may be negative, positive or zero. The array addresses may be
 *    reversed/swapped.
 *
 *    Note that arraying of the signal into words is distinct from the
 *    vectors. The width of a signal is the width of a WORD.
 *
 * ivl_signal_dimensions
 *    The signal may be an array (of vectors) in which case this
 *    function returns >0, the number of dimensions of the array.
 *
 * ivl_signal_discipline
 *    If the signal has been declared with a domain (Verilog-AMS) then
 *    this function will return a non-nil ivl_discipline_t.
 *
 * ivl_signal_msb (deprecated)
 * ivl_signal_lsb (deprecated)
 * ivl_signal_packed_dimensions
 * ivl_signal_packed_msb
 * ivl_signal_packed_lsb
 * ivl_signal_width
 *    These functions return the msb and lsb packed indices. The
 *    packed dimensions are declared differently from array
 *    dimensions, like so:
 *       reg [4:1][7:0] sig...
 *    which has two packed dimensions. The [4:1] dimension is the
 *    first, and so forth. If the signal is a scalar, it has 0
 *    dimension.
 *
 *    The ivl_signal_msb/ivl_signal_lsb functions are deprecated
 *    versions that only work with variables that have less than two
 *    dimensions. They will return msb==lsb==0 for scalars.
 *
 * ivl_signal_port
 *    If the signal is a port to a module, this function returns the
 *    port direction. If the signal is not a port, it returns
 *    IVL_SIP_NONE.
 *
 * ivl_signal_signed
 *    A signal, which is a vector, may be signed. In Verilog 2000, any
 *    net or variable may be signed. This function returns true if the
 *    signal is signed.
 *
 * ivl_signal_local
 *    A signal that was generated by the compiler as a place holder is
 *    marked as local.
 *
 * ivl_signal_lifetime
 *    Signals declared inside subroutines or procedural blocks can
 *    carry an explicit lifetime override (`static` or `automatic`)
 *    that differs from the containing scope default.
 *
 * ivl_signal_forced_net
 *    Return whether the signal is a net that is the subject of a force
 *    statement.
 *
 * ivl_signal_type
 *    Return the type of the signal, i.e., reg, wire, tri0, etc.
 *
 * ivl_signal_data_type
 *    Return the data type of the signal, i.e. logic, real, bool,
 *    etc. All the signals connected to a nexus should have the same
 *    data type
 *
 * ivl_signal_resolution_function
 *    For a signal declared with a user-defined nettype that has a
 *    resolution function, return the function scope. Return nil for all
 *    other signals. Aliases return the canonical nettype's resolver.
 *
 * ivl_signal_npath
 * ivl_signal_path
 *    This function returns the delay path object for the signal. The
 *    delay path has this signal as the output, the source is attached
 *    to the delay path itself.
 *
 * ivl_signal_name (DEPRECATED)
 *    This function returns the fully scoped hierarchical name for the
 *    signal. The name refers to the entire vector that is the signal.
 *
 *    NOTE: This function is deprecated. The hierarchical name is too
 *    vague a construct when escaped names can have . characters in
 *    them. Do no use this function in new code, it will disappear.
 *
 * ivl_signal_basename
 *    This function returns the name of the signal, without the scope
 *    information. This is the tail of the signal name. Since Verilog
 *    has an escape syntax, this name can contain any ASCII
 *    characters, except NULL or white space. The leading \ and
 *    trailing ' ' of escaped names in Verilog source are not part of
 *    the name, so not included here.
 *
 * ivl_signal_attr
 *    Icarus Verilog supports attaching attributes to signals, with
 *    the attribute value (a string) associated with a key. This
 *    function returns the attribute value for the given key. If the
 *    key does not exist, the function returns 0.
 *
 * ivl_signal_file
 * ivl_signal_lineno
 *    Returns the file and line where this signal is defined.
 */

extern ivl_scope_t ivl_signal_scope(ivl_signal_t net);
extern ivl_nexus_t ivl_signal_nex(ivl_signal_t net, unsigned word);
extern int         ivl_signal_array_base(ivl_signal_t net);
extern unsigned    ivl_signal_array_count(ivl_signal_t net);
extern unsigned    ivl_signal_array_addr_swapped(ivl_signal_t net);
extern unsigned    ivl_signal_dimensions(ivl_signal_t net);
  /* The declared bounds of unpacked dimension <dim>, counting from the
     leftmost (0). ivl_signal_array_base/array_count describe the FLAT
     word array the signal is stored as, which is all a one-dimensional
     signal needs; these say what shape that storage is declared to
     have, which a multi-dimensional one also needs -- an open-array
     formal built from it is nested, and its per-dimension bounds are
     what svLow/svHigh report (IEEE 1800-2017 H.10.2). Returns 0 for
     a dim beyond ivl_signal_dimensions(). */
extern int         ivl_signal_array_dim_msb(ivl_signal_t net, unsigned dim);
extern int         ivl_signal_array_dim_lsb(ivl_signal_t net, unsigned dim);
extern ivl_discipline_t ivl_signal_discipline(ivl_signal_t net);
extern unsigned    ivl_signal_packed_dimensions(ivl_signal_t net);
extern int         ivl_signal_packed_msb(ivl_signal_t net, unsigned dim);
extern int         ivl_signal_packed_lsb(ivl_signal_t net, unsigned dim);
extern int         ivl_signal_msb(ivl_signal_t net) __attribute__((deprecated));
extern int         ivl_signal_lsb(ivl_signal_t net) __attribute__((deprecated));
extern unsigned    ivl_signal_width(ivl_signal_t net);
extern ivl_signal_port_t ivl_signal_port(ivl_signal_t net);
extern int         ivl_signal_module_port_index(ivl_signal_t net);
/* True for a SystemVerilog const variable/formal, including const ref. */
extern int         ivl_signal_const(ivl_signal_t net);
/* True for a task/function formal declared with the 2023 `ref static` qualifier. */
extern int         ivl_signal_ref_static(ivl_signal_t net);
extern int         ivl_signal_signed(ivl_signal_t net);
extern int         ivl_signal_integer(ivl_signal_t net);
/* True when a variable is declared with the SystemVerilog `time` type. */
extern int         ivl_signal_is_time(ivl_signal_t net);
extern int         ivl_signal_local(ivl_signal_t net);
/* True when the variable's declaration has an initializer. */
extern int         ivl_signal_decl_init(ivl_signal_t net);
/* True when an always_comb or always_latch process assigns this variable. */
extern int         ivl_signal_comb_driven(ivl_signal_t net);
/* Declared trireg charge strength, or IVL_DR_HiZ for other signals. */
extern ivl_drive_t ivl_signal_charge_strength(ivl_signal_t net);
extern ivl_lifetime_t ivl_signal_lifetime(ivl_signal_t net);
extern unsigned    ivl_signal_forced_net(ivl_signal_t net);
/* True if elaboration converted a variable to an unresolved wire. */
extern int         ivl_signal_coerced_to_uwire(ivl_signal_t net);
/* Test for a recorded continuous driver on a canonical word and bit. */
extern int         ivl_signal_word_bit_driven(ivl_signal_t net, unsigned word,
                                               unsigned bit);
extern unsigned    ivl_signal_npath(ivl_signal_t net);
extern ivl_delaypath_t ivl_signal_path(ivl_signal_t net, unsigned idx);
extern ivl_signal_type_t ivl_signal_type(ivl_signal_t net);
/* Declared built-in net kind as a VPI vpiNetType code (vpiWire for a net
   that has no more specific declared kind). IEEE 1800-2017/2023 37.16. */
extern int ivl_signal_declared_net_type(ivl_signal_t net);
extern ivl_variable_type_t ivl_signal_data_type(ivl_signal_t net);
extern ivl_type_t  ivl_signal_net_type(ivl_signal_t net);
/* The original interconnect declaration, independent of its resolved type. */
extern int         ivl_signal_is_interconnect(ivl_signal_t net);
/* True if the declaration uses a user-defined nettype, resolved or not. */
extern int         ivl_signal_is_user_nettype(ivl_signal_t net);
/* Built-in unpacked-struct net anchors expose their bound member nets in
   declaration order. The count is zero for every other signal. */
extern unsigned    ivl_signal_unpacked_struct_member_count(ivl_signal_t net);
extern ivl_signal_t ivl_signal_unpacked_struct_member(ivl_signal_t net,
                                                       unsigned idx);
extern const char* ivl_signal_unpacked_struct_member_name(ivl_signal_t net,
                                                          unsigned idx);
/* True if the interconnect declaration specified packed or unpacked ranges. */
extern int         ivl_signal_interconnect_declared_shape(ivl_signal_t net);
/* The number of packed dimensions in the interconnect declaration. */
extern unsigned    ivl_signal_interconnect_packed_rank(ivl_signal_t net);
/* Packed bounds as written in the interconnect declaration. */
extern void        ivl_signal_interconnect_packed_bounds(ivl_signal_t net,
                                 unsigned dim, int*left, int*right);
/* Connected leaf type metadata for explicitly shaped interconnects. */
extern unsigned    ivl_signal_interconnect_leaf_types(ivl_signal_t net);
extern void        ivl_signal_interconnect_leaf_position(ivl_signal_t net,
                                 unsigned idx, unsigned*word, unsigned*bit);
extern ivl_type_t  ivl_signal_interconnect_leaf_type(ivl_signal_t net,
                                 unsigned idx);
extern unsigned    ivl_signal_interconnect_leaf_typedef_aliases(ivl_signal_t net,
                                 unsigned idx);
extern const char* ivl_signal_interconnect_leaf_typedef_alias(ivl_signal_t net,
                                 unsigned idx, unsigned adx);
extern ivl_scope_t ivl_signal_resolution_function(ivl_signal_t net);
extern const char* ivl_signal_name(ivl_signal_t net);
extern const char* ivl_signal_basename(ivl_signal_t net);
extern const char* ivl_signal_attr(ivl_signal_t net, const char*key);

extern const char* ivl_signal_file(ivl_signal_t net);
extern unsigned ivl_signal_lineno(ivl_signal_t net);

extern unsigned        ivl_signal_attr_cnt(ivl_signal_t net);
extern ivl_attribute_t ivl_signal_attr_val(ivl_signal_t net, unsigned idx);
/* Return NULL at the end of the source declaration attributes. */
extern const struct ivl_decl_attr_s* ivl_signal_decl_attr(ivl_signal_t net,
							 unsigned idx);

/* ivl_nexus_t ivl_signal_pin(ivl_signal_t net, unsigned idx); */
/* unsigned    ivl_signal_pins(ivl_signal_t net); */

/*
 * These functions get information about a process. A process is
 * an initial or always block within the original Verilog source, that
 * is translated into a type and a single statement. (The statement
 * may be a compound statement.)
 *
 * ivl_process_type
 * ivl_process_analog
 *    The ivl_process_type function returns the type of the process,
 *    an "initial" or "always" statement. The ivl_process_analog
 *    returns true if the process is analog.
 *
 * ivl_process_scope
 *    A process is placed in a scope. The statement within the process
 *    operates within the scope of the process unless there are calls
 *    outside the scope.
 *
 * The ivl_process_stmt function gets the statement that forms the
 * process. See the statement related functions for how to manipulate
 * statements.
 *
 * Processes can have attributes attached to them. the attr_cnt and
 * attr_val methods return those attributes.
 */
extern ivl_process_type_t ivl_process_type(ivl_process_t net);
extern ivl_process_type_t ivl_process_source_type(ivl_process_t net);
extern int ivl_process_analog(ivl_process_t net);

extern ivl_scope_t ivl_process_scope(ivl_process_t net);

extern ivl_statement_t ivl_process_stmt(ivl_process_t net);

  /* The source body root of a VPI process declaration, or null when the
     process has no source declaration. */
extern ivl_statement_t ivl_process_vpi_stmt(ivl_process_t net);

extern unsigned        ivl_process_attr_cnt(ivl_process_t net);
extern ivl_attribute_t ivl_process_attr_val(ivl_process_t net, unsigned idx);

extern const char* ivl_process_file(ivl_process_t net);
extern unsigned ivl_process_lineno(ivl_process_t net);

/*
 * These functions manage statements of various type. This includes
 * all the different kinds of statements (as enumerated in
 * ivl_statement_type_t) that might occur in behavioral code.
 *
 * The ivl_statement_type() function returns the type code for the
 * statement. This is the major type, and implies which of the later
 * functions are applicable to the statement.
 *
 * the ivl_statement_file() and _lineno() functions return the source
 * file and line number of the statement in the Verilog source. This
 * information is useful for diagnostic information.
 */
extern ivl_statement_type_t ivl_statement_type(ivl_statement_t net);

extern const char* ivl_stmt_file(ivl_statement_t net);
extern unsigned ivl_stmt_lineno(ivl_statement_t net);
/* Lexical source ordinals sharing an entry, from outermost to innermost.
   Zero ends the list. */
extern unsigned ivl_stmt_coverage_ordinal(ivl_statement_t net, unsigned index);

/*
 * The following functions retrieve specific single values from the
 * statement. These values are the bits of data and parameters that
 * make up the statement. Many of these functions apply to more than
 * one type of statement, so the comment in front of them tells which
 * statement types can be passed to the function.
 *
 * FUNCTION SUMMARY:
 *
 * ivl_stmt_block_scope
 *    If the block is named, then there is a scope associated with
 *    this. The code generator may need to know this in order to
 *    handle disable statements.
 *
 * ivl_stmt_events
 * ivl_stmt_needs_t0_trigger
 * ivl_stmt_nevent
 *    Statements that have event arguments (TRIGGER and WAIT) make
 *    those event objects available through these methods.
 *
* ivl_stmt_lval
 * ivl_stmt_lvals
 *    Return the number of l-values for an assignment statement, or
 *    the specific l-value. If there is more than 1 l-value, then the
 *    l-values are presumed to be vector values concatenated together
 *    from msb (idx==0) to lsb.
 *
 * ivl_stmt_rval
 *    Return the rval expression of the assignment. This is the value
 *    that is to be calculated and assigned to the l-value in all the
 *    assignment statements.
 *
 * ivl_stmt_force_link_rval
 *    For an IVL_ST_FORCE, return the expression used to keep the force live
 *    after its initial activation. This may differ from ivl_stmt_rval, which
 *    remains the expression evaluated when the statement executes. When no
 *    distinct link source exists, this returns ivl_stmt_rval.
 *    A distinct IVL_EX_CONCAT is a link descriptor with one signal per
 *    l-value, indexed in the same order as ivl_stmt_lval.
 *
 * ivl_stmt_cassign_link_rval
 *    For an IVL_ST_CASSIGN, return the expression used to keep the
 *    procedural continuous assignment live after initial activation,
 *    using the same convention as ivl_stmt_force_link_rval.
 *
 * ivl_stmt_proc_cont_previous
 *    Return the private RHS cache shared by a procedural FORCE or CASSIGN
 *    and the generated ASSIGN that reevaluates it. The generated ASSIGN's
 *    l-values are private link sources, one per original destination.
 *    Return null for assignments without such a process.
 *
 * ivl_stmt_sub_stmt
 *    Some statements contain a single, subordinate statement. An
 *    example is the IVL_ST_WAIT, which contains the statement to be
 *    executed after the wait completes. This method retrieves that
 *    sub-statement.
 *
 * SEMANTIC NOTES:
 *
 * - Assignments: IVL_ST_ASSIGN, IVL_ST_ASSIGN_NB, IVL_CASSIGN, IVL_ST_FORCE
 *
 * The assignments support ivl_stmt_rval to get the r-value expression
 * that is to be assign to the l-value, and ivl_stmt_lval[s] to get
 * the l-value that receives the value. The compiler has already made
 * sure that the types (l-value and r-value) are compatible.
 *
 * If the l-value is a vector, then the compiler also makes sure the
 * expression width of the r-values matches. It handles padding or
 * operator sizing as needed to get the width exactly right.
 *
 * The blocking and non-blocking assignments may also have an internal
 * delay. These are of the form "lval = #<delay> rval;" and <delay> is
 * the internal delay expression. (It is internal because it is inside
 * the statement.) The ivl_stmt_delay_expr function returns the
 * expression for the delay, or nil if there is no delay expression.
 *
 * The blocking assignment (IVL_ST_ASSIGN) may have an associated
 * opcode, that can be extracted from ivl_stmt_opcode(). This opcode
 * is the compressed operator used it statements like this:
 *      foo += <expr>
 * The ivl_stmt_opcode() returns null (0) if this is not a compressed
 * assignment statement.
 *
 * - IVL_ST_CASSIGN
 * This reflects a procedural continuous assignment to an l-value. The
 * l-value is the same as any other assignment (use ivl_stmt_lval).
 *
 * The value to be assigned is an ivl_expr_t retrieved by the
 * ivl_stmt_rval function. The run time is expected to calculate the
 * value of the expression at the assignment, then continuous assign
 * that constant value. If the expression is non-constant, the code
 * generator is supposed to know what to do about that, too.
 *
 * - IVL_ST_CONTRIB
 * This is an analog contribution statement. The ivl_stmt_lexp
 * function returns the l-value expression which is guaranteed to be a
 * branch access expression. The ivl_stmt_rval returns the r-value
 * expression for the assignment.
 *
 * - IVL_ST_DELAY, IVL_ST_DELAYX
 * These statement types are delay statements. They are a way to
 * attach a delay to a statement. The ivl_stmt_sub_stmt() function
 * gets the statement to be executed after the delay. If this is
 * IVL_ST_DELAY, then the ivl_stmt_delay_val function gets the
 * constant delay. If this is IVL_ST_DELAYX, then the
 * ivl_stmt_delay_expr gets the expression of the delay. In this case,
 * the expression is not necessarily constant.
 *
 * Whether constant or calculated, the resulting delay is in units of
 * simulation ticks. The compiler has already taken care of converting
 * the delay to the time scale/precision of the scope.
 *
 * - IVL_ST_FORCE
 * This is very much like IVL_ST_CASSIGN, but adds that l-values can
 * include nets (tri, wire, etc). Memory words are restricted from
 * force l-values, and also non-constant bit or part selects. The
 * compiler will assure these constraints are met.
 *
 * - IVL_ST_FORLOOP
 * This contains the key portions of a for loop, broken into the init
 * statement, the sub statement, and the step statement. There is also
 * a condition expression that the code generator must check. It is up
 * to the target code generator to put these to use. In general, the
 * result needs to reflect this:
 *
 *      ivl_stmt_init_stmt(net);
 *      while( <ivl_stmt_cond_expr> is true ) {
 *          ivl_stmt_sub_stmt(net);
 *        continue_label:
 *          ivl_stmt_step_stmt(net);
 *      }
 *      out_label:
 *
 * - IVL_ST_TRIGGER
 * This represents the "-> name" statement that sends a trigger to a
 * named event. The ivl_stmt_nevent function should always return 1,
 * and the ivl_stmt_events(net,0) function returns the target event,
 * as an ivl_event_t. The only behavior of this statement is to send a
 * "trigger" to the target event.
 *
 * - IVL_ST_WAIT
 * This is the edge sensitive wait (for event) statement. The
 * statement contains an array of events that are to be tested, and a
 * single statement that is to be executed when any of the array of
 * events triggers.
 *
 * the ivl_stmt_events function accesses the array of events to wait
 * for, and the ivl_stmt_sub_stmt function gets the sub-statement,
 * which may be null, that is to be executed when an event
 * triggers. The statement waits even if the sub-statement is nul.
 */

  /* IVL_ST_BLOCK, IVL_ST_FORK, IVL_ST_FORK_JOIN_ANY, IVL_ST_FORK_JOIN_NONE */
extern unsigned ivl_stmt_block_count(ivl_statement_t net);
  /* IVL_ST_BLOCK, IVL_ST_FORK, IVL_ST_FORK_JOIN_ANY, IVL_ST_FORK_JOIN_NONE */
extern ivl_scope_t ivl_stmt_block_scope(ivl_statement_t net);
  /* IVL_ST_BLOCK: scope of a monitored fork whose end block events guard
     this synthetic completion wrapper, or null. */
extern ivl_scope_t ivl_stmt_block_event_scope(ivl_statement_t net);
  /* IVL_ST_BLOCK, IVL_ST_FORK, IVL_ST_FORK_JOIN_ANY, IVL_ST_FORK_JOIN_NONE */
extern ivl_statement_t ivl_stmt_block_stmt(ivl_statement_t net, unsigned i);
  /* IVL_ST_BLOCK, IVL_ST_FORK, IVL_ST_FORK_JOIN_ANY, IVL_ST_FORK_JOIN_NONE */
extern ivl_randsequence_block_t ivl_stmt_block_randsequence(ivl_statement_t net);
  /* IVL_ST_BLOCK: the exact child statement that is the source body of a
     compound source @ event-control wrapper, or null. */
extern ivl_statement_t ivl_stmt_block_source_event_body(ivl_statement_t net);
  /* IVL_ST_BLOCK: the exact child statement that is the source body of a
     source `wait (expr)` statement, or null. */
extern ivl_statement_t ivl_stmt_block_source_wait_body(ivl_statement_t net);
  /* IVL_ST_BLOCK: the forwarded source child of a lexical wrapper, or null. */
extern ivl_statement_t ivl_stmt_block_vpi_source(ivl_statement_t net);
  /* IVL_ST_BLOCK: nonzero when the block is the lowered form of a
   * procedural `expect' statement (IEEE 1800-2017 16.17 / 2023 16.17),
   * which VPI exposes as vpiExpectStmt (IEEE 1800-2017 37.73). */
extern int ivl_stmt_is_expect(ivl_statement_t net);
  /* Source expect label and pass/fail action statements. */
extern const char* ivl_stmt_expect_label(ivl_statement_t net);
extern ivl_statement_t ivl_stmt_expect_action(ivl_statement_t net, int pass);
  /* IEEE 1800-2017/2023 37.73: property specification of a plain
     clocked Boolean expect.  The expression and clock list are null/zero
     for other expect shapes.  Clock edge codes are 0 any, 1 posedge,
     2 negedge, 3 both edges. */
extern ivl_expr_t ivl_stmt_expect_spec_expr(ivl_statement_t net);
extern unsigned ivl_stmt_expect_spec_clock_count(ivl_statement_t net);
extern int ivl_stmt_expect_spec_clock_edge(ivl_statement_t net, unsigned idx);
extern ivl_expr_t ivl_stmt_expect_spec_clock_expr(ivl_statement_t net,
							 unsigned idx);
extern ivl_expr_t ivl_stmt_expect_spec_clock_guard(ivl_statement_t net,
							  unsigned idx);
  /* IVL_ST_BREAK */
extern ivl_flow_control_t ivl_stmt_break_kind(ivl_statement_t net);
  /* IVL_ST_UTASK IVL_ST_DISABLE */
extern ivl_scope_t ivl_stmt_call(ivl_statement_t net);
/* On ALLOC and FREE, a nonzero slot resumes or parks a rand join lane. */
extern unsigned ivl_stmt_lane_slot(ivl_statement_t net);
  /* IVL_ST_UTASK */
extern unsigned ivl_stmt_is_super_call(ivl_statement_t net);
  /* IVL_ST_CASE,IVL_ST_CASER,IVL_ST_CASEX,IVL_ST_CASEZ */
extern unsigned ivl_stmt_case_count(ivl_statement_t net);
  /* IVL_ST_CASE,IVL_ST_CASER,IVL_ST_CASEX,IVL_ST_CASEZ */
extern ivl_expr_t ivl_stmt_case_expr(ivl_statement_t net, unsigned i);
  /* IVL_ST_CASE, IVL_ST_CASER, IVL_ST_CASEX, IVL_ST_CASEZ */
extern ivl_expr_t ivl_stmt_case_cond(ivl_statement_t net);
  /* IVL+ST_CASE,IVL_ST_CASER,IVL_ST_CASEX,IVL_ST_CASEZ */
extern ivl_case_quality_t ivl_stmt_case_quality(ivl_statement_t net);
  /* True when a case node is the internal lowering of unique/unique0/priority if. */
extern unsigned ivl_stmt_case_is_quality_if(ivl_statement_t net);
  /* IVL_ST_CASE,IVL_ST_CASER,IVL_ST_CASEX,IVL_ST_CASEZ */
extern ivl_statement_t ivl_stmt_case_stmt(ivl_statement_t net, unsigned i);
  /* IVL_ST_CONDIT IVL_ST_FORLOOP IVL_ST_CASE IVL_ST_REPEAT IVL_ST_WHILE */
extern unsigned ivl_stmt_case_group(ivl_statement_t net, unsigned i);
  /* IVL_ST_CASE, IVL_ST_CASER, IVL_ST_CASEX, IVL_ST_CASEZ */
extern ivl_expr_t      ivl_stmt_cond_expr(ivl_statement_t net);
/* True for a parsed synchronous clocking drive with cycle delay. */
extern unsigned        ivl_stmt_is_clocking_drive(ivl_statement_t net);
  /* IVL_ST_CONDIT */
extern ivl_statement_t ivl_stmt_cond_false(ivl_statement_t net);
  /* IVL_ST_WAIT: true when the statement is source `wait (expr)` syntax
     rather than an `@` event control. */
extern int ivl_stmt_source_wait(ivl_statement_t net);
  /* IVL_ST_WAIT, IVL_ST_WAIT_OBJ, IVL_ST_WAIT_ARR, IVL_ST_BLOCK: true
     when the statement is source `@` event-control lowering, not a wait
     statement or internal wait. */
extern int ivl_stmt_source_event_control(ivl_statement_t net);
  /* IVL_ST_CONDIT */
extern ivl_statement_t ivl_stmt_cond_true(ivl_statement_t net);
  /* Source syntax for IVL_ST_CONDIT, independent of the lowered arms. */
typedef enum ivl_if_kind_e {
      IVL_IF_NONE = 0, IVL_IF_PLAIN, IVL_IF_ELSE
} ivl_if_kind_t;
extern ivl_if_kind_t ivl_stmt_if_kind(ivl_statement_t net);
  /* Typed expression before truth reduction, when retained for VPI. */
extern ivl_expr_t ivl_stmt_if_source_expr(ivl_statement_t net);
  /* Only the selected arm of this IVL_ST_CONDIT was elaborated. */
extern unsigned ivl_stmt_if_is_folded(ivl_statement_t net);
  /* True when IVL_ST_CONDIT is the lowering of an immediate assertion. */
extern unsigned ivl_stmt_is_immediate_assertion(ivl_statement_t net);
  /* IVL_ST_ASSIGN IVL_ST_ASSIGN_NB IVL_ST_DELAYX */
extern ivl_expr_t ivl_stmt_delay_expr(ivl_statement_t net);
  /* IVL_ST_DELAY */
extern uint64_t ivl_stmt_delay_val(ivl_statement_t net);
  /* IVL_ST_DELAY, IVL_ST_DELAYX: true for a standalone source delay
     control rather than an intra-assignment delay. */
extern int ivl_stmt_source_delay(ivl_statement_t net);
  /* IVL_ST_WAIT IVL_ST_TRIGGER */
extern unsigned    ivl_stmt_needs_t0_trigger(ivl_statement_t net);
extern unsigned    ivl_stmt_nevent(ivl_statement_t net);
extern ivl_event_t ivl_stmt_events(ivl_statement_t net, unsigned idx);
  /* IVL_ST_TRIGGER_OBJ IVL_ST_NB_TRIGGER_OBJ IVL_ST_WAIT_OBJ:
     the object-handle expression and the per-class event slot. */
extern ivl_expr_t  ivl_stmt_evobj_expr(ivl_statement_t net);
extern unsigned    ivl_stmt_evobj_slot(ivl_statement_t net);
extern int         ivl_stmt_evobj_is_handle(ivl_statement_t net);
  /* IVL_ST_TRIGGER_ARR IVL_ST_NB_TRIGGER_ARR IVL_ST_WAIT_ARR:
     the run-time element index expression, the array's design-global
     base slot, and its element count (for bounds checking). */
extern ivl_expr_t  ivl_stmt_evarr_index(ivl_statement_t net);
extern unsigned    ivl_stmt_evarr_base(ivl_statement_t net);
extern unsigned    ivl_stmt_evarr_count(ivl_statement_t net);
  /* IVL_ST_DISABLE */
extern bool ivl_stmt_flow_control(ivl_statement_t net);
  /* IVL_ST_CONTRIB */
extern ivl_expr_t ivl_stmt_lexp(ivl_statement_t net);
  /* IVL_ST_ASSIGN IVL_ST_ASSIGN_NB IVL_ST_CASSIGN IVL_ST_DEASSIGN
     IVL_ST_FORCE IVL_ST_RELEASE */
extern ivl_lval_t ivl_stmt_lval(ivl_statement_t net, unsigned idx);
  /* IVL_ST_ASSIGN IVL_ST_ASSIGN_NB IVL_ST_CASSIGN IVL_ST_DEASSIGN
     IVL_ST_FORCE IVL_ST_RELEASE */
extern unsigned ivl_stmt_lvals(ivl_statement_t net);
  /* IVL_ST_ASSIGN IVL_ST_ASSIGN_NB IVL_ST_CASSIGN */
extern unsigned ivl_stmt_lwidth(ivl_statement_t net);
  /* IVL_ST_STASK */
extern const char* ivl_stmt_name(ivl_statement_t net);
  /* IVL_ST_STASK: per-argument display roles ('f', 's' or 'v'), or an empty
   * string when the task is outside the display/write/strobe/monitor
   * families (IEEE 1800-2017/2023 21.2.1). */
extern const char* ivl_stmt_display_roles(ivl_statement_t net);
  /* IVL_ST_ASSIGN */
extern char ivl_stmt_opcode(ivl_statement_t net);
  /* IVL_ST_ASSIGN: compiler-expanded associative read-modify-write. */
extern int ivl_stmt_is_assoc_rmw(ivl_statement_t net);
  /* IVL_ST_STASK */
extern ivl_expr_t ivl_stmt_parm(ivl_statement_t net, unsigned idx);
  /* IVL_ST_STASK */
extern unsigned ivl_stmt_parm_count(ivl_statement_t net);
  /* IVL_ST_STASK: optional compiler-known ref-output destination. */
extern ivl_lval_t ivl_stmt_ref_lval(ivl_statement_t net);
/* Argument index for a VPI ref-output, or ~0U if none. Its full l-value
 * chain is available through ivl_stmt_lval and ivl_stmt_lvals. */
extern unsigned ivl_stmt_ref_lval_arg(ivl_statement_t net);
  /* IVL_ST_STASK: asynchronous PLA probes (0 = memory, 1 = input). */
extern ivl_event_t ivl_stmt_pla_probe(ivl_statement_t net, unsigned arg);
  /* IVL_ST_STASK: exact dynamic virtual-interface method candidates. */
extern ivl_scope_t ivl_stmt_vif_method(ivl_statement_t net, unsigned idx);
extern unsigned    ivl_stmt_vif_methods(ivl_statement_t net);
  /* IVL_ST_ASSIGN IVL_ST_ASSIGN_NB IVL_ST_CASSIGN IVL_ST_CONTRIB
     IVL_ST_FORCE */
extern ivl_expr_t ivl_stmt_rval(ivl_statement_t net);
  /* IVL_ST_FORCE */
extern ivl_expr_t ivl_stmt_force_link_rval(ivl_statement_t net);
  /* IVL_ST_FORCE: unfolded source RHS for user VPI traversal, or null. */
extern ivl_expr_t ivl_stmt_force_vpi_rhs(ivl_statement_t net);
extern ivl_expr_t ivl_stmt_cassign_link_rval(ivl_statement_t net);
extern ivl_signal_t ivl_stmt_proc_cont_previous(ivl_statement_t net);
  /* IVL_ST_STASK */
extern ivl_sfunc_as_task_t ivl_stmt_sfunc_as_task(ivl_statement_t net);
  /* IVL_ST_DELAY, IVL_ST_DELAYX, IVL_ST_FOREVER, IVL_ST_FORLOOP,
     IVL_ST_REPEAT, IVL_ST_WAIT, IVL_ST_WHILE */
extern ivl_statement_t ivl_stmt_sub_stmt(ivl_statement_t net);
/* IVL_ST_WAIT_ORDER only: failure continuation for wait_order's optional else. */
extern ivl_statement_t ivl_stmt_wait_order_fail_stmt(ivl_statement_t net);
  /* IVL_ST_WAIT_ORDER: ordered operand list. Each item is a static named
     event, a dynamic event-formal handle expression, a named-event array
     element selected by a run-time index, or a per-instance class event
     selected by an object expression and class event slot. */
extern unsigned ivl_stmt_wait_order_item_count(ivl_statement_t net);
extern int ivl_stmt_wait_order_item_is_expr(ivl_statement_t net, unsigned idx);
extern int ivl_stmt_wait_order_item_is_array(ivl_statement_t net, unsigned idx);
extern int ivl_stmt_wait_order_item_is_class_obj(ivl_statement_t net,
							  unsigned idx);
extern ivl_event_t ivl_stmt_wait_order_item_event(ivl_statement_t net,
						  unsigned idx);
extern ivl_expr_t ivl_stmt_wait_order_item_expr(ivl_statement_t net,
						 unsigned idx);
extern ivl_event_t ivl_stmt_wait_order_item_array_event(
						  ivl_statement_t net, unsigned idx);
extern ivl_expr_t ivl_stmt_wait_order_item_array_index(
						  ivl_statement_t net, unsigned idx);
extern ivl_expr_t ivl_stmt_wait_order_item_class_object(
						  ivl_statement_t net, unsigned idx);
extern unsigned ivl_stmt_wait_order_item_class_slot(ivl_statement_t net,
							     unsigned idx);
  /* IVL_ST_FORLOOP */
extern ivl_statement_t ivl_stmt_init_stmt(ivl_statement_t net);
  /* IVL_ST_FORLOOP */
extern ivl_statement_t ivl_stmt_step_stmt(ivl_statement_t net);
  /* IVL_ST_FORLOOP: true for source `for' syntax, false for generated
     array-copy and foreach loops. */
extern int ivl_stmt_source_for(ivl_statement_t net);
  /* IVL_ST_FORLOOP: scope introduced by a declaring `for' initializer. */
extern ivl_scope_t ivl_stmt_for_scope(ivl_statement_t net);
  /* Collapsed source begin/end wrappers that surround this statement. */
extern unsigned ivl_stmt_vpi_begin_wrappers(ivl_statement_t net);
  /* Source assignment operands preserved when lowering splits or rewrites
     an assignment. When ivl_stmt_vpi_source_assign is true, these give the
     resolved source left-hand side and typed source right-hand side. */
extern int ivl_stmt_vpi_source_assign(ivl_statement_t net);
extern unsigned ivl_stmt_vpi_source_lvals(ivl_statement_t net);
extern ivl_lval_t ivl_stmt_vpi_source_lval(ivl_statement_t net, unsigned idx);
extern ivl_expr_t ivl_stmt_vpi_source_rval(ivl_statement_t net);
/* Source-order LHS expression for the assignment, including a vpiConcatOp
 * tree for a concatenation. */
extern ivl_expr_t ivl_stmt_vpi_lhs_expr(ivl_statement_t net);
extern ivl_expr_t ivl_stmt_vpi_source_lhs_expr(ivl_statement_t net);
/* Source repeat count of a repeat(expr) @event intra-assignment control,
   or null when the source assignment had no repeat control. */
extern ivl_expr_t ivl_stmt_vpi_source_repeat_count(ivl_statement_t net);
/* The source expression of an explicit intra-assignment repeat on an NBA.
   Returns null when absent, otherwise fills the file indices and lines
   of the repeat and event controls. */
extern ivl_expr_t ivl_stmt_nb_repeat_control(ivl_statement_t net,
					    unsigned*repeat_file, unsigned*repeat_line,
					    unsigned*event_file, unsigned*event_line);
/* Source condition expression of a lowered `wait (expr)` statement block,
   or null when the statement is not a source wait. */
extern ivl_expr_t ivl_stmt_vpi_source_wait_condition(ivl_statement_t net);


/* SWITCHES
 *
 * The switches represent the tran devices in the design.
 *
 * FUNCTION SUMMARY
 *
 * ivl_switch_type
 *    Return the enumerated value that is the type of the switch.
 *
 * ivl_switch_basename
 *    This is the name given to the device in the source code.
 *
 * ivl_switch_a
 * ivl_switch_b
 *    The a and b ports are the two ports of the switch.
 *
 * ivl_switch_enable
 *    If the device has an enable (tranifX) then this is the enable
 *    port.
 *
 * SEMANTIC NOTES
 * The a/b ports can be any type, but the types must exactly
 * match, including vector widths. The enable must be a scalar.
 *
 * The IVL_SW_TRAN_VP is an exception to the above. In this case,
 * the B side may be a different size, and the a side will have a
 * a fixed width. The unused bits are padded to Z on the A side.
 */
extern ivl_switch_type_t ivl_switch_type(ivl_switch_t net);
/* True for a source-level switch primitive. Generated hierarchy, alias
 * and select links return false. */
extern int ivl_switch_is_primitive(ivl_switch_t net);
extern ivl_scope_t ivl_switch_scope(ivl_switch_t net);
extern const char*ivl_switch_basename(ivl_switch_t net);
extern ivl_nexus_t ivl_switch_a(ivl_switch_t net);
extern ivl_nexus_t ivl_switch_b(ivl_switch_t net);
extern ivl_nexus_t ivl_switch_enable(ivl_switch_t net);
extern ivl_island_t ivl_switch_island(ivl_switch_t net);

  /* These are only support for IVL_SW_TRAN_VP switches. */
extern unsigned ivl_switch_width(ivl_switch_t net);
extern unsigned ivl_switch_part(ivl_switch_t net);
extern unsigned ivl_switch_offset(ivl_switch_t net);
/* A hierarchy-isolating tran that preserves EVCD inout-side attribution is
 * tagged with its zero-based module-port and concatenation-component index.
 * Ordinary switches return -1 for both properties. */
extern int ivl_switch_port_index(ivl_switch_t net);
extern int ivl_switch_port_component(ivl_switch_t net);
extern ivl_expr_t ivl_switch_delay(ivl_switch_t net, unsigned transition);

/* Not implemented yet
extern unsigned        ivl_switch_attr_cnt(ivl_switch_t net);
extern ivl_attribute_t ivl_switch_attr_val(ivl_switch_t net, unsigned idx);
*** */
extern const char* ivl_switch_file(ivl_switch_t net);
extern unsigned ivl_switch_lineno(ivl_switch_t net);

/* TYPES
 *
 * ivl_type_base
 *    This returns the base type for the type. See the
 *    ivl_variable_type_t definition for the various base types.
 *
 * ivl_type_element
 *    Return the type of the element of an array. This is only valid
 *    for array types.
 *
 * ivl_type_packed_width
 *    Returns the total width of all packed dimensions.
 *
 * ivl_type_is_packed_vector
 *    Returns TRUE when the type uses the canonical packed-vector ABI at
 *    foreign-language boundaries. This includes explicit packed bit/logic
 *    vectors (even [0:0]), integer, time, packed arrays/structs/unions, and
 *    enums whose base type has that representation. It returns FALSE for
 *    scalar bit/logic and the byte/shortint/int/longint atom types.
 *
 * ivl_type_is_chandle
 *    Returns TRUE when the type is chandle. DPI maps this type to void*,
 *    which must remain distinct from a 64-bit integer on all host ABIs.
 *
 * ivl_type_is_shortreal
 *    Returns TRUE when the type is shortreal. Both shortreal and real use
 *    IVL_VT_REAL internally, but DPI maps them to distinct C float and
 *    double ABIs.
 *
 * ivl_type_signed
 *    Return TRUE if the type represents a signed packed vector or
 *    signed atomic type, and FALSE otherwise.
 *
 * SEMANTIC NOTES
 *
 * Class types have names and properties.
 */
extern ivl_variable_type_t ivl_type_base(ivl_type_t net);
extern ivl_type_t ivl_type_element(ivl_type_t net);
/* Saved fixed-array declaration type of a signal, or NULL when the signal
 * has no direct fixed unpacked-array declaration metadata. */
extern ivl_type_t ivl_signal_declared_array_type(ivl_signal_t net);
/* Ranges of one static unpacked-array type node (IEEE 1800-2017 37.17,
 * 1800-2023 37.17). ivl_type_element() returns the next node or leaf. */
extern unsigned ivl_type_static_array_dimensions(ivl_type_t net);
extern int ivl_type_static_array_dim_msb(ivl_type_t net, unsigned dim);
extern int ivl_type_static_array_dim_lsb(ivl_type_t net, unsigned dim);
extern ivl_type_t ivl_type_assoc_index(ivl_type_t net);
extern int ivl_type_assoc_wildcard(ivl_type_t net);
extern unsigned ivl_type_packed_dimensions(ivl_type_t net);
extern int ivl_type_packed_lsb(ivl_type_t net, unsigned dim);
extern int ivl_type_packed_msb(ivl_type_t net, unsigned dim);
/* Packed array nodes (netparray_t) keep their own declared dimensions,
   separate from the dimensions of an aggregate element type. */
extern int ivl_type_is_packed_array(ivl_type_t net);
extern unsigned ivl_type_packed_array_dimensions(ivl_type_t net);
extern int ivl_type_packed_array_msb(ivl_type_t net, unsigned dim);
extern int ivl_type_packed_array_lsb(ivl_type_t net, unsigned dim);
extern unsigned ivl_type_packed_width(ivl_type_t net);
extern int ivl_type_is_packed_vector(ivl_type_t net);
/* Return the enumeration descriptor when NET is an enum type, or NULL for
 * every other type. This lets targets preserve a sparse enum domain instead
 * of treating the declaration as an unconstrained packed vector. */
extern ivl_enumtype_t ivl_type_enum(ivl_type_t net);
/* Return TRUE for an unpacked or packed union record. */
extern int ivl_type_is_union(ivl_type_t net);
/* Return TRUE specifically for a `union tagged` record. */
extern int ivl_type_is_tagged_union(ivl_type_t net);
/* Return TRUE specifically for a `union soft packed` record. */
extern int ivl_type_is_soft_union(ivl_type_t net);
extern int ivl_type_is_chandle(ivl_type_t net);
extern int ivl_type_is_shortreal(ivl_type_t net);
extern int ivl_type_signed(ivl_type_t net);
extern const char* ivl_type_name(ivl_type_t net);
/* The typedef name of a struct, union or enum type, without its scope
 * (IEEE 1800-2023 37.25 detail 1), or NULL when it has none. ivl_type_name
 * stays class-only. */
extern const char* ivl_type_typedef_name(ivl_type_t net);
/* The lexical typedef chain carried on the edge from a fixed unpacked
 * array NODE to its element, outermost first and including the defining
 * name (IEEE 1800-2023 37.25 detail 1). */
extern unsigned ivl_type_element_typedef_aliases(ivl_type_t net);
extern const char* ivl_type_element_typedef_alias(ivl_type_t net,
                                                  unsigned idx);
/* Return TRUE when fixed unpacked array NODE is the anonymous outer layer
 * formed by variable declarator dimensions. */
extern int ivl_type_static_array_declarator_root(ivl_type_t net);
/* The typedef aliases a variable was declared with, outermost first, when
 * its typedef names another typedef (`typedef a b; b v;` gives "b"); the
 * aliased typedef's own name is ivl_type_typedef_name() of its type
 * (IEEE 1800-2023 37.25 detail 1). */
extern unsigned ivl_signal_typedef_aliases(ivl_signal_t net);
extern const char* ivl_signal_typedef_alias(ivl_signal_t net, unsigned idx);
/* The typedef aliases struct or union member IDX was declared with, the
 * same way as ivl_signal_typedef_aliases (IEEE 1800-2023 37.25 detail 1). */
extern unsigned ivl_type_prop_typedef_aliases(ivl_type_t net, int idx);
extern const char* ivl_type_prop_typedef_alias(ivl_type_t net, int idx,
                                               unsigned adx);
extern ivl_type_t ivl_type_super(ivl_type_t net);
/* Interface-class relationships are separate from the single concrete
 * superclass chain (IEEE 1800-2017 8.26). */
extern unsigned ivl_type_interface_count(ivl_type_t net);
extern ivl_type_t ivl_type_interface(ivl_type_t net, unsigned idx);
/* Return TRUE for the synthetic class carrier of an interface/VIF type. */
extern int ivl_type_is_interface(ivl_type_t net);
extern int ivl_type_typedef_vpi_type(ivl_type_t net);
extern const char* ivl_type_interface_modport(ivl_type_t net);
extern const char* ivl_type_interface_defname(ivl_type_t net);
extern const char* ivl_type_method_prefix(ivl_type_t net);
extern int ivl_type_queue_assoc_compat(ivl_type_t net);
/* Return the maximum number of elements in a bounded queue, or zero for an
 * unbounded queue (and for non-queue types). */
extern uint64_t ivl_type_queue_max_size(ivl_type_t net);
extern int         ivl_type_properties(ivl_type_t net);
extern const char* ivl_type_prop_name(ivl_type_t net, int idx);
extern ivl_type_t  ivl_type_prop_type(ivl_type_t net, int idx);
/* Return the declaring class-scope signal that stores a static property,
 * or NULL for a non-static property. IDX is the absolute property index;
 * inherited and hidden properties therefore retain declaring identity. */
extern ivl_signal_t ivl_type_prop_signal(ivl_type_t net, int idx);
/* Returns the qualifier bits for class property or unpacked-struct member idx.
 * Bit 0: static, Bit 1: protected, Bit 2: local,
 * Bit 3: rand,   Bit 4: randc,     Bit 5: const */
extern int         ivl_type_prop_qual(ivl_type_t net, int idx);
/* Return the validated explicit default expression for unpacked-struct
 * member IDX (IEEE 1800-2017 37.23 detail 7, 2023 37.25 detail 7), or
 * NULL when the member has no explicit initializer. */
extern ivl_expr_t   ivl_type_prop_default_expr(ivl_type_t net, int idx);
/* VPI variable shape for a non-array or packed array type. SHAPE is
   0 for neither scalar nor vector, 1 for scalar, and 2 for vector. */
extern int ivl_type_vpi_variable(ivl_type_t net, unsigned*packed_ranges,
				 int*shape);

extern int         ivl_type_constraints(ivl_type_t net);
extern const char* ivl_type_constraint_name(ivl_type_t net, int idx);
extern const char* ivl_type_constraint_ir(ivl_type_t net, int idx);
extern int ivl_type_constraint_static(ivl_type_t net, int idx);
extern int         ivl_type_constraint_state_calls(ivl_type_t net);
extern int         ivl_type_constraint_state_call_constraint(ivl_type_t net, int idx);
extern const char* ivl_type_constraint_state_call_scope_name(ivl_type_t net, int idx);
extern unsigned    ivl_type_constraint_state_call_width(ivl_type_t net, int idx);
extern int         ivl_type_constraint_state_call_signed(ivl_type_t net, int idx);
extern int         ivl_type_constraint_state_call_virtual(ivl_type_t net, int idx);

extern unsigned ivl_type_constraint_state_call_deps(ivl_type_t net, int idx);
extern unsigned ivl_type_constraint_state_call_dep(ivl_type_t net, int idx,
    unsigned dep);
extern unsigned ivl_type_constraint_state_call_dep_kind(ivl_type_t net, int idx,
    unsigned dep);
extern unsigned ivl_type_constraint_state_call_dep_leaf(ivl_type_t net, int idx,
    unsigned dep);

/* Covergroup bin metadata on synthesized covergroup class types.
 * Only valid when the class type represents a covergroup. */
extern int      ivl_type_covgrp_bins(ivl_type_t net);
extern int      ivl_type_covgrp_ncoverpoints(ivl_type_t net);
extern int      ivl_type_covgrp_wide_ranges(ivl_type_t net);
extern unsigned ivl_type_covgrp_wide_range_width(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_wide_range_low(ivl_type_t net, int idx,
					       unsigned word);
extern uint64_t ivl_type_covgrp_wide_range_high(ivl_type_t net, int idx,
					        unsigned word);
extern unsigned ivl_type_covgrp_bin_cp(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_bin_prop(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_bin_lo(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_bin_hi(ivl_type_t net, int idx);
/* I1 (Phase 62o): 0=normal counted bin, 1=ignore_bin (excluded), 2=illegal_bin (errors). */
extern unsigned ivl_type_covgrp_bin_kind(ivl_type_t net, int idx);
/* M11: tuple (AND-group id within a prop; tuples OR) and coverage
 * item id (coverpoint or cross) of a bin record, plus the per-item
 * option table (at_least/weight, cross flag). */
extern unsigned ivl_type_covgrp_bin_tuple(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_bin_item(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_bin_trans_repeat(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_bin_trans_min(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_bin_trans_max(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_bin_trans_alt(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_bin_trans_alt_count(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_bin_trans_family(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_bin_trans_base(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_bin_guard(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_dyn_bins(ivl_type_t net);
extern unsigned ivl_type_covgrp_dyn_bin_cp(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_item(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_kind(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_family(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_dyn_bin_array_size(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_dyn_bin_name(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_dyn_bin_lo_ir(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_dyn_bin_hi_ir(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_value_width(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_value_signed(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_guard(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_trans_seq(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_trans_term(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_dyn_bin_trans_repeat(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_dyn_bin_trans_min(ivl_type_t net, int idx);
extern uint64_t ivl_type_covgrp_dyn_bin_trans_max(ivl_type_t net, int idx);
/* Compact per-instance cross plans. Term kinds are 0=fixed normal-bin
 * property, 1=dynamic bin family, 2=transition-bin property, and
 * 3=logical member of a transition family. Cross-bin kinds are
 * 0=normal, 1=ignore, and 2=illegal. */
extern int      ivl_type_covgrp_crosses(ivl_type_t net);
extern unsigned ivl_type_covgrp_cross_family(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_item(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_n_dims(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_retain_auto(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_cross_terms(ivl_type_t net);
extern unsigned ivl_type_covgrp_cross_term_family(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_term_dim(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_term_index(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_term_kind(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_term_source_id(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_term_source_aux(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_cross_bins(ivl_type_t net);
extern unsigned ivl_type_covgrp_cross_bin_family(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_bin_kind(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_bin_target(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_cross_bin_guard(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_cross_bin_name(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_cross_bin_select_ir(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_items(ivl_type_t net);
extern unsigned ivl_type_covgrp_item_at_least(ivl_type_t net, int idx);
/* Covergroup declaration options; property indexes are -1 when absent. */
extern unsigned ivl_type_covgrp_merge_instances(ivl_type_t net);
extern unsigned ivl_type_covgrp_weight(ivl_type_t net);
extern unsigned ivl_type_covgrp_type_weight(ivl_type_t net);
extern unsigned ivl_type_covgrp_get_inst_coverage(ivl_type_t net);
extern unsigned ivl_type_covgrp_per_instance(ivl_type_t net);
extern int ivl_type_covgrp_weight_prop(ivl_type_t net);
extern int ivl_type_covgrp_get_inst_coverage_prop(ivl_type_t net);
extern int ivl_type_covgrp_per_instance_prop(ivl_type_t net);
extern unsigned ivl_type_covgrp_goal(ivl_type_t net);
extern int ivl_type_covgrp_goal_prop(ivl_type_t net);
extern const char* ivl_type_covgrp_comment(ivl_type_t net);
extern const char* ivl_type_covgrp_name(ivl_type_t net);
extern const char* ivl_type_covgrp_type_comment(ivl_type_t net);
extern int ivl_type_covgrp_comment_prop(ivl_type_t net);
extern int ivl_type_covgrp_name_prop(ivl_type_t net);
extern unsigned ivl_type_covgrp_item_weight(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_item_type_weight(ivl_type_t net, int idx);
extern int ivl_type_covgrp_item_type_weight_prop(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_item_weight_ir(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_item_goal(ivl_type_t net, int idx);
extern unsigned ivl_type_covgrp_item_cross_num_print_missing(
	ivl_type_t net, int idx);
extern int ivl_type_covgrp_item_goal_prop(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_item_comment(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_item_type_comment(ivl_type_t net, int idx);
extern int ivl_type_covgrp_item_comment_prop(ivl_type_t net, int idx);
  /* Hidden per-instance scalar slots for the supported mutable item options
     (-1 for legacy metadata without materialized runtime state). */
extern int      ivl_type_covgrp_item_at_least_prop(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_item_weight_prop(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_item_at_least_ir(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_item_auto_bin_max_prop(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_item_auto_bin_max_ir(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_item_is_cross(ivl_type_t net, int idx);
  /* M12-7: coverpoint/cross label ("" when unnamed). */
extern const char* ivl_type_covgrp_item_name(ivl_type_t net, int idx);
  /* Parent-property source of a cross iff guard for event-driven
     sampling (-1 when unguarded or not property-backed). */
extern int      ivl_type_covgrp_item_guardsrc(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_item_has_guard(ivl_type_t net, int idx);
  /* M11-3: event-driven sampling of class-embedded covergroups —
     hidden parent-handle property and per-coverpoint parent source /
     guard property indexes (-1 = none). */
extern int      ivl_type_covgrp_parent_prop(ivl_type_t net);
extern int      ivl_type_covgrp_event_prop(ivl_type_t net);
extern int      ivl_type_covgrp_event_edge(ivl_type_t net);
extern int      ivl_type_covgrp_owner_prop(ivl_type_t net);
extern int      ivl_type_covgrp_srcprop(ivl_type_t net, int idx);
extern int      ivl_type_covgrp_guardsrc(ivl_type_t net, int idx);
extern const char* ivl_type_covgrp_sample_ir(ivl_type_t net, int idx);


#if defined(__MINGW32__) || defined (__CYGWIN__)
#  define DLLEXPORT __declspec(dllexport)
#else
#  define DLLEXPORT
#endif

extern DLLEXPORT int target_design(ivl_design_t des);
extern DLLEXPORT const char* target_query(const char*key);

/* Optional target_query keys understood by the core:

   "requires_design"
      Return the exact string "false" only when target_design() accepts a
      skeletal ivl_design_t with no scopes, processes, constants, or other
      target-side graph objects. The core still completes parse, elaboration,
      semantic checks and netlist functors. Global metadata such as time
      precision and disciplines remains available. A missing hook, null
      answer, or any other value retains the full graph. */

/* "stream_processes"
      Return the exact string "true" only when the target exports all three
      incremental entry points below. The core calls target_design_begin()
      after definitions are materialized, target_process() synchronously for
      each process, and target_design_end() after the last process. Missing
      hooks or any other answer retain the historical target_design() call.
      Their return values follow target_design(): zero is success, a positive
      value is an approximate code-generation error count, and a negative
      value is a system or infrastructure failure. */

/* "order_processes"
      An incremental target may additionally return the exact string "true"
      when it exports target_process_order(). Before lowering any process, the
      core supplies lightweight descriptors in the base order historically
      observed through ivl_design_process(): reversed analog processes first,
      followed by reversed ordinary processes. The target may permute complete
      descriptors to apply its normal ordering policy. Subsequent
      target_process() callbacks arrive in exactly that returned order. */

/* target_design

   The "target_design" function is called once after the whole design
   is processed and available to the target. The target doesn't return
   from this function until it is finished with the design.

   The return value of this function should normally be zero. If the
   code generator detects errors, however, then the code generator
   returns a positive number to indicate the approximate number of
   errors detected (before it gave up.) Return values <0 are reserved
   for system and infrastructure errors.

   This function is implemented in the loaded target, and not in the
   ivl core. This function is how the target module is invoked. */

typedef int  (*target_design_f)(ivl_design_t des);
typedef int  (*target_design_begin_f)(ivl_design_t des);
typedef int  (*target_process_f)(ivl_process_t process);
typedef int  (*target_design_end_f)(ivl_design_t des);

typedef enum ivl_process_order_flag_e {
      IVL_PROCESS_ORDER_ANALOG        = 0x01,
      IVL_PROCESS_ORDER_SCHEDULE_INIT = 0x02,
      IVL_PROCESS_ORDER_INTERFACE_PORT_BINDING = 0x04
} ivl_process_order_flag_t;

/* The cookie identifies the source process and must remain attached to its
 * complete descriptor. All other fields are read-only ordering metadata. */
typedef struct ivl_process_order_s {
      size_t cookie;
      ivl_process_type_t type;
      ivl_scope_t scope;
      const char*file;
      unsigned lineno;
      unsigned flags;
} ivl_process_order_s;

typedef int  (*target_process_order_f)(ivl_process_order_s*processes,
                                       size_t count);
typedef const char* (*target_query_f) (const char*key);


_END_DECL

#undef ENUM_UNSIGNED_INT

#endif /* IVL_ivl_target_H */
