/*
 * Copyright (c) 2008-2026 Stephen Williams (steve@icarus.com)
 * Copyright (c) 2023 Leo Moser (leo.moser@pm.me)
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

# include  "version_base.h"
# include  "vpi_priv.h"
# include  "vthread.h"
# include  "compile.h"
# include  "vvp_island.h"
# include  "schedule.h"
# include  "logic.h"
# include  "part.h"
# include  "concat.h"
# include  "resolv.h"
# include  "udp.h"
#ifdef CHECK_WITH_VALGRIND
# include  "vvp_cleanup.h"
#endif
# include  <vector>
# include  <algorithm>
# include  <cstdio>
# include  <cstdarg>
# include  <cstring>
# include  <cassert>
# include  <cstdlib>
# include  <cmath>
# include  <iostream>
# include  <climits>
# include  <memory>
# include  <unordered_map>

#ifndef vpiCoverageMerge
# define vpiCoverageMerge 754
#endif

/* Annex K names not yet exposed by vpi_user.h. */
#define VPI_SCHED_EVENT_TYPE 53
#define VPI_SCHEDULED_PROPERTY 46
#define VPI_CANCEL_EVENT 7

using namespace std;

/* Public VPI entry points unwrap an activation-bound proxy before doing
   their type-specific dynamic_casts, keeping the bound context active for
   the duration of the call. */
struct vpip_frame_call_ {
      vpiHandle target;
      vpi_frame_binding*binding;
      vthread_frame_ctx_save save;
      bool bound;
      bool entered;
      explicit vpip_frame_call_(vpiHandle ref);
      ~vpip_frame_call_();
      bool invalid() const { return bound && !entered; }
      vpiHandle wrap(vpiHandle res) const;
};

/* Packed and queue slice bounds can be arbitrary-width signed or unsigned
 * integral expressions. Convert exactly when the value fits in int64_t and
 * saturate only values outside that range. Exact negative values matter for
 * indexed slices: q[-100 +: 102] and q[-1 +: 102] have different upper
 * bounds before 7.10.1 clamping. */
bool vpip_vec4_to_int64_saturated(const vvp_vector4_t&vec, bool is_signed,
                                    int64_t&value)
{
      unsigned long word;
      if (vec.size() <= 64 && vec.small_2state_word(word)) {
	    uint64_t bits = word;
	    unsigned wid = vec.size();
	    if (is_signed && wid && ((bits >> (wid-1)) & 1)) {
		    // Sign extend. A 64-bit INT64_MIN is exact here too.
		  if (wid < 64)
			bits |= ~uint64_t(0) << wid;
		  value = static_cast<int64_t>(bits);
	    } else if (bits >> 63) {
		  value = LLONG_MAX;
	    } else {
		  value = static_cast<int64_t>(bits);
	    }
	    return true;
      }

      uint64_t bits = 0;
      bool overflow = false;
      const unsigned size = vec.size();
      const unsigned words = (size - 1) / vec.BITS_PER_WORD + 1;
      const unsigned sign_index = (size - 1) / vec.BITS_PER_WORD;
      const unsigned sign_offset = (size - 1) % vec.BITS_PER_WORD;
      unsigned long sign_word = size > vec.BITS_PER_WORD
	    ? vec.abits_ptr_[sign_index] : vec.abits_val_;
      bool negative = is_signed && ((sign_word >> sign_offset) & 1);

      for (unsigned idx = 0; idx < words; idx += 1) {
	    unsigned base = idx * vec.BITS_PER_WORD;
	    unsigned count = size - base;
	    if (count > vec.BITS_PER_WORD)
		  count = vec.BITS_PER_WORD;
	    unsigned long mask = count == vec.BITS_PER_WORD
		  ? ~0UL : (1UL << count) - 1UL;
	    unsigned long abits = size > vec.BITS_PER_WORD
		  ? vec.abits_ptr_[idx] : vec.abits_val_;
	    unsigned long bbits = size > vec.BITS_PER_WORD
		  ? vec.bbits_ptr_[idx] : vec.bbits_val_;
	    unsigned long word = abits & mask;
	    if (bbits & mask)
		  return false;

	    if (base < 64) {
		  unsigned copy = count < 64 - base ? count : 64 - base;
		  unsigned long low_mask = copy == vec.BITS_PER_WORD
			? ~0UL : (1UL << copy) - 1UL;
		  bits |= uint64_t(word & low_mask) << base;
	    }

	    unsigned high = base < 63 ? 63 - base : 0;
	    if (high < count) {
		  unsigned long high_mask = mask & (~0UL << high);
		  if ((word & high_mask) != (negative ? high_mask : 0))
			  overflow = true;
	    }
      }

      if (overflow)
	    value = negative ? LLONG_MIN : LLONG_MAX;
      else {
	    if (negative && size < 64)
		  bits |= ~uint64_t(0) << size;
	    value = static_cast<int64_t>(bits);
      }
      return true;
}

vpi_mode_t vpi_mode_flag = VPI_MODE_NONE;
FILE*vpi_trace = 0;

static s_vpi_vlog_info  vpi_vlog_info;
static s_vpi_error_info vpip_last_error = { 0, 0, 0, 0, 0, 0, 0 };

const char* direction_as_string(int dir)
{
      switch (dir) {
	  case vpiInput:
	    return "input";
	  case vpiOutput:
	    return "output";
	  case vpiInout:
	    return "inout";
	  case vpiMixedIO:
	    return "mixed io";
	  case vpiNoDirection:
	    return "no direction";
	  default:
	    return "INVALID-DIRECTION";
      }
}

__vpiHandle::~__vpiHandle()
{ }

int __vpiHandle::vpi_get(int)
{ return vpiUndefined; }

int64_t __vpiHandle::vpi_get64(int code)
{ return (code == _vpiNexusId) ? 0 : vpiUndefined; }

char* __vpiHandle::vpi_get_str(int)
{ return 0; }

void __vpiHandle::vpi_get_value(p_vpi_value val)
{
      /* Handles that do not override this method provide no strength
	 data; suppress the request so callers such as $display warn
	 instead of reading an uninitialized value. */
      if (val->format == vpiStrengthVal
	  || interconnect_vpi_type() == vpiInterconnectArray)
	    val->format = vpiSuppressVal;
}

vpiHandle __vpiHandle::vpi_put_value(p_vpi_value, int)
{ return 0; }

vpiHandle __vpiHandle::vpi_handle(int)
{ return 0; }

vpiHandle __vpiHandle::vpi_iterate(int)
{ return 0; }

vpiHandle __vpiHandle::vpi_index(int)
{ return 0; }

void __vpiHandle::vpi_get_delays(p_vpi_delay)
{ }

void __vpiHandle::vpi_put_delays(p_vpi_delay)
{ }

__vpiBaseVar::__vpiBaseVar(__vpiScope*scope, const char*name, vvp_net_t*net,
                           bool automatic_storage)
: scope_(scope), name_(name), net_(net),
  automatic_storage_(automatic_storage)
{
}

char* __vpiBaseVar::vpi_get_str(int code)
{
      return generic_get_str(code, scope_, name_, NULL);
}

vpiHandle __vpiBaseVar::vpi_handle(int code)
{
      switch (code) {
	  case vpiScope:
	    return scope_;
	  default:
	    return 0;
      }
}

#ifdef CHECK_WITH_VALGRIND
__vpiBaseVar::~__vpiBaseVar()
{
      vvp_net_delete(net_);
}
#endif

/*
 * The default behavior for the vpi_free_object to an object is to
 * suppress the actual operation. This is because handles are
 * generally allocated semi-permanently within vvp context. Dynamic
 * objects will override the free_object_fun method to return an
 * appropriately effective function.
 */
static int suppress_free(vpiHandle)
{ return 1; }
__vpiHandle::free_object_fun_t __vpiHandle::free_object_fun(void)
{ return &suppress_free; }

/*
 * The vpip_string function creates a constant string from the pass
 * input. This constant string is permanently allocated from an
 * efficient string buffer store.
 */
struct vpip_string_chunk {
      struct vpip_string_chunk*next;
      char data[64*1024 - sizeof (struct vpip_string_chunk*)];
};

unsigned vpip_size(__vpiSignal *sig)
{
      return abs(sig->msb.get_value() - sig->lsb.get_value()) + 1;
}

__vpiScope* vpip_scope(__vpiSignal*sig)
{
      if (sig->is_netarray)
	    return static_cast<__vpiScope*>(vpi_handle(vpiScope,
	                                               sig->within.parent));
      else
	    return sig->within.scope;
}

__vpiScope* vpip_scope(__vpiRealVar*sig)
{
      if (sig->is_netarray)
	    return static_cast<__vpiScope*>(vpi_handle(vpiScope,
	                                               sig->within.parent));
      else
	    return sig->within.scope;
}

vpiHandle vpip_module(__vpiScope*scope)
{
      while(scope && scope->get_type_code() != vpiModule) {
	    scope = scope->scope;
      }
      assert(scope);
      return scope;
}

const char *vpip_string(const char*str)
{
      static vpip_string_chunk first_chunk = {0, {0}};
      static vpip_string_chunk*chunk_list = &first_chunk;
      static unsigned chunk_fill = 0;

      unsigned len = strlen(str);
      assert( (len+1) <= sizeof chunk_list->data );

      if ( (len+1) > (sizeof chunk_list->data - chunk_fill) ) {
	    vpip_string_chunk*tmp = new vpip_string_chunk;
	    tmp->next = chunk_list;
	    chunk_list = tmp;
	    chunk_fill = 0;
      }

      char*res = chunk_list->data + chunk_fill;
      chunk_fill += len + 1;

      strcpy(res, str);
      return res;
}

static unsigned hash_string(const char*text)
{
      unsigned h = 0;

      while (*text) {
	    h = (h << 4) ^ (h >> 28) ^ (unsigned)*text;
	    text += 1;
      }
      return h;
}

const char* vpip_name_string(const char*text)
{
      const unsigned HASH_SIZE = 4096;
      static const char*hash_table[HASH_SIZE] = {0};

      unsigned hash_value = hash_string(text) % HASH_SIZE;

	/* If we easily find the string in the hash table, then return
	   that and be done. */
      if (hash_table[hash_value]
	  && (strcmp(hash_table[hash_value], text) == 0)) {
	    return hash_table[hash_value];
      }

	/* The existing hash entry is not a match. Replace it with the
	   newly allocated value, and return the new pointer as the
	   result to the add. */
      const char*res = vpip_string(text);
      hash_table[hash_value] = res;

      return res;
}

/*
 * vpi_chk_error() reports on the previous VPI routine call (IEEE 1800-2023
 * 38.2). A routine that can fail clears the state on entry; a failure
 * records it here and runs the cbPLIError/cbError callbacks (38.36.3).
 */
void vpip_clear_error(void)
{
      vpip_last_error.state = 0;
      vpip_last_error.level = 0;
}

void vpip_set_error(PLI_INT32 level, const char*message)
{
      static std::string text;
      text = message ? message : "";
      vpip_last_error = {vpiPLI, level, const_cast<char*>(text.c_str()),
                         0, 0, 0, 0};
      vpip_run_error_callbacks(vpip_last_error);
}

extern "C" void vpip_report_runtime_error(char*message, char*file, PLI_INT32 line)
{
      vpip_last_error = {vpiRun, vpiError, message, 0, 0, file, line};
      vpip_run_error_callbacks(vpip_last_error);
      // The severity task owns the message and file strings.
      vpip_clear_error();
}

PLI_INT32 vpi_chk_error(p_vpi_error_info info)
{
      if (vpip_last_error.state == 0)
	    return 0;

      if (info) {
            *info = vpip_last_error;
            info->product = vpi_vlog_info.product;
            info->code = (char *)"";
      }

      return vpip_last_error.level;
}

PLI_INT32 vpi_compare_objects(vpiHandle obj1, vpiHandle obj2)
{
      assert(obj1);
      assert(obj2);

	// Does this actually work for all cases?
      if (obj1 != obj2) return 0;
      else return 1;
}

/*
 * Copy the internal information to the data structure. Do not free or
 * change the tfname/user_data since they are a pointer to the real
 * string/data values. We also support passing a task or function handle
 * instead of just a handle to a vpiUserSystf.
 */
void vpi_get_systf_info(vpiHandle ref, p_vpi_systf_data data)
{
      struct __vpiUserSystf* rfp = dynamic_cast<__vpiUserSystf*>(ref);
      if (rfp == 0) {
	    struct __vpiSysTaskCall*call = dynamic_cast<__vpiSysTaskCall*>(ref);
	    assert(call);
	    rfp = call->defn;
      }

	/* Assert that vpiUserDefn is true! */
      assert(rfp->is_user_defn);

      data->type = rfp->info.type;
      data->sysfunctype = rfp->info.sysfunctype;
      data->tfname = rfp->info.tfname;
      data->calltf = rfp->info.calltf;
      data->compiletf = rfp->info.compiletf;
      data->sizetf = rfp->info.sizetf;
      data->user_data = rfp->info.user_data;
}

/*
 * When a task is called, this value is set so that vpi_handle can
 * fathom the vpi_handle(vpiSysTfCall,0) function.
 */
struct __vpiSysTaskCall*vpip_cur_task = 0;
static vpiHandle active_timeformat = 0;

extern "C" void vpip_set_active_timeformat(vpiHandle call)
{
      active_timeformat = call;
}

PLI_INT32 vpi_free_object(vpiHandle ref)
{
      int rtn;

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_free_object(%p)", ref);
	    fflush(vpi_trace);
      }

	// IEEE 1800-2023 38.38: vpi_release_handle() returns 0 on failure.
	// A NULL handle is a failed call, not a reason to abort.
      if (!ref) {
	    vpip_set_error(vpiError, "vpi_free_object: null handle");
	    if (vpi_trace)
		  fprintf(vpi_trace, " --> 0\n");
	    return 0;
      }
      __vpiHandle::free_object_fun_t fun = ref->free_object_fun();
      rtn = fun (ref);

      if (vpi_trace)
	    fprintf(vpi_trace, " --> %d\n", rtn);

      return rtn;
}

PLI_INT32 vpi_release_handle(vpiHandle ref)
{
	// Since SystemVerilog vpi_free_object() has been
	// renamed vpi_release_handle(), and thus
	// vpi_free_object() has been deprecated.
      return vpi_free_object(ref);
}

static int vpip_get_global(int property)
{
      switch (property) {

	  case vpiTimeUnit:
	  case vpiTimePrecision:
	    return vpip_get_time_precision();

	  default: {
	    char message[80];
	    snprintf(message, sizeof message, "vpi error: bad global property: %d", property);
	    vpip_set_error(vpiError, message);
	    return vpiUndefined;
          }
      }
}

static const char* vpi_property_str(PLI_INT32 code)
{
      static char buf[32];
      switch (code) {
	  case vpiConstType:
	    return "vpiConstType";
	  case vpiDelayType:
	    return "vpiDelayType";
	  case vpiName:
	    return "vpiName";
	  case vpiFullName:
	    return "vpiFullName";
	  case vpiTimeUnit:
	    return "vpiTimeUnit";
	  case vpiTimePrecision:
	    return "vpiTimePrecision";
          case vpiSize:
	    return "vpiSize";
	  case vpiElement:
	    return "vpiElement";
          case _vpiNexusId:
	    return "_vpiNexusId";
	  default:
	    snprintf(buf, sizeof(buf), "%d", (int)code);
      }
      return buf;
}

const char* vpi_type_as_string(PLI_INT32 code)
{
      static char buf[32];
      switch (code) {
	  case VPI_IODECL_TYPE: return "vpiIODecl";
	  case vpiAlways: return "vpiAlways";
	  case vpiInitial: return "vpiInitial";
	  case vpiFinal: return "vpiFinal";
	  case vpiProcess: return "vpiProcess";
	  case vpiSequenceDecl: return "vpiSequenceDecl";
	  case VPI_REF_OBJ_TYPE: return "vpiRefObj";
	  case vpiBegin: return "vpiBegin";
	  case vpiAssignment: return "vpiAssignment";
	  case vpiContAssign: return "vpiContAssign";
          case vpiAliasStmt: return "vpiAliasStmt";
	  case vpiParamAssign: return "vpiParamAssign";
	  case vpiAttribute: return "vpiAttribute";
	  case vpiDeassign: return "vpiDeassign";
	  case vpiDoWhile: return "vpiDoWhile";
	  case vpiEventStmt: return "vpiEventStmt";
	  case vpiFork: return "vpiFork";
	  case vpiForce: return "vpiForce";
	  case vpiIfElse: return "vpiIfElse";
	  case vpiForInitStmt: return "vpiForInitStmt";
	  case vpiForIncStmt: return "vpiForIncStmt";
	  case vpiNullStmt: return "vpiNullStmt";
	  case vpiExpectStmt: return "vpiExpectStmt";
	  case vpiPropertySpec: return "vpiPropertySpec";
	  case vpiOrderedWait: return "vpiOrderedWait";
	  case vpiWaitFork: return "vpiWaitFork";
	  case vpiDisableFork: return "vpiDisableFork";
	  case vpiBreak: return "vpiBreak";
	  case vpiContinue: return "vpiContinue";
	  case vpiReturnStmt: return "vpiReturnStmt";
	  case vpiRelease: return "vpiRelease";
	  case vpiAssignStmt: return "vpiAssignStmt";
	  case vpiCase: return "vpiCase";
	  case vpiDelayControl: return "vpiDelayControl";
	  case vpiDisable: return "vpiDisable";
	  case vpiEventControl: return "vpiEventControl";
	  case vpiForever: return "vpiForever";
	  case vpiIf: return "vpiIf";
	  case vpiRepeat: return "vpiRepeat";
	  case vpiRepeatControl: return "vpiRepeatControl";
	  case vpiTaskCall: return "vpiTaskCall";
	  case vpiWait: return "vpiWait";
	  case vpiWhile: return "vpiWhile";
	  case vpiFor:
	    return "vpiFor";
	  case vpiArrayType:
	    return "vpiArrayType";
	  case vpiBitVar:
	    return "vpiBitVar";
	  case vpiEnumVar:
	    return "vpiEnumVar";
	  case vpiStructVar:
	    return "vpiStructVar";
	  case vpiUnionVar:
	    return "vpiUnionVar";
	  case vpiStructNet:
	    return "vpiStructNet";
	  case vpiUnionNet:
	    return "vpiUnionNet";
	  case vpiPackedArrayVar:
	    return "vpiPackedArrayVar";
	  case vpiByteVar:
	    return "vpiByteVar";
	  case vpiShortRealVar:
	    return "vpiShortRealVar";
	  case vpiChandleVar:
	    return "vpiChandleVar";
	  case vpiClassVar:
	    return "vpiClassVar";
	  case vpiConstraint:
	    return "vpiConstraint";
	  case vpiVirtualInterfaceVar:
	    return "vpiVirtualInterfaceVar";
	  case vpiConstant:
	    return "vpiConstant";
	  case vpiDelayDevice:
	    return "vpiDelayDevice";
	  case vpiDelayTerm:
	    return "vpiDelayTerm";
	  case vpiEnumTypespec:
	    return "vpiEnumTypespec";
	  case vpiBitTypespec:
	    return "vpiBitTypespec";
	  case vpiLogicTypespec:
	    return "vpiLogicTypespec";
	  case vpiFunction:
	    return "vpiFunction";
	  case vpiFrame:
	    return "vpiFrame";
	  case vpiForeachStmt:
	    return "vpiForeachStmt";
	  case vpiGenScope:
	    return "vpiGenScope";
	  case vpiIntVar:
	    return "vpiIntVar";
	  case vpiIntegerVar:
	    return "vpiIntegerVar";
	  case vpiImmediateAssert:
	    return "vpiImmediateAssert";
	  case vpiImmediateAssume:
	    return "vpiImmediateAssume";
	  case vpiImmediateCover:
	    return "vpiImmediateCover";
	  case vpiIterator:
	    return "vpiIterator";
	  case vpiLongIntVar:
	    return "vpiLongIntVar";
	  case vpiMemory:
	    return "vpiMemory";
	  case vpiMemoryWord:
	    return "vpiMemoryWord";
	  case vpiModule:
	    return "vpiModule";
	  case vpiNamedBegin:
	    return "vpiNamedBegin";
	  case vpiNamedEvent:
	    return "vpiNamedEvent";
	  case vpiNamedEventArray:
	    return "vpiNamedEventArray";
	  case vpiNamedFork:
	    return "vpiNamedFork";
	  case vpiPackage:
	    return "vpiPackage";
	  case vpiPathTerm:
	    return "vpiPathTerm";
	  case vpiPort:
	    return "vpiPort";
	  case vpiNet:
	    return "vpiNet";
	  case vpiInterconnectNet:
	    return "vpiInterconnectNet";
	  case vpiInterconnectArray:
	    return "vpiInterconnectArray";
	  case vpiNettypeDecl:
	    return "vpiNettypeDecl";
	  case vpiNetArray:
	    return "vpiNetArray";
	  case vpiNetBit:
	    return "vpiNetBit";
	  case vpiPrimTerm:
	    return "vpiPrimTerm";
	  case vpiPrimitive:
	    return "vpiPrimitive";
	  case vpiParameter:
	    return "vpiParameter";
	  case vpiTypeParameter:
	    return "vpiTypeParameter";
	  case vpiBitSelect:
	    return "vpiBitSelect";
	  case vpiPartSelect:
	    return "vpiPartSelect";
	  case vpiIndexedPartSelect:
	    return "vpiIndexedPartSelect";
	  case vpiRealVar:
	    return "vpiRealVar";
	  case vpiReg:
	    return "vpiReg";
	  case vpiRegArray:
	    return "vpiRegArray";
	  case vpiRegBit:
	    return "vpiRegBit";
	  case vpiShortIntVar:
	    return "vpiShortIntVar";
	  case vpiStringVar:
	    return "vpiStringVar";
	  case vpiSysFuncCall:
	    return "vpiSysFuncCall";
	  case vpiSysTaskCall:
	    return "vpiSysTaskCall";
	  case vpiTask:
	    return "vpiTask";
	  case vpiTimeVar:
	    return "vpiTimeVar";
	  case vpiVarSelect:
	    return "vpiVarSelect";
	  case vpiUserSystf:
	    return "vpiUserSystf";
	  default:
	    snprintf(buf, sizeof(buf), "%d", (int)code);
      }
      return buf;
}

