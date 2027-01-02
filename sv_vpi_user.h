#ifndef SV_VPI_USER_H
#define SV_VPI_USER_H
/*
 * Copyright (c) 2010-2021 Stephen Williams (steve@icarus.com)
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

# include  "vpi_user.h"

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

/********* OBJECT TYPES ***********/
#define vpiInterconnectNet  533
#define vpiInterconnectArray 534
#define vpiFinal            676
#define vpiPackage          600
#define vpiInterface        601
#define vpiProgram          602
#define vpiModport          603
/* M12-6: modport port declarations: vpi_iterate(vpiIODecl, modport)
 * yields one handle per modport port; vpi_get(vpiDirection) gives
 * vpiInput/vpiOutput/vpiInout (vpiNoDirection for ref). vpiIODecl is
 * the Annex K code 28 from vpi_user.h; this header once used 604, which
 * vvp still accepts as an iteration code. */
#define vpiCovergroup       605
#define vpiArrayType        606
#define vpiArrayMember      607
#define   vpiStaticArray      1
#define   vpiDynamicArray     2
#define   vpiAssocArray       3
#define   vpiQueueArray       4
#define vpiLongIntVar       610
#define vpiShortIntVar      611
#define vpiIntVar           612
#define vpiShortRealVar     613
#define vpiByteVar          614
#define vpiLogicVar         vpiReg
#define vpiClassVar         615
#define vpiStringVar        616
#define vpiEnumVar          617
#define vpiStructVar        618
#define vpiUnionVar         619
#define vpiStructNet        683
#define vpiUnionNet         525
#define vpiBitVar           620
#ifndef vpiVarBit
# define vpiVarBit          vpiRegBit
#endif
#define vpiChandleVar       622
#define vpiPackedArrayVar   623
#define vpiArrayVar         vpiRegArray
#define vpiVirtualInterfaceVar 728
/* Annex M alias: a virtual-interface declaration of a class typespec. */
#define vpiInterfaceDecl      vpiVirtualInterfaceVar
/* The reference-object view of a declaration (IEEE 1800 Annex L). */
#define vpiRefObj             608

/* M12-7: covergroup drill-down (Icarus extension — IEEE 1800 defines
 * no covergroup VPI object model; UCIS covers interchange). On a
 * class variable (or nested class member) holding a covergroup
 * object: vpi_iterate(vpiCoverpoint/vpiCoverCross) yields the
 * coverage items; vpi_iterate(vpiCoverBin, item) yields its value
 * bins. Item handles: vpiName = the coverpoint/cross label,
 * vpi_get(vpiCoverAtLeast/vpiCoverWeight), and
 * vpi_get_value(vpiRealVal) = the item's instance coverage percent.
 * Bin handles: vpiName = the bin counter property name,
 * vpi_get(vpiCoverCount) = this instance's hit count,
 * vpi_get(vpiCoverTypeCount) = the type-merged count. */
#define vpiCoverpoint       660
#define vpiCoverCross       661
#define vpiCoverBin         662
#define vpiCoverAtLeast     663
#define vpiCoverWeight      664
/* IEEE 1800-2023 Annex M object types. They share their values with the
   coverpoint and cover-weight types above, which are not standard; the
   object a vpi_iterate() call starts from tells them apart. */
#define vpiPropertyInst     660
#define vpiSequenceInst     664
#define vpiSequenceDecl     661
/* A formal argument of a sequence declaration (IEEE 1800-2017 37.51,
 * 1800-2023 37.53). */
#define vpiSeqFormalDecl    679
#define vpiCoverCount       665
#define vpiCoverTypeCount   666
/* IEEE 1800-2017 37.49 / 1800-2023 37.51: a concurrent property
 * declaration in a module, interface, package or generate scope. The
 * Annex M code is also the existing signal query selector below, which
 * keeps its meaning for vpi_get() on signals. */
#define vpiPropertyDecl     655
/* A formal argument of a property declaration (IEEE 1800-2017 37.49,
 * 1800-2023 37.51). */
#define vpiPropFormalDecl   699
/* IEEE 1800-2017 37.46 / 1800-2023 37.48: a clocking block declaration
 * owned by a module, interface, program, checker or generate scope. The
 * Annex M object code is also used for a callback constant below; the
 * code spaces are independent. */
#define vpiClockingBlock    650
#define vpiClockingIODecl   651
#define vpiClockingEvent    690
/* IEEE 1800-2017/2023 Annex M operation code for an event-expression iff
   guard (used by the clocking block event control graph). */
#define vpiIffOp            68
#define vpiInputSkew        706
#define vpiOutputSkew       707
#define vpiInputEdge        651
#define vpiOutputEdge       652
#define vpiPackedArrayMember 655
#define vpiStructUnionMember 615
/* Icarus extension: true when a vpiClassVar or member has a declared
 * unpacked struct type. */
#define vpiIsStruct         667

