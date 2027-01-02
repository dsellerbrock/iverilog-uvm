#ifndef VPI_USER_H
#define VPI_USER_H
/*
 * Copyright (c) 1999-2026 Stephen Williams (steve@icarus.com)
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


#if defined(__MINGW32__) || defined (__CYGWIN__)
#  define DLLEXPORT __declspec(dllexport)
#else
#  define DLLEXPORT
#endif

#ifdef __cplusplus
# define EXTERN_C_START extern "C" {
# define EXTERN_C_END }
#else
# define EXTERN_C_START
# define EXTERN_C_END
#endif

#ifndef __GNUC__
# undef  __attribute__
# define __attribute__(x)
#endif

EXTERN_C_START

# include  <stdarg.h>
# include  <stdio.h>
# include  <stdarg.h>
# include  "_pli_types.h"

#ifndef ICARUS_VPI_CONST
#define ICARUS_VPI_CONST
#endif
#ifdef __cplusplus
typedef class __vpiHandle *vpiHandle;
#else
typedef struct __vpiHandle *vpiHandle;
#endif

/*
 * This structure is created by the VPI application to provide hooks
 * into the application that the compiler/simulator can access.
 */
typedef struct t_vpi_systf_data {
      PLI_INT32 type;
      PLI_INT32 sysfunctype;
      const char *tfname;
      PLI_INT32 (*calltf)   (ICARUS_VPI_CONST PLI_BYTE8*);
      PLI_INT32 (*compiletf)(ICARUS_VPI_CONST PLI_BYTE8*);
      PLI_INT32 (*sizetf)   (ICARUS_VPI_CONST PLI_BYTE8*);
      ICARUS_VPI_CONST PLI_BYTE8 *user_data;
} s_vpi_systf_data, *p_vpi_systf_data;

/* The type in the above structure can have one of the following
   values: */
#define vpiSysTask  1
#define vpiSysFunc  2

typedef struct t_vpi_vlog_info
{
      PLI_INT32 argc;
      char      **argv;
      char      *product;
      char      *version;
} s_vpi_vlog_info, *p_vpi_vlog_info;


typedef struct t_vpi_time {

      /*
	Type can be :

	vpiScaledRealTime == 1
	vpiSimTime        == 2
	vpiSuppressTime   == 3
      */

      PLI_INT32 type;
      PLI_UINT32 high;
      PLI_UINT32 low;
      double real;
} s_vpi_time, *p_vpi_time;

#define vpiScaledRealTime 1
#define vpiSimTime        2
#define vpiSuppressTime   3

typedef struct t_vpi_vecval {
      PLI_INT32 aval, bval; /* ab encoding: 00=0, 10=1, 11=X, 01=Z */
} s_vpi_vecval, *p_vpi_vecval;

typedef struct t_vpi_strengthval {
      PLI_INT32 logic;
      PLI_INT32 s0, s1;
} s_vpi_strengthval, *p_vpi_strengthval;

/*
 * This structure holds values that are passed back and forth between
 * the simulator and the application.
 */
typedef struct t_vpi_value {
      PLI_INT32 format;
      union {
	    char      *str;
	    PLI_INT32 scalar;
	    PLI_INT32 integer;
	    double real;
	    struct t_vpi_time *time;
	    struct t_vpi_vecval *vector;
	    struct t_vpi_strengthval *strength;
	    char      *misc;
      } value;
} s_vpi_value, *p_vpi_value;


/*

  Conform the IEEE 1364, We add the
  Standard vpi_delay structure to
  enable the modpath delay values


  Conform IEEE 1364, Pg 670 :

  The "da" field of the s_vpi_delay
  structure shall be a user allocated
  array of "s_vpi_time" structure

  The array shall store delay values returned
  by vpi_get_delay(). The number of elements in
  the array shall be determined by

  (1) The number of delays to be retrieved
      ( normally this is used in vpi_get_delays (..) )
  {
    (1.1) Set by "no_of_delays" field

    (1.2) For the primitive_object, the no_of_delays
        shall be 2 or 3

    (1.3) For path_delay object the no_of_delays shall
        be 1,2,3,6, 12

    (1.4) For timing_check_object, the no_of_delays shall
        be match the number of limits existing in the
	Time Check

    (1.5) For intermodule_path object, the no_of_delays shall
        be 2 or 3
  }




  (2) The "mtm_flag" && "pulsere_flag"


  Normally, if you set mtm = X, pulsere = Y
  then, you will need allocate (num * no_of_delay)
  s_vpi_time elements for 'da' array before calling
  the vpi_get/put_delays (..)

  ---------------------------------------------------------------------------
  |                |                         |                              |
  | mtm_flag       | No of s_vpi_time array  |   order in which delay       |
  | pulsere_flag   | element required by the |   elements shall be filed    |
  |                | s_vpi_delay->da         |                              |
  |                |                         |                              |
  |----------------|-------------------------|------------------------------|
  |                |                         | 1o delay  da[0]--> 1o delay  |
  | mtm = false    | no_of_delay             | 2o delay  da[1]--> 2o delay  |
  | pulere = false |                         |                              |
  |                |                         |                              |
  |----------------|-------------------------|------------------------------|
  |                |                         | 1o delay  da[0]--> min delay |
  | mtm = true     |                         |           da[1]--> typ delay |
  | pulere = false | 3*no_of_delay           |           da[2]--> max delay |
  |                |                         | 2o delay  da[3]--> min delay |
  |                |                         |           da[4]--> typ delay |
  |                |                         |           ....               |
  |----------------|-------------------------|------------------------------|
  |                |                         | 1o delay  da[0]--> delay     |
  | mtm = false    |                         |           da[1]--> rej limit |
  | pulere = true  | 3*no_of_delay           |           da[2]--> err limit |
  |                |                         | 2o delay  da[3]--> delay     |
  |                |                         |           da[4]--> rej limit |
  |                |                         |           ....               |
  |----------------|-------------------------|------------------------------|
  |                |                         | 1o delay da[0]--> min delay  |
  | mtm = true     |                         |          da[1]--> typ delay  |
  | pulere = true  | 9*no_of_delay           |          da[2]--> max delay  |
  |                |                         |          da[3]--> min delay  |
  |                |                         |          da[4]--> typ delay  |
  |                |                         |          da[5]--> max delay  |
  |                |                         |          da[6]--> min delay  |
  |                |                         |          da[7]--> typ delay  |
  |                |                         |          da[8]--> max delay  |
  |                |                         | 2o delay da[9]--> min delay  |
  |                |                         |          ....                |
   -------------------------------------------------------------------------

   IMPORTANT :

   The delay Structure has to be allocated before passing a pointer to
   "vpi_get_delays ( )".

*/


typedef struct t_vpi_delay  {
      struct t_vpi_time  *da; /* Array of delay data */
      PLI_INT32  no_of_delays ;
      PLI_INT32  time_type; /* vpiScaledRealTime, vpiSimTime */
      PLI_INT32  mtm_flag;
      PLI_INT32  append_flag;
      PLI_INT32  pulsere_flag;
} s_vpi_delay, *p_vpi_delay;





/* These are valid codes for the format of the t_vpi_value structure. */
#define vpiBinStrVal    1
#define vpiOctStrVal    2
#define vpiDecStrVal    3
#define vpiHexStrVal    4
#define vpiScalarVal    5
#define vpiIntVal       6
#define vpiRealVal      7
#define vpiStringVal    8
#define vpiVectorVal    9
#define vpiStrengthVal 10
#define vpiTimeVal     11
#define vpiObjTypeVal  12
#define vpiSuppressVal 13
#define vpiShortIntVal 14
#define vpiLongIntVal  15
#define vpiShortRealVal 16
#define vpiRawTwoStateVal 17
#define vpiRawFourStateVal 18


/* SCALAR VALUES */
#define vpi0 0
#define vpi1 1
#define vpiZ 2
#define vpiX 3
#define vpiH 4
#define vpiL 5
#define vpiDontCare 6

/* STRENGTH VALUES */
#define vpiSupplyDrive  0x80
#define vpiStrongDrive  0x40
#define vpiPullDrive    0x20
#define vpiLargeCharge  0x10
#define vpiWeakDrive    0x08
#define vpiMediumCharge 0x04
#define vpiSmallCharge  0x02
#define vpiHiZ          0x01