namespace {

int internal_object_type_(vpiHandle ref, int property = vpiType)
{
      if (property == vpiType)
	    if (int interconnect_type = ref->interconnect_vpi_type())
		  return interconnect_type;

      // Numeric and string type lookups must report the same public object type.
      int type = ref->get_vpi_type_code();
      if (type == vpiAssertion) {
	    int assertion_type = ref->vpi_get(vpiType);
	    if (assertion_type != vpiUndefined) return assertion_type;
      }
      if (type == vpiMemory && is_net_array(ref)) return vpiNetArray;
      return type;
}

int compat_type_(int mode, vpiHandle ref, int type);

}

PLI_INT32 vpi_get(int property, vpiHandle ref)
{
      vpip_clear_error();
	/* We don't care what the ref is there is only one delay selection. */
      if (property == _vpiDelaySelection) return vpip_delay_selection;

      if (ref == 0)
	    return vpip_get_global(property);

	  // No objects are currently represented as protected by the simulator.
	  // vpiIsProtected is defined for every object, so return FALSE before
	  // dispatching to type-specific property handlers.
	  if (property == 74) return 0; // vpiIsProtected (not yet named in vpi_user.h)

      vpip_frame_call_ frame_call(ref);
      if (frame_call.invalid()) return vpiUndefined;
      ref = frame_call.target;

      if (property == vpiType || property == _vpiInternalType) {
	    int type = internal_object_type_(ref, property);
	    if (property == vpiType)
		  type = compat_type_(VPIP_COMPAT_1800v2012, ref, type);
	    if (vpi_trace) {
		  fprintf(vpi_trace, "vpi_get(%s, %p) --> %s\n",
			  property == vpiType ? "vpiType" : "_vpiInternalType",
			  ref, vpi_type_as_string(type));
	    }
	    return type;
      }

      int res = ref->vpi_get(property);

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_get(%s, %p) --> %d\n",
		    vpi_property_str(property), ref, res);
      }

      return res;
}

PLI_INT64 vpi_get64(int property, vpiHandle ref)
{
	  if (ref == 0)
		return vpiUndefined;
	  if (property != _vpiNexusId && property != vpiObjId) {
		if (vpi_trace)
		      fprintf(vpi_trace, "vpi_get64(%s, %p) is not currently supported.\n",
			      vpi_property_str(property), ref);
		return vpiUndefined;
	  }

      vpip_frame_call_ frame_call(ref);
      if (frame_call.invalid()) return vpiUndefined;
      ref = frame_call.target;

	  int64_t res = ref->vpi_get64(property);

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_get64(%s, %p) --> %" PRId64 "\n",
		    vpi_property_str(property), ref, res);
      }

      return res;
}

char* vpi_get_str(PLI_INT32 property, vpiHandle ref)
{
	/* We don't care what the ref is there is only one delay selection. */
      if (property == _vpiDelaySelection) {
	    switch (vpip_delay_selection) {
		case _vpiDelaySelMinimum:
		  return simple_set_rbuf_str("MINIMUM");
		case _vpiDelaySelTypical:
		  return simple_set_rbuf_str("TYPICAL");
		case _vpiDelaySelMaximum:
		  return simple_set_rbuf_str("MAXIMUM");
		default:
		  assert(0);
	    }
      }

      if (ref == 0) {
	    fprintf(stderr, "vpi error: vpi_get_str(%s, 0) called "
		    "with null vpiHandle.\n", vpi_property_str(property));
	    return 0;
      }

      vpip_frame_call_ frame_call(ref);
      if (frame_call.invalid()) return 0;
      ref = frame_call.target;

      if (property == vpiType || property == _vpiInternalType) {
	    int type = internal_object_type_(ref, property);
	    if (property == vpiType)
		  type = compat_type_(VPIP_COMPAT_1800v2012, ref, type);
	    if (vpi_trace) {
		  fprintf(vpi_trace, "vpi_get_str(%s, %p) --> %s\n",
			  property == vpiType ? "vpiType" : "_vpiInternalType",
			  ref, vpi_type_as_string(type));
	    }
	    return const_cast<char*>(vpi_type_as_string(type));
      }

      char*res = ref->vpi_get_str(property);
      if (!res && property == 54 /* vpiDecompile */)
	    res = vpip_decompile_str(ref);

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_get_str(%s, %p) --> %s\n",
		    vpi_property_str(property), ref, res? res : "<NULL>");
      }

      return res;
}

__vpiScope*vpip_timescale_scope_from_handle(vpiHandle obj)
{
      if (auto*scope = obj->class_member_declaration_scope()) return scope;

      const struct __vpiSysTaskCall*task;
      struct __vpiSignal*signal;
      struct __vpiRealVar*real;
      const __vpiNamedEvent*event;

      switch (obj->get_type_code()) {
	  case vpiSysTaskCall:
	    task = dynamic_cast<__vpiSysTaskCall*>(obj);
	    return task->scope;

	  case vpiModule:
	  case vpiInterface:
	  case vpiProgram:
	  case vpiPackage:
	  case vpiTask:
	  case vpiFunction:
	  case vpiNamedBegin:
	  case vpiFor:
	  case vpiForeachStmt:
	  case vpiNamedFork:
	  case vpiGenScope:
	  case vpiClassTypespec:
	    // All of these are __vpiScope subclasses; cast and return directly.
	    return dynamic_cast<__vpiScope*>(obj);

	  case vpiNet:
	  case vpiReg:
	  case vpiIntegerVar:
	  case vpiBitVar:
	  case vpiByteVar:
	  case vpiShortIntVar:
	  case vpiIntVar:
	  case vpiLongIntVar:
	    signal = dynamic_cast<__vpiSignal*>(obj);
	    return vpip_scope(signal);

	  case vpiRealVar:
	    real = dynamic_cast<__vpiRealVar*>(obj);
	    return vpip_scope(real);

	  case vpiNamedEvent:
	    event = dynamic_cast<__vpiNamedEvent*>(obj);
	    return event->get_scope();

	  case vpiMemory:
	  case vpiMemoryWord:
	        case vpiBitSelect:
      case vpiPartSelect:
      case vpiIndexedPartSelect:
	    return dynamic_cast<__vpiScope*>(obj->vpi_handle(vpiScope));

	  default:
	    // Non-scope handle (e.g. class instance, port). Return null so
	    // callers fall back to the default time precision/units.
	    return 0;
      }
}

int vpip_time_units_from_handle(vpiHandle obj)
{
      if (obj == 0)
	    return vpip_get_time_precision();

      const __vpiScope*scope = vpip_timescale_scope_from_handle(obj);
      if (scope == 0)
	    return vpip_get_time_precision();

      return scope->time_units;
}

int vpip_time_precision_from_handle(vpiHandle obj)
{
      if (obj == 0)
	    return vpip_get_time_precision();

      const __vpiScope*scope = vpip_timescale_scope_from_handle(obj);
      if (scope == 0)
	    return vpip_get_time_precision();

      return scope->time_precision;
}

double vpip_scaled_time_from_handle(vvp_time64_t time, vpiHandle obj)
{
      int scale = vpip_get_time_precision() -
	          vpip_time_units_from_handle(obj);
      if (scale >= 0)
	    return (double)time * pow(10.0, scale);
      else
	    return (double)time / pow(10.0, -scale);
}

class __vpiTimeQueue : public __vpiHandle {
    public:
      explicit __vpiTimeQueue(vvp_time64_t time) : time_(time) { }
      int get_type_code(void) const override { return vpiTimeQueue; }
      vvp_time64_t time(void) const { return time_; }
    private:
      vvp_time64_t time_;
};

class __vpiTimeQueueIterator : public __vpiIterator {
    public:
      explicit __vpiTimeQueueIterator(const vector<vvp_time64_t>& times)
      {
            for (vector<vvp_time64_t>::const_iterator time = times.begin();
                 time != times.end(); ++time)
                  items.push_back(new __vpiTimeQueue(*time));
            args = items.empty() ? 0 : &items[0];
            nargs = items.size();
            next = 0;
            free_args_flag = false;
      }
      ~__vpiTimeQueueIterator() override
      {
            for (vector<vpiHandle>::iterator item = items.begin();
                 item != items.end(); ++item)
                  delete *item;
      }
      free_object_fun_t free_object_fun(void) override;
      vector<vpiHandle> items;
};

static int iterator_free_time_queue(vpiHandle ref)
{
      delete dynamic_cast<__vpiTimeQueueIterator*>(ref);
      return 1;
}

__vpiHandle::free_object_fun_t __vpiTimeQueueIterator::free_object_fun(void)
{ return &iterator_free_time_queue; }

void vpi_get_time(vpiHandle obj, s_vpi_time*vp)
{
      vvp_time64_t time;

      assert(vp);

      if (__vpiTimeQueue* queue = dynamic_cast<__vpiTimeQueue*>(obj))
            time = queue->time();
      else
            time = schedule_simtime();

      switch (vp->type) {
          case vpiSimTime:
	    vp->high = (time >> 32) & 0xffffffff;
	    vp->low = time & 0xffffffff;
	    break;

          case vpiScaledRealTime:
	    vp->real = vpip_scaled_time_from_handle(time, obj);
	    break;

          default: {
	      /* 38.13: only vpiScaledRealTime and vpiSimTime request a
		 time. Any other type is an error; *vp is left unchanged. */
            char message[64];
            snprintf(message, sizeof message,
		     "vpi_get_time: unknown type: %d", (int)vp->type);
            fprintf(stderr, "%s\n", message);
            vpip_set_error(vpiError, message);
	    break;
	  }
      }
}

PLI_INT32 vpi_get_vlog_info(p_vpi_vlog_info vlog_info_p)
{
    if (vlog_info_p != 0) {
	  *vlog_info_p = vpi_vlog_info;
	  return 1;
    } else {
	  return 0;
    }
}

void vpi_set_vlog_info(int argc, char** argv)
{
    static char icarus_product[] = "Icarus Verilog";
    static char icarus_version[] = VERSION;
    vpi_vlog_info.product = icarus_product;
    vpi_vlog_info.version = icarus_version;
    vpi_vlog_info.argc    = argc;
    vpi_vlog_info.argv    = argv;

    static char trace_buf[1024];
    if (const char*path = getenv("VPI_TRACE"))  {
	  if (!strcmp(path,"-"))
		vpi_trace = stdout;
	  else {
		vpi_trace = fopen(path, "w");
		if (!vpi_trace) {
		      perror(path);
		      exit(1);
		}
		setvbuf(vpi_trace, trace_buf, _IOLBF, sizeof(trace_buf));
	  }
    }
}

static void vec4_get_value_string(const vvp_vector4_t&word_val, unsigned width,
				  s_vpi_value*vp)
{
      unsigned nchar = width / 8;
      unsigned tail = width % 8;

      char*rbuf = static_cast<char *>(need_result_buf(nchar + 1, RBUF_VAL));
      char*cp = rbuf;

      if (tail > 0) {
	    char char_val = 0;
	    for (unsigned idx = width-tail; idx < width ;  idx += 1) {
		  vvp_bit4_t val = word_val.value(idx);
		  if (val == BIT4_1)
			char_val |= 1 << idx;
	    }

	    if (char_val != 0)
		  *cp++ = char_val;
	    else if (cp != rbuf)
		  *cp++ = ' ';
      }

      for (unsigned idx = 0 ;  idx < nchar ;  idx += 1) {
	    unsigned bit = (nchar - idx - 1) * 8;
	    char char_val = 0;
	    for (unsigned bdx = 0 ;  bdx < 8 ;  bdx += 1) {
		  vvp_bit4_t val = word_val.value(bit+bdx);
		  if (val == BIT4_1)
			char_val |= 1 << bdx;
	    }
	    // Ignore leading null-bytes and replace other null-bytes with space.
	    // The LRM is not entirely clear on how null bytes should be handled.
	    // This is the implementation chosen for iverilog.
	    if (char_val != 0)
		  *cp++ = char_val;
	    else if (cp != rbuf)
		  *cp++ = ' ';
      }

      *cp = 0;
      vp->value.str = rbuf;
}

/*
 * This is a generic function to convert a vvp_vector4_t value into a
 * vpi_value structure. The format is selected by the format of the
 * value pointer. The width is the real width of the word, in case the
 * word_val width is not accurate.
 */
void vpip_vec4_get_value(const vvp_vector4_t&word_val, unsigned width,
			 bool signed_flag, s_vpi_value*vp)
{
      char *rbuf = 0;

      switch (vp->format) {
	  case vpiStrengthVal:
	    /* A vector value converted here has no strength; suppress the
	       format so callers such as $display warn instead of aborting. */
	    vp->format = vpiSuppressVal;
	    break;

	  default:
	    fprintf(stderr, "sorry: Format %d not implemented for "
	                    "getting vector values.\n", (int)vp->format);
	    assert(0);

	  case vpiSuppressVal:
	    break;

	  case vpiBinStrVal:
	    rbuf = static_cast<char *>(need_result_buf(width+1, RBUF_VAL));
	    for (unsigned idx = 0 ;  idx < width ;  idx += 1) {
		  vvp_bit4_t bit = word_val.value(idx);
		  rbuf[width-idx-1] = vvp_bit4_to_ascii(bit);
	    }
	    rbuf[width] = 0;
	    vp->value.str = rbuf;
	    break;

	  case vpiOctStrVal: {
		unsigned hwid = ((width+2) / 3) + 1;
		rbuf = static_cast<char *>(need_result_buf(hwid, RBUF_VAL));
		vpip_vec4_to_oct_str(word_val, rbuf, hwid);
		vp->value.str = rbuf;
		break;
	  }

	  case vpiDecStrVal: {
		unsigned dwid = width * 30103ULL / 100000 + 3;
		rbuf = static_cast<char *>(need_result_buf(dwid, RBUF_VAL));
		vpip_vec4_to_dec_str(word_val, rbuf, dwid, signed_flag);
		vp->value.str = rbuf;
		break;
	  }

	  case vpiHexStrVal: {
		unsigned  hwid = ((width + 3) / 4) + 1;
		rbuf = static_cast<char *>(need_result_buf(hwid, RBUF_VAL));
		vpip_vec4_to_hex_str(word_val, rbuf, hwid);
		vp->value.str = rbuf;
		break;
	  }

          case vpiScalarVal: {
	        // scalars should be of size 1
	        assert(width == 1);
	        switch(word_val.value(0)) {
		    case BIT4_0:
		      vp->value.scalar = vpi0;
		      break;
	            case BIT4_1:
                      vp->value.scalar = vpi1;
                      break;
	            case BIT4_X:
                      vp->value.scalar = vpiX;
                      break;
	            case BIT4_Z:
                      vp->value.scalar = vpiZ;
                      break;
		}
                break;
          }

	  case vpiIntVal: {
		uint32_t val = 0;
		if (word_val.size())
		      vector4_to_value(word_val, val, signed_flag, false);

		vp->value.integer = val;
		break;
	  }

	  case vpiTimeVal: {
		uint32_t low = 0;
		uint32_t high = 0;
		for (unsigned idx = 0; idx < width && idx < 64; idx += 1) {
		      if (word_val.value(idx) != BIT4_1)
			    continue;
		      if (idx < 32)
			    low |= uint32_t(1) << idx;
		      else
			    high |= uint32_t(1) << (idx - 32);
		}
		vp->value.time->type = vpiSimTime;
		vp->value.time->high = high;
		vp->value.time->low = low;
		break;
	  }

	  case vpiObjTypeVal:
	    // Use the following case to actually set the value!
	    vp->format = vpiVectorVal;
	    // fallthrough
	  case vpiVectorVal: {
		unsigned hwid = (width + 31)/32;

		s_vpi_vecval *op = static_cast<p_vpi_vecval>
		                   (need_result_buf(hwid * sizeof(s_vpi_vecval), RBUF_VAL));
		vp->value.vector = op;

		op->aval = op->bval = 0;
		for (unsigned idx = 0 ;  idx < width ;  idx += 1) {
		      switch (word_val.value(idx)) {
			  case BIT4_0:
			    op->aval &= ~(1 << idx % 32);
			    op->bval &= ~(1 << idx % 32);
			    break;
			  case BIT4_1:
			    op->aval |=  (1 << idx % 32);
			    op->bval &= ~(1 << idx % 32);
			    break;
			  case BIT4_X:
			    op->aval |= (1 << idx % 32);
			    op->bval |= (1 << idx % 32);
			    break;
			  case BIT4_Z:
			    op->aval &= ~(1 << idx % 32);
			    op->bval |=  (1 << idx % 32);
			    break;
		      }
		      if (!((idx+1) % 32) && (idx+1 < width)) {
			    op++;
			    op->aval = op->bval = 0;
		      }
		}
		break;
	  }

	  case vpiStringVal:
		vec4_get_value_string(word_val, width, vp);
		break;

	  case vpiRealVal:
		vector4_to_value(word_val, vp->value.real, signed_flag);
		break;
      }
}

void vpip_vec2_get_value(const vvp_vector2_t&word_val, unsigned width,
			 bool signed_flag, s_vpi_value*vp)
{
      switch (vp->format) {
	  default:
	    fprintf(stderr, "sorry: Format %d not implemented for "
	                    "getting vector2 values.\n", (int)vp->format);
	    assert(0);

	  case vpiSuppressVal:
	    break;

	  case vpiObjTypeVal:
	    vp->format = vpiIntVal;
	    // fallthrough
	  case vpiIntVal:
	    vector2_to_value(word_val, vp->value.integer, signed_flag);
	    break;

	  case vpiVectorVal: {
		unsigned hwid = (width + 31)/32;

		s_vpi_vecval *op = static_cast<p_vpi_vecval>
		                   (need_result_buf(hwid * sizeof(s_vpi_vecval), RBUF_VAL));
		vp->value.vector = op;

		op->aval = op->bval = 0;
		for (unsigned idx = 0 ;  idx < width ;  idx += 1) {
		      if (word_val.value(idx)) {
			    op->aval |=  (1 << idx % 32);
			    op->bval &= ~(1 << idx % 32);
		      } else {
			    op->aval &= ~(1 << idx % 32);
			    op->bval &= ~(1 << idx % 32);
		      }
		      if (!((idx+1) % 32) && (idx+1 < width)) {
			    op++;
			    op->aval = op->bval = 0;
		      }
		}
		break;
	  }
      }

}