/********* TYPESPECS *************/
#define vpiClassTypespec    630
#define vpiEnumTypespec     633
#define vpiEnumConst        634
#define vpiStructTypespec   638
#define vpiUnionTypespec    639
#define vpiBitTypespec      640
#define vpiLogicTypespec    641
#define vpiPackedArrayTypespec 692
#define vpiTypespecMember   644
#define vpiTypeParameter    609
/* One-to-one relation from a variable or net to its typespec. Icarus uses
 * the same number for the vpiCovergroup object type above. */
#define vpiTypespec         605
/* Property: true for a packed struct or union typespec. */
#define vpiPacked           630
/* IEEE 1800-2017/2023 Annex M property: true when the union typespec or
 * union variable is tagged. Shares its value with vpiChandleTypespec; the
 * object that vpi_get() inspects tells the two apart. */
#define vpiTagged           632
/* IEEE 1800-2023 Annex M property: true for a soft packed union.
 * Shares its value with vpiUnionTypespec; the inspected object tells them
 * apart. */
#define vpiSoft             639

#define vpiClassDefn        652
#define vpiMethods          730
#define vpiConstraint       653
#define vpiClassObj         621
#define vpiVirtual          635

/* IEEE 1800-2017/2023 class object identity property. */
#define vpiObjId            660

/********* One-to-One ***********/
#define vpiExtends          677
#define vpiIndexTypespec    702
#define vpiBaseTypespec     703
#define vpiElemTypespec     704
/* IEEE 1800 Annex M: VPI iteration over explicitly declared typedefs. */
#define vpiTypedef          725
/* IEEE 1800 Annex M: package objects imported into the current scope. */
#define vpiImport           726
#define vpiDerivedClasses   727
#define vpiSequenceTypespec 696
#define vpiPropertyTypespec 697
#define vpiEventTypespec    698
#define vpiIntegerTypespec  635
#define vpiLongIntTypespec  625
#define vpiShortRealTypespec 626
#define vpiByteTypespec     627
#define vpiShortIntTypespec 628
#define vpiIntTypespec      629
#define vpiStringTypespec   631
#define vpiChandleTypespec  632
#define vpiArrayTypespec    642
#define vpiVoidTypespec     643
#define vpiTimeTypespec     636
#define vpiRealTypespec     637
#define vpiInterfaceTypespec 906
#define vpiTypedefAlias     701
#define vpiIsModPort        669

/********* Many-to-One ***********/
#define vpiMember           742

/********* One-to-One and One-to-Many ***********/
#define vpiElement          743
#define vpiInstance         745

/********* Assertion object iterator (IEEE 1800-2017/2023 Annex M) ***********/
#define vpiAssertion        744
/* Assertion object vpiType values (IEEE 1800 Annex M). */
#define vpiAssert           686
#define vpiAssume            687
#define vpiCover             688

/* Coverage control operations (IEEE 1800-2017/2023 Annex M.2). */
#define vpiCoverageStart     750
#define vpiCoverageStop      751
#define vpiCoverageReset     752
#define vpiCoverageCheck     753
#define vpiCoverageMerge     754
#define vpiCoverageSave      755

/* Coverage type properties. */
#define vpiAssertCoverage    760
#define vpiFsmStateCoverage  761
#define vpiStatementCoverage 762
#define vpiToggleCoverage    763

/* Coverage status properties. */
#define vpiCovered           765
#define vpiCoverMax          766 /* Backward-compatible name. */
#define vpiCoveredMax        766
#define vpiCoveredCount      767

/* Assertion coverage status properties. */
#define vpiAssertAttemptCovered 770
#define vpiAssertSuccessCovered 771
#define vpiAssertFailureCovered 772
#define vpiAssertVacuousSuccessCovered 773
#define vpiAssertDisableCovered 774
#define vpiAssertKillCovered    777

/* FSM coverage properties and handle types. */
#define vpiFsmStates          775
#define vpiFsmStateExpression 776
#define vpiFsm                758
#define vpiFsmHandle          759

/* Assertion source-range properties (IEEE 1800 Annex M.2). */
#define vpiStartLine        661
#define vpiColumn           662
#define vpiEndLine          663
#define vpiEndColumn        664
/* vpiType values for immediate assertion statements (IEEE 1800 Annex E).
 * VPI property codes are a separate value set; vpiImmediateAssert shares the
 * integer value of the Icarus vpiCoverCount property code. */
#define vpiImmediateAssert  665
#define vpiImmediateAssume  694
#define vpiImmediateCover   695

/* Assertion control constants (IEEE 1800-2017/2023 Annex M).
   vpiAssertionReset is also defined in vpi_user.h. */