/* OBJECT CODES */
#define vpiAliasStmt    646 /* alias statement */
#define vpiAlways        1 /* always procedure */
#define vpiBegin          4 /* block statement */
#define vpiDisable       12 /* named block disable statement */
#define vpiEventControl  13 /* wait on event, e.g., @e */
#define vpiEventStmt     14 /* event trigger, e.g., ->e */
#define vpiAssignStmt    2 /* quasi-continuous assignment */
#define vpiAssignment    3 /* procedural assignment */
#define vpiContAssign   8
#define vpiDeassign     9
#define vpiConstant     7
#define vpiIntConst     7
#define vpiTimeConst    8
#define vpiCase         5 /* case statement */
#define vpiCaseItem     6 /* case statement item */
#define vpiDelayControl 11 /* delay statement (e.g., #10) */
#define vpiDoWhile    670 /* do-while statement */
#define vpiFor         15
#define vpiForever     17 /* forever statement */
#define vpiFuncCall    19 /* function call */
#define vpiFunction    20
#define vpiGate        21 /* primitive gate */
#define vpiFork        18 /* fork-join block */
#define vpiIf          22 /* if statement */
#define vpiIfElse      23 /* if-else statement */
#define vpiInitial     24 /* initial procedure */
#define vpiIntegerVar  25
#define vpiInterModPath 26
#define vpiIterator    27
#define vpiIODecl      28 /* input/output declaration */
#define vpiMemory      29
#define vpiMemoryWord  30
#define vpiModPath     31
#define vpiModule      32
#define vpiNamedBegin  33
#define vpiNamedEvent  34
#define vpiNamedEventArray 129
#define vpiNamedFork   35
#define vpiWait        69
#define vpiElseStmt    73
#define vpiForIncStmt  74 /* increment statement in for loop */
#define vpiForInitStmt 75 /* initialization statement in for loop */
#define vpiExpectStmt  674
/* IEEE 1800-2017/2023 37.73: property specification links of an expect
   statement (Annex M.2). */
#define vpiPropertySpec  656
#define vpiPropertyExpr  657
#define vpiForeachStmt 675
#define vpiOrderedWait 671
#define vpiWaitFork    672
#define vpiDisableFork 673
#define vpiReturnStmt  691
#define vpiNet         36
#define vpiNullStmt    38 /* a semicolon */
#define vpiTchk        61 /* timing check */
#define vpiTchkTerm    62 /* terminal of timing check */
#define vpiNetBit      37
#define vpiOperation   39 /* behavioral operation */
#define vpiNettypeDecl 523
#define vpiParamAssign 40 /* parameter assignment */
#define vpiDefParam    10 /* defparam */
#define vpiParameter   41
#define vpiPartSelect  42
#define vpiIndexedPartSelect 130
#define vpiBaseExpr  131
#define vpiWidthExpr 132
#define vpiAutomatics 136 /* automatic variables of a frame */
#define vpiPathTerm    43
#define vpiPort        44
#define vpiPortBit     45
#define vpiPrimTerm    46 /* primitive terminal */
#define vpiRealVar     47
#define vpiReg         48
#define vpiRegBit      49
#define vpiRepeatControl 52
#define vpiSchedEvent  53 /* vpi_put_value() event */
#define vpiSpecParam   54 /* specparam */
#define vpiSwitch      55 /* transistor switch */
#define vpiSysFuncCall 56
#define vpiSysTaskCall 57
#define vpiTableEntry  58 /* UDP state table entry */
#define vpiTask        59
#define vpiTaskCall    60
#define vpiTimeVar     63
#define vpiTimeQueue   64
#define vpiUdp         65 /* user-defined primitive */
#define vpiRepeat      51 /* repeat statement */
#define vpiVarSelect   68 /* variable array selection */
#define vpiUdpDefn     66
#define vpiPrimitive  103 /* primitive (gate, switch, UDP) */
#define vpiUserSystf   67
#define vpiWhile       70 /* while statement */
#define vpiBreak       684
#define vpiContinue    685
#define vpiNetArray   114
#define vpiRange      115
#define vpiIndex       78
#define vpiLeftRange   79
#define vpiLhs         77 /* left-hand side of assignment */
#define vpiHighConn    76 /* higher connection to port */
#define vpiLowConn     80 /* lower connection to port */
#define vpiParent      81
#define vpiRhs         82 /* right-hand side of assignment */
#define vpiRightRange  83
#define vpiScope       84
#define vpiSysTfCall   85
#define vpiTchkDataTerm 86 /* timing check data term */
#define vpiTchkNotifier 87 /* timing check notifier */
#define vpiTchkRefTerm  88 /* timing check reference term */
#define vpiArgument    89
#define vpiDriver      91 /* driver for a net */
#define vpiBit         90
#define vpiLoad        93 /* load on net or reg */
#define vpiModDataPathIn 94 /* data terminal of a module path */
#define vpiInternalScope 92
#define vpiModPathIn     95
#define vpiModPathOut    96
#define vpiOperand       97 /* operand of expression */
#define vpiPortInst      98 /* connected port instance */
#define vpiProcess       99 /* process in module, program or interface */
#define vpiVariables   100
#define vpiUse         101 /* usage */
#define vpiLoopVars    737 /* foreach loop index variables */
/* IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3904): the preserved property
   expression graph of a concurrent assertion (vpi_handle on an assertion
   handle), with the repetition bounds of its repeat operators. */
#define vpiPropertyGraph 780
/* IEEE 1800-2017 37.52 / 1800-2023 37.54 (#3903): source cycle-delay
   operations preserved in expect/assert properties. vpiUnaryCycleDelayOp
   and vpiCycleDelayOp are standard vpiOpType values of vpiOperation
   nodes. Their vpiOperand iterators return the sequence operands first,
   followed by the left and optional right bound constants. */
#define vpiUnaryCycleDelayOp 53 /* unary cycle delay (##) operator */
#define vpiCycleDelayOp      54 /* binary cycle delay (##) operator */
#define vpiUnboundedConst    10 /* $ value used in assertion ranges */
#define vpiSourceGraphOp     1000 /* container of a property's preserved
                    source expressions when a chain holds several
                    top-level operands; a vpiOpType value */
#define vpiSourceGraph       1001 /* vpi_handle() relation: the preserved
                    source expression graph of an assertion (37.52/37.54) */
/* IEEE 1800-2017 / 1800-2023 Annex M.2 property/sequence operators. */
#define vpiOverlapImplyOp      52 /* |-> overlapped implication */
#define vpiNonOverlapImplyOp   51 /* |=> nonoverlapped implication */
#define vpiOverlapFollowedByOp 87 /* #-# overlapped followed_by */
#define vpiNonOverlapFollowedByOp 88 /* #=# nonoverlapped followed_by */
#define vpiCompAndOp           79 /* composite and operator */
#define vpiCompOrOp            80 /* composite or operator */
#define vpiImplyOp             50 /* -> implication operator */
#define vpiIffOp               68 /* iff operator */
#define vpiNexttimeOp          89 /* nexttime operator */
#define vpiAlwaysOp            90 /* always operator */
#define vpiEventuallyOp        91 /* eventually operator */
#define vpiUntilOp             92 /* until operator */
#define vpiUntilWithOp         93 /* until_with operator */
#define vpiImpliesOp           94 /* implies operator */
#define vpiOpStrong         656 /* strength of temporal operator */
#define vpiRepeatLo      781 /* lower repetition bound */
#define vpiRepeatHi      782 /* upper repetition bound */
#define vpiExpr        102
#define vpiStmt        104 /* statement in process or task */

/* IEEE 1800-2017 / 1800-2023 Annex K VPI relations. */
#define vpiInTerm       120 /* drivers of a delay device */
#define vpiInstanceArray 121 /* instance arrays */
#define vpiLocalDriver  122 /* local drivers within a module */
#define vpiLocalLoad    123 /* local loads within a module */
#define vpiOutTerm      124 /* loads of a delay device */
#define vpiPorts        125 /* module ports */
#define vpiSimNet       126 /* simulated net after collapsing */
#define vpiTaskFunc     127 /* task/function */

/* IEEE 1800-2017/2023 Annex M pattern object types. */
#define vpiAnyPattern     667
#define vpiTaggedPattern  668
#define vpiStructPattern  669


/********************** object types added with 1364-2001 *********************/

#define vpiAttribute  105 /* attribute of an object */
#define vpiBitSelect  106 /* bit-select of parameter, var select */
#define vpiCallback   107
#define vpiDelayTerm  108 /* delay term which is a load or driver */
#define vpiDelayDevice 109 /* delay object within a net */
#define vpiFrame      110 /* reentrant task/function frame */
#define vpiGateArray  111 /* gate instance array */
#define vpiModuleArray 112 /* module instance array */
#define vpiPrimitiveArray 113 /* primitive instance array */
#define vpiRegArray   116
#define vpiSwitchArray 117 /* switch instance array */
#define vpiUdpArray   118 /* UDP instance array */

/********************** object types added with 1364-2005 *********************/
#define vpiContAssignBit 128 /* bit of a vector continuous assignment */
#define vpiGenScopeArray 133 /* array of generated scopes */
#define vpiGenScope   134
#define vpiGenVar     135 /* object used to instantiate generate scopes */