/*
 * Convert a real value to the appropriate integer.
 */
static PLI_INT32 get_real_as_int(double real)
{
      double rtn;

	/* We would normally want to return 'bx for a NaN or
	 * +/- infinity, but for an integer the standard says
	 * to convert 'bx to 0, so we just return 0. */
      if (real != real || (real && (real == 0.5*real))) {
	    return 0;
      }

      rtn = std::round(real);

      return (PLI_INT32) rtn;
}

/*
 * This is a generic function to convert a double value into a
 * vpi_value structure. The format is selected by the format of the
 * value pointer.
 */
void vpip_real_get_value(double real, s_vpi_value*vp)
{
      char *rbuf = 0;

      switch (vp->format) {
	  default:
	    fprintf(stderr, "sorry: Format %d not implemented for "
	                    "getting real values.\n", (int)vp->format);
	    assert(0);

	  case vpiSuppressVal:
	    break;

	  case vpiStringVal:
	  case vpiStrengthVal:
	  case vpiVectorVal:
	    /* String, strength and vector formats are not defined for a real
	       value; report them as suppressed so callers such as $display can
	       warn instead of aborting or returning an uninitialized buffer. */
	    vp->format = vpiSuppressVal;
	    vp->value.str = 0;
	    break;

	  case vpiObjTypeVal:
	    // Use the following case to actually set the value!
	    vp->format = vpiRealVal;
	    // fallthrough
	  case vpiRealVal:
	    vp->value.real = real;
	    break;

	  case vpiIntVal:
	    vp->value.integer = get_real_as_int(real);
	    break;

	  case vpiDecStrVal:
	    rbuf = static_cast<char *>(need_result_buf(1025, RBUF_VAL));
	    vpip_vec4_to_dec_str(vvp_vector4_t(1024, real), rbuf, 1025, true);
	    vp->value.str = rbuf;
	    break;

	  case vpiBinStrVal: {
	    uint64_t val = vlg_round_to_u64(real);
	    unsigned len = 0;

	    while (val > 0) {
		  len += 1;
		  val /= 2;
	    }

	    val = vlg_round_to_u64(real);
	    rbuf = static_cast<char *>(need_result_buf(len + 2, RBUF_VAL));
	    for (unsigned idx = 0 ;  idx < len ;  idx += 1) {
		  rbuf[len-idx-1] = (val & 1)? '1' : '0';
		  val /= 2;
	    }
	    rbuf[len] = 0;
	    if (len == 0) {
		  rbuf[0] = '0';
		  rbuf[1] = 0;
	    }
	    vp->value.str = rbuf;
	    break;
	  }

	  case vpiOctStrVal:
	    rbuf = static_cast<char *>(need_result_buf(23, RBUF_VAL));
	    snprintf(rbuf, 23, "%" PRIo64, vlg_round_to_u64(real));
	    vp->value.str = rbuf;
	    break;

	  case vpiHexStrVal:
	    rbuf = static_cast<char *>(need_result_buf(17, RBUF_VAL));
	    snprintf(rbuf, 17, "%" PRIx64, vlg_round_to_u64(real));
	    vp->value.str = rbuf;
	    break;
      }
}

/*
 * IEEE 1800-2023 38.34: vpiStringVal and vpiStrengthVal are illegal
 * formats for putting a value to a real object. Report an illegal put as
 * an error (stderr and vpi_chk_error) so the caller can leave the object
 * unchanged, instead of aborting in real_from_vpi_value().
 */
bool vpip_real_put_format_ok(const s_vpi_value*vp)
{
      switch (vp->format) {
	  case vpiRealVal:
	  case vpiIntVal:
	  case vpiScalarVal:
	  case vpiVectorVal:
	  case vpiBinStrVal:
	  case vpiOctStrVal:
	  case vpiDecStrVal:
	  case vpiHexStrVal:
	    return true;
	  default:
	    break;
      }
      char msg[128];
      snprintf(msg, sizeof msg, "vpi_put_value: format %d cannot be put "
	       "to a real object (IEEE 1800-2023 38.34)", (int)vp->format);
      fprintf(stderr, "VPI error: %s\n", msg);
      vpip_set_error(vpiError, msg);
      return false;
}

double real_from_vpi_value(s_vpi_value*vp)
{
      vvp_vector4_t vec4(1024);
      double result;
      bool is_signed = false;

      switch (vp->format) {
	  default:
	    fprintf(stderr, "sorry: Format %d not implemented for "
	                    "putting real values.\n", (int)vp->format);
	    assert(0);

	  case vpiRealVal:
	    result = vp->value.real;
	    break;

	  case vpiIntVal:
	    result = (double) vp->value.integer;
	    break;

	  case vpiScalarVal:
	  case vpiVectorVal:
	    vec4 = vec4_from_vpi_value(vp, 32);
	    // A VPI vector carries no signedness; convert it as unsigned.
	    vector4_to_value(vec4, result, false);
	    break;

	  case vpiBinStrVal:
	    vpip_bin_str_to_vec4(vec4, vp->value.str);
	    if (vp->value.str[0] == '-') is_signed = true;
	    vector4_to_value(vec4, result, is_signed);
	    break;

	  case vpiOctStrVal:
	    vpip_oct_str_to_vec4(vec4, vp->value.str);
	    if (vp->value.str[0] == '-') is_signed = true;
	    vector4_to_value(vec4, result, is_signed);
	    break;

	  case vpiDecStrVal:
	    vpip_dec_str_to_vec4(vec4, vp->value.str);
	    if (vp->value.str[0] == '-') is_signed = true;
	    vector4_to_value(vec4, result, is_signed);
	    break;

	  case vpiHexStrVal:
	    vpip_hex_str_to_vec4(vec4, vp->value.str);
	    if (vp->value.str[0] == '-') is_signed = true;
	    vector4_to_value(vec4, result, is_signed);
	    break;

      }

      return result;
}

void vpip_string_get_value(const string&val, s_vpi_value*vp)
{
      char *rbuf = 0;

      switch (vp->format) {
	  case vpiSuppressVal:
	    break;

	  case vpiObjTypeVal:
	    // Use the following case to actually set the value!
	    vp->format = vpiStringVal;
	    // fallthrough
	  case vpiStringVal:
	    rbuf = static_cast<char *>(need_result_buf(val.size() + 1, RBUF_VAL));
	    strcpy(rbuf, val.c_str());
	    vp->value.str = rbuf;
	    break;

	  default:
	    /* Non-string formats are not defined for a string value; suppress
	       the format so callers such as $display warn instead of aborting. */
	    vp->format = vpiSuppressVal;
	    vp->value.str = 0;
	    break;
      }
}


void vpi_get_value(vpiHandle expr, s_vpi_value*vp)
{
      vpip_clear_error();
      assert(expr);
      assert(vp);

      vpip_frame_call_ frame_call(expr);
      if (frame_call.invalid()) return;
      expr = frame_call.target;

      if (expr->class_member_declaration_scope()) {
	    vp->format = vpiSuppressVal;
	    vpip_set_error(vpiError, "vpi_get_value: class member declaration has no value");
	    return;
      }

      if (expr->is_unpacked_aggregate_net()) {
	    vp->format = vpiSuppressVal;
	    vpip_set_error(vpiError, "vpi_get_value: unpacked aggregate net has no value");
	    return;
      }

	// Never bother with suppressed values. All the derived
	// classes can ignore this type.
      if (vp->format == vpiSuppressVal)
	    return;

      expr->vpi_get_value(vp);

      if (vpi_trace) switch (vp->format) {
		case vpiStringVal:
		  fprintf(vpi_trace,"vpi_get_value(%p=<%d>) -> string=\"%s\"\n",
			  expr, expr->get_type_code(), vp->value.str);
		  break;

		case vpiBinStrVal:
		  fprintf(vpi_trace, "vpi_get_value(<%d>...) -> binstr=%s\n",
			  expr->get_type_code(), vp->value.str);
		  break;

		case vpiIntVal:
		  fprintf(vpi_trace, "vpi_get_value(<%d>...) -> int=%d\n",
			  expr->get_type_code(), (int)vp->value.integer);
		  break;

		case vpiSuppressVal:
		  fprintf(vpi_trace, "vpi_get_value(<%d>...) -> <suppress>\n",
			  expr->get_type_code());
		  break;

		default:
		  fprintf(vpi_trace, "vpi_get_value(<%d>...) -> <%d>=?\n",
			  expr->get_type_code(), (int)vp->format);
	    }
}

struct vpip_put_value_event : __vpiHandle, vvp_gen_event_s {
      vpiHandle handle;
      s_vpi_value value;
      int flags;
      vvp_time64_t due;
      bool canceled;
      bool scheduled;
      int get_type_code(void) const override { return VPI_SCHED_EVENT_TYPE; }
      int vpi_get(int code) override
      {
	    if (code == VPI_SCHEDULED_PROPERTY) return scheduled;
	    return __vpiHandle::vpi_get(code);
      }
      virtual void run_run() override;
      ~vpip_put_value_event() override;
};

static std::vector<vpip_put_value_event*> vpip_pending_put_values;
static std::vector<vpip_put_value_event*> vpip_returned_put_values;

static void vpip_delete_returned_put_values()
{
      for (std::vector<vpip_put_value_event*>::iterator cur =
           vpip_returned_put_values.begin();
           cur != vpip_returned_put_values.end(); ++cur)
	    delete *cur;
      vpip_returned_put_values.clear();
}

static void vpip_untrack_put_value(vpip_put_value_event* event)
{
      std::vector<vpip_put_value_event*>::iterator found =
            std::find(vpip_pending_put_values.begin(),
                      vpip_pending_put_values.end(), event);
      if (found != vpip_pending_put_values.end())
            vpip_pending_put_values.erase(found);
}

vpip_put_value_event::~vpip_put_value_event()
{
      vpip_untrack_put_value(this);
}

void vpip_put_value_event::run_run()
{
      vpip_untrack_put_value(this);
      scheduled = false;
      if (!canceled)
            handle->vpi_put_value(&value, flags);
      switch (value.format) {
	    /* Free the copied string. */
	  case vpiBinStrVal:
	  case vpiOctStrVal:
	  case vpiDecStrVal:
	  case vpiHexStrVal:
	  case vpiStringVal:
	    free(value.value.str);
	    break;
	    /* Free the copied time structure. */
	  case vpiTimeVal:
	    free(value.value.time);
	    break;
	    /* Free the copied vector structure. */
	  case vpiVectorVal:
	    free(value.value.vector);
	    break;
	    /* Free the copied strength structure. */
	  case vpiStrengthVal:
	    free(value.value.strength);
	    break;
	    /* Everything else is static in the structure. */
	  default:
	    break;
      }
}

/* Make a copy of a pointer to a time structure. */
static t_vpi_time *timedup(const t_vpi_time *val)
{
      t_vpi_time *rtn;
      rtn = static_cast<t_vpi_time *> (malloc(sizeof(t_vpi_time)));
      *rtn = *val;
      return rtn;
}

/* Make a copy of a pointer to a vector value structure. */
static t_vpi_vecval *vectordup(const t_vpi_vecval *val, PLI_INT32 size)
{
      unsigned num_bytes;
      t_vpi_vecval *rtn;
      assert(size > 0);
      num_bytes = ((size + 31)/32)*sizeof(t_vpi_vecval);
      rtn = static_cast<t_vpi_vecval *> (malloc(num_bytes));
      memcpy(rtn, val, num_bytes);
      return rtn;
}

/* Make a copy of a pointer to a strength structure. */
static t_vpi_strengthval *strengthdup(const t_vpi_strengthval *val)
{
      t_vpi_strengthval *rtn;
      rtn = static_cast<t_vpi_strengthval *>
            (malloc(sizeof(t_vpi_strengthval)));
      *rtn = *val;
      return rtn;
}

vpiHandle vpi_put_value(vpiHandle obj, s_vpi_value*vp,
			s_vpi_time*when, PLI_INT32 flags)
{
      vpip_clear_error();
      if (!obj) {
	    vpip_set_error(vpiError, "vpi_put_value: null handle");
	    return 0;
      }

      vpip_frame_call_ frame_call(obj);
      if (frame_call.invalid()) return 0;
      obj = frame_call.target;

      if (obj->interconnect_vpi_type() == vpiInterconnectArray) {
	    vpip_set_error(vpiError, "vpi_put_value: interconnect array has no value");
	    return 0;
      }

      if (obj->is_unpacked_aggregate_net()) {
	    vpip_set_error(vpiError, "vpi_put_value: unpacked aggregate net has no value");
	    return 0;
      }

      if (flags == VPI_CANCEL_EVENT) {
	    vpip_put_value_event* event =
		  dynamic_cast<vpip_put_value_event*>(obj);
	    if (event) {
		  event->canceled = true;
		  event->scheduled = false;
	    }
	    return 0;
      }

      if (obj->class_member_declaration_scope()) {
	    vpip_set_error(vpiError, "vpi_put_value: class member declaration has no value");
	    return 0;
      }

	  const bool return_event = (flags & vpiReturnEvent) != 0;
      flags &= ~vpiReturnEvent;

      if (flags!=vpiNoDelay && flags!=vpiForceFlag && flags!=vpiReleaseFlag) {
	    vvp_time64_t dly;
	    int scale;

	    if (vpi_get(vpiAutomatic, obj)) {
		  fprintf(stderr, "VPI error: cannot put a value with "
				  "a delay on automatically allocated "
				  "variable '%s'.\n",
				  vpi_get_str(vpiName, obj));
		  return 0;
	    }

	    assert(when != 0);

	    switch (when->type) {
		case vpiScaledRealTime:
		  scale = vpip_time_units_from_handle(obj) -
		          vpip_get_time_precision();
		  if (scale >= 0) {
			dly = (vvp_time64_t)(when->real * pow(10.0, scale));
		  } else {
			dly = (vvp_time64_t)(when->real / pow(10.0, -scale));
		  }
		  break;
		case vpiSimTime:
		  dly = vpip_timestruct_to_time(when);
		  break;
		default:
		  dly = 0;
		  break;
	    }

	    if ((dly == 0) && schedule_at_rosync()) {
		  fprintf(stderr, "VPI error: attempted to put a value to "
				  "variable '%s' during a read-only synch "
				  "callback.\n", vpi_get_str(vpiName, obj));
		  return 0;
	    }

	    vpip_put_value_event*put = new vpip_put_value_event;
	    put->handle = obj;
            put->due = schedule_simtime() + dly;
            put->canceled = false;
	    put->scheduled = true;
	    if (dynamic_cast<__vpiNamedEvent*>(obj)) {
		  put->value.format = vpiIntVal;
		  put->value.value.integer = 0;
	    } else {
		  assert(vp);
		  put->value = *vp;
	    }
	      /* Since this is a scheduled put event we must copy any pointer
	       * data to keep it available until the event is actually run. */
	    switch (put->value.format) {
		  /* Copy the string items. */
		case vpiBinStrVal:
		case vpiOctStrVal:
		case vpiDecStrVal:
		case vpiHexStrVal:
		case vpiStringVal:
		  put->value.value.str = strdup(put->value.value.str);
		  break;
		  /* Copy a time pointer item. */
		case vpiTimeVal:
		  put->value.value.time = timedup(put->value.value.time);
		  break;
		  /* Copy a vector pointer item. */
		case vpiVectorVal:
		  put->value.value.vector = vectordup(put->value.value.vector,
		                                      vpi_get(vpiSize, obj));
		  break;
		  /* Copy a strength pointer item. */
		case vpiStrengthVal:
		  put->value.value.strength =
		      strengthdup(put->value.value.strength);
		  break;
		  /* Everything thing else is already in the structure. */
		default:
		  break;
	    }
	    put->flags = flags;
            if (flags == vpiInertialDelay || flags == vpiTransportDelay) {
                  for (std::vector<vpip_put_value_event*>::iterator cur =
                       vpip_pending_put_values.begin();
                       cur != vpip_pending_put_values.end(); ++cur) {
                        vpip_put_value_event* pending = *cur;
                        if (vpi_compare_objects(pending->handle, obj) &&
                            (flags == vpiInertialDelay ||
                             pending->due > put->due))
                        {
                              pending->canceled = true;
                              pending->scheduled = false;
                        }
                  }
            }
            vpip_pending_put_values.push_back(put);
	    if (return_event) {
		  static bool cleanup_registered = false;
		  if (!cleanup_registered) {
			std::atexit(vpip_delete_returned_put_values);
			cleanup_registered = true;
		  }
		  vpip_returned_put_values.push_back(put);
	    }
	    schedule_generic(put, dly, false, true, !return_event);
	    return return_event ? put : 0;
      }

      if (schedule_at_rosync()) {
            fprintf(stderr, "VPI error: attempted to put a value to "
			    "variable '%s' during a read-only synch "
			    "callback.\n", vpi_get_str(vpiName, obj));
            return 0;
      }

      obj->vpi_put_value(vp, flags);

      return 0;
}

static vpiHandle frame_bind_handle_(vpiHandle proto, vpi_frame_binding*binding);
static vpiHandle frame_bind_return_(vpiHandle handle, vpi_frame_binding*binding);

static bool frame_binding_live_(const vpi_frame_binding*binding)
{
      if (!(binding && binding->active && binding->scope
            && binding->context && binding->generation))
            return false;
      if (vthread_context_generation(binding->context) != binding->generation)
            return false;
      return vthread_context_live_matches_scope(binding->context,
                                                binding->scope);
}

class __vpiFrameBoundHandle : public __vpiHandle {
    public:
      __vpiFrameBoundHandle(vpiHandle proto, vpi_frame_binding*binding)
      : proto_(proto), binding_(binding) { }
      int get_type_code(void) const override
      { return proto_ ? proto_->get_type_code() : vpiUndefined; }
      int get_vpi_type_code(void) const override
      { return proto_ ? proto_->get_vpi_type_code() : vpiUndefined; }
      int interconnect_vpi_type(void) const override
      { return proto_ ? proto_->interconnect_vpi_type() : 0; }
      bool is_typedef_typespec(void) const override
      { return proto_ ? proto_->is_typedef_typespec() : false; }
      __vpiScope* class_member_declaration_scope() const override
      { return proto_ ? proto_->class_member_declaration_scope() : nullptr; }
      vvp_net_t*backing_net() override
      { return proto_ ? proto_->backing_net() : 0; }
      int vpi_get(int code) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return vpiUndefined;
	    int res = proto_->vpi_get(code);
	    vthread_pop_frame_context(&save);
	    return res;
      }
      int64_t vpi_get64(int code) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return vpiUndefined;
	    int64_t res = proto_->vpi_get64(code);
	    vthread_pop_frame_context(&save);
	    return res;
      }
      char*vpi_get_str(int code) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return 0;
	    char*res = proto_->vpi_get_str(code);
	    vthread_pop_frame_context(&save);
	    return res;
      }
      void vpi_get_value(p_vpi_value val) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return;
	    proto_->vpi_get_value(val);
	    vthread_pop_frame_context(&save);
      }
      vpiHandle vpi_put_value(p_vpi_value val, int flags) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return 0;
	    vpiHandle res = proto_->vpi_put_value(val, flags);
	    vthread_pop_frame_context(&save);
	    if (res == proto_) return this;
	    return frame_bind_return_(res, binding_);
      }
      vpiHandle vpi_handle(int code) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return 0;
	    vpiHandle res = proto_->vpi_handle(code);
	    vthread_pop_frame_context(&save);
	    return frame_bind_return_(res, binding_);
      }
      vpiHandle vpi_iterate(int code) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return 0;
	    vpiHandle res = proto_->vpi_iterate(code);
	    vthread_pop_frame_context(&save);
	    return frame_bind_return_(res, binding_);
      }
      vpiHandle vpi_index(int idx) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return 0;
	    vpiHandle res = proto_->vpi_index(idx);
	    vthread_pop_frame_context(&save);
	    return frame_bind_return_(res, binding_);
      }
      void vpi_get_delays(p_vpi_delay del) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return;
	    proto_->vpi_get_delays(del);
	    vthread_pop_frame_context(&save);
      }
      void vpi_put_delays(p_vpi_delay del) override
      {
	    vthread_frame_ctx_save save;
	    if (!enter_(save)) return;
	    proto_->vpi_put_delays(del);
	    vthread_pop_frame_context(&save);
      }
      vpiHandle bound_target() const { return proto_; }
      vpi_frame_binding*bound_binding() const { return binding_; }
      bool bind_enter(vthread_frame_ctx_save&save) const { return enter_(save); }
    private:
      bool enter_(vthread_frame_ctx_save&save) const
      {
	    if (!(proto_ && frame_binding_live_(binding_)))
		  return false;
	    vthread_push_frame_context(binding_, &save);
	    return true;
      }
      vpiHandle proto_;
      vpi_frame_binding*binding_;
};