#define vpiAssertionLock                      645
#define vpiAssertionUnlock                    646
#define vpiAssertionDisable                   620
#define vpiAssertionEnable                    621
#define vpiAssertionKill                      623
#define vpiAssertionEnableStep                624
#define vpiAssertionDisableStep               625
#define vpiAssertionClockSteps                626
#define vpiAssertionSysLock                   647
#define vpiAssertionSysUnlock                 648
#define vpiAssertionSysOn                     627
#define vpiAssertionSysOff                    628
#define vpiAssertionSysKill                   632
#define vpiAssertionSysEnd                    629
#define vpiAssertionSysReset                  630
#define vpiAssertionDisablePassAction         633
#define vpiAssertionEnablePassAction          634
#define vpiAssertionDisableFailAction         635
#define vpiAssertionEnableFailAction          636
#define vpiAssertionDisableVacuousAction      637
#define vpiAssertionEnableNonvacuousAction    638
#define vpiAssertionSysEnablePassAction       639
#define vpiAssertionSysEnableFailAction       640
#define vpiAssertionSysDisablePassAction      641
#define vpiAssertionSysDisableFailAction      642
#define vpiAssertionSysEnableNonvacuousAction 643
#define vpiAssertionSysDisableVacuousAction   644

/* Assertion callback reasons (IEEE 1800-2017 40.x). All are delivered
   by the automaton engine: cbAssertionStart (each attempt tick),
   cbAssertionSuccess, cbAssertionFailure, cbAssertionStepSuccess /
   cbAssertionStepFailure (an attempt advanced one step of the
   sequence, or died mid-sequence -- reported once per clock tick,
   covering every attempt that stepped that tick), and -- from the
   global control tasks -- cbAssertionDisable/Enable
   ($assertoff/$asserton transitions) and cbAssertionReset
   ($assertkill emits cbAssertionKill and cbAssertionReset). The legacy
   engine (IVL_SVA_LEGACY=1) delivers
   everything except the step reasons. */
#define cbAssertionStart        606
#define cbAssertionSuccess      607
#define cbAssertionFailure      608
#define cbAssertionStepSuccess  609
#define cbAssertionStepFailure  610
#define cbAssertionDisable      611
#define cbAssertionEnable       612
#define cbAssertionReset        613
#define cbAssertionKill         614
#define cbAssertionVacuousSuccess 657
#define cbAssertionDisabledEvaluation 658
/* IEEE 1800-2023 39.4.2 per-assertion control reasons (Annex M values). */
#define cbAssertionLock                   661
#define cbAssertionUnlock                 662
#define cbAssertionEnablePassAction       645
#define cbAssertionEnableFailAction       646
#define cbAssertionDisablePassAction      647
#define cbAssertionDisableFailAction      648
#define cbAssertionEnableNonvacuousAction 649
#define cbAssertionDisableVacuousAction   650
/* IEEE 1800-2023 39.4.1 assertion system callback reasons (Annex M). */
#define cbAssertionSysInitialized            615
#define cbAssertionSysOn                     616
#define cbAssertionSysOff                    617
#define cbAssertionSysKill                   631
#define cbAssertionSysLock                   659
#define cbAssertionSysUnlock                 660
#define cbAssertionSysEnd                    618
#define cbAssertionSysReset                  619
#define cbAssertionSysEnablePassAction       651
#define cbAssertionSysEnableFailAction       652
#define cbAssertionSysDisablePassAction      653
#define cbAssertionSysDisableFailAction      654
#define cbAssertionSysEnableNonvacuousAction 655
#define cbAssertionSysDisableVacuousAction   656

/* Attempt information passed to an assertion callback.

   attemptStartTime is the completing attempt's real launch time,
   recovered from a start-time ring, when the assertion has a fixed
   attempt latency AND the report can only come from a full-length
   attempt: always for cbAssertionSuccess, and for cbAssertionFailure
   on an implication (an unobligated attempt dies silently). It is the
   current time for cbAssertionStart, for variable-latency/cyclic and
   legacy/multiclock checkers, and for a plain-sequence failure --
   there an attempt may die at its FIRST step, so the failing tick IS
   its start and no launch is recovered.

   detail: for the step reasons it points at the step info below, whose
   matched-expression list and state pair are zeroed (a step report
   covers every attempt that stepped that tick, so no single state
   transition applies). For all other reasons failExpr is 0 -- there is
   no SVA sub-expression handle model. */
typedef struct t_vpi_assertion_step_info {
      PLI_INT32 matched_expression_count;
      vpiHandle *matched_exprs;
      PLI_INT32 stateFrom;
      PLI_INT32 stateTo;
} s_vpi_assertion_step_info, *p_vpi_assertion_step_info;

typedef struct t_vpi_attempt_info {
      union {
            vpiHandle failExpr;
            p_vpi_assertion_step_info step;
      } detail;
      s_vpi_time attemptStartTime;
} s_vpi_attempt_info, *p_vpi_attempt_info;

/********* generic object properties ***********/
#define vpiNullConst         11
#define vpiIsRandomized     608
#define vpiRandType         610
# define vpiNotRand            1
# define vpiRand               2
# define vpiRandC              3
#define vpiConstantVariable 612
#define vpiProtectedVis       2
#define vpiLocalVis           3
#define vpiAllocScheme      658
# define vpiAutomaticScheme   1
# define vpiDynamicScheme     2
# define vpiOtherScheme       3

/********* task/function properties **********/
#define vpiOtherFunc          6

/* Icarus-specific function type to use string as the return type */
#define vpiStringFunc       10
#define vpiSysFuncString    vpiSysFuncString

EXTERN_C_END

#endif /* SV_VPI_USER_H */