/* PROPERTIES */
#define vpiUndefined   (-1)
#define vpiQualifier   650
#define vpiImplicitDecl 26 /* implicitly declared net (Boolean) */
#define vpiUniqueQualifier    1
#define vpiPriorityQualifier  2
#ifdef ICARUS_VPI_INTERNAL_TYPES
# define vpiType _vpiInternalType
#else
# define vpiType          1
#endif
#define vpiOpType         39 /* operation subtype */
#define vpiMinusOp         1
#define vpiPlusOp          2
#define vpiNotOp           3
#define vpiBitNegOp        4
#define vpiUnaryAndOp      5
#define vpiUnaryNandOp     6
#define vpiUnaryOrOp       7
#define vpiUnaryNorOp      8
#define vpiUnaryXorOp      9
#define vpiUnaryXNorOp    10
#define vpiSubOp          11
#define vpiDivOp          12
#define vpiModOp          13
#define vpiEqOp           14
#define vpiNeqOp          15
#define vpiCaseEqOp       16
#define vpiCaseNeqOp      17
#define vpiGtOp           18
#define vpiGeOp           19
#define vpiLtOp           20
#define vpiLeOp           21
#define vpiLShiftOp       22
#define vpiRShiftOp       23
#define vpiAddOp          24
#define vpiMultOp         25
#define vpiLogAndOp       26
#define vpiLogOrOp        27
#define vpiBitAndOp       28
#define vpiBitOrOp        29
#define vpiBitXorOp       30
#define vpiBitXNorOp      31
#define vpiBitXnorOp      vpiBitXNorOp
#define vpiConditionOp    32
#define vpiConcatOp       33
#define vpiMultiConcatOp  34
#define vpiEventOrOp      35
#define vpiNullOp         36 /* null operation */
#define vpiListOp         37
#define vpiMinTypMaxOp    38
#define vpiPosedgeOp      39
#define vpiNegedgeOp      40
#define vpiArithLShiftOp  41
#define vpiArithRShiftOp  42
#define vpiPowerOp        43
#define vpiCastOp         67 /* type'() operator */
/* IEEE 1800-2017 37.52 / 1800-2023 37.54: sequence repetition,
   first_match, and combinator operators in the property expression graph. */
#define vpiConsecutiveRepeatOp 60 /* e[*m:n] */
#define vpiRepeatOp      59 /* e[=m:n] */
#define vpiGotoRepeatOp  61 /* e[->m:n] */
#define vpiFirstMatchOp  56 /* first_match(s) */
#define vpiIntersectOp   55 /* intersection operator */
#define vpiThroughoutOp  57 /* throughout operator */
#define vpiWithinOp      58 /* within operator */
/* #3904: the root of a preserved property graph that concatenates more
   than one top-level item (e.g. `a[->2] ##1 b'); its operands are the
   top-level items in order. */
#define vpiSequenceOp    48 /* property graph concatenation root */
#define vpiBlocking      41 /* blocking assignment (Boolean) */
#define vpiCaseType      42 /* case statement subtype */
#define vpiCaseExact      1 /* exact match */
#define vpiCaseX          2 /* ignore X's */
#define vpiCaseZ          3 /* ignore Z's */
#define vpiNetDeclAssign 43 /* assign part of declaration (Boolean) */
#define vpiScheduled     46 /* object still scheduled (Boolean) */
#define vpiActive        49
#define vpiCell          51
#define vpiConfig        52
#define vpiDecompile     54 /* decompile the object */
#define vpiDelayType     56 /* delay subtype */
#define vpiModPathDelay            1 /* module path delay */
#define vpiInterModPathDelay       2 /* intermodule path delay */
#define vpiMIPDelay                3 /* module input port delay */
#define vpiLibrary       58 /* configuration library */
#define vpiOffset        60 /* offset from LSB */
#define vpiResolvedNetType 61 /* net subtype after resolution */
#define vpiSaveRestartID 62 /* unique ID for save/restart data */
#define vpiSaveRestartLocation 63 /* name of save/restart data file */
#define vpiValid         64 /* validity of a reentrant task/function frame */
#define vpiValidFalse     0
#define vpiValidTrue      1
#define vpiName           2
#define vpiFullName       3
#define vpiSize           4
#define vpiFile           5
#define vpiLineNo         6
#define vpiTopModule      7
#define vpiCellInstance   8
#define vpiDefName        9
#define vpiProtected     10 /* source protected object (Boolean) */
#define vpiDefAttribute  55 /* attribute defined for the object (Boolean) */
#define vpiIteratorType  57 /* object type of an iterator */
#define vpiTimeUnit      11
#define vpiTimePrecision 12
#define vpiDefNetType    13 /* default net type */
#define vpiUnconnDrive   14 /* unconnected port drive strength */
#   define vpiHighZ        1
#   define vpiPull1        2
#   define vpiPull0        3
#define vpiActiveTimeFormat 119
#define vpiDefFile       15
#define vpiDefLineNo     16
#define vpiScalar        17
#define vpiVector        18
#define vpiExplicitName  19 /* port is explicitly named */
#define vpiDelay         72 /* net or gate delay */

#define vpiDirection 20 /* direction of port: */
#   define vpiInput 1
#   define vpiOutput 2
#   define vpiInout 3
#   define vpiMixedIO 4 /* Not currently output */
#   define vpiNoDirection 5
#define vpiConnByName 21 /* connected by name (Boolean) */

#define vpiTermIndex 30 /* index of a primitive terminal */
#define vpiStrength0 31 /* 0-strength of net or gate */
#define vpiStrength1 32 /* 1-strength of net or gate */

/* Primitive subtype properties. */
#define vpiPrimType 33
#   define vpiSeqPrim 27
#   define vpiCombPrim 28

/* Primitive subtype values returned by vpi_get(vpiPrimType, primitive). */
#   define vpiAndPrim       1
#   define vpiNandPrim      2
#   define vpiNorPrim       3
#   define vpiOrPrim        4
#   define vpiXorPrim       5
#   define vpiXnorPrim      6
#   define vpiBufPrim       7
#   define vpiNotPrim       8
#   define vpiBufif0Prim    9
#   define vpiBufif1Prim   10
#   define vpiNotif0Prim   11
#   define vpiNotif1Prim   12
#   define vpiNmosPrim     13
#   define vpiPmosPrim     14
#   define vpiCmosPrim     15
#   define vpiRnmosPrim    16
#   define vpiRpmosPrim   17
#   define vpiRcmosPrim    18
#   define vpiRtranPrim    19
#   define vpiRtranif0Prim 20
#   define vpiRtranif1Prim 21
#   define vpiTranPrim     22
#   define vpiTranif0Prim  23
#   define vpiTranif1Prim  24
#   define vpiPullupPrim   25
#   define vpiPulldownPrim 26

#define vpiNetType       22
#define vpiNetTypedefAlias 705
#define vpiWith           715
#   define vpiWire         1
#   define vpiWand         2
#   define vpiWor          3
#   define vpiTri          4
#   define vpiTri0         5
#   define vpiTri1         6
#   define vpiTriReg       7
#   define vpiTriAnd       8
#   define vpiTriOr        9
#   define vpiSupply1     10
#   define vpiSupply0     11
#   define vpiNone        12
#   define vpiUwire       13
#   define vpiNettypeNet  14
#   define vpiNettypeNetSelect 15
#   define vpiInterconnect 16
#define vpiExplicitScalared 23 /* explicitly scalared (Boolean) */
#define vpiExplicitVectored 24 /* explicitly vectored (Boolean) */
#define vpiExpanded      25 /* vector expanded to bits (Boolean) */
#define vpiChargeStrength 27 /* charge decay strength of a net */
#define vpiArray         28
#define vpiPortIndex     29
#define vpiEdge          36
#   define vpiNoEdge       0x00 /* No edge */
#   define vpiEdge01       0x01 /* 0 --> 1 */
#   define vpiEdge10       0x02 /* 1 --> 0 */
#   define vpiEdge0x       0x04 /* 0 --> x */
#   define vpiEdgex1       0x08 /* x --> 1 */
#   define vpiEdge1x       0x10 /* 1 --> x */
#   define vpiEdgex0       0x20 /* x --> 0 */
#   define vpiPosedge      (vpiEdgex1|vpiEdge01|vpiEdge0x)
#   define vpiNegedge      (vpiEdgex0|vpiEdge10|vpiEdge1x)
#   define vpiAnyEdge      (vpiPosedge|vpiNegedge)
#define vpiPolarity      34 /* polarity of a module path */
#define vpiDataPolarity  35 /* data polarity of a module path */
#   define vpiPositive     1
#   define vpiNegative     2
#   define vpiUnknown      3
#define vpiPathType      37 /* full or parallel module path */
#   define vpiPathFull     1
#   define vpiPathParallel 2
#define vpiTchkType      38 /* timing check subtypes (IEEE 1800 Annex K) */
#   define vpiSetup        1 /* $setup */
#   define vpiHold         2 /* $hold */
#   define vpiPeriod       3 /* $period */
#   define vpiWidth        4 /* $width */
#   define vpiSkew         5 /* $skew */
#   define vpiRecovery     6 /* $recovery */
#   define vpiNoChange     7 /* $nochange */
#   define vpiSetupHold    8 /* $setuphold */
#   define vpiFullskew     9 /* $fullskew */
#   define vpiRecrem      10 /* $recrem */
#   define vpiRemoval     11 /* $removal */
#   define vpiTimeskew    12 /* $timeskew */
#define vpiDefDelayMode  47 /* default delay mode of a module */
#   define vpiDelayModeNone    1
#   define vpiDelayModePath    2
#   define vpiDelayModeDistrib 3
#   define vpiDelayModeUnit    4
#   define vpiDelayModeZero    5
#   define vpiDelayModeMTM     6
#define vpiDefDecayTime  48 /* default decay time of a module */
#define vpiConstType 40
#define vpiAssignmentOp 82 /* Normal assignment */
#define vpiIsModPort 669
#   define vpiDecConst    1
#   define vpiRealConst   2
#   define vpiBinaryConst 3
#   define vpiOctConst    4
#   define vpiHexConst    5
#   define vpiStringConst 6
#define vpiFuncType  44
#   define vpiIntFunc     1
#   define vpiRealFunc    2
#   define vpiTimeFunc    3
#   define vpiSizedFunc   4
#   define vpiSizedSignedFunc 5
#define vpiAccessType 604
#define vpiLocalVarDecls 609
#   define vpiForkJoinAcc 1
#   define vpiExternAcc   2
#   define vpiDPIExportAcc 3
#   define vpiDPIImportAcc 4
#define vpiDPIPure 665
#define vpiDPIContext 666
#define vpiDPICStr 667
#   define vpiDPI 1
#   define vpiDPIC 2
#define vpiDPICIdentifier 668
#define vpiVisibility 620
#   define vpiPublicVis 1
/* IEEE 1800-2017 / 1800-2023 37.63 and Annex M */
#define vpiAlwaysType 624
#define vpiAlwaysComb 2
#define vpiAlwaysFF 3
#define vpiAlwaysLatch 4
/* IEEE 1800-2023 37.61 / Annex M */
#define vpiHasActual  636
#define vpiOrigin 713
#define vpiPrefix 714
#define vpiSysFuncType     vpiFuncType
#   define vpiSysFuncInt   vpiIntFunc
#   define vpiSysFuncReal  vpiRealFunc
#   define vpiSysFuncTime  vpiTimeFunc
#   define vpiSysFuncSized vpiSizedFunc
#define vpiUserDefn       45
#define vpiAutomatic      50
#define vpiConstantSelect 53
#define vpiSigned         65
#define vpiLocalParam     70
#define vpiCondition      71
#define vpiModPathHasIfNone 71 /* mod path has an ifnone statement */
#define vpiIndexedPartSelectType 72 /* indexed part-select type */
#define vpiPosIndexed      1 /* +: */
#define vpiNegIndexed      2 /* -: */
#define vpiIsMemory       73 /* array is a memory (Boolean) */
#define vpiIsProtected    74 /* object is protected (Boolean) */
/* IVL private properties, also see vvp/vpi_priv.h for other properties */
#define _vpiNexusId        0x1000000
/* used in vvp/vpi_priv.h  0x1000001 */
#define _vpiDelaySelection 0x1000002
#  define _vpiDelaySelMinimum 1
#  define _vpiDelaySelTypical 2
#  define _vpiDelaySelMaximum 3
/* used in vvp/vpi_priv.h  0x1000003 */
/* used in vvp/vpi_priv.h  0x1000004 */
#define _vpiModPathConditionText 0x1000005
#define _vpiModPathIfNone        0x1000006
  /* The &&& condition text of a vpiTchkTerm, in the form the compiler
     prints conditions (for SDF COND matching, IEEE 1800 32.4.2). */