static bool frame_automatic_item_(vpiHandle item)
{
      if (!item || item->vpi_get(vpiAutomatic) != 1)
            return false;
      const char*name = item->vpi_get_str(vpiName);
      if (!name || !*name || name[0] == '$')
            return false;
      switch (item->get_type_code()) {
          case vpiReg:
          case vpiBitVar:
          case vpiByteVar:
          case vpiShortIntVar:
          case vpiIntVar:
          case vpiLongIntVar:
          case vpiIntegerVar:
          case vpiTimeVar:
          case vpiRealVar:
          case vpiStringVar:
          case vpiEnumVar:
          case vpiStructVar:
          case vpiUnionVar:
          case vpiStructNet:
          case vpiUnionNet:
          case vpiClassVar:
          case vpiPackedArrayVar:
          case vpiArrayVar:
          case vpiMemory:
          case vpiNamedEvent:
          case vpiNamedEventArray:
            return true;
          default:
            return false;
      }
}

static vpiHandle frame_bind_handle_(vpiHandle proto, vpi_frame_binding*binding)
{
      if (!(proto && binding && binding->active))
            return 0;
      if (dynamic_cast<__vpiFrameBoundHandle*>(proto))
            return proto;
      std::map<vpiHandle, vpiHandle>::iterator found =
            binding->handles.find(proto);
      if (found != binding->handles.end())
            return found->second;
      vpiHandle bound = new __vpiFrameBoundHandle(proto, binding);
      binding->handles[proto] = bound;
      return bound;
}

static vpiHandle frame_bind_return_(vpiHandle handle, vpi_frame_binding*binding)
{
      if (!handle)
            return 0;
      if (dynamic_cast<__vpiFrameBoundHandle*>(handle))
            return handle;
      if (!(binding && binding->active)) {
            if (__vpiIterator*iter = dynamic_cast<__vpiIterator*>(handle))
                  vpi_free_object(iter);
            return 0;
      }
      if (__vpiIterator*iter = dynamic_cast<__vpiIterator*>(handle)) {
            unsigned remain = iter->nargs > iter->next
                  ? iter->nargs - iter->next : 0;
            if (!remain) {
                  vpi_free_object(iter);
                  return 0;
            }
            vpiHandle*args = static_cast<vpiHandle*>(
                  malloc(remain * sizeof(vpiHandle)));
            for (unsigned idx = 0 ; idx < remain ; idx += 1)
                  args[idx] = frame_bind_handle_(iter->args[iter->next + idx],
                                                binding);
            vpi_free_object(iter);
            vpiHandle bound = vpip_make_iterator(remain, args, true);
            if (__vpiIteratorBase*base =
                  dynamic_cast<__vpiIteratorBase*>(bound))
                  base->frame_binding = binding;
            return bound;
      }
      return frame_bind_handle_(handle, binding);
}

vpip_frame_call_::vpip_frame_call_(vpiHandle ref)
: target(ref), binding(0), bound(false), entered(false)
{
      if (__vpiFrameBoundHandle*proxy =
            dynamic_cast<__vpiFrameBoundHandle*>(ref)) {
            bound = true;
            binding = proxy->bound_binding();
            if (proxy->bind_enter(save)) {
                  target = proxy->bound_target();
                  entered = true;
            } else {
                  target = 0;
            }
      }
}

vpip_frame_call_::~vpip_frame_call_()
{
      if (entered)
            vthread_pop_frame_context(&save);
}

vpiHandle vpip_frame_call_::wrap(vpiHandle res) const
{
      if (!bound)
            return res;
      if (!(entered && target))
            return 0;
      return frame_bind_return_(res, binding);
}

class __vpiFrame : public __vpiHandle {
    public:
      __vpiFrame(__vpiScope*scope, vpiHandle parent)
      : scope_(scope), parent_(parent), stmt_(0), active_(true),
        binding_(new vpi_frame_binding(scope)) { }
      int get_type_code(void) const override { return vpiFrame; }
      int vpi_get(int code) override
      {
	    if (code == vpiActive) return active_ ? 1 : 0;
	    return scope_ ? scope_->vpi_get(code) : vpiUndefined;
      }
      char*vpi_get_str(int code) override
      {
	    return scope_ ? scope_->vpi_get_str(code) : 0;
      }
      vpiHandle vpi_handle(int code) override
      {
	    switch (code) {
		case vpiScope:
		case vpiOrigin: return scope_;
		case vpiParent: return parent_;
		case vpiStmt: return stmt_;
		default: return 0;
	    }
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code == vpiAutomatics) {
		  if (!(scope_ && binding_ && binding_->active))
			return 0;
		  std::vector<vpiHandle> items;
		  for (vpiHandle item : scope_->intern) {
			if (frame_automatic_item_(item))
			      items.push_back(frame_bind_handle_(item, binding_));
		  }
		  if (items.empty())
			return 0;
		  vpiHandle*args = static_cast<vpiHandle*>(
			malloc(items.size() * sizeof(vpiHandle)));
		  for (size_t idx = 0 ; idx < items.size() ; idx += 1)
			args[idx] = items[idx];
		  vpiHandle iter = vpip_make_iterator(
			static_cast<unsigned>(items.size()), args, true);
		  if (__vpiIteratorBase*base =
			dynamic_cast<__vpiIteratorBase*>(iter))
			base->frame_binding = binding_;
		  return iter;
	    }
	    return scope_ ? scope_->vpi_iterate(code) : 0;
      }
      void retire()
      {
            active_ = false;
            if (binding_) {
                  binding_->active = false;
                  binding_->handles.clear();
            }
      }
      void bind_context(vvp_context_t context)
      {
            if (!(binding_ && binding_->active && context))
                  return;
            if (!binding_->context) {
                  binding_->context = context;
                  binding_->generation = vthread_context_generation(context);
            }
      }
      vvp_context_t bound_context() const
      { return binding_ ? binding_->context : 0; }
      void set_statement(vpiHandle stmt) { stmt_ = stmt; }
    private:
      __vpiScope*scope_;
      vpiHandle parent_;
      vpiHandle stmt_;
      bool active_;
      vpi_frame_binding*binding_;
};

vpiHandle vpip_make_frame_handle(__vpiScope*scope, vpiHandle parent)
{
      return new __vpiFrame(scope, parent);
}

void vpip_retire_frame_handle(vpiHandle frame)
{
      if (frame)
	    static_cast<__vpiFrame*>(frame)->retire();
}

void vpip_set_frame_statement(vpiHandle frame, vpiHandle stmt)
{
      if (frame)
	    static_cast<__vpiFrame*>(frame)->set_statement(stmt);
}

void vpip_bind_frame_context(vpiHandle frame, vvp_context_t context)
{
      if (frame)
	    static_cast<__vpiFrame*>(frame)->bind_context(context);
}

vvp_context_t vpip_frame_bound_context(vpiHandle frame)
{
      if (!frame)
            return 0;
      return static_cast<__vpiFrame*>(frame)->bound_context();
}

vpiHandle vpi_handle(PLI_INT32 type, vpiHandle ref)
{
      vpiHandle res = 0;

      if (ref == 0) {
	      // A few types can apply to a nil handle. These are ways
	      // that the current function can get started finding things.
	    switch (type) {
		case vpiFrame:
		  return vthread_get_live_frame();

		case vpiActiveTimeFormat:
		  return active_timeformat;

		case vpiScope:
		    // The IEEE1364-2005 doesn't seem to allow this,
		    // but some users seem to think it's handy, so
		    // return the scope that contains this SysTfCall.
		  assert(vpip_cur_task);
		  res = vpip_cur_task->vpi_handle(vpiScope);
		  break;

		case vpiSysTfCall:
		    // This is how VPI users get a first handle into
		    // the system. This is the handle of the system
		    // task/function call currently being executed.
		  if (vpi_trace) {
			fprintf(vpi_trace, "vpi_handle(vpiSysTfCall, 0) "
				"-> %p (%s)\n", vpip_cur_task,
				vpip_cur_task->defn->info.tfname);
		  }
		  return vpip_cur_task;

		default:
		  fprintf(stderr, "VPI error: vpi_handle(type=%d, ref=0).\n",
			  (int)type);
		  res = 0;
		  break;
	    }

      } else {

	    if (type == vpiSysTfCall) {
		  fprintf(stderr, "VPI error: vpi_handle(vpiSysTfCall, "
			  "ref!=0).\n");
		  return 0;
	    }

	    vpip_frame_call_ frame_call(ref);
	    if (frame_call.invalid()) return 0;
	    res = frame_call.wrap(frame_call.target->vpi_handle(type));
      }


      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_handle(vpiScope, ref=%p) "
		    "-> %p\n", vpip_cur_task, ref);
      }

      return res;
}

class __vpiUdpTableEntry : public __vpiHandle {
    public:
      explicit __vpiUdpTableEntry(const std::string& value) : value_(value) { }
      int get_type_code(void) const override { return vpiTableEntry; }
      int vpi_get(int code) override
      {
	    if (code == vpiSize) return value_.size();
	    return __vpiHandle::vpi_get(code);
      }
      void vpi_get_value(p_vpi_value value) override
      {
	    if (value->format == vpiStringVal || value->format == vpiObjTypeVal) {
		  vpip_string_get_value(value_, value);
		  return;
	    }
	    if (value->format != vpiVectorVal) {
		  __vpiHandle::vpi_get_value(value);
		  return;
	    }
	    unsigned count = (value_.size() + 3) / 4;
	    s_vpi_vecval *vec = static_cast<s_vpi_vecval*>(
		  need_result_buf(count * sizeof(s_vpi_vecval), RBUF_VAL));
	    memset(vec, 0, count * sizeof(s_vpi_vecval));
	    for (unsigned idx = 0; idx < value_.size(); idx += 1) {
		  unsigned slot = idx % 4;
		  unsigned word = idx / 4;
		  unsigned shift = 24 - (slot % 2) * 16;
		  if (slot < 2)
			vec[word].aval |= static_cast<unsigned char>(value_[idx]) << shift;
		  else
			vec[word].bval |= static_cast<unsigned char>(value_[idx]) << shift;
	    }
	    value->value.vector = vec;
      }
    private:
      std::string value_;
};

class __vpiUdpDefn : public __vpiHandle {
    public:
      explicit __vpiUdpDefn(vvp_udp_s *defn) : defn_(defn)
      {
	    for (unsigned idx = 0; idx < defn_->table_size(); idx += 1)
		  entries_.push_back(new __vpiUdpTableEntry(defn_->table_entry(idx)));
      }
      int get_type_code(void) const override { return vpiUdpDefn; }
      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiSize: return defn_->port_count();
		case vpiProtected: return 0;
		case vpiPrimType: return defn_->is_sequential() ? vpiSeqPrim : vpiCombPrim;
		default: return __vpiHandle::vpi_get(code);
	    }
      }
      char *vpi_get_str(int code) override
      {
	    if (code == vpiName || code == vpiFullName || code == vpiDefName)
		  return const_cast<char*>(defn_->name());
	    return __vpiHandle::vpi_get_str(code);
      }
      vpiHandle vpi_iterate(int code) override
      {
	    if (code != vpiTableEntry || entries_.empty()) return 0;
	    return vpip_make_iterator(entries_.size(), &entries_[0], false);
      }
    private:
      vvp_udp_s *defn_;
      std::vector<vpiHandle> entries_;
};

static std::map<vvp_udp_s*, vpiHandle> vpip_udp_definitions;

vpiHandle vpip_get_udp_handle(vvp_udp_s *defn)
{
      std::map<vvp_udp_s*, vpiHandle>::iterator found = vpip_udp_definitions.find(defn);
      if (found != vpip_udp_definitions.end()) return found->second;
      vpiHandle handle = new __vpiUdpDefn(defn);
      vpip_udp_definitions[defn] = handle;
      return handle;
}

static vpiHandle vpip_make_udp_iterator()
{
      unsigned count = udp_defn_count();
      if (count == 0) return 0;

      vpiHandle *items = new vpiHandle[count];
      for (unsigned idx = 0; idx < count; idx += 1) {
	    vvp_udp_s *defn = udp_defn_at(idx);
	    items[idx] = vpip_get_udp_handle(defn);
      }
      return vpip_make_iterator(count, items, true);
}

/*
 * This function asks the object to return an iterator for
 * the specified reference. It is up to the iterate_ method to
 * allocate a properly formed iterator.
 */
static vpiHandle vpi_iterate_global(int type)
{
      switch (type) {
          case vpiTimeQueue: {
                vector<vvp_time64_t> times;
                schedule_get_time_queue(times);
                if (times.empty()) return 0;
                return new __vpiTimeQueueIterator(times);
          }

	  case vpiInstance:
	    // fallthrough
	  case vpiModule:
	    // fallthrough
	  case vpiProgram:
	    // fallthrough
	  case vpiInterface:
	    // fallthrough
	  case vpiPackage:
	    return vpip_make_root_iterator(type);

	  case vpiUdpDefn:
	    return vpip_make_udp_iterator();

	  case vpiClassDefn:
	    return vpip_make_class_defn_iterator();

	  case vpiCovergroup:
	    // M12: all covergroup types in the design.
	    return vpip_make_covergroup_iterator();

	  case vpiAssertion:
	    // M12B: all concurrent assertions in the design.
	    return vpip_make_assertion_iterator();

	  case vpiPropertyInst:
	  case vpiSequenceInst:
	    return vpip_make_assertion_inst_iterator(type);

	  case vpiUserSystf:
	    return vpip_make_systf_iterator();
      }

      return 0;
}

class __vpiDeclAttribute : public __vpiHandle {
    public:
      __vpiDeclAttribute(vpiHandle owner, const char*name, unsigned file_idx,
			 int line, vpiHandle constant, int natural_format,
			 bool defn)
      : owner_(owner), name_(name), file_idx_(file_idx), line_(line),
	constant_(constant), natural_format_(natural_format), defn_(defn) { }

      int get_type_code() const override { return vpiAttribute; }

      int vpi_get(int code) override
      {
	    switch (code) {
		case vpiDefAttribute: return defn_ ? 1 : 0;
		case vpiDefLineNo:
		case vpiLineNo: return line_;
		default: return __vpiHandle::vpi_get(code);
	    }
      }

      char* vpi_get_str(int code) override
      {
	    if (code == vpiName)
		  return simple_set_rbuf_str(name_.c_str());
	    if ((code == vpiDefFile || code == vpiFile) && file_idx_ < file_names.size())
		  return simple_set_rbuf_str(file_names[file_idx_]);
	    return nullptr;
      }

      vpiHandle vpi_handle(int code) override
      {
	    return (code == vpiParent) ? owner_ : nullptr;
      }

      void vpi_get_value(p_vpi_value value) override
      {
	    if (value->format == vpiObjTypeVal)
		  value->format = natural_format_;
	    if (value->format == vpiTimeVal) {
		  if (auto*bits = dynamic_cast<__vpiBinaryConst*>(constant_.get())) {
			value->value.time = static_cast<p_vpi_time>(
			      need_result_buf(sizeof(s_vpi_time), RBUF_VAL));
			vpip_vec4_get_value(bits->bits, bits->bits.size(),
					    bits->signed_flag, value);
			return;
		  }
	    }
	    constant_->vpi_get_value(value);
      }

    private:
      vpiHandle owner_;
      std::string name_;
      unsigned file_idx_;
      int line_;
      std::unique_ptr<__vpiHandle> constant_;
      int natural_format_;
	// 1 for a definition-site attribute, 0 for an instance attribute.
      bool defn_;
};

struct decl_attribute_list {
      std::vector<vpiHandle> items;
      ~decl_attribute_list()
      {
	    for (vpiHandle item : items)
		  delete item;
      }
};

// Attribute handles live with the design. Only annotated owners need storage.
static std::unordered_map<vpiHandle, decl_attribute_list> decl_attributes;

void vpip_register_decl_attribute(vpiHandle owner, const char*name,
				  unsigned file_idx, int line,
				  vpiHandle constant, int natural_format,
				  bool defn)
{
      // Name lookup and port expressions expose this wrapper for ref formals.
      owner = vpip_wrap_refobj(owner);
      decl_attributes[owner].items.push_back(
	    new __vpiDeclAttribute(owner, name, file_idx, line, constant, natural_format,
				   defn));
}

vpiHandle vpi_iterate(PLI_INT32 type, vpiHandle ref)
{
      vpiHandle rtn = 0;

      assert(vpi_mode_flag != VPI_MODE_NONE);
      if (vpi_mode_flag == VPI_MODE_REGISTER) {
	    fprintf(stderr, "vpi error: vpi_iterate called during "
		    "vpi_register_systf. You can't do that!\n");
	    return 0;
      }

      if (ref == 0)
	    rtn = vpi_iterate_global(type);
	  else if (type == vpiUdpDefn)
	    rtn = vpi_iterate_global(type);
	  else if (type == vpiAttribute) {
	    auto it = decl_attributes.find(vpip_wrap_refobj(ref));
	    if (it != decl_attributes.end()) {
		  auto&items = it->second.items;
		  rtn = vpip_make_iterator(items.size(), items.data(), false);
	    }
	  }
      else {
	    vpip_frame_call_ frame_call(ref);
	    if (frame_call.invalid()) return 0;
	    rtn = frame_call.wrap(frame_call.target->vpi_iterate(type));
      }

      if (__vpiIterator*iter = dynamic_cast<__vpiIterator*>(rtn))
	    iter->reference = ref;
      if (__vpiIteratorBase*iter = dynamic_cast<__vpiIteratorBase*>(rtn))
	    iter->iterator_type = type;

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_iterate(%d, %p) ->%s\n",
	    (int)type, ref, rtn ? "" : " (null)");
      }

      return rtn;
}

vpiHandle vpi_handle_by_index(vpiHandle ref, PLI_INT32 idx)
{
	/* 38.19: a selection that is not a legal index select returns a
	   null handle; a null parent selects nothing. */
      if (ref == 0) {
	    vpip_set_error(vpiError, "vpi_handle_by_index: null parent handle");
	    return 0;
      }
      vpip_frame_call_ frame_call(ref);
      if (frame_call.invalid()) return 0;
      return frame_call.wrap(frame_call.target->vpi_index(idx));
}

static vpiHandle clocking_child_by_name_(vpiHandle cb, const char*name);

static vpiHandle find_name(const char *name, vpiHandle handle)
{
      vpiHandle rtn = 0;
      if (!handle) return 0;
      if (vpi_get(vpiType, handle) == vpiClockingBlock) {
	    const char*nm = vpi_get_str(vpiName, handle);
	    if (!nm || !*nm) return 0;
	    return clocking_child_by_name_(handle, name);
      }
      __vpiScope*ref = dynamic_cast<__vpiScope*>(handle);
      if (!ref) return 0;

      /* check module names */
      if (!strcmp(name, vpi_get_str(vpiName, handle)))
	    rtn = handle;

      /* brute force search for the name in all objects in this scope */
      for (unsigned i = 0 ;  i < ref->intern.size() ;  i += 1) {
	      /* The standard says that since a port does not have a full
	       * name it cannot be found by name. Because of this we need
	       * to skip ports here so the correct handle can be located. */
	    if (vpi_get(vpiType, ref->intern[i]) == vpiPort) continue;
	    const char *nm = vpi_get_str(vpiName, ref->intern[i]);
	    if (nm && !strcmp(name, nm)) {
		  rtn = ref->intern[i];
		  break;
	    } else if (ref->intern[i]->get_type_code() == vpiMemory &&
	               ref->intern[i]->interconnect_vpi_type() == 0) {
		  /* We need to iterate on the words */
		  vpiHandle word_i, word_h;
		  word_i = vpi_iterate(vpiMemoryWord, ref->intern[i]);
		  while (word_i && (word_h = vpi_scan(word_i))) {
			nm = vpi_get_str(vpiName, word_h);
			if (nm && !strcmp(name, nm)) {
			      rtn = word_h;
			      vpi_free_object(word_i);
			      break;
			}
		  }
	    }
	    /* found it yet? */
	    if (rtn) break;
      }

      return rtn;
}