#define _vpiTchkConditionText    0x1000007
  /* Object classification used by bundled system tasks for storage dispatch. */
#define _vpiInternalType         0x1000008

/* DELAY MODES */
#define vpiNoDelay            1
#define vpiInertialDelay      2
#define vpiTransportDelay     3
#define vpiPureTransportDelay 4

#define vpiForceFlag   5
#define vpiReleaseFlag 6
#define vpiCancelEvent 7
#define vpiForce       16 /* force statement */
#define vpiRelease     50 /* release statement */
#define vpiReturnEvent 0x1000
#define vpiUserAllocFlag 0x2000
#define vpiOneValue    0x4000
#define vpiPropagateOff 0x8000

/* VPI FUNCTIONS */
extern vpiHandle vpi_register_systf(const struct t_vpi_systf_data*ss);
extern void vpi_get_systf_info(vpiHandle obj, p_vpi_systf_data data);

/* I/O routines */
extern PLI_UINT32 vpi_mcd_open(char *name);
extern PLI_UINT32 vpi_mcd_close(PLI_UINT32 mcd);
extern char      *vpi_mcd_name(PLI_UINT32 mcd);
extern PLI_INT32  vpi_mcd_printf(PLI_UINT32 mcd, const char*fmt, ...)
#if defined(__MINGW32__) && !defined(__clang__)
      __attribute__((format (gnu_printf,2,3)));
#else
      __attribute__((format (printf,2,3)));
#endif
extern PLI_INT32  vpi_printf(const char*fmt, ...)
#if defined(__MINGW32__) && !defined(__clang__)
      __attribute__((format (gnu_printf,1,2)));
#else
      __attribute__((format (printf,1,2)));
#endif

extern PLI_INT32  vpi_vprintf(const char*fmt, va_list ap);
extern PLI_INT32  vpi_mcd_vprintf(PLI_UINT32 mcd, const char*fmt, va_list ap);

extern PLI_INT32  vpi_flush(void);
extern PLI_INT32  vpi_mcd_flush(PLI_UINT32 mcd);

/* proposed extensions */
/*
 * These functions are proposed extensions to Verilog, and
 * are described by the Verilog PLI task force as issue#347.
 *
 * The vpi_fopen() function is exactly the same as the $fopen system
 * function. That is, it takes a path string and a mode string, and
 * opens the file. The result is a 32bit value with bit 31 set, the
 * remaining bits made up a small integer to represent the file.
 *
 * The vpi_get_file(fd) function takes as input a descriptor as
 * returned by vpi_fopen or $fopen. Bit 31 must be set. The result
 * is the C FILE* that represents the file.
 */
extern PLI_INT32 vpi_fopen(const char*name, const char*mode);
extern FILE *vpi_get_file(PLI_INT32 fd);

/*
 * support for VPI callback functions.
 */
typedef struct t_cb_data {
      PLI_INT32 reason;
      PLI_INT32 (*cb_rtn)(struct t_cb_data*cb);
      vpiHandle obj;
      p_vpi_time time;
      p_vpi_value value;
      PLI_INT32 index;
      ICARUS_VPI_CONST PLI_BYTE8 *user_data;
} s_cb_data, *p_cb_data;

#define cbValueChange        1
#define cbStmt               2
#define cbForce              3
#define cbRelease            4
#define cbAtStartOfSimTime   5
#define cbReadWriteSynch     6
#define cbReadOnlySynch      7
#define cbNextSimTime        8
#define cbAfterDelay         9
#define cbEndOfCompile      10
#define cbStartOfSimulation 11
#define cbEndOfSimulation   12
#define cbError             13
#define cbTchkViolation     14
#define cbStartOfSave       15
#define cbEndOfSave         16
#define cbStartOfRestart    17
#define cbEndOfRestart      18
#define cbStartOfReset      19
#define cbEndOfReset        20
#define cbEnterInteractive  21
#define cbExitInteractive   22
#define cbInteractiveScopeChange 23
#define cbUnresolvedSystf   24
#define cbAssign            25
#define cbDeassign          26
#define cbDisable           27
/* A run-time error in a PLI/VPI routine call (IEEE 1800-2023 38.36.3). */
#define cbPLIError          28
/* An operating-system signal occurred: cb_data.index names the signal
   (IEEE 1800-2023 38.36.3). */
#define cbSignal            29
/* IEEE 1800-2017 clause 38 simulation-time callback: after every
   nonblocking update of the current time slot has been applied, and
   before cbReadWriteSynch / cbAtEndOfSimTime. */
#define cbNBASynch          30
#define cbAtEndOfSimTime    31

/* Compile-based binding to a VPI compatibility mode (IEEE 1800-2023
 * 36.12.2.1 and Annex L): defining one VPI_COMPATIBILITY_VERSION_* symbol
 * before this header retargets these calls to that mode's entry points.
 * The IEEE 1800-2017 and 1800-2023 modes use the 1800v2012 entry points. */
#if (defined(VPI_COMPATIBILITY_VERSION_1364v1995) + \
     defined(VPI_COMPATIBILITY_VERSION_1364v2001) + \
     defined(VPI_COMPATIBILITY_VERSION_1364v2005) + \
     defined(VPI_COMPATIBILITY_VERSION_1800v2005) + \
     defined(VPI_COMPATIBILITY_VERSION_1800v2009) + \
     defined(VPI_COMPATIBILITY_VERSION_1800v2012) + \
     defined(VPI_COMPATIBILITY_VERSION_1800v2017) + \
     defined(VPI_COMPATIBILITY_VERSION_1800v2023)) > 1
#error "Only one VPI_COMPATIBILITY_VERSION symbol definition is allowed."
#endif
#if defined(VPI_COMPATIBILITY_VERSION_1364v1995)
#define vpi_compare_objects vpi_compare_objects_1364v1995
#define vpi_control vpi_control_1364v1995
#define vpi_get vpi_get_1364v1995
#define vpi_get_str vpi_get_str_1364v1995
#define vpi_get_value vpi_get_value_1364v1995
#define vpi_handle vpi_handle_1364v1995
#define vpi_handle_by_index vpi_handle_by_index_1364v1995
#define vpi_handle_by_multi_index vpi_handle_by_multi_index_1364v1995
#define vpi_handle_by_name vpi_handle_by_name_1364v1995
#define vpi_handle_multi vpi_handle_multi_1364v1995
#define vpi_iterate vpi_iterate_1364v1995
#define vpi_put_value vpi_put_value_1364v1995
#define vpi_register_cb vpi_register_cb_1364v1995
#define vpi_scan vpi_scan_1364v1995
#elif defined(VPI_COMPATIBILITY_VERSION_1364v2001)
#define vpi_compare_objects vpi_compare_objects_1364v2001
#define vpi_control vpi_control_1364v2001
#define vpi_get vpi_get_1364v2001
#define vpi_get_str vpi_get_str_1364v2001
#define vpi_get_value vpi_get_value_1364v2001
#define vpi_handle vpi_handle_1364v2001
#define vpi_handle_by_index vpi_handle_by_index_1364v2001
#define vpi_handle_by_multi_index vpi_handle_by_multi_index_1364v2001
#define vpi_handle_by_name vpi_handle_by_name_1364v2001
#define vpi_handle_multi vpi_handle_multi_1364v2001
#define vpi_iterate vpi_iterate_1364v2001
#define vpi_put_value vpi_put_value_1364v2001
#define vpi_register_cb vpi_register_cb_1364v2001
#define vpi_scan vpi_scan_1364v2001
#elif defined(VPI_COMPATIBILITY_VERSION_1364v2005)
#define vpi_compare_objects vpi_compare_objects_1364v2005
#define vpi_control vpi_control_1364v2005
#define vpi_get vpi_get_1364v2005
#define vpi_get_str vpi_get_str_1364v2005
#define vpi_get_value vpi_get_value_1364v2005
#define vpi_handle vpi_handle_1364v2005
#define vpi_handle_by_index vpi_handle_by_index_1364v2005
#define vpi_handle_by_multi_index vpi_handle_by_multi_index_1364v2005
#define vpi_handle_by_name vpi_handle_by_name_1364v2005
#define vpi_handle_multi vpi_handle_multi_1364v2005
#define vpi_iterate vpi_iterate_1364v2005
#define vpi_put_value vpi_put_value_1364v2005
#define vpi_register_cb vpi_register_cb_1364v2005
#define vpi_scan vpi_scan_1364v2005
#elif defined(VPI_COMPATIBILITY_VERSION_1800v2005)
#define vpi_compare_objects vpi_compare_objects_1800v2005
#define vpi_control vpi_control_1800v2005
#define vpi_get vpi_get_1800v2005
#define vpi_get_str vpi_get_str_1800v2005
#define vpi_get_value vpi_get_value_1800v2005
#define vpi_handle vpi_handle_1800v2005
#define vpi_handle_by_index vpi_handle_by_index_1800v2005
#define vpi_handle_by_multi_index vpi_handle_by_multi_index_1800v2005
#define vpi_handle_by_name vpi_handle_by_name_1800v2005
#define vpi_handle_multi vpi_handle_multi_1800v2005
#define vpi_iterate vpi_iterate_1800v2005
#define vpi_put_value vpi_put_value_1800v2005
#define vpi_register_cb vpi_register_cb_1800v2005
#define vpi_scan vpi_scan_1800v2005
#elif defined(VPI_COMPATIBILITY_VERSION_1800v2009)
#define vpi_compare_objects vpi_compare_objects_1800v2009
#define vpi_control vpi_control_1800v2009
#define vpi_get vpi_get_1800v2009
#define vpi_get_str vpi_get_str_1800v2009
#define vpi_get_value vpi_get_value_1800v2009
#define vpi_handle vpi_handle_1800v2009
#define vpi_handle_by_index vpi_handle_by_index_1800v2009
#define vpi_handle_by_multi_index vpi_handle_by_multi_index_1800v2009
#define vpi_handle_by_name vpi_handle_by_name_1800v2009
#define vpi_handle_multi vpi_handle_multi_1800v2009
#define vpi_iterate vpi_iterate_1800v2009
#define vpi_put_value vpi_put_value_1800v2009
#define vpi_register_cb vpi_register_cb_1800v2009
#define vpi_scan vpi_scan_1800v2009
#elif defined(VPI_COMPATIBILITY_VERSION_1800v2012) || \
      defined(VPI_COMPATIBILITY_VERSION_1800v2017) || \
      defined(VPI_COMPATIBILITY_VERSION_1800v2023)
#define vpi_compare_objects vpi_compare_objects_1800v2012
#define vpi_control vpi_control_1800v2012
#define vpi_get vpi_get_1800v2012
#define vpi_get_str vpi_get_str_1800v2012
#define vpi_get_value vpi_get_value_1800v2012
#define vpi_handle vpi_handle_1800v2012
#define vpi_handle_by_index vpi_handle_by_index_1800v2012
#define vpi_handle_by_multi_index vpi_handle_by_multi_index_1800v2012
#define vpi_handle_by_name vpi_handle_by_name_1800v2012
#define vpi_handle_multi vpi_handle_multi_1800v2012
#define vpi_iterate vpi_iterate_1800v2012
#define vpi_put_value vpi_put_value_1800v2012
#define vpi_register_cb vpi_register_cb_1800v2012
#define vpi_scan vpi_scan_1800v2012
#endif

extern vpiHandle vpi_register_cb(p_cb_data data);
extern void vpi_get_cb_info(vpiHandle object, p_cb_data cb_data_p);
extern PLI_INT32 vpi_remove_cb(vpiHandle ref);

/*
 * This function allows a vpi application to control the simulation
 * engine. The operation parameter specifies the function to
 * perform. The remaining parameters (if any) are interpreted by the
 * operation. The vpi_sim_control definition (now named vpi_control)
 * was added to P1364-2000 14 July 1999. See PLI Task Force ID: PTF-161
 *
 * vpiFinish - perform the $finish operation, as soon as the user
 *             function returns. This operation takes a single
 *             parameter, a diagnostic exit code.
 *
 * vpiStop -
 * vpiReset -
 * vpiSetInteractiveScope -
 */
extern PLI_INT32 vpi_control(PLI_INT32 operation, ...);
/************* vpi_control() constants (added with 1364-2000) *************/
#define vpiStop                66  /* execute simulator's $stop */
#define vpiFinish              67  /* execute simulator's $finish */
#define vpiReset               68  /* execute simulator's $reset */
#define vpiSetInteractiveScope 69  /* set simulator's interactive scope */
#define vpiAssertionReset      622 /* IEEE 1800-2017 39.5.2 */
#define __ivl_legacy_vpiStop 1
#define __ivl_legacy_vpiFinish 2

/* Verilog-AMS still uses the original name of vpi_sim_control. It defines
   the return type to be bool, but to avoid polluting the namespace, we
   return a PLI_INT32. */
extern PLI_INT32 vpi_sim_control(PLI_INT32 operation, ...);

extern vpiHandle  vpi_handle(PLI_INT32 type, vpiHandle ref);
extern vpiHandle  vpi_iterate(PLI_INT32 type, vpiHandle ref);
extern vpiHandle  vpi_scan(vpiHandle iter);
extern vpiHandle  vpi_handle_by_index(vpiHandle ref, PLI_INT32 idx);
extern vpiHandle  vpi_handle_by_multi_index(vpiHandle ref, PLI_INT32 num_index,
                                            PLI_INT32 *index_array);
extern vpiHandle  vpi_handle_by_name(const char*name, vpiHandle scope);
extern vpiHandle  vpi_handle_multi(PLI_INT32 type, vpiHandle ref1, vpiHandle ref2);

extern void  vpi_get_time(vpiHandle obj, s_vpi_time*t);
extern PLI_INT32 vpi_get(int property, vpiHandle ref);
extern PLI_INT64 vpi_get64(int property, vpiHandle ref);
extern char      *vpi_get_str(PLI_INT32 property, vpiHandle ref);
extern void  vpi_get_value(vpiHandle expr, p_vpi_value value);

/*
 * This function puts a value into the object referenced by the
 * handle. This assumes that the value supports having its value
 * written to. The time parameter specifies when the assignment is to
 * take place. This allows you to schedule an assignment to happen in
 * the future.
 *
 * The flags value specifies the delay model to use in assigning the
 * value. This specifies how the time value is to be used.
 *
 *  vpiNoDelay -- Set the value immediately. The p_vpi_time parameter
 *      may be NULL, in this case. This is like a blocking assignment
 *      in behavioral code.
 *
 *  vpiInertialDelay -- Set the value using the transport delay. The
 *      p_vpi_time parameter is required and specifies when the
 *      assignment is to take place. This is like a non-blocking
 *      assignment in behavioral code.
 */
extern vpiHandle vpi_put_value(vpiHandle obj, p_vpi_value value,
			       p_vpi_time when, PLI_INT32 flags);

extern PLI_INT32 vpi_free_object(vpiHandle ref);
extern PLI_INT32 vpi_release_handle(vpiHandle ref);
extern PLI_INT32 vpi_get_vlog_info(p_vpi_vlog_info vlog_info_p);

/*
  These Routines will enable the modpath vpiHandle
  to read/write delay values
*/
extern void vpi_get_delays(vpiHandle expr, p_vpi_delay delays);

extern void vpi_put_delays(vpiHandle expr, p_vpi_delay delays);


/*
 * Check to see if two handles point to the same object.
 */
extern PLI_INT32 vpi_compare_objects(vpiHandle obj1, vpiHandle obj2);