static bool parse_index_(const char*&suffix, PLI_INT32&index)
{
      if (*suffix++ != '[') return false;
      char*end = 0;
      long value = strtol(suffix, &end, 10);
      if (end == suffix || *end != ']' || value < INT_MIN ||
          value > INT_MAX) return false;
      index = static_cast<PLI_INT32>(value);
      suffix = end + 1;
      return true;
}

/* Resolve a leaf with index brackets. An ordinary fixed array with more than
   one unpacked dimension takes one checked index per declared dimension,
   with numeric-low origins and rightmost-fastest strides (the layout of
   normalize_variable_unpacked and __vpiArray::interconnect_index). Remaining
   brackets stay packed selections on the resolved word. */
static vpiHandle find_indexed_name_(const string&leaf, vpiHandle scope,
                                    bool&multidim_owner)
{
      multidim_owner = false;
      string base;
      const char*suffix = 0;
      if (!leaf.empty() && leaf[0] == '\\') {
            size_t end = leaf.find(' ');
            if (end == string::npos) return 0;
            base = leaf.substr(1, end - 1);
            suffix = leaf.c_str() + end + 1;
      } else {
            size_t open = leaf.find('[');
            if (open == string::npos) return 0;
            base = leaf.substr(0, open);
            suffix = leaf.c_str() + open;
      }
      if (!suffix || *suffix != '[' || base.empty()) return 0;
      vpiHandle obj = find_name(base.c_str(), scope);
      if (!obj) return 0;

      unsigned inst_rank = obj->vpi_inst_array_rank();
      if (inst_rank > 1) {
            vector<PLI_INT32> indices;
            const char*scan = suffix;
            while (*scan) {
                  PLI_INT32 index;
                  if (!parse_index_(scan, index)) return 0;
                  indices.push_back(index);
            }
            multidim_owner = true;
            if (indices.size() < inst_rank) return 0;
            vpiHandle out = obj->vpi_inst_array_lookup(indices.data(),
                                                       inst_rank);
            for (size_t dim = inst_rank; out && dim < indices.size();
                 dim += 1)
                  out = vpi_handle_by_index(out, indices[dim]);
            return out;
      }

      __vpiArray*array = dynamic_cast<__vpiArray*>(obj);
      const size_t dims = array ? array->unpacked_ranges.size() : 0;
      if (array && !array->interconnect_vpi_type()
          && !array->is_virtual_interface_array() && dims > 1) {
            vector<PLI_INT32> indices;
            const char*scan = suffix;
            while (*scan) {
                  PLI_INT32 index;
                  if (!parse_index_(scan, index)) return 0;
                  indices.push_back(index);
            }

            if (indices.size() < dims) {
		  /* A leading index on the first declared axis is a partial
		     tuple and must not expose a flat word. A leading index
		     outside that axis is the legacy canonical word name used
		     by whole-array port views (#3960), so keep the flat
		     lookup for it. */
                  const __vpiSignal::packed_range_t&first =
                        array->unpacked_ranges[0];
                  const int64_t first_low = std::min(first.left, first.right);
                  const int64_t first_high = std::max(first.left, first.right);
                  if (indices[0] >= first_low && indices[0] <= first_high) {
                        multidim_owner = true;
                        vpiHandle out = obj;
                        for (size_t dim = 0; dim < indices.size(); dim += 1) {
                              out = vpi_handle_by_index(out, indices[dim]);
                              if (!out) return 0;
                        }
                        return out;
                  }
                  /* Keep the legacy flat canonical word lookup for a
                     leading index outside the first declared axis. */
                  int64_t flat = indices[0] - array->first_addr.get_value();
                  if (flat >= 0 && flat < (int64_t)array->get_size()) {
                        vpiHandle out = array->get_iter_index(nullptr,
                                                              (int)flat);
                        for (size_t dim = 1; out && dim < indices.size();
                             dim += 1)
                              out = vpi_handle_by_index(out, indices[dim]);
                        if (out) return out;
                  }
            } else {
                  multidim_owner = true;
                  int64_t offset = 0;
                  for (size_t dim = 0; dim < dims; dim += 1) {
                        const __vpiSignal::packed_range_t&range =
                              array->unpacked_ranges[dim];
                        const int64_t low = std::min(range.left, range.right);
                        const int64_t high = std::max(range.left, range.right);
                        if (indices[dim] < low || indices[dim] > high)
                              return 0;
                        uint64_t stride = 1;
                        for (size_t tail = dim + 1; tail < dims; tail += 1) {
                              const __vpiSignal::packed_range_t&next =
                                    array->unpacked_ranges[tail];
                              const uint64_t width = static_cast<uint64_t>(
                                    std::max(next.left, next.right) -
                                    std::min(next.left, next.right)) + 1;
                              if (stride > UINT64_MAX / width) return 0;
                              stride *= width;
                        }
                        const int64_t slot = indices[dim] - low;
                        if (stride > static_cast<uint64_t>(INT64_MAX) ||
                            slot > INT64_MAX / static_cast<int64_t>(stride))
                              return 0;
                        offset += slot * static_cast<int64_t>(stride);
                        if (offset >= static_cast<int64_t>(array->get_size()))
                              return 0;
                  }
                  if (offset > INT_MAX) return 0;
                  obj = array->get_iter_index(nullptr,
                                              static_cast<int>(offset));
                  if (!obj) return 0;
                  for (size_t dim = dims; dim < indices.size(); dim += 1) {
                        obj = vpi_handle_by_index(obj, indices[dim]);
                        if (!obj) return 0;
                  }
                  return obj;
            }
      }

      while (*suffix) {
            PLI_INT32 index;
            if (!parse_index_(suffix, index)) return 0;
            obj = vpi_handle_by_index(obj, index);
            if (!obj) return 0;
      }
      return obj;
}

// Find the end of the escaped identifier or simple identifier
static char * find_rest(char *name)
{
      char *rest;
      if (*name == '\\') {
	    rest = strchr(name, ' ');
	    if (rest) {
		  *rest++ = 0; // The space is not part of the string
		    // There should be a '.' after the escaped ID if there is
		    // anything more. If it is missing add it to avoid a crash
		  if ((*rest != '.') && (*rest != 0)) {
			*--rest = '.';
			fprintf(stderr, "ERROR: Malformed scope string: \"%s\"", name);
		  }
		  if (*rest == 0) {
			rest = 0;
		  }
	    }
      } else {
	    rest = strchr(name, '.');
      }
      return rest;
}

static vpiHandle find_scope(const char *name, vpiHandle handle, int depth)
{
      vector<char> name_buf (strlen(name)+1);
      strcpy(&name_buf[0], name);
      char*nm_first = &name_buf[0];
      char*nm_rest = find_rest(nm_first);
      if (*nm_first == '\\') ++nm_first;
      if (nm_rest) {
	    *nm_rest++ = 0;
      }

      vpiHandle rtn = 0;
      // Scope handles in the elaborated hierarchy remain valid for the
      // simulation lifetime. Repeated hierarchical VPI lookups (for example,
      // UVM HDL backdoor reads) can therefore reuse successful parent/name
      // resolutions instead of rebuilding and scanning the parent's iterator.
      // Do not cache misses.
      static map<vpiHandle, map<string, vpiHandle> > scope_cache;
      string child_name(nm_first);
      map<vpiHandle, map<string, vpiHandle> >::const_iterator parent_cache =
	    scope_cache.find(handle);
      if (parent_cache != scope_cache.end()) {
	    map<string, vpiHandle>::const_iterator child_cache =
		  parent_cache->second.find(child_name);
	    if (child_cache != parent_cache->second.end()) {
		  if (nm_rest)
			rtn = find_scope(nm_rest, child_cache->second, depth+1);
		  else
			rtn = child_cache->second;
		  return rtn;
	    }
      }

      vpiHandle iter = handle==0
	    ? vpi_iterate(vpiModule, NULL)
	    : vpi_iterate(vpiInternalScope, handle);

      vpiHandle hand;
      while (iter && (hand = vpi_scan(iter))) {
	    const char *nm = vpi_get_str(vpiName, hand);

	    if (strcmp(nm_first,nm)==0) {
		  scope_cache[handle][child_name] = hand;
		  if (nm_rest)
			rtn=find_scope(nm_rest, hand, depth+1);
		  else
			rtn = hand;
	    }

	    /* found it yet ? */
	    if (rtn) {
		  vpi_free_object(iter);
		  break;
	    }
      }

      if (!rtn && handle) {
	    iter = vpi_iterate(vpiClockingBlock, handle);
	    while (iter && (hand = vpi_scan(iter))) {
		  const char*nm = vpi_get_str(vpiName, hand);
		  if (nm && *nm && strcmp(nm_first, nm) == 0) {
			scope_cache[handle][child_name] = hand;
			if (nm_rest)
			      rtn = find_scope(nm_rest, hand, depth+1);
			else
			      rtn = hand;
		  }
		  if (rtn) {
			vpi_free_object(iter);
			break;
		  }
	    }
      }

      return rtn;
}

// Find the end of the first escaped identifier or simple identifier
static char * find_next(char *name)
{
      char *next;
      if (*name == '\\') {
	    next = strchr(name, ' ');
	    if (next) {
		  ++next;
		  /* A packed selection follows the escaped leaf; only a dot
		     continues the hierarchical path. */
		  if (*next != '.') next = 0;
	    }
      } else {
	    next = strchr(name, '.');
      }
      return next;
}

/*
 * M12: dotted-path descent into class objects — resolve "….obj.prop"
 * by finding the class variable then its member. The recursion through
 * vpi_handle_by_name on the prefix walks object chains of any depth
 * (M12-5): each intermediate hop resolves to a class variable or a
 * nested member handle, and vpip_class_member_by_name descends both.
 */
static vpiHandle class_member_descent_(const char*name, vpiHandle scope)
{
      const char*last_dot = strrchr(name, '.');
      if (!last_dot || last_dot == name)
	    return 0;
      std::string prefix(name, last_dot - name);
      vpiHandle base = vpi_handle_by_name(prefix.c_str(), scope);
      if (!base)
	    return 0;
      return vpip_class_member_by_name(base, last_dot + 1);
}

static vpiHandle clocking_child_by_name_(vpiHandle cb, const char*name)
{
      const char*cb_name = vpi_get_str(vpiName, cb);
      if (!cb_name || !*cb_name) return 0;
      vpiHandle iter = vpi_iterate(vpiClockingIODecl, cb);
      vpiHandle item;
      while (iter && (item = vpi_scan(iter))) {
	    const char*ioname = vpi_get_str(vpiName, item);
	    if (ioname && strcmp(ioname, name) == 0)
		  return item;
      }
      iter = vpi_iterate(vpiPropertyDecl, cb);
      while (iter && (item = vpi_scan(iter))) {
	    const char*pname = vpi_get_str(vpiName, item);
	    if (pname && strcmp(pname, name) == 0)
		  return item;
      }
      iter = vpi_iterate(vpiSequenceDecl, cb);
      while (iter && (item = vpi_scan(iter))) {
	    const char*sname = vpi_get_str(vpiName, item);
	    if (sname && strcmp(sname, name) == 0)
		  return item;
      }
      return 0;
}

static vpiHandle clocking_io_descent_(const char*name, vpiHandle scope)
{
      const char*last_dot = strrchr(name, '.');
      if (!last_dot || last_dot == name)
	    return 0;
      std::string prefix(name, last_dot - name);
      vpiHandle base = vpi_handle_by_name(prefix.c_str(), scope);
      if (!base || vpi_get(vpiType, base) != vpiClockingBlock)
	    return 0;
      return clocking_child_by_name_(base, last_dot + 1);
}

static vpiHandle packed_struct_member_descent_(const char*name,
                                               vpiHandle scope)
{
      const char*last_dot = strrchr(name, '.');
      if (!last_dot || last_dot == name) return 0;
      std::string prefix(name, last_dot - name);
      vpiHandle base = vpi_handle_by_name(prefix.c_str(), scope);
      if (!base) return 0;

      const char*leaf = last_dot + 1;
      std::string member_name;
      const char*suffix = nullptr;
      if (*leaf == '\\') {
	    const char*end = strchr(leaf, ' ');
	    if (!end) return 0;
	    member_name.assign(leaf + 1, end - leaf - 1);
	    suffix = end + 1;
      } else {
	    const char*open = strchr(leaf, '[');
	    if (open) {
		  member_name.assign(leaf, open - leaf);
		  suffix = open;
	    } else {
		  member_name = leaf;
	    }
      }
      vpiHandle member = vpip_packed_member_by_name(base,
						     member_name.c_str());
      if (!member) member = vpip_array_word_member_by_name(
		    base, member_name.c_str());
      if (!member) return 0;
      while (suffix && *suffix) {
	    PLI_INT32 index;
	    if (!parse_index_(suffix, index)) return 0;
	    member = vpi_handle_by_index(member, index);
	    if (!member) return 0;
      }
      return member;
}

static vpiHandle unpacked_struct_member_descent_(const char*name,
                                                 vpiHandle scope)
{
      const char*last_dot = strrchr(name, '.');
      if (!last_dot || last_dot == name)
	    return 0;
      std::string prefix(name, last_dot - name);
      vpiHandle base = vpi_handle_by_name(prefix.c_str(), scope);
      if (!base) return 0;

      const char*leaf = last_dot + 1;
      std::string member_name;
      const char*suffix = nullptr;
      if (*leaf == '\\') {
	    const char*end = strchr(leaf, ' ');
	    if (!end) return 0;
	    member_name.assign(leaf + 1, end - leaf - 1);
	    suffix = end + 1;
      } else {
	    const char*open = strchr(leaf, '[');
	    if (open) {
		  member_name.assign(leaf, open - leaf);
		  suffix = open;
	    } else {
		  member_name = leaf;
	    }
      }
      vpiHandle member = vpip_unpacked_struct_member_by_name(
	    base, member_name.c_str());
      if (!member) return 0;
      while (suffix && *suffix) {
	    PLI_INT32 index;
	    if (!parse_index_(suffix, index)) return 0;
	    member = vpi_handle_by_index(member, index);
	    if (!member) return 0;
      }
      return member;
}

vpiHandle vpi_handle_by_name(const char *name, vpiHandle scope)
{
      vpiHandle hand;

	// UDP definitions are design-wide objects, not children of a module
	// instance. Allow their definition name to be used as a root lookup.
      if (!scope) {
	    if (vvp_udp_s *defn = udp_find_name(name))
		  return vpip_get_udp_handle(defn);
      }

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_handle_by_name(%s, %p) -->\n",
		    name, scope);
      }

	// M12: package-qualified names ("pkg::item"). Find the
	// package among the root instances, then the item inside it
	// (nested "pkg::a.b" resolves the tail within the package).
      if (const char*sep = strstr(name, "::")) {
	    std::string pkgname(name, sep - name);
	    const char*item = sep + 2;
	    vpiHandle iter = vpip_make_root_iterator(vpiPackage);
	    vpiHandle pkg;
	    while (iter && (pkg = vpi_scan(iter))) {
		  char*pn = vpi_get_str(vpiName, pkg);
		  if (pn && pkgname == pn) {
			vpi_free_object(iter);
			if (strchr(item, '.'))
			      return vpi_handle_by_name(item, pkg);
			return find_name(const_cast<char*>(item), pkg);
		  }
	    }
	    return 0;
      }

	// Chop the name into path and base. For example, if the name
	// is "a.b.c", then nm_path becomes "a.b" and nm_base becomes
	// "c". If the name is "c" then nm_path is nil and nm_base is "c".
      vector<char> name_buf (strlen(name)+1);
      strcpy(&name_buf[0], name);
      char*nm_path = &name_buf[0];
      char*nm_base;

	// Check to see if we have an escaped identifier and if so search
	// the long way because a '.' could be in the escaped name.
      if (strchr(nm_path, '\\')) {
	    char *next;
	    nm_base = nm_path;
	    while ((next = find_next(nm_base))) {
		  nm_base = ++next;
	    }
	    if (nm_path == nm_base) {
		  nm_path = 0;
	    } else {
		  *(nm_base-1) = 0;
	    }

	// If there is no escaped identifier then just look for the last '.'
      } else {
	    nm_base = strrchr(nm_path, '.');
	    if (nm_base) {
		  *nm_base++ = 0;
	    } else {
		  nm_base = nm_path;
		  nm_path = 0;
	    }
      }

      /* If scope provided, look in corresponding module; otherwise
       * traverse the hierarchy specified in name to find the leaf module
       * and try finding it there.
       */
      if (scope) {
	    /* A clocking block owns atomic clockvars and property declarations.
	       Resolve a simple leaf relative to that block. */
	    if (vpi_get(vpiType, scope) == vpiClockingBlock) {
	          if (nm_path)
			return 0;
	          vpiHandle item = clocking_child_by_name_(scope, nm_base);
	          return vpip_wrap_refobj(item);
	    }
	    /* Some implementations support either a module or a scope. */
	    switch (vpi_get(vpiType, scope)) {
		case vpiScope:
	          hand = vpi_handle(vpiModule, scope);
	          break;
		case vpiModule:
	          hand = scope;
	          break;
		default:
		  if (vpi_trace) {
			fprintf(vpi_trace, "vpi_handle_by_name: "
				"Scope is not a vpiScope or vpiModule\n");
		  }
	          // Use vpi_chk_error() here when it is implemented.
	          return 0;
	    }

      } else if (nm_path) {
	      // The name has a path, and no other scope handle was
	      // passed in. That suggests we are looking for "a.b.c"
	      // in the root scope. So convert "a.b" to a scope and
	      // start there to look for "c".
	    hand = find_scope(nm_path, NULL, 0);
	    nm_path = 0;

      } else {
	      // Special case: scope==<nil>, meaning we are looking in
	      // the root, and there is no path to the name, i.e. the
	      // string is "c" instead of "top.c". Try to find "c" as
	      // a scope and return that.
	    hand = find_scope(nm_base, NULL, 0);
      }

      if (hand == 0) {
	      // The prefix may be an unpacked-struct net or a class variable.
	    if (vpiHandle member = unpacked_struct_member_descent_(name, scope))
		  return member;
	    if (vpiHandle member = packed_struct_member_descent_(name, scope))
		  return member;
	    if (vpiHandle member = class_member_descent_(name, scope))
		  return member;
	    if (vpiHandle io = clocking_io_descent_(name, scope))
		  return io;

	    if (vpi_trace) {
		  fprintf(vpi_trace, "vpi_handle_by_name: "
			  "Scope does not exist. Giving up.\n");
	    }

	    return 0;
      }

	// If there is a path part, then use it to find the
	// scope. For example, if the full name is a.b.c, then
	// the nm_path string is a.b and we search for that
	// scope. If we find it, then set hand to that scope.
      if (nm_path) {
	    vpiHandle tmp = find_scope(nm_path, hand, 0);
	    while (tmp == 0 && hand != 0) {
		  hand = vpi_handle(vpiScope, hand);
		  tmp = find_scope(nm_path, hand, 0);
	    }
	    hand = tmp;
      }

	string indexed_leaf(nm_base);
	// find_name() expects escaped identifiers to be stripped
      if (*nm_base == '\\') {
	    // Skip the \ at the beginning
	    ++nm_base;

	    // Drop the space at the end if it exists
	    char *next;
	    if ((next = strchr(nm_base, ' '))) {
		  *next = 0;
	    }
      }

	// Now we have the correct scope, look for the item.  The stripped
	// escaped base may itself exist, but an index suffix after its terminating
	// space still needs to be consumed before returning it.
      size_t escaped_end = indexed_leaf.empty() ? string::npos
	    : indexed_leaf.find(' ');
      bool escaped_indexed = !indexed_leaf.empty() && indexed_leaf[0] == '\\'
	    && escaped_end != string::npos
	    && escaped_end + 1 < indexed_leaf.size()
	    && indexed_leaf[escaped_end + 1] == '[';
      // Resolve array words by their parent and index first. A literal-name
      // search walks every word of the memory before reaching mem[index].
      bool multidim_owner = false;
      vpiHandle out = find_indexed_name_(indexed_leaf, hand, multidim_owner);
	if (out == 0 && !escaped_indexed && !multidim_owner)
	    out = find_name(nm_base, hand);

	/* A label on an assertion has both its procedural named-block scope
	   and its VPI assertion identity. For a leaf lookup, expose the
	   assertion object so vpi_register_assertion_cb receives the required
	   vpiAssertion handle. Keep the named scope available for paths that
	   descend into its local objects. */
	if (out && (out->get_type_code() == vpiNamedBegin
		    || out->get_type_code() == vpiNamedFork)) {
	      __vpiScope*parent = dynamic_cast<__vpiScope*>(hand);
	      const char*leaf_name_buf = out->vpi_get_str(vpiName);
	      std::string leaf_name = leaf_name_buf ? leaf_name_buf : "";
	      if (parent && !leaf_name.empty()) {
		    for (size_t idx = 0; idx < parent->intern.size(); idx += 1) {
			  vpiHandle item = parent->intern[idx];
			  const char*item_name = item->vpi_get_str(vpiName);
			  if (item->get_type_code() == vpiAssertion && item_name
			      && leaf_name == item_name) {
				out = item;
				break;
			  }
		    }
	      }
	}

	// Fall back to aggregate or class-member descent for dotted paths
	// whose prefix is a net aggregate or class variable.
      if (out == 0)
	    out = unpacked_struct_member_descent_(name, scope);
      if (out == 0)
	    out = packed_struct_member_descent_(name, scope);
      if (out == 0)
	    out = class_member_descent_(name, scope);

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_handle_by_name: DONE\n");
      }

      return vpip_wrap_refobj(out);
}