/*
 * These functions support attaching user data to an instance of a
 * system task or function. These functions only apply to
 * vpiSysTaskCall or vpiSysFuncCall handles.
 */
extern PLI_INT32 vpi_put_userdata(vpiHandle obj, void*data);
extern void*vpi_get_userdata(vpiHandle obj);

/* Save and retrieve application data using a save/restart ID. */
extern PLI_INT32 vpi_put_data(PLI_INT32 id, PLI_BYTE8* dataLoc,
                              PLI_INT32 numOfBytes);
extern PLI_INT32 vpi_get_data(PLI_INT32 id, PLI_BYTE8* dataLoc,
                              PLI_INT32 numOfBytes);

/*
 * Support for handling errors.
 */
typedef struct t_vpi_error_info {
      PLI_INT32 state;
      PLI_INT32 level;
      char      *message;
      char      *product;
      char      *code;
      char      *file;
      PLI_INT32 line;
} s_vpi_error_info, *p_vpi_error_info;

/* error_info states */
# define  vpiCompile  1
# define  vpiPLI      2
# define  vpiRun      3

/* error_info levels */
/* vpi_chk_error() states (IEEE 1800-2023 Annex K) */
# define  vpiCompile   1
# define  vpiPLI       2
# define  vpiRun       3
# define  vpiNotice    1
# define  vpiWarning   2
# define  vpiError     3
# define  vpiSystem    4
# define  vpiInternal  5

extern PLI_INT32 vpi_chk_error(p_vpi_error_info info);


/* This is the table of startup routines included in each module. */
extern DLLEXPORT void (*vlog_startup_routines[])(void);


/*
 * ICARUS VERILOG EXTENSIONS
 *
 * The vpip_* functions are Icarus Verilog extensions. They are not
 * standard VPI functions, so use these at your own risk.
 *
 * The vpip_format_* functions format values in string format in the
 * manner of the $display system task.
 */

  /* Format a scalar a la %v. The str points to a 4byte character
     buffer. The value must be a vpiStrengthVal. */
extern void vpip_format_strength(char*str, s_vpi_value*value, unsigned bit);
  /* Set the return value to return from the vvp run time. This is
     usually 0 or 1. This is the exit code that the vvp process
     returns, and in distinct from the finish_number that is an
     argument to $fatal and other severity tasks. The $fatal and
     $finish system tasks bundled with iverilog use this function to
     tell vvp to exit SUCCESS or FAILURE. */
extern void vpip_set_return_value(int value);
/* IEEE 1800-2023 19.9 functional-coverage database control. */
#define VPIP_COVGRP_DB_SET_NAME 0
#define VPIP_COVGRP_DB_LOAD     1
extern int vpip_covgrp_db(int op, const char*name);

/* Internal HDL assertion-coverage operations (40.3.2.1–40.3.2.3).
   The first four values match the SystemVerilog control constants. */
enum {
      vpipCovStart = 0,
      vpipCovStop = 1,
      vpipCovReset = 2,
      vpipCovCheck = 3,
      vpipCovGet,
      vpipCovGetMax
};
extern PLI_INT32 vpip_assertion_coverage(PLI_INT32 op, PLI_INT32 hierarchical,
					 vpiHandle instance, const char*definition);
/* Internal Clause 40 snapshot API. The coverage type is the HDL constant. */
extern PLI_INT32 vpip_coverage_snapshot(PLI_INT32 save, PLI_INT32 type,
                                       const char*name);
/* Private bridge for the built-in live toggle coverage functions. */
enum {
      VPIP_TOGGLE_START = vpipCovStart,
      VPIP_TOGGLE_STOP = vpipCovStop,
      VPIP_TOGGLE_RESET = vpipCovReset,
      VPIP_TOGGLE_CHECK = vpipCovCheck,
      VPIP_TOGGLE_GET = vpipCovGet,
      VPIP_TOGGLE_GET_MAX = vpipCovGetMax,
      VPIP_TOGGLE_DISABLED = -3,
      VPIP_TOGGLE_REQUEST = 6
};
extern int vpip_toggle_coverage(int op, int hierarchy, vpiHandle target,
                                const char*definition);
/* Internal bridge for live statement coverage. Control operations use
   the SV_COV_START through SV_COV_CHECK values. */
#define VPIP_STMT_COV_GET 4
#define VPIP_STMT_COV_GET_MAX 5
#define VPIP_STMT_COV_UNAVAILABLE (-3)
extern int vpip_stmt_coverage(int op, int hierarchy, vpiHandle instance,
                             const char*definition);
/* Private vpi_control dispatch for the code coverage system functions.
 * Arguments: operation, hierarchical flag, instance, definition,
 * and optional int* receiving whether any coverage is available. */
#define VPIP_FSM_COVERAGE 0x49564653
enum {
      VPIP_FSM_START, VPIP_FSM_STOP, VPIP_FSM_RESET, VPIP_FSM_CHECK,
      VPIP_FSM_GET, VPIP_FSM_GET_MAX
};

extern s_vpi_vecval vpip_calc_clog2(vpiHandle arg);

/* Draw from the caller's process RNG, optionally reseeding it first.
   Return 0 only when no thread is running. */
extern int vpip_object_urandom(const PLI_INT32*seed, unsigned int*val);
/* R21 / IEEE 1800-2023 20.17.2: retrieve the call stack (scope + call-site
   file:line for each enclosing task/function call, innermost first) of the
   thread currently executing a VPI call. The string is implementation-
   defined. call_file/call_line are the location of the $stacktrace call
   itself, used for the innermost frame since that location is always
   available, unlike best-effort tracking for outer frames. */
extern const char* vpip_get_stacktrace(const char*call_file, long call_line);
extern void vpip_print_stacktrace(const char*call_file, long call_line);
extern void vpip_print_finish_stats(void);
/* IEEE 1800-2023 20.11 assertion control: apply control_type ctl
   (Table 20-5) to the assertions selected by assertion_type atype
   (Table 20-6), directive_type dtype (Table 20-7), levels, and the nsel
   hierarchical selectors (nsel 0 means the whole design). Returns 0 when
   nothing was recorded. */
extern PLI_INT32 vpip_assertion_control(PLI_INT32 ctl, PLI_INT32 atype,
                                        PLI_INT32 dtype, PLI_INT32 levels,
                                        const char*const*selectors,
                                        PLI_INT32 nsel);
/* Control state `what' (vpipAssertState*) of the assertion that the front
   end numbered `id' in identity space `space' (vpipAssertSpace*), looked up
   from the calling scope. */
extern PLI_INT32 vpip_assertion_state(vpiHandle scope, PLI_INT32 space,
                                      PLI_INT32 id, PLI_INT32 what);
#define vpipAssertSpaceConcurrent     0
#define vpipAssertSpaceImmediate      1
#define vpipAssertSpaceDeferred       2
#define vpipAssertSpaceImmediateCover 3
#define vpipAssertSpaceProcedural     4   /* id = procedural assertion id */
#define vpipAssertSpaceExpect         5   /* id = expect statement id */
#define vpipAssertStateEnabled        0
#define vpipAssertStateKillGeneration 1
#define vpipAssertStateFailAction     2
#define vpipAssertStatePassAction     3
#define vpipAssertStateVacuousAction  4
#define vpipAssertStateTakeMatured    5   /* procedural: take matured count */
#define vpipAssertStateResetGenerationLo 6 /* bits 31:0 of reset generation */
#define vpipAssertStateResetGenerationHi 7 /* bits 63:32 of reset generation */
/* IEEE 1800-2023 16.14.6: queue a pending instance of procedural concurrent
   assertion pid on the process of the system task call callh, and tie pid
   to the checker that the front end numbered idx in scope. The call's
   arguments after pid are the values the instance saves (16.14.6.1);
   vpip_proc_assert_cap(callh) is $ivl_sva_proc_cap(pid, idx, j, dest),
   which writes saved value j of the idx-th instance the checker took at
   its last clock into dest. */
extern void vpip_proc_assert_enqueue(PLI_INT32 pid, vpiHandle callh);
extern void vpip_register_proc_assertion(PLI_INT32 idx, PLI_INT32 pid,
                                         PLI_INT32 each, vpiHandle scope);
extern void vpip_proc_assert_cap(vpiHandle callh);
/* True while a VPI string function call is executing with a result slot. */
extern int vpip_systf_call_returns_string(void);
/* True when the current VVP design was compiled as SystemVerilog. */
extern int vpip_is_system_verilog_mode(void);
extern void vpip_make_systf_system_defined(vpiHandle ref);
/* M12B: register a concurrent assertion for VPI enumeration
   (vpi_iterate(vpiAssertion, ...)). name/file are copied. idx is the
   compile-time index that identifies this assertion within its scope. */
extern void vpip_register_assertion(PLI_INT32 idx, const char*name,
                                    const char*file, PLI_INT32 line,
                                    vpiHandle scope, PLI_INT32 depth_arg,
                                    PLI_INT32 flags,
                                    PLI_INT32 assertion_kind,
                                    PLI_INT32 inst_kind,
                                    const char*inst_name,
                                    PLI_INT32 control_type,
                                    const char*property_graph,
                                    const char*source_graph);
/* IEEE 1800-2023 39.3.2: attach the assertion's source column and end
   position to the identity registered by vpip_register_assertion. */