// Return tuple {x1, x2, x3} with:
// x1: True when cur and net2 are connected
// x2: Ptr to previous node
// x3: True when net is connected to output of previous node
tuple<bool, vvp_net_ptr_t, bool> check_connected_to_concat8_and_part_sa(vvp_net_ptr_t cur, vvp_net_t* net2, vvp_net_ptr_t parent) {

      vvp_net_ptr_t prev = vvp_net_ptr_t(nullptr, 0);

      while (cur.ptr()) {
	    if (cur.ptr() == net2 && dynamic_cast<vvp_fun_part_sa*>(parent.ptr()->fun)) {
		    // Pass on the return value if found
		  return {true, prev.ptr() ? prev : parent, prev.ptr() == nullptr};
	    } else if (dynamic_cast<vvp_fun_concat8*>(cur.ptr()->fun) || dynamic_cast<vvp_fun_part_sa*>(cur.ptr()->fun) || dynamic_cast<vvp_fun_concat*>(cur.ptr()->fun)) {
		  auto res = check_connected_to_concat8_and_part_sa(cur.ptr()->out_, net2, cur);
		  if (get<0>(res)) {
			return res;
		  }
	    }

	      // Next net in linked list
	    prev = cur;
	    cur = cur.ptr()->port[cur.port()];
      }

	// net2 is not connected to this concat8
      return {false, vvp_net_ptr_t(nullptr, 0), false};
}

// Check if net2 is connected to current_net through a net of vvp_fun_concat8s
// Return tuple {x1, x2, x3} with:
// x1: True when cur and net2 are connected with concats and part_sas
// x2: Ptr to previous node
// x3: True when net is connected to output of x2
tuple<bool, vvp_net_ptr_t, bool> check_connected_to_concat8(vvp_net_ptr_t cur, vvp_net_t* net2, vvp_net_ptr_t parent)
{
      vvp_net_ptr_t prev = vvp_net_ptr_t(nullptr, 0);
	// For everything connected
      while (cur.ptr()) {
	      // Check if it's a concat8
	    if (cur.ptr() == net2) {
		  return {true, vvp_net_ptr_t(nullptr, 0), false};
	    } else if (dynamic_cast<vvp_fun_concat8*>(cur.ptr()->fun) || dynamic_cast<vvp_fun_part_sa*>(cur.ptr()->fun) || dynamic_cast<vvp_fun_concat*>(cur.ptr()->fun)) {
		  auto res = check_connected_to_concat8(cur.ptr()->out_, net2, cur);
		  if (get<0>(res)) {
			if (!get<1>(res).ptr() && dynamic_cast<vvp_fun_part_sa*>(parent.ptr()->fun)) {
			      // `parent` is the last part_sa node in front of our destination
			      // We want to place the intermod node here
			      return {true, prev.ptr() ? prev : parent, prev.ptr() == nullptr};
			}
			return res;
		  }
	    }

	      // Next net in linked list
	    prev = cur;
	    cur = cur.ptr()->port[cur.port()];
      }

	// net2 is not connected to this concat8
      return {false, vvp_net_ptr_t(nullptr, 0), false};
}

// Follow one packed partial driver through a resolver to the same slice.
// A resolver's other slices are not paths from this driver.
static tuple<bool, vvp_net_ptr_t, bool>
check_connected_through_part_pv(vvp_net_ptr_t cur, vvp_net_t*net2)
{
      auto*pv = dynamic_cast<vvp_fun_part_pv*>(cur.ptr()->fun);
      if (!pv || pv->get_wid() != 1)
	return {false, vvp_net_ptr_t(nullptr, 0), false};

      for (vvp_net_ptr_t res = cur.ptr()->out_; res.ptr();
	   res = res.ptr()->port[res.port()]) {
	auto*core = dynamic_cast<resolv_core*>(res.ptr()->fun);
	unsigned source_port = res.port();
	if (!core) {
	      auto*ext = dynamic_cast<resolv_extend*>(res.ptr()->fun);
	      if (ext) {
		    core = ext->core();
		    source_port = ext->core_port(source_port);
	      }
	}
	const auto*tri = dynamic_cast<resolv_tri*>(core);
	if (!tri || !tri->is_plain_tri()
	    || !core->sole_part_pv_source(pv->get_base(), cur.ptr(), source_port))
	      continue;
	for (vvp_net_ptr_t select = core->output_net()->out_; select.ptr();
	     select = select.ptr()->port[select.port()]) {
	      auto*part = dynamic_cast<vvp_fun_part_sa*>(select.ptr()->fun);
	      if (!part || part->get_base() != pv->get_base()
		  || part->get_wid() != pv->get_wid())
		    continue;
	      vvp_net_ptr_t prev(nullptr, 0);
	      for (vvp_net_ptr_t sink = select.ptr()->out_; sink.ptr();
		   sink = sink.ptr()->port[sink.port()]) {
		    if (sink.ptr() == net2)
			  return {true, prev.ptr() ? prev : select,
				  !prev.ptr()};
		    prev = sink;
	      }
	}
      }
      return {false, vvp_net_ptr_t(nullptr, 0), false};
}

static bool quiet_intermodpath_lookup = false;
  /* Set while a PORT/NETDELAY-style lookup tries every source; such a
     delay is from all sources, never one source/load pair. */
static bool any_source_lookup = false;

static vpiHandle intermodpath_handle(PLI_INT32 type, vpiHandle source,
				     vpiHandle load, bool point_to_point);

/*
 * IEEE 1800-2023 32.4.4: "In the case of multisource nets, unique delays
 * can be annotated between each source/load pair". The load port reads a
 * resolver that has already combined every source, so the load gets its
 * own copy of that resolver: each source the SDF names reaches the copy
 * through its own intermodpath, the other drivers reach it directly (and
 * keep their strengths), and only this load is moved to the copy.
 */
struct load_resolver_s {
      vvp_net_t*net;			// the copy's output net
      resolv_core*core;
      std::vector<vvp_net_ptr_t> dest;	// where each port's driver lands
      std::vector<vvp_net_t*> delayed;	// a port's intermodpath, if any
};
static std::map<vvp_net_t*, load_resolver_s> load_resolvers;

static bool fanout_has(const vvp_net_t*from, vvp_net_ptr_t to)
{
      for (vvp_net_ptr_t cur = from->out_; cur.ptr();
	   cur = cur.ptr()->port[cur.port()])
	    if (cur == to) return true;
      return false;
}

static vvp_net_t* multisource_intermodpath(vvp_net_t*source, vvp_net_t*load,
					    unsigned width,
					    vvp_fun_intermodpath*&fun)
{
      vvp_net_ptr_t load_in(load, 0);
      auto found = load_resolvers.find(load);
      if (found == load_resolvers.end()) {
	      /* Find the resolver that the source drives and the load reads. */
	    resolv_core*core = 0;
	    for (vvp_net_ptr_t cur = source->out_; cur.ptr() && !core;
		 cur = cur.ptr()->port[cur.port()]) {
		  resolv_core*cand = dynamic_cast<resolv_core*>(cur.ptr()->fun);
		  if (!cand)
			if (auto*ext = dynamic_cast<resolv_extend*>(cur.ptr()->fun))
			      cand = ext->core();
		  if (cand && fanout_has(cand->output_net(), load_in))
			core = cand;
	    }
	    if (!core) return 0;

	    load_resolver_s copy;
	    copy.net = new vvp_net_t;
	    copy.core = core->clone_empty(copy.net);
	    copy.net->fun = copy.core;
	    unsigned nports = core->port_count();
	    for (unsigned base = 0; base < nports; base += 4) {
		  vvp_net_t*node = copy.net;
		  if (base > 0) {
			node = new vvp_net_t;
			node->fun = new resolv_extend(copy.core, base);
		  }
		  for (unsigned port = base; port < nports && port < base + 4; port += 1)
			copy.dest.push_back(vvp_net_ptr_t(node, port - base));
	    }
	    copy.delayed.assign(nports, 0);
	    for (unsigned port = 0; port < nports; port += 1) {
		  core->replay_input(port, copy.dest[port]);
		  if (vvp_net_t*driver = core->input_source(port)) {
			copy.core->set_input_source(port, driver);
			driver->link(copy.dest[port]);
		  }
	    }
	    core->output_net()->unlink(load_in);
	    copy.net->link(load_in);
	    found = load_resolvers.insert(std::make_pair(load, copy)).first;
      }

      load_resolver_s&copy = found->second;
      for (unsigned port = 0; port < copy.core->port_count(); port += 1) {
	    if (copy.core->input_source(port) != source) continue;
	    if (!copy.delayed[port]) {
		  vvp_net_t*node = new vvp_net_t;
		  node->fun = new vvp_fun_intermodpath(node, width);
		  source->unlink(copy.dest[port]);
		  source->link(vvp_net_ptr_t(node, 0));
		  node->link(copy.dest[port]);
		  copy.delayed[port] = node;
	    }
	    fun = dynamic_cast<vvp_fun_intermodpath*>(copy.delayed[port]->fun);
	    return copy.delayed[port];
      }
      return 0;
}

static vpiHandle find_intermodpath_from_scope(vpiHandle scope, vpiHandle load)
{
      vpiHandle ports = vpi_iterate(vpiPort, scope);
      vpiHandle port;
      while (ports && (port = vpi_scan(ports))) {
	    int dir = vpi_get(vpiDirection, port);
	    if (dir != vpiOutput && dir != vpiInout) continue;
	    vpiHandle path = vpi_handle_multi(vpiInterModPath, port, load);
	    if (path) {
		  vpi_free_object(ports);
		  return path;
	    }
      }

      vpiHandle modules = vpi_iterate(vpiModule, scope);
      vpiHandle module;
      while (modules && (module = vpi_scan(modules))) {
	    vpiHandle path = find_intermodpath_from_scope(module, load);
	    if (path) {
		  vpi_free_object(modules);
		  return path;
	    }
      }
      return nullptr;
}

static bool interconnect_net_on_load_path(vvp_net_t* named_net,
                                          vpiPortInfo* load,
                                          vpiHandle scope)
{
      vpiHandle ports = vpi_iterate(vpiPort, scope);
      vpiHandle port;
      while (ports && (port = vpi_scan(ports))) {
            auto* source = dynamic_cast<vpiPortInfo*>(port);
            if (!source || (source->get_direction() != vpiOutput &&
                            source->get_direction() != vpiInout))
                  continue;
            vvp_net_t* boundary = source->get_port();
            if (!boundary || !boundary->out_.ptr()) continue;

            bool saw_named_net = false;
            for (vvp_net_ptr_t cur = boundary->out_; cur.ptr();
                 cur = cur.ptr()->port[cur.port()]) {
                  if (cur.ptr() == named_net) saw_named_net = true;
                  if (cur.ptr() == load->get_port() && saw_named_net) {
                        vpi_free_object(ports);
                        return true;
                  }
            }
      }

      vpiHandle modules = vpi_iterate(vpiModule, scope);
      vpiHandle module;
      while (modules && (module = vpi_scan(modules))) {
            if (interconnect_net_on_load_path(named_net, load, module)) {
                  vpi_free_object(modules);
                  return true;
            }
      }
      return false;
}

extern "C" vpiHandle vpip_interconnect_ports_connected(vpiHandle source,
                                                       vpiHandle load,
                                                       bool point_to_point)
{
      bool saved_quiet = quiet_intermodpath_lookup;
      quiet_intermodpath_lookup = true;
      vpiHandle path = intermodpath_handle(vpiInterModPath, source, load, point_to_point);
      quiet_intermodpath_lookup = saved_quiet;
      return path;
}

extern "C" bool vpip_interconnect_port_uses_part_select(vpiHandle port_handle)
{
      auto* port = dynamic_cast<vpiPortInfo*>(port_handle);
      if (!port || !port->get_port()) return false;

      std::set<vvp_net_t*> seen;
      for (vvp_net_ptr_t cur = port->get_port()->out_; cur.ptr();
           cur = cur.ptr()->port[cur.port()]) {
            if (!seen.insert(cur.ptr()).second) break;
            if (dynamic_cast<vvp_fun_part*>(cur.ptr()->fun) ||
                dynamic_cast<vvp_fun_part_pv*>(cur.ptr()->fun))
                  return true;
      }

      seen.clear();
      for (vvp_net_ptr_t cur = port->get_port()->port[0]; cur.ptr();
           cur = cur.ptr()->port[0]) {
            if (!seen.insert(cur.ptr()).second) break;
            if (dynamic_cast<vvp_fun_part*>(cur.ptr()->fun) ||
                dynamic_cast<vvp_fun_part_pv*>(cur.ptr()->fun))
                  return true;
      }
      return false;
}

extern "C" bool vpip_interconnect_through_net(vpiHandle net, vpiHandle load)
{
      auto* named_net = dynamic_cast<__vpiSignal*>(net);
      auto* load_port = dynamic_cast<vpiPortInfo*>(load);
      if (!named_net || !named_net->node || !load_port || !load_port->get_port())
            return false;

      for (vvp_net_ptr_t cur = named_net->node->out_; cur.ptr();
           cur = cur.ptr()->port[cur.port()]) {
            if (cur.ptr() == load_port->get_port()) return true;
      }

      vpiHandle scope = vpi_handle(vpiScope, load);
      while (scope && vpi_handle(vpiScope, scope))
            scope = vpi_handle(vpiScope, scope);
      return scope && interconnect_net_on_load_path(named_net->node, load_port, scope);
}

extern "C" vpiHandle vpip_interconnect_net_to_load(vpiHandle net,
                                                   vpiHandle load)
{
      if (!vpip_interconnect_through_net(net, load)) return nullptr;
      return vpip_interconnect_ports_connected(nullptr, load, false);
}

/*
 * IEEE 1800-2023 32.4.4: a PORT delay "shall represent the delay from all
 * sources on the net to that port", and an INTERCONNECT whose source is
 * not on the load's net is "annotated anyway". When no module port drives
 * the load (a testbench reg, say), put that delay at the load itself:
 * splice one intermodpath into the single edge that feeds the load's port
 * boundary, found by walking downstream from the port's actual
 * (vpiHighConn). Whole input ports only; bits and inout islands are left
 * to the source-port search.
 */
static vpiHandle load_side_intermodpath(vpiHandle ref)
{
      vpiPortInfo*load = dynamic_cast<vpiPortInfo*>(ref);
      if (!load || load->get_direction() != vpiInput) return nullptr;
      vvp_net_t*boundary = load->get_port();
      if (!boundary || dynamic_cast<vvp_island_port*>(boundary->fun))
	    return nullptr;
      __vpiSignal*actual = dynamic_cast<__vpiSignal*>(vpi_handle(vpiHighConn, ref));
      if (!actual || !actual->node) return nullptr;

      const vvp_net_ptr_t target(boundary, 0);
      std::vector<vvp_net_t*> todo(1, actual->node);
      std::set<vvp_net_t*> seen;
      while (!todo.empty()) {
	    vvp_net_t*from = todo.back();
	    todo.pop_back();
	    if (!seen.insert(from).second) continue;
	    vvp_net_ptr_t prev(nullptr, 0);
	    for (vvp_net_ptr_t cur = from->out_; cur.ptr();
		 prev = cur, cur = cur.ptr()->port[cur.port()]) {
		  if (!(cur == target)) {
			todo.push_back(cur.ptr());
			continue;
		  }
		    // An earlier annotation already delays this load: reuse
		    // that delay, so ABSOLUTE overwrites and INCREMENT adds
		    // instead of a second delay in series.
		  if (auto*prior = dynamic_cast<vvp_fun_intermodpath*>(from->fun)) {
			__vpiInterModPath*path = vpip_make_intermodpath(from, load, load);
			path->intermodpath = prior;
			return path;
		  }
		  vvp_net_t*node = new vvp_net_t;
		  vvp_fun_intermodpath*fun = new vvp_fun_intermodpath(
			node, vpi_get(vpiSize, ref));
		  node->fun = fun;
		  if (prev.ptr()) prev.ptr()->port[prev.port()] = vvp_net_ptr_t(node, 0);
		  else from->out_ = vvp_net_ptr_t(node, 0);
		  node->port[0] = boundary->port[0];
		  boundary->port[0] = vvp_net_ptr_t(nullptr, 0);
		  node->out_ = target;
		  __vpiInterModPath*path = vpip_make_intermodpath(node, load, load);
		  path->intermodpath = fun;
		  return path;
	    }
      }
      return nullptr;
}

vpiHandle vpi_handle_multi(PLI_INT32 type,
                           vpiHandle ref1,
                           vpiHandle ref2)
{
      return intermodpath_handle(type, ref1, ref2, true);
}