extern void vpip_register_assertion_range(PLI_INT32 idx,
					  PLI_INT32 start_line,
					  PLI_INT32 start_column,
					  PLI_INT32 end_line,
					  PLI_INT32 end_column,
					  vpiHandle scope);
/* Assertion attempt-row and NFA-guard metadata used by system.vpi. */
extern void vpip_assertion_step_row_expr(PLI_INT32 idx, vpiHandle scope,
					PLI_INT32 row, PLI_INT32 index,
					vpiHandle expr);
extern void vpip_assertion_nfa_guard(PLI_INT32 idx, vpiHandle scope,
				     PLI_INT32 guard, vpiHandle expr);
/* M12B-cb: report a success/failure event for the assertion identified
   by (scope, idx); fires any matching registered callbacks. */
enum {
      vpipAssertReportCoverageSuccess = -1,
      vpipAssertReportDispatchSuccess = -2,
      vpipAssertReportDispatchVacuousSuccess = -3
};
extern void vpip_assertion_report(PLI_INT32 idx, PLI_INT32 reason,
                                  vpiHandle scope);
/* Immediate-cover source identities and evaluation results (IEEE 1800-2017
   16.3 / 40.5.3; 2023 16.3 / 40.5.2). */
extern void vpip_register_immediate_cover(PLI_INT32 source_id,
                                          const char*name, const char*file,
                                          PLI_INT32 line,
                                          PLI_INT32 start_line,
                                          PLI_INT32 start_column,
                                          PLI_INT32 end_line,
                                          PLI_INT32 end_column,
                                          vpiHandle scope);
extern void vpip_report_immediate_cover(PLI_INT32 source_id,
                                         PLI_INT32 success,
                                         vpiHandle scope);
/* Simple immediate-assertion identities and outcomes for VPI callbacks. */
extern void vpip_report_immediate_assertion(PLI_INT32 source_id,
                                            PLI_INT32 success,
                                            vpiHandle scope,
                                            vpiHandle fail_expr);
/* Internal fixed-checker attempt identity. clock records every sampled
   edge, including edges on which assertion control suppresses starts. */
extern void vpip_assertion_clock(PLI_INT32 idx, vpiHandle scope);
extern void vpip_assertion_report_age(PLI_INT32 idx, PLI_INT32 reason,
                                      vpiHandle scope, PLI_INT32 age,
                                      PLI_INT32 row);
extern void vpip_assertion_report_at(PLI_INT32 idx, PLI_INT32 reason,
				     vpiHandle scope, const s_vpi_time* source);
/* Internal Boolean-until attempt cohort. Publish returns the number of
   attempts transferred to the verdict dispatcher for reason. */
enum {
      vpipAssertCohortStart,
      vpipAssertCohortClear,
      vpipAssertCohortPublish,
      vpipAssertCohortReport
};
extern PLI_UINT64 vpip_assertion_cohort(PLI_INT32 idx, vpiHandle scope,
                                      PLI_INT32 op, PLI_INT32 reason);
/* Private task operations for nexttime over a standalone repetition. */
enum vpip_sva_nexttime_op {
      vpipSvaNexttimeTick, vpipSvaNexttimeClear,
      vpipSvaNexttimeFinish, vpipSvaNexttimeDispatch
};
extern void vpip_assertion_nexttime(vpiHandle callh, PLI_INT32 op);
/* M12B-cb: non-zero iff any assertion callback is registered (lets the
   synthesized checkers skip reporting when nothing is watching). */
extern PLI_INT32 vpip_assertion_cb_active(void);
/* IEEE 1800-2023 39.4.2: register step-table row `row' of (scope, idx):
   its reason, from/to state ids and n expressions (source file, line and
   text). Then report one step of one attempt by row; the attempt is named
   by its clock age (age >= 0) or by the START serial the checker saved for
   it (serial > 0). Dropped unless stepping is enabled for the attempt
   (39.5.2). */
extern void vpip_assertion_step_row(PLI_INT32 idx, vpiHandle scope,
                                    PLI_INT32 row, PLI_INT32 reason,
                                    PLI_INT32 from, PLI_INT32 to,
                                    PLI_INT32 n, const char*const*files,
                                    const PLI_INT32*lines,
                                    const char*const*texts);
extern void vpip_assertion_step(PLI_INT32 idx, vpiHandle scope,
                                PLI_INT32 row, PLI_INT32 age,
                                PLI_INT32 serial);
/* The automaton checker describes its automaton once (guards as source
   file/line/text; edges as from, to, guard count, guard indices), then
   reports each slot's tick as state and guard bit strings. */
extern void vpip_assertion_nfa(PLI_INT32 idx, vpiHandle scope,
                               PLI_INT32 nstates, PLI_INT32 start,
                               PLI_INT32 accept, PLI_INT32 nguards,
                               const char*const*files, const PLI_INT32*lines,
                               const char*const*texts, PLI_INT32 nwords,
                               const PLI_INT32*words);
extern void vpip_assertion_nfa_step(PLI_INT32 idx, vpiHandle scope,
                                    PLI_INT32 serial, const char*pre,
                                    const char*nx, const char*guards,
                                    PLI_INT32 ob);
/* Save a guarded failure at its verdict, then report and consume the
   same record in Reactive (start == NULL). */
extern void vpip_assertion_nfa_failure(PLI_INT32 idx, vpiHandle scope,
                                       PLI_INT32 record, const char*pre,
                                       const char*guards,
                                       const s_vpi_time*start);
/* The serial of the most recent cbAssertionStart of (scope, idx). */
extern PLI_INT32 vpip_assertion_serial(PLI_INT32 idx, vpiHandle scope);
/* M12B-rest: report an event on EVERY registered assertion (global
   assertion control: cbAssertionDisable/Enable/Reset from
   $assertoff/$asserton/$assertkill). */
extern void vpip_assertion_report_all(PLI_INT32 reason);

/* M12B-cb: assertion callback (IEEE 1800-2017 40.x). Register cb_rtn to
   be called with (reason, time, assertion, attempt_info, user_data) when
   the assertion succeeds or fails. t_vpi_attempt_info is completed in
   sv_vpi_user.h; forward-declared here so plain vpi_user.h consumers
   still parse. */
struct t_vpi_attempt_info;
typedef PLI_INT32 (*vpi_assertion_cb_func)(PLI_INT32 reason, p_vpi_time,
                                           vpiHandle assertion,
                                           struct t_vpi_attempt_info*,
                                           PLI_BYTE8*);
extern vpiHandle vpi_register_assertion_cb(vpiHandle assertion,
                                           PLI_INT32 reason,
                                           vpi_assertion_cb_func cb_rtn,
                                           PLI_BYTE8*user_data);

  /* Perform fwrite to mcd files. This is used to write raw data,
     which may include nulls. */
extern void vpip_mcd_rawwrite(PLI_UINT32 mcd, const char*buf, size_t count);

  /* Return driver information for a net bit. The information is returned
     in the 'counts' array as follows:
       counts[0] - number of drivers driving '0' onto the net
       counts[1] - number of drivers driving '1' onto the net
       counts[2] - number of drivers driving 'X' onto the net
       counts[3] - set to 1 if the net is forced, 0 otherwise
     The 'ref' argument should reference a net. The 'idx' argument selects
     which bit of the net is examined. */
extern void vpip_count_drivers(vpiHandle ref, unsigned idx,
                               unsigned counts[4]);

/* Register an Icarus-private EVCD wakeup when a resolver input changes even
   if its resolved value and strength do not. This callback is deliberately
   separate from the ordinary cbValueChange list. */
extern vpiHandle vpip_register_driver_activity_cb(p_cb_data data);

/* Return one flattened EVCD module-port component. A concatenated source
   port has one component per declaration item. For inout components the
   fixture and DUT handles expose the aggregate driver stream on each side
   before hierarchy-edge resolution; other directions return null handles. */
extern int vpip_get_port_component(vpiHandle ref, unsigned idx,
                                   const char **name, unsigned *width,
                                   int *left, int *right,
                                   vpiHandle *fixture,
                                   unsigned *fixture_base,
                                   int *fixture_connected,
                                   vpiHandle *dut,
                                   int *dut_connected);

/* Private EVCD samples for one component bit, ordered fixture then DUT.
   Return zero when the component uses the original inout path. */
extern int vpip_sample_evcd_inout(vpiHandle ref, unsigned component,
                                  unsigned bit, s_vpi_strengthval strengths[2],
                                  unsigned active[2], unsigned present[2]);

/*
 * Stopgap fix for br916. We need to reject any attempt to pass a thread
 * variable to $strobe or $monitor. To do this, we use some private VPI
 * properties that are normally only used by the VVP thread cleanup code.
 * Normally the following definitions are provided by vvp/vpi_priv.h, but
 * for the stopgap fix we need to make them more widely available.
 */
#define BR916_STOPGAP_FIX
#ifdef BR916_STOPGAP_FIX
#define _vpiFromThr 0x1000001
/* Per-argument roles of a $display/$write/$strobe/$monitor call
 * (IEEE 1800-2017/2023 21.2.1). */
#define _vpiDisplayRoles 0x1000009
#   define _vpiNoThr   0
#   define _vpiString  1
#   define _vpiVThr    2
#   define _vpiWord    3
#   define _vpi_at_PV  4
#   define _vpi_at_A   5
#   define _vpi_at_APV 6
#   define _vpiObj     7
#   define _vpi_at_PE  8
#endif

#if defined(__MINGW32__) || defined (__CYGWIN__)
/*
 * In Linux, when loaded, a shared library can automatically bind to functions
 * provided by its client. In Windows, a DLL can only do this statically at
 * link time, and is then tied to a specific client. So to enable VPI modules
 * to be used by both the compiler and the simulator, we construct a jump table
 * for the VPI routines that we can pass down to the VPI modules.
 */

// Increment the version number any time vpip_routines_s is changed.
static const PLI_UINT32 vpip_routines_version = 28;

typedef struct {
    vpiHandle   (*register_cb)(p_cb_data);
    PLI_INT32   (*remove_cb)(vpiHandle);
    vpiHandle   (*register_systf)(const struct t_vpi_systf_data*ss);
    void        (*get_systf_info)(vpiHandle, p_vpi_systf_data);
    vpiHandle   (*handle_by_name)(const char*, vpiHandle);
    vpiHandle   (*handle_by_index)(vpiHandle, PLI_INT32);
    vpiHandle   (*handle_multi)(PLI_INT32, vpiHandle, vpiHandle);
    vpiHandle   (*handle)(PLI_INT32, vpiHandle);
    vpiHandle   (*iterate)(PLI_INT32, vpiHandle);
    vpiHandle   (*scan)(vpiHandle);
    PLI_INT32   (*get)(int, vpiHandle);
    PLI_INT64   (*get64)(int, vpiHandle);
    char*       (*get_str)(PLI_INT32, vpiHandle);
    void        (*get_delays)(vpiHandle, p_vpi_delay);
    void        (*put_delays)(vpiHandle, p_vpi_delay);
    void        (*get_value)(vpiHandle, p_vpi_value);
    vpiHandle   (*put_value)(vpiHandle, p_vpi_value, p_vpi_time, PLI_INT32);
    void        (*get_time)(vpiHandle, s_vpi_time*);
    void*       (*get_userdata)(vpiHandle);
    PLI_INT32   (*put_userdata)(vpiHandle, void*);
    PLI_INT32   (*get_data)(PLI_INT32, PLI_BYTE8*, PLI_INT32);
    PLI_INT32   (*put_data)(PLI_INT32, PLI_BYTE8*, PLI_INT32);
    PLI_UINT32  (*mcd_open)(char *);
    PLI_UINT32  (*mcd_close)(PLI_UINT32);
    PLI_INT32   (*mcd_flush)(PLI_UINT32);
    char*       (*mcd_name)(PLI_UINT32);
    PLI_INT32   (*mcd_vprintf)(PLI_UINT32, const char*, va_list);
    PLI_INT32   (*flush)(void);
    PLI_INT32   (*vprintf)(const char*, va_list);
    PLI_INT32   (*chk_error)(p_vpi_error_info);
    PLI_INT32   (*compare_objects)(vpiHandle, vpiHandle);
    PLI_INT32   (*free_object)(vpiHandle);
    PLI_INT32   (*release_handle)(vpiHandle);
    PLI_INT32   (*get_vlog_info)(p_vpi_vlog_info info) ;
    PLI_INT32   (*vcontrol)(PLI_INT32, va_list);
    PLI_INT32   (*fopen)(const char*, const char*);
    FILE*       (*get_file)(PLI_INT32);
    s_vpi_vecval(*calc_clog2)(vpiHandle);
    void        (*count_drivers)(vpiHandle, unsigned, unsigned [4]);
    vpiHandle   (*register_driver_activity_cb)(p_cb_data);
    int         (*get_port_component)(vpiHandle, unsigned, const char**,
                                      unsigned*, int*, int*, vpiHandle*,
                                      unsigned*, int*, vpiHandle*, int*);
    void        (*format_strength)(char*, s_vpi_value*, unsigned);
    void        (*make_systf_system_defined)(vpiHandle);
    void        (*mcd_rawwrite)(PLI_UINT32, const char*, size_t);
    void        (*set_return_value)(int);
    void        (*register_assertion)(PLI_INT32, const char*, const char*, PLI_INT32, vpiHandle, PLI_INT32, PLI_INT32, PLI_INT32, PLI_INT32, const char*, PLI_INT32, const char*, const char*);
    void        (*assertion_report)(PLI_INT32, PLI_INT32, vpiHandle);
    void        (*assertion_clock)(PLI_INT32, vpiHandle);
    void        (*assertion_report_age)(PLI_INT32, PLI_INT32, vpiHandle,
                                       PLI_INT32, PLI_INT32);
    PLI_INT32   (*assertion_cb_active)(void);
    vpiHandle   (*register_assertion_cb)(vpiHandle, PLI_INT32, vpi_assertion_cb_func, PLI_BYTE8*);
    void        (*assertion_report_all)(PLI_INT32);
    int         (*object_urandom)(const PLI_INT32*, unsigned int*);
    void        (*print_stacktrace)(const char*, long);
    PLI_INT32   (*assertion_control)(PLI_INT32, PLI_INT32, PLI_INT32,
                                     PLI_INT32, const char*const*, PLI_INT32);
    PLI_INT32   (*assertion_state)(vpiHandle, PLI_INT32, PLI_INT32, PLI_INT32);
    void        (*proc_assert_enqueue)(PLI_INT32, vpiHandle);
    void        (*register_proc_assertion)(PLI_INT32, PLI_INT32, PLI_INT32,
                                           vpiHandle);
    void        (*register_immediate_cover)(PLI_INT32, const char*,
                                             const char*, PLI_INT32,
                                             PLI_INT32, PLI_INT32,
                                             PLI_INT32, PLI_INT32,
                                             vpiHandle);
    void        (*report_immediate_cover)(PLI_INT32, PLI_INT32, vpiHandle);
    void        (*report_immediate_assertion)(PLI_INT32, PLI_INT32,
                                               vpiHandle, vpiHandle);
    void        (*print_finish_stats)(void);
    int         (*covgrp_db)(int, const char*);
    int         (*stmt_coverage)(int, int, vpiHandle, const char*);
    void        (*assertion_step_row)(PLI_INT32, vpiHandle, PLI_INT32,
                                      PLI_INT32, PLI_INT32, PLI_INT32,
                                      PLI_INT32, const char*const*,
                                      const PLI_INT32*, const char*const*);
    void        (*assertion_step)(PLI_INT32, vpiHandle, PLI_INT32, PLI_INT32,
                                  PLI_INT32);
    void        (*assertion_nfa)(PLI_INT32, vpiHandle, PLI_INT32, PLI_INT32,
                                 PLI_INT32, PLI_INT32, const char*const*,
                                 const PLI_INT32*, const char*const*,
                                 PLI_INT32, const PLI_INT32*);
    void        (*assertion_nfa_step)(PLI_INT32, vpiHandle, PLI_INT32,
                                      const char*, const char*, const char*,
                                      PLI_INT32);
    void        (*assertion_nfa_failure)(PLI_INT32, vpiHandle, PLI_INT32,
                                         const char*, const char*,
                                         const s_vpi_time*);
    PLI_INT32   (*assertion_serial)(PLI_INT32, vpiHandle);
    void        (*proc_assert_cap)(vpiHandle);
    PLI_INT32   (*compat_get)(int, PLI_INT32, vpiHandle);
    char*       (*compat_get_str)(int, PLI_INT32, vpiHandle);
    vpiHandle   (*compat_iterate)(int, PLI_INT32, vpiHandle);
    int         (*sample_evcd_inout)(vpiHandle, unsigned, unsigned,
                                     s_vpi_strengthval*, unsigned*, unsigned*);
    PLI_INT32   (*assertion_coverage)(PLI_INT32, PLI_INT32, vpiHandle, const char*);
    PLI_INT32   (*coverage_snapshot)(PLI_INT32, PLI_INT32, const char*);
    void        (*register_assertion_range)(PLI_INT32, PLI_INT32, PLI_INT32,
                                            PLI_INT32, PLI_INT32, vpiHandle);
	/* Appended after the initial table: a module built against an older
	   header keeps reading the members at their original offsets. */
    void        (*assertion_step_row_expr)(PLI_INT32, vpiHandle, PLI_INT32,
                                           PLI_INT32, vpiHandle);
    void        (*assertion_nfa_guard)(PLI_INT32, vpiHandle, PLI_INT32,
                                       vpiHandle);
    PLI_UINT64  (*assertion_cohort)(PLI_INT32, vpiHandle, PLI_INT32, PLI_INT32);
    void        (*assertion_nexttime)(vpiHandle, PLI_INT32);
    void        (*assertion_report_at)(PLI_INT32, PLI_INT32, vpiHandle,
				       const s_vpi_time*);
    int         (*toggle_coverage)(int, int, vpiHandle, const char*);
} vpip_routines_s;

extern DLLEXPORT PLI_UINT32 vpip_set_callback(vpip_routines_s*routines, PLI_UINT32 version);

#endif // defined(__MINGW32__) || defined (__CYGWIN__)

EXTERN_C_END

#endif /* VPI_USER_H */