static vpiHandle intermodpath_handle(PLI_INT32 type, vpiHandle ref1,
				     vpiHandle ref2, bool point_to_point)
{
      if (type == vpiInterModPath && !ref1 && ref2) {
	    vpiHandle scope = vpi_handle(vpiScope, ref2);
	    while (scope && vpi_handle(vpiScope, scope))
		  scope = vpi_handle(vpiScope, scope);
	    quiet_intermodpath_lookup = true;
	    any_source_lookup = true;
	    vpiHandle path = scope ? find_intermodpath_from_scope(scope, ref2) : nullptr;
	    any_source_lookup = false;
	    quiet_intermodpath_lookup = false;
	    if (!path) path = load_side_intermodpath(ref2);
	    return path;
      }

      if (vpi_trace) {
	    fprintf(vpi_trace, "vpi_handle_multi(%d, %p, %p) -->\n",
	            type, ref1, ref2);
      }

      if (type != vpiInterModPath) {
	    fprintf(stderr, "sorry: vpi_handle_multi currently supports"
	            "only vpiInterModPath\n");
	    return nullptr;
      }

	// Indicates whether port1 refers to a single bit
      bool port1_has_index = false;
      int port1_bit_index = 0;
      vpiPortBitInfo* port1_bit = dynamic_cast<vpiPortBitInfo*>(ref1);

      if (port1_bit) {
	      // Get the bit index
	    port1_has_index = true;
	    port1_bit_index = vpi_get(vpiBit, port1_bit);
	      // Update the ref1 to point to the base port
	    ref1 = vpi_handle(vpiParent, port1_bit);
      }

	// Indicates whether port2 refers to a single bit
      bool port2_has_index = false;
      int port2_bit_index = 0;
      vpiPortBitInfo* port2_bit = dynamic_cast<vpiPortBitInfo*>(ref2);

      if (port2_bit) {
	      // Get the bit index
	    port2_has_index = true;
	    port2_bit_index = vpi_get(vpiBit, port2_bit);
	      // Update the ref1 to point to the base port
	    ref2 = vpi_handle(vpiParent, port2_bit);
      }

      vpiPortInfo* port1 = dynamic_cast<vpiPortInfo*>(ref1);

      if (!port1) {
	    if (!quiet_intermodpath_lookup) fprintf(stderr, "sorry: second argument of vpi_handle_multi"
		    "must be a vpiPort\n");
	    return nullptr;
      }

      vpiPortInfo* port2 = dynamic_cast<vpiPortInfo*>(ref2);

      if (!port2) {
	    if (!quiet_intermodpath_lookup) fprintf(stderr, "sorry: third argument of vpi_handle_multi"
		    "must be a vpiPort\n");
	    return nullptr;
      }

	// Get the names of both ports
      std::string port1_name(vpi_get_str(vpiName, ref1));
      std::string port2_name(vpi_get_str(vpiName, ref2));

	// If both ports are vpiOutput, we have to reassign the __vpiSignal from port1
	// to port2 because otherwise the non-delayed version of the signal is dumped
	// even tho the intermodpath is correctly inserted
      __vpiSignal* output_signal = nullptr;

      if (port1->get_direction() == vpiOutput && port2->get_direction() == vpiOutput) {
	    vpiHandle scope_port2 = vpi_handle(vpiScope, ref2);
	    assert(scope_port2);

	      // Iterate over nets in the scope of port2
	    vpiHandle net_i = vpi_iterate(vpiNet, scope_port2) ;
	    vpiHandle net;

	    while ((net = vpi_scan(net_i)) != NULL) {
		  std::string net_name(vpi_get_str(vpiName, net));

		    // Compare whether the net matches with the port name
		  if (net_name == port2_name) {
			output_signal = dynamic_cast<__vpiSignal*>(net);
		  }
	    }
      }

      vvp_net_t* net2 = port2->get_port();
      vvp_net_t* net1 = port1->get_port();

      if (net1 == nullptr || net2 == nullptr) {
	    if (!quiet_intermodpath_lookup) fprintf(stderr, "Error: Could not find net. "
		    "Did you run iverilog with '-ginterconnect'?\n");
	    return nullptr;
      }

      if (net1 == net2) {
	    if (!quiet_intermodpath_lookup) fprintf(stderr, "Error: Net for both ports is the same. "
		    "Did you pass the same port twice?\n");
	    return nullptr;
      }

	// An inout port isolated for SDF (-ginterconnect with $sdf_annotate)
	// names the inner end of its tran branch (IEEE 1800 32.4.4).
      vvp_island_port*island1 = dynamic_cast<vvp_island_port*>(net1->fun);
      vvp_island_port*island2 = dynamic_cast<vvp_island_port*>(net2->fun);
      if (island2) {
	    if (port1_has_index || port2_has_index) {
		  if (!quiet_intermodpath_lookup) fprintf(stderr, "sorry: INTERCONNECT "
			  "to a bit of an inout port is not supported.\n");
		  return nullptr;
	    }
	      // The source must drive the island that holds the load.
	    bool same_island = island1 && island1->island() == island2->island();
	    for (vvp_net_ptr_t cur = net1->out_ ; !same_island && cur.ptr()
		       ; cur = cur.ptr()->port[cur.port()]) {
		  vvp_island_port*tmp = dynamic_cast<vvp_island_port*>(cur.ptr()->fun);
		  same_island = tmp && tmp->island() == island2->island();
	    }
	    vvp_net_t*path = 0;
	    vvp_fun_intermodpath*fun = same_island
		  ? island_tran_interconnect(net2, true, vpi_get(vpiSize, ref2), path)
		  : 0;
	    if (!fun) {
		  if (!quiet_intermodpath_lookup) fprintf(stderr, "Error: Could not "
			  "find the inout boundary of %s driven by %s.\n",
			  port2_name.c_str(), port1_name.c_str());
		  return nullptr;
	    }
	    __vpiInterModPath*intermodpath = vpip_make_intermodpath(path, port1, port2);
	    intermodpath->intermodpath = fun;
	    return intermodpath;
      }
	// An inout source feeding an input load: the load's own boundary
	// still takes the delay; start the search from the outer end.
      if (island1) {
	    vvp_net_t*outer = 0;
	    for (vvp_island_branch*cur = island1->island()->branches()
		       ; cur ; cur = cur->next_branch)
		  if (cur->b == net1) outer = cur->a;
	    if (!outer) {
		  if (!quiet_intermodpath_lookup) fprintf(stderr, "Error: Could not "
			  "find the inout boundary of %s.\n", port1_name.c_str());
		  return nullptr;
	    }
	    net1 = outer;
      }

      // Port boundaries may use a transparent buffer, a Z-preserving buffer,
      // or a settled variable sampler; each has one physical input edge.
      auto is_port_boundary = [](vvp_net_fun_t* fun) {
	return dynamic_cast<vvp_fun_bufz*>(fun) ||
	       dynamic_cast<vvp_fun_sample*>(fun);
      };
      if (!island1 && !is_port_boundary(net1->fun)) {
	if (!quiet_intermodpath_lookup) fprintf(stderr, "Error: functor of net1 must be a port buffer or sampler\n");
	return nullptr;
      }

      if (!is_port_boundary(net2->fun)) {
	if (!quiet_intermodpath_lookup) fprintf(stderr, "Error: functor of net2 must be a port buffer or sampler\n");
	return nullptr;
      }

      const bool whole_ports = !port1_has_index && !port2_has_index && !island1
	    && port1->get_direction() == vpiOutput && port2->get_direction() == vpiInput;
      const bool expose_device = point_to_point && !any_source_lookup;
      const vvp_net_ptr_t load_edge(net2, 0);

	// If port1 is actually a port bit, we have to get to the correct vvp_fun_part
	// after which we insert the intermodpath delay
      if (port1_has_index) {
	    vvp_net_ptr_t* net1_ptr = &net1->out_;

	      // Search for part selects connected to port1
	    vvp_net_t* current_net = net1_ptr->ptr();

	    while (current_net) {
		  const vvp_fun_part* part = dynamic_cast<vvp_fun_part*>(current_net->fun);

		    // Its a part select!
		  if (part) {
			  // Is it the correct part select?
			if (part->get_base() == (unsigned)port1_bit_index) {
			      assert(part->get_wid() == 1);
			      net1 = current_net; // Replace net1 as this is our new start point
			      break;
			}
		  }

		  current_net = current_net->port[0].ptr(); // Port boundary has one input, index 0
	    }
      }

	// The usual path walks downstream from the source port boundary. For a
	// down-hierarchy annotation the source and load can instead be sibling
	// consumers of the same signal. In that case the load is the next node in
	// the source boundary's fanout chain, so search from that link.
	      for (unsigned pass = 0; pass < 2; ++pass) {
	    vvp_net_t* output_net = net1;
	    vvp_net_ptr_t cur;
	    vvp_net_ptr_t prev(nullptr, 0);
	    if (pass) {
		  if ((port1->get_direction() != vpiOutput &&
		       port1->get_direction() != vpiInout) ||
		      (port2->get_direction() != vpiInput &&
		       port2->get_direction() != vpiInout))
			break;
		  cur = net1->port[0];
		  if (!cur.ptr()) break;
		  prev = vvp_net_ptr_t(net1, 0);
	    } else {
		  cur = net1->out_;
	    }

	      while (cur.ptr()) {
	    if (whole_ports && cur.port() == 0 && cur.ptr()->out_ == load_edge) {
		  if (auto*stage = dynamic_cast<vvp_fun_intermodpath*>(cur.ptr()->fun)) {
			if (auto*device = stage->delay_device.get()) {
			      if (device->path.port1 == port1 && device->path.port2 == port2) {
				    if (expose_device) vpip_index_intermodpath(device);
				    return &device->path;
			      }
			}
		  }
	    }

	      // Either port2 is directly connected to port1
	      // Or in the second case port2 is indirectly connected
	      // to port1 through a net of concat8s
	    bool is_connected, is_output;
	    vvp_net_ptr_t previous_node;
	    tie(is_connected, previous_node, is_output) = port2_has_index
		  ? check_connected_to_concat8(cur, net2, vvp_net_ptr_t(net1, 0))
		  : check_connected_to_concat8_and_part_sa(cur, net2, vvp_net_ptr_t(net1, 0));
	    if (!is_connected && !port2_has_index)
		  tie(is_connected, previous_node, is_output) =
		    check_connected_through_part_pv(cur, net2);
	    if ( (!port2_has_index && cur.ptr() == net2) || is_connected ) {
		  vvp_net_t*new_net = new vvp_net_t;
		  const bool direct = whole_ports && cur == load_edge;
		  vvp_fun_intermodpath*obj;
		  if (direct) {
			const vvp_vector4_t*live;
			if (auto*sampler = dynamic_cast<vvp_fun_sample*>(net2->fun))
			      live = &sampler->input_value();
			else
			      live = static_cast<vvp_fun_bufz*>(net2->fun)->input_value();
			unsigned width = port2->get_width();
			obj = new vvp_fun_intermodpath(new_net,
			      live && live->size() == width ? *live : vvp_vector4_t(width));
		  } else {
			obj = new vvp_fun_intermodpath(new_net, 1);
		  }

		  if (is_connected) {
			if (is_output) {
			      output_net = previous_node.ptr(); // net2 is direct output of part_sa
			      cur = output_net->out_;
			      prev = vvp_net_ptr_t(nullptr, 0);
			} else {
			      prev = previous_node;
			      cur = prev.ptr()->port[prev.port()];
			}
		  }

		  new_net->fun = obj;
		  new_net->out_ = cur;

		    // Port2 is in the middle of the list
		    // Insert intermodpath before port2 and keep everything else intact
		  if (prev.ptr()) {
			prev.ptr()->port[prev.port()] = vvp_net_ptr_t(new_net, 0); // Point to port 0 of vvp_fun_intermodpath
			new_net->port[0] = cur.ptr()->port[cur.port()]; // Connect the next net in list
			cur.ptr()->port[cur.port()] = vvp_net_ptr_t(nullptr, 0); // Only port2 is connected to intermodpath
		    // Port2 is first in list
		    // Insert intermodpath before port2 and keep everything else intact
		  } else {
			output_net->out_ = vvp_net_ptr_t(new_net, 0); // Point to port 0 of vvp_fun_intermodpath
			new_net->port[0] = cur.ptr()->port[cur.port()]; //  Connect the next net in list
			cur.ptr()->port[cur.port()] = vvp_net_ptr_t(nullptr, 0); // Only port2 is connected to intermodpath
		  }

		    // If both ports are vpiOutput and port2 is not a vector,
		    // we have to reassign the __vpiSignal so that the delayed
		    // values get dumped
		  if (output_signal && !port2_has_index) {
			net2->fil = net1->fil;
			net1->fil = nullptr;
			output_signal->node = net2;
		  }

		  if (direct) {
			obj->delay_device.reset(new __vpiInterModPathDelay(new_net, obj, port1, port2));
			if (expose_device) vpip_index_intermodpath(obj->delay_device.get());
			return &obj->delay_device->path;
		  }

		    // Create the VPI intermodpath object
		  __vpiInterModPath* intermodpath = vpip_make_intermodpath(new_net, port1, port2);
		  intermodpath->intermodpath = obj;

		    // Finally done, return the intermodpath object
		  return intermodpath;
	    }

	    prev = cur;
	    cur = cur.ptr()->port[cur.port()]; // Next net in linked list
	      }
	      }

      if (!port1_has_index && !port2_has_index && !any_source_lookup) {
	    vvp_fun_intermodpath*fun = 0;
	    if (vvp_net_t*path = multisource_intermodpath(net1, net2,
							   vpi_get(vpiSize, ref2), fun)) {
		  __vpiInterModPath*intermodpath = vpip_make_intermodpath(path, port1, port2);
		  intermodpath->intermodpath = fun;
		  return intermodpath;
	    }
      }

      if (!quiet_intermodpath_lookup) {
	    fprintf(stderr, "VPI error: Could not insert intermodpath!\n");
	    fprintf(stderr, "\tport1 = %s, port1_has_index = %d, port1_bit_index = %d\n", port1_name.c_str(), port1_has_index, port1_bit_index);
	    fprintf(stderr, "\tport2 = %s, port2_has_index = %d, port2_bit_index = %d\n", port2_name.c_str(), port2_has_index, port2_bit_index);
      }
      return nullptr;
}

/*
  We increment the two vpi methods to enable the
  read/write of SDF delay values from/into
  the modpath vpiHandle


  basically, they will redirect the generic vpi_interface

  vpi_get_delay ( .. )
  vpi_put_delay ( .. )


  to the

  modpath_get_delay ( .. ) ;
  modpath_put_delay ( .. ) ;

*/



void vpi_get_delays(vpiHandle expr, p_vpi_delay delays)
{
      assert(expr);
      assert(delays);

      expr->vpi_get_delays(delays);

      if (vpi_trace) {
	    fprintf(vpi_trace,
		    "vpi_get_delays(%p, %p) -->\n", expr, delays);
      }
}


void vpi_put_delays(vpiHandle expr, p_vpi_delay delays)
{
      assert(expr  );
      assert(delays );

      expr->vpi_put_delays(delays);

      if (vpi_trace) {
	    fprintf(vpi_trace,
		    "vpi_put_delays(%p, %p) -->\n", expr, delays);
      }
}








extern "C" PLI_INT32 vpi_vprintf(const char*fmt, va_list ap)
{
      return vpi_mcd_vprintf(1, fmt, ap);
}

extern "C" PLI_INT32 vpi_printf(const char *fmt, ...)
{
      va_list ap;
      va_start(ap, fmt);
      int r = vpi_mcd_vprintf(1, fmt, ap);
      va_end(ap);
      return r;
}

extern "C" PLI_INT32 vpi_flush(void)
{
      return vpi_mcd_flush(1);
}


extern "C" PLI_INT32 vpi_sim_vcontrol(int operation, va_list ap)
{
      long diag_msg;

      switch (operation) {
	  case VPIP_FSM_COVERAGE: {
	    int op = va_arg(ap, int);
	    bool hierarchy = va_arg(ap, int) != 0;
	    vpiHandle instance = va_arg(ap, vpiHandle);
	    const char*definition = va_arg(ap, const char*);
	    int*available = va_arg(ap, int*);
	    return vpip_fsm_coverage(op, hierarchy, instance, definition, available);
	  }
	  case vpiCoverageStart:
	  case vpiCoverageStop:
	  case vpiCoverageReset:
	  case vpiCoverageCheck: {
	    enum { SV_COV_ERROR = -1, SV_COV_NOCOV = 0, SV_COV_OK = 1 };
	    PLI_INT32 type = va_arg(ap, PLI_INT32);
	    vpiHandle instance = va_arg(ap, vpiHandle);

	    vpip_clear_error();
	    if (type < vpiAssertCoverage || type > vpiToggleCoverage) {
		  vpip_set_error(vpiError, "vpi_control: invalid coverage type");
		  return SV_COV_ERROR;
	    }

	    switch (instance ? instance->get_type_code() : vpiUndefined) {
		case vpiModule:
		  if (type == vpiFsmStateCoverage)
			return vpip_fsm_coverage(operation - vpiCoverageStart,
			                         false, instance, nullptr);
		  if (type == vpiToggleCoverage) {
			int result = vpip_toggle_coverage(operation - vpiCoverageStart,
							  false, instance, nullptr);
			if (result == VPIP_TOGGLE_DISABLED)
			      return (operation == vpiCoverageStop
				      || operation == vpiCoverageReset)
				     ? SV_COV_OK : SV_COV_NOCOV;
			return result;
		  }
		  /* fall through */
		case vpiInterface:
		case vpiProgram:
		case vpiPackage:
		  /* No instance-level coverage is collected. Table 40-1
		     defines Stop and Reset as successful no-ops here. */
		  return (operation == vpiCoverageStop || operation == vpiCoverageReset)
		       ? SV_COV_OK : SV_COV_NOCOV;
		default:
		  vpip_set_error(vpiError, "vpi_control: unsupported coverage target");
		  return SV_COV_ERROR;
	    }
	  }

	  case vpiCoverageMerge: {
	    PLI_INT32 type = va_arg(ap, PLI_INT32);
	    if (type == vpiToggleCoverage) {
		  const char*name = va_arg(ap, const char*);
		  return vpip_coverage_snapshot(0, 23, name) == 1 ? 0 : -1;
	    }
	    /* The VPI coverage database operation is unavailable. */
	    return -1;
	  }

	  case vpiCoverageSave: {
	    PLI_INT32 type = va_arg(ap, PLI_INT32);
	    if (type == vpiToggleCoverage) {
		  const char*name = va_arg(ap, const char*);
		  return vpip_coverage_snapshot(1, 23, name) == 1 ? 0 : -1;
	    }
	    if (type == vpiFsmStateCoverage) {
		  const char*name = va_arg(ap, const char*);
		  if (!name || vpip_fsm_coverage(VPIP_FSM_CHECK, true, nullptr, "$root"))
			return -1;
		  return 0;
	    }
	    fprintf(stderr, "Unsupported VPI control operation %d.\n", operation);
	    return 0;
	  }

	  case vpiFinish:
	  case __ivl_legacy_vpiFinish:
            diag_msg = va_arg(ap, PLI_INT32);
	    schedule_finish(diag_msg);
	    break;

	  case vpiStop:
	  case __ivl_legacy_vpiStop:
            diag_msg = va_arg(ap, PLI_INT32);
	    schedule_stop(diag_msg);
	    break;

	  case vpiAssertionSysLock:
	  case vpiAssertionSysUnlock:
	  case vpiAssertionSysOn:
	  case vpiAssertionSysOff:
	  case vpiAssertionSysKill:
	  case vpiAssertionSysReset:
	  case vpiAssertionSysEnd:
	  case vpiAssertionSysEnablePassAction:
	  case vpiAssertionSysDisablePassAction:
	  case vpiAssertionSysEnableFailAction:
	  case vpiAssertionSysDisableFailAction:
	  case vpiAssertionSysEnableNonvacuousAction:
	  case vpiAssertionSysDisableVacuousAction:
	    return vpip_assertion_sys_control(operation, va_arg(ap, vpiHandle));

	/* 39.5.2 lock/unlock controls. */
	  case vpiAssertionLock:
	  case vpiAssertionUnlock:
	    return vpip_assertion_lock_control(operation, va_arg(ap, vpiHandle));

	/* 39.5.2 pass/fail action controls. */
	  case vpiAssertionDisablePassAction:
	  case vpiAssertionEnablePassAction:
	  case vpiAssertionDisableFailAction:
	  case vpiAssertionEnableFailAction:
	    return vpip_assertion_action_control(operation, va_arg(ap, vpiHandle));

	/* 39.5.2 exact-statement pass controls. */
	  case vpiAssertionDisableVacuousAction:
	  case vpiAssertionEnableNonvacuousAction:
	    return vpip_assertion_exact_control(operation, va_arg(ap, vpiHandle));

	  case vpiAssertionDisable:
	  case vpiAssertionEnable:
	    return vpip_assertion_enable_control(va_arg(ap, vpiHandle),
						 operation == vpiAssertionEnable);

	  case vpiAssertionEnableStep: {
	    vpiHandle obj = va_arg(ap, vpiHandle);
	    p_vpi_time start = va_arg(ap, p_vpi_time);
	    PLI_INT32 mode = va_arg(ap, PLI_INT32);
	    return vpip_assertion_step_control(obj, start, true, mode);
	  }

	  case vpiAssertionDisableStep: {
	    vpiHandle obj = va_arg(ap, vpiHandle);
	    p_vpi_time start = va_arg(ap, p_vpi_time);
	    return vpip_assertion_step_control(obj, start, false,
					       vpiAssertionClockSteps);
	  }

	  case vpiAssertionReset:
	    if (!vpip_reset_assertion(va_arg(ap, vpiHandle))) {
		  vpi_printf("VPI error: vpiAssertionReset needs a supported assertion handle.\n");
		  return 0;
	    }
	    break;

	  default:
	    fprintf(stderr, "Unsupported VPI control operation %d.\n", operation);
	    return 0;
      }
      return 1;
}

extern "C" PLI_INT32 vpi_sim_control(PLI_INT32 operation, ...)
{
      va_list ap;
      va_start(ap, operation);
      int r = vpi_sim_vcontrol(operation, ap);
      va_end(ap);
      return r;
}

extern "C" PLI_INT32 vpi_control(PLI_INT32 operation, ...)
{
      va_list ap;
      va_start(ap, operation);
      int r = vpi_sim_vcontrol(operation, ap);
      va_end(ap);
      return r;
}

extern "C" vpiHandle vpi_handle_by_multi_index(vpiHandle ref,
                                                 PLI_INT32 num_index,
                                                 PLI_INT32 *index_array)
{
      if (num_index < 0 || (num_index && !index_array)) return 0;
      if (ref) {
            unsigned rank = ref->vpi_inst_array_rank();
            if (rank > 1) {
                  if (num_index != static_cast<PLI_INT32>(rank)) return 0;
                  return ref->vpi_inst_array_lookup(index_array, rank);
            }
      }
      for (PLI_INT32 idx = 0; idx < num_index; idx++) {
            ref = vpi_handle_by_index(ref, index_array[idx]);
            if (!ref) return 0;
      }
      return ref;
}

/*
 * VPI compatibility modes (IEEE 1800-2023 36.12). An application compiled
 * with a VPI_COMPATIBILITY_VERSION_* symbol calls the Annex L entry points
 * below. Table 36-10 is the complete list of how the modes differ, and every
 * row is about which objects an iteration yields or which type an object
 * reports, so only vpi_get, vpi_get_str and vpi_iterate are mode-specific;
 * the other functions behave the same in every mode. Rows 8 and 9 (class
 * definition vpiInterfaceDecl iterations) have no counterpart here because
 * vvp does not iterate class definitions at all.
 */
namespace {
enum compat_elem_t { ELEM_NONE, ELEM_REG, ELEM_INTEGER, ELEM_TIME, ELEM_REAL };

bool compat_1364_(int mode) { return mode <= VPIP_COMPAT_1364v2005; }

/* The Table 36-10 element kind of a variable array, or ELEM_NONE for
   anything else (net arrays and SystemVerilog-only element types keep
   their native behavior, see 36.12.3). */
compat_elem_t compat_array_elem_(vpiHandle ref)
{
      __vpiArray*arr = dynamic_cast<__vpiArray*>(ref);
      if (!arr || arr->nets || arr->is_virtual_interface_array())
            return ELEM_NONE;
      if (arr->value_kind == __vpiArray::ARRAY_VALUE_REAL) return ELEM_REAL;
      if (arr->value_kind != __vpiArray::ARRAY_VALUE_VEC4) return ELEM_NONE;
      if (arr->integer_array) return ELEM_INTEGER;
      if (arr->typespec)
            return arr->typespec->get_type_code() == vpiTimeTypespec
                  ? ELEM_TIME : ELEM_NONE;
      return ELEM_REG;
}

/* Rows 3 and 4: an IEEE 1364 integer, time or (after 1995) real array is
   a vpiIntegerVar, vpiTimeVar or vpiRealVar with vpiArray TRUE. */
int compat_scalar_array_type_(int mode, compat_elem_t elem)
{
      if (!compat_1364_(mode)) return 0;
      switch (elem) {
	  case ELEM_INTEGER: return vpiIntegerVar;
	  case ELEM_TIME:    return vpiTimeVar;
	  case ELEM_REAL:
	    return mode == VPIP_COMPAT_1364v1995 ? 0 : vpiRealVar;
	  default:           return 0;
      }
}

int compat_type_(int mode, vpiHandle ref, int type)
{
      if (type == vpiMemory) {
	    compat_elem_t elem = compat_array_elem_(ref);
	    if (elem == ELEM_NONE) return type;
	    if (int scalar = compat_scalar_array_type_(mode, elem)) return scalar;
	      // Row 1: only IEEE 1364-1995 has vpiMemory objects.
	    if (elem == ELEM_REG && mode == VPIP_COMPAT_1364v1995)
		  return vpiMemory;
	    return vpiRegArray;
      }
      if (type == vpiMemoryWord) {
	    compat_elem_t elem = compat_array_elem_(ref->vpi_handle(vpiParent));
	    if (compat_scalar_array_type_(mode, elem)) return vpiVarSelect;
	    switch (elem) {
		  // Row 2: only IEEE 1364-1995 has vpiMemoryWord objects.
		case ELEM_REG:
		  return mode == VPIP_COMPAT_1364v1995 ? vpiMemoryWord : vpiReg;
		case ELEM_INTEGER: return vpiIntegerVar;
		case ELEM_TIME:    return vpiTimeVar;
		case ELEM_REAL:    return vpiRealVar;
		default:           return type;
	    }
      }
      return type;
}

/* Scan a native iteration into out, keeping what keep() accepts. */
template <class KEEP> void compat_collect_(vpiHandle iter,
                                           std::vector<vpiHandle>&out,
                                           KEEP keep)
{
      if (!iter) return;
      while (vpiHandle item = vpi_scan(iter))
	    if (keep(item)) out.push_back(item);
}

vpiHandle compat_make_iterator_(const std::vector<vpiHandle>&items)
{
      if (items.empty()) return 0;
      vpiHandle*args = static_cast<vpiHandle*>(
            malloc(items.size() * sizeof(vpiHandle)));
      std::copy(items.begin(), items.end(), args);
      return vpip_make_iterator(items.size(), args, true);
}
}

PLI_INT32 vpip_compat_get(int mode, PLI_INT32 property, vpiHandle ref)
{
      if (!ref || mode < 0 || mode > VPIP_COMPAT_1800v2012)
	    return vpi_get(property, ref);
      if (property == vpiType) {
	    vpip_clear_error();
	    return compat_type_(mode, ref, internal_object_type_(ref));
      }
      if (property == vpiArray && vpi_get(_vpiInternalType, ref) == vpiMemory
          && compat_scalar_array_type_(mode, compat_array_elem_(ref)))
	    return 1;
      return vpi_get(property, ref);
}

char* vpip_compat_get_str(int mode, PLI_INT32 property, vpiHandle ref)
{
      if (ref && property == vpiType)
	    return const_cast<char*>(vpi_type_as_string(
                  vpip_compat_get(mode, vpiType, ref)));
      return vpi_get_str(property, ref);
}

vpiHandle vpip_compat_iterate(int mode, PLI_INT32 type, vpiHandle ref)
{
	// Rows 8-9: the 1800-2005 and 1800-2009 modes report class
	// virtual-interface declarations as reference objects.
      if ((mode == VPIP_COMPAT_1800v2005 || mode == VPIP_COMPAT_1800v2009)
	  && (type == vpiVirtualInterfaceVar || type == vpiInterfaceDecl)) {
	    vpiHandle native = ref && ref->get_type_code() == vpiClassDefn
		  ? vpip_lexical_vif_iter(ref) : vpi_iterate(type, ref);
	    std::vector<vpiHandle> items;
	    compat_collect_(native, items, [](vpiHandle) { return true; });
	    for (size_t idx = 0; idx < items.size(); idx += 1)
		  items[idx] = vpip_wrap_decl_refobj(items[idx]);
	    return compat_make_iterator_(items);
      }

	// Rows 5-7 describe the IEEE 1800 iterations, which are native.
      if (!compat_1364_(mode)) return vpi_iterate(type, ref);

      compat_elem_t ref_elem = ref ? compat_array_elem_(ref) : ELEM_NONE;
      if (ref_elem != ELEM_NONE) {
	      // Row 6: elements of a non-reg array are var selects.
	    bool scalar = compat_scalar_array_type_(mode, ref_elem) != 0;
	    if (type == vpiVarSelect)
		  return scalar ? vpi_iterate(vpiMemoryWord, ref) : 0;
	    if ((type == vpiReg || type == vpiMemoryWord) && ref_elem != ELEM_REG)
		  return 0;
	    return vpi_iterate(type, ref);
      }

      std::vector<vpiHandle> items;
      auto is_reg_array = [](vpiHandle h) {
	    return compat_array_elem_(h) == ELEM_REG;
      };
      switch (type) {
	  case vpiVariables:
	      // Row 5: reg variables and reg arrays are not variables.
	    compat_collect_(vpi_iterate(type, ref), items, [&](vpiHandle h) {
		  return internal_object_type_(h) != vpiReg && !is_reg_array(h);
	    });
	    return compat_make_iterator_(items);
	  case vpiRegArray:
	      // Row 1: IEEE 1364-1995 has vpiMemory instead.
	    if (mode == VPIP_COMPAT_1364v1995) return 0;
	    // fallthrough
	  case vpiMemory:
	      // Rows 3, 4 and 7: only arrays of reg are reg arrays.
	    compat_collect_(vpi_iterate(type, ref), items, is_reg_array);
	    return compat_make_iterator_(items);
	  case vpiIntegerVar:
	  case vpiTimeVar:
	  case vpiRealVar:
	      // Rows 3 and 4: the arrays of this type are part of the iteration.
	    compat_collect_(vpi_iterate(type, ref), items,
	                    [](vpiHandle) { return true; });
	    compat_collect_(vpi_iterate(vpiMemory, ref), items, [&](vpiHandle h) {
		  return compat_scalar_array_type_(mode, compat_array_elem_(h))
		        == type;
	    });
	    return compat_make_iterator_(items);
	  default:
	    return vpi_iterate(type, ref);
      }
}

/* The Annex L entry points of every compatibility mode. The IEEE 1800-2017
   and 1800-2023 modes use the 1800v2012 set. */
#define VPIP_COMPAT_ENTRY_POINTS(SUFFIX, MODE)                                \
extern "C" PLI_INT32 vpi_compare_objects_##SUFFIX(vpiHandle obj1,            \
                                                  vpiHandle obj2)            \
{ return vpi_compare_objects(obj1, obj2); }                                   \
extern "C" PLI_INT32 vpi_control_##SUFFIX(PLI_INT32 operation, ...)          \
{                                                                             \
      va_list ap;                                                             \
      va_start(ap, operation);                                                \
      int r = vpi_sim_vcontrol(operation, ap);                                \
      va_end(ap);                                                             \
      return r;                                                               \
}                                                                             \
extern "C" PLI_INT32 vpi_get_##SUFFIX(PLI_INT32 property, vpiHandle ref)     \
{ return vpip_compat_get(MODE, property, ref); }                              \
extern "C" char* vpi_get_str_##SUFFIX(PLI_INT32 property, vpiHandle ref)     \
{ return vpip_compat_get_str(MODE, property, ref); }                          \
extern "C" void vpi_get_value_##SUFFIX(vpiHandle expr, p_vpi_value value)    \
{ vpi_get_value(expr, value); }                                               \
extern "C" vpiHandle vpi_handle_##SUFFIX(PLI_INT32 type, vpiHandle ref)      \
{ return vpi_handle(type, ref); }                                             \
extern "C" vpiHandle vpi_handle_by_index_##SUFFIX(vpiHandle ref,             \
                                                  PLI_INT32 idx)             \
{ return vpi_handle_by_index(ref, idx); }                                     \
extern "C" vpiHandle vpi_handle_by_multi_index_##SUFFIX(                     \
      vpiHandle ref, PLI_INT32 num_index, PLI_INT32 *index_array)             \
{ return vpi_handle_by_multi_index(ref, num_index, index_array); }            \
extern "C" vpiHandle vpi_handle_by_name_##SUFFIX(const char* name,           \
                                                 vpiHandle scope)            \
{ return vpi_handle_by_name(name, scope); }                                   \
extern "C" vpiHandle vpi_handle_multi_##SUFFIX(PLI_INT32 type,               \
                                               vpiHandle ref1,               \
                                               vpiHandle ref2)               \
{ return vpi_handle_multi(type, ref1, ref2); }                                \
extern "C" vpiHandle vpi_iterate_##SUFFIX(PLI_INT32 type, vpiHandle ref)     \
{ return vpip_compat_iterate(MODE, type, ref); }                              \
extern "C" vpiHandle vpi_put_value_##SUFFIX(vpiHandle obj,                   \
                                            p_vpi_value value,               \
                                            p_vpi_time when,                 \
                                            PLI_INT32 flags)                 \
{ return vpi_put_value(obj, value, when, flags); }                            \
extern "C" vpiHandle vpi_register_cb_##SUFFIX(p_cb_data data)                \
{ return vpi_register_cb(data); }                                             \
extern "C" vpiHandle vpi_scan_##SUFFIX(vpiHandle iter)                       \
{ return vpi_scan(iter); }

VPIP_COMPAT_ENTRY_POINTS(1364v1995, VPIP_COMPAT_1364v1995)
VPIP_COMPAT_ENTRY_POINTS(1364v2001, VPIP_COMPAT_1364v2001)
VPIP_COMPAT_ENTRY_POINTS(1364v2005, VPIP_COMPAT_1364v2005)
VPIP_COMPAT_ENTRY_POINTS(1800v2005, VPIP_COMPAT_1800v2005)
VPIP_COMPAT_ENTRY_POINTS(1800v2009, VPIP_COMPAT_1800v2009)
VPIP_COMPAT_ENTRY_POINTS(1800v2012, VPIP_COMPAT_1800v2012)

/*
 * This routine calculated the return value for $clog2.
 * It is easier to do it here vs trying to to use the VPI interface.
 */
extern "C" s_vpi_vecval vpip_calc_clog2(vpiHandle arg)
{
      s_vpi_vecval rtn;
      s_vpi_value val;
      vvp_vector4_t vec4;
      bool is_neg = false;  // At this point only a real can be negative.

	/* Get the value as a vvp_vector4_t. */
      val.format = vpiObjTypeVal;
      vpi_get_value(arg, &val);
      if (val.format == vpiRealVal) {
	    vpi_get_value(arg, &val);
	      /* All double values can be represented in 1024 bits. */
	    vec4 = vvp_vector4_t(1024, val.value.real);
	    if (val.value.real < 0) is_neg = true;
      } else {
	    val.format = vpiVectorVal;
	    vpi_get_value(arg, &val);
	    unsigned wid = vpi_get(vpiSize, arg);
	    vec4 = vvp_vector4_t(wid, BIT4_0);
	    for (unsigned idx=0; idx < wid; idx += 1) {
		PLI_INT32 aval = val.value.vector[idx/32].aval;
		PLI_INT32 bval = val.value.vector[idx/32].bval;
		aval >>= idx % 32;
		bval >>= idx % 32;
		int bitmask = (aval&1) | ((bval<<1)&2);
		vvp_bit4_t bit = scalar_to_bit4(bitmask);
		vec4.set_bit(idx, bit);
	    }
      }

      if (vec4.has_xz()) {
	    rtn.aval = rtn.bval = 0xFFFFFFFFU;  /* Set to 'bx. */
	    return rtn;
      }

      vvp_vector2_t vec2(vec4);

      if (is_neg) vec2.trim_neg(); /* This is a special trim! */
      else vec2.trim(); /* This makes less work shifting. */

	/* Calculate the clog2 result. */
      PLI_INT32 res = 0;
      if (!vec2.is_zero()) {
	    vec2 -= vvp_vector2_t(1, vec2.size());
	    while(!vec2.is_zero()) {
		  res += 1;
		  vec2 >>= 1;
	    }
      }

      rtn.aval = res;
      rtn.bval = 0;
      return rtn;
}

/*
 * This routine provides the information needed to implement $countdrivers.
 * It is done here for performance reasons - interrogating the drivers
 * individually via the VPI interface would be much slower.
 */
extern "C" void vpip_count_drivers(vpiHandle ref, unsigned idx,
                                   unsigned counts[4])
{
      struct __vpiSignal*rfp = dynamic_cast<__vpiSignal*>(ref);
      assert(rfp);
      rfp->node->count_drivers(idx, counts);
}

#if defined(__MINGW32__) || defined (__CYGWIN__)
vpip_routines_s vpi_routines = {
    .register_cb                = vpi_register_cb,
    .remove_cb                  = vpi_remove_cb,
    .register_systf             = vpi_register_systf,
    .get_systf_info             = vpi_get_systf_info,
    .handle_by_name             = vpi_handle_by_name,
    .handle_by_index            = vpi_handle_by_index,
    .handle_multi               = vpi_handle_multi,
    .handle                     = vpi_handle,
    .iterate                    = vpi_iterate,
    .scan                       = vpi_scan,
    .get                        = vpi_get,
    .get64                      = vpi_get64,
    .get_str                    = vpi_get_str,
    .get_delays                 = vpi_get_delays,
    .put_delays                 = vpi_put_delays,
    .get_value                  = vpi_get_value,
    .put_value                  = vpi_put_value,
    .get_time                   = vpi_get_time,
    .get_userdata               = vpi_get_userdata,
    .put_userdata               = vpi_put_userdata,
    .get_data                   = vpi_get_data,
    .put_data                   = vpi_put_data,
    .mcd_open                   = vpi_mcd_open,
    .mcd_close                  = vpi_mcd_close,
    .mcd_flush                  = vpi_mcd_flush,
    .mcd_name                   = vpi_mcd_name,
    .mcd_vprintf                = vpi_mcd_vprintf,
    .flush                      = vpi_flush,
    .vprintf                    = vpi_vprintf,
    .chk_error                  = vpi_chk_error,
    .compare_objects            = vpi_compare_objects,
    .free_object                = vpi_free_object,
    .release_handle             = vpi_release_handle,
    .get_vlog_info              = vpi_get_vlog_info,
    .vcontrol                   = vpi_sim_vcontrol,
    .fopen                      = vpi_fopen,
    .get_file                   = vpi_get_file,
    .calc_clog2                 = vpip_calc_clog2,
    .count_drivers              = vpip_count_drivers,
    .register_driver_activity_cb = vpip_register_driver_activity_cb,
    .get_port_component        = vpip_get_port_component,
    .format_strength            = vpip_format_strength,
    .make_systf_system_defined  = vpip_make_systf_system_defined,
    .mcd_rawwrite               = vpip_mcd_rawwrite,
    .set_return_value           = vpip_set_return_value,
    .register_assertion         = vpip_register_assertion,
    .assertion_report           = vpip_assertion_report,
    .assertion_clock            = vpip_assertion_clock,
    .assertion_report_age       = vpip_assertion_report_age,
    .assertion_cb_active        = vpip_assertion_cb_active,
    .register_assertion_cb      = vpi_register_assertion_cb,
    .assertion_report_all       = vpip_assertion_report_all,
    .object_urandom             = vpip_object_urandom,
    .print_stacktrace           = vpip_print_stacktrace,
    .assertion_control          = vpip_assertion_control,
    .assertion_state            = vpip_assertion_state,
    .proc_assert_enqueue        = vpip_proc_assert_enqueue,
    .register_proc_assertion    = vpip_register_proc_assertion,
    .register_immediate_cover   = vpip_register_immediate_cover,
    .report_immediate_cover    = vpip_report_immediate_cover,
    .report_immediate_assertion = vpip_report_immediate_assertion,
    .print_finish_stats         = vpip_print_finish_stats,
    .covgrp_db                  = vpip_covgrp_db,
    .stmt_coverage              = vpip_stmt_coverage,
    .assertion_step_row         = vpip_assertion_step_row,
    .assertion_step             = vpip_assertion_step,
    .assertion_nfa              = vpip_assertion_nfa,
    .assertion_nfa_step         = vpip_assertion_nfa_step,
    .assertion_nfa_failure      = vpip_assertion_nfa_failure,
    .assertion_serial           = vpip_assertion_serial,
    .proc_assert_cap            = vpip_proc_assert_cap,
    .compat_get                 = vpip_compat_get,
    .compat_get_str             = vpip_compat_get_str,
    .compat_iterate             = vpip_compat_iterate,
    .sample_evcd_inout          = vpip_sample_evcd_inout,
    .assertion_coverage         = vpip_assertion_coverage,
    .coverage_snapshot          = vpip_coverage_snapshot,
    .register_assertion_range   = vpip_register_assertion_range,
    .assertion_step_row_expr    = vpip_assertion_step_row_expr,
    .assertion_nfa_guard        = vpip_assertion_nfa_guard,
    .assertion_cohort           = vpip_assertion_cohort,
    .assertion_nexttime         = vpip_assertion_nexttime,
    .assertion_report_at        = vpip_assertion_report_at,
    .toggle_coverage            = vpip_toggle_coverage,
};
#endif
