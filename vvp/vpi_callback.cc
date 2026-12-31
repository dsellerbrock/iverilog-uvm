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

/*
 * Callbacks are objects that carry a function to be called when some
 * event in the simulation occurs. The VPI code create a __vpiCallback
 * object, and that object is put in some location that the simulation
 * can look when the event in question is tripped.
 */

# include  "vpi_user.h"
# include  "vpi_priv.h"
# include  "vvp_net.h"
# include  "schedule.h"
# include  "event.h"
# include  "resolv.h"
# include  "vvp_island.h"
# include  "vvp_net_sig.h"
# include  "class_type.h"
# include  "compile.h"
# include  "config.h"
#ifdef CHECK_WITH_VALGRIND
#include  "vvp_cleanup.h"
#endif
# include  <cstdio>
# include  <csignal>
# include  <cassert>
# include  <cstdlib>
# include  <unordered_map>
# include  <vector>

using namespace std;

class __vpiForceReleaseStmt : public __vpiHandle {
    public:
      __vpiForceReleaseStmt(int type_, long file_idx_, long lineno_)
          : type(type_), file_idx(file_idx_), lineno(lineno_) { }
      int get_type_code(void) const override
          { return type; }
      vpiHandle vpi_handle(int code) override
          { return vpip_force_conn_relation(this, code); }
      int vpi_get(int code) override
          { return code == vpiLineNo ? lineno : __vpiHandle::vpi_get(code); }
      char* vpi_get_str(int code) override
          { return code == vpiFile && file_idx >= 0
                 && static_cast<size_t>(file_idx) < file_names.size()
                 ? simple_set_rbuf_str(file_names[file_idx])
                 : __vpiHandle::vpi_get_str(code); }
    private:
      int type;
      long file_idx;
      long lineno;
};

static thread_local vpiHandle current_force_statement = 0;
static std::unordered_map<vvp_code_t, vpiHandle> force_statements;

class statement_callback : public __vpiCallback {
    public:
      statement_callback(p_cb_data data, __vpiScope*module,
			 __vpiStmtNode*stmt)
	  : module_scope(module), stmt_node(stmt)
      {
	    cb_data = *data;
	    cb_time = *data->time;
	    cb_data.time = &cb_time;
	    cb_data.value = 0;
      }
      PLI_INT32 remove() override;

      __vpiScope*module_scope;
      __vpiStmtNode*stmt_node;
      struct t_vpi_time cb_time;
};

struct statement_dispatch_s {
      statement_callback*callback;
      __vpiStmtNode*statement;
};

bool vpip_statement_callbacks_active = false;
static std::vector<statement_callback*> statement_callbacks;
static std::unordered_map<vvp_code_t, std::vector<__vpiStmtNode*> >
      statement_code_nodes;
static std::unordered_map<vvp_code_t, __vpiStmtNode*>
      statement_call_nodes;
static std::unordered_map<vvp_code_t, std::vector<statement_dispatch_s> >
      statement_dispatch;

static bool stmt_callback_capable_(int type)
{
      switch (type) {
	  case vpiBegin:
	  case vpiNamedBegin:
	  case vpiFork:
	  case vpiNamedFork:
	  case vpiIf:
	  case vpiIfElse:
	  case vpiWhile:
	  case vpiRepeat:
	  case vpiFor:
	  case vpiForever:
	  case vpiWait:
	  case vpiCase:
	  case vpiAssignment:
	  case vpiAssignStmt:
	  case vpiDeassign:
	  case vpiDisable:
	  case vpiReturnStmt:
	  case vpiForce:
	  case vpiRelease:
	  case vpiEventStmt:
	  case vpiDelayControl:
	  case vpiEventControl:
	  case vpiExpectStmt:
	  case vpiTaskCall:
	  case vpiSysTaskCall:
	    return true;
	  default:
	    return false;
      }
}

static __vpiScope* stmt_module_scope_(__vpiScope*scope)
{
      for (; scope; scope = scope->scope) {
	    int type = scope->get_type_code();
	    if (type == vpiModule) return scope;
	    if (type == vpiProgram || type == vpiInterface) return 0;
      }
      return 0;
}

static void append_statement_dispatch_(vvp_code_t code,
				      statement_callback*callback,
				      __vpiStmtNode*statement)
{
      statement_dispatch_s entry = { callback, statement };
      statement_dispatch[code].push_back(entry);
}

void vpip_note_statement_code(vvp_code_t code, vpiHandle handle)
{
      __vpiStmtNode*statement = dynamic_cast<__vpiStmtNode*>(handle);
      assert(code && statement);
      statement_code_nodes[code].push_back(statement);
}

void vpip_note_call_site_code(vvp_code_t code, vpiHandle handle)
{
      __vpiStmtNode*statement = dynamic_cast<__vpiStmtNode*>(handle);
      assert(code && statement);
      statement_call_nodes[code] = statement;
}

vpiHandle vpip_statement_node_for_code(vvp_code_t code)
{
      std::unordered_map<vvp_code_t, std::vector<__vpiStmtNode*> >::const_iterator
	    found = statement_code_nodes.find(code);
      if (found == statement_code_nodes.end() || found->second.empty())
	    return 0;
      return found->second.back();
}

vpiHandle vpip_call_site_node_for_code(vvp_code_t code)
{
      std::unordered_map<vvp_code_t, __vpiStmtNode*>::const_iterator found =
	    statement_call_nodes.find(code);
      return found == statement_call_nodes.end() ? 0 : found->second;
}

PLI_INT32 statement_callback::remove()
{
      PLI_INT32 result = __vpiCallback::remove();
      vpip_statement_callbacks_active = false;
      for (size_t idx = 0; idx < statement_callbacks.size(); idx += 1)
	    if (statement_callbacks[idx]->cb_data.cb_rtn) {
		  vpip_statement_callbacks_active = true;
		  break;
	    }
      return result;
}

void vpip_note_force_statement(vvp_code_t code, vpiHandle statement)
{
      force_statements[code] = statement;
}

vpiHandle vpip_force_statement_for(vvp_code_t code)
{
      auto found = force_statements.find(code);
      return found == force_statements.end() ? 0 : found->second;
}

vpiHandle vpip_set_force_statement(vpiHandle statement)
{
      vpiHandle previous = current_force_statement;
      current_force_statement = statement;
      return previous;
}

int vpip_force_statement_type(const char*text)
{
      if (strcmp(text, "VPI force statement") == 0) return vpiForce;
      if (strcmp(text, "VPI release statement") == 0) return vpiRelease;
      if (strcmp(text, "VPI assign statement") == 0) return vpiAssignStmt;
      if (strcmp(text, "VPI deassign statement") == 0) return vpiDeassign;
      return 0;
}

vpiHandle vpip_build_force_statement(int type, long file_idx, long lineno)
{
      return new __vpiForceReleaseStmt(type, file_idx, lineno);
}

static const char*cb_reason_name(PLI_INT32 reason)
{
      switch (reason) {
	  case cbValueChange:
	    return "cbValueChange";
	  case cbStmt:
	    return "cbStmt";
	  case cbForce:
	    return "cbForce";
	  case cbRelease:
	    return "cbRelease";
	  case cbAtStartOfSimTime:
	    return "cbAtStartOfSimTime";
	  case cbReadWriteSynch:
	    return "cbReadWriteSynch";
	  case cbReadOnlySynch:
	    return "cbReadOnlySynch";
	  case cbNextSimTime:
	    return "cbNextSimTime";
	  case cbAfterDelay:
	    return "cbAfterDelay";
	  case cbEndOfCompile:
	    return "cbEndOfCompile";
	  case cbStartOfSimulation:
	    return "cbStartOfSimulation";
	  case cbEndOfSimulation:
	    return "cbEndOfSimulation";
	  case cbError:
	    return "cbError";
	  case cbTchkViolation:
	    return "cbTchkViolation";
	  case cbStartOfSave:
	    return "cbStartOfSave";
	  case cbEndOfSave:
	    return "cbEndOfSave";
	  case cbStartOfRestart:
	    return "cbStartOfRestart";
	  case cbEndOfRestart:
	    return "cbEndOfRestart";
	  case cbStartOfReset:
	    return "cbStartOfReset";
	  case cbEndOfReset:
	    return "cbEndOfReset";
	  case cbEnterInteractive:
	    return "cbEnterInteractive";
	  case cbExitInteractive:
	    return "cbExitInteractive";
	  case cbInteractiveScopeChange:
	    return "cbInteractiveScopeChange";
	  case cbUnresolvedSystf:
	    return "cbUnresolvedSystf";
	  case cbNBASynch:
	    return "cbNBASynch";
	  case cbAtEndOfSimTime:
	    return "cbAtEndOfSimTime";
	  default:
	    return "unrecognised";
      }
}

static bool check_callback_time(p_cb_data data, bool allow_suppress)
{
      assert(data);
      if (!data->time) {
	    if (!allow_suppress) {
		  fprintf(stderr, "VPI error: null value passed in cb_data.time "
				  "when registering %s callback\n.",
				  cb_reason_name(data->reason));
		  return false;
	    }
	    return true;
      }
      switch (data->time->type) {
	  case vpiSimTime:
	    break;
	  case vpiScaledRealTime:
	    break;
	  case vpiSuppressTime:
	    if (!allow_suppress) {
		  fprintf(stderr, "VPI error: vpiSuppressTime is not valid "
				  "when registering %s callback\n.",
				  cb_reason_name(data->reason));
		  return false;
	    }
	    break;
	  default:
	    fprintf(stderr, "VPI error: invalid type passed in cb_data time "
			    "structure when registering %s callback\n.",
			    cb_reason_name(data->reason));
	    return false;
      }
      return true;
}

static void set_callback_time(p_cb_data data)
{
      assert(data && data->time);
      data->time->low  = 0;
      data->time->high = 0;
      data->time->real = 0.0;
      switch (data->time->type) {
	  case vpiSimTime:
	    vpip_time_to_timestruct(data->time, schedule_simtime());
	    break;
	  case vpiScaledRealTime:
	    data->time->real = vpip_scaled_time_from_handle(schedule_simtime(), data->obj);
	    break;
	  case vpiSuppressTime:
	    break;
	  default:
	    assert(0);
	    break;
      }
}

/*
 * Callback handles are created when the VPI function registers a
 * callback. The handle is stored by the run time, and it triggered
 * when the run-time thing that it is waiting for happens.
 *
 * This is the thing that the VPI code references by the vpiHandle. It
 * also points to callback data that the caller attached to the event,
 * as well as the time structure to receive data.
 *
 * The cb_sync is a private member that points to the schedulable
 * event that is triggered when the event happens. The sync_cb class
 * represents the action to execute when the scheduler gets to this
 * event. This member is only used for things like cbReadOnlySync.
 */

class sync_callback;

struct sync_cb  : public vvp_gen_event_s {
      sync_callback*handle;
      bool sync_flag;

      ~sync_cb () override { }

      virtual void run_run() override;
};

__vpiCallback::__vpiCallback()
{
      next = 0;
}

__vpiCallback::~__vpiCallback()
{
}

int __vpiCallback::get_type_code(void) const
{ return vpiCallback; }

PLI_INT32 __vpiCallback::remove()
{
      cb_data.cb_rtn = 0;
      return 1;
}


value_callback::value_callback(p_cb_data data)
{
      cb_data = *data;
      if (data->time) {
	    cb_time = *(data->time);
      } else {
	    cb_time.type = vpiSuppressTime;
      }
      cb_data.time = &cb_time;
      if (data->value) {
	    cb_value = *(data->value);
      } else {
	    cb_value.format = vpiSuppressVal;
      }
      cb_data.value = &cb_value;
}

/*
 * Normally, any assign to a value triggers a value change callback,
 * so return a constant true here. This is a stub.
 */
bool value_callback::test_value_callback_ready(void)
{
      return true;
}

static bool vpip_real_value_change(value_callback*cbh, vpiHandle ref)
{
      struct __vpiRealVar*rfp = dynamic_cast<__vpiRealVar*>(ref);
	if (!rfp || !rfp->net)
	      return false;
      vvp_vpi_callback*obj = dynamic_cast<vvp_vpi_callback*>(rfp->net->fil);
	if (!obj)
	      return false;

      obj->add_vpi_callback(cbh);
	return true;
}

class value_part_callback : public value_callback {
    public:
      explicit value_part_callback(p_cb_data data);
      ~value_part_callback() override;

      value_part_callback(const value_part_callback&) = delete;
      value_part_callback& operator=(const value_part_callback&) = delete;

      bool test_value_callback_ready(void) override;

    private:
      char*value_bits_;
};

inline value_part_callback::value_part_callback(p_cb_data data)
: value_callback(data)
{
      struct __vpiPV*pobj = dynamic_cast<__vpiPV*>(data->obj);
      struct __vpiSignal*sobj = dynamic_cast<__vpiSignal*>(data->obj);
      assert(pobj || sobj);

      vvp_vpi_callback*sig_fil;
      vvp_net_t*net = pobj ? pobj->net : sobj->node;
      sig_fil = dynamic_cast<vvp_vpi_callback*>(net->fil);
      assert(sig_fil);

      sig_fil->add_vpi_callback(this);
	// Get a reference value that can be used to compare with an
	// updated value. Use the filter get_value to get the value,
	// and get it in BinStr form so that compares are easy. Note
	// that the vpiBinStr format has the MSB first, but the tbase
	// is lsb first.
      s_vpi_value tmp_value;
      tmp_value.format = vpiBinStrVal;
      data->obj->vpi_get_value(&tmp_value);

      unsigned width = ::vpi_get(vpiSize, data->obj);
      value_bits_ = new char[width+1];
      memcpy(value_bits_, tmp_value.value.str, width);
      value_bits_[width] = 0;
}

value_part_callback::~value_part_callback()
{
      delete[]value_bits_;
}

bool value_part_callback::test_value_callback_ready(void)
{
      struct __vpiPV*pobj = dynamic_cast<__vpiPV*>(cb_data.obj);
      struct __vpiSignal*sobj = dynamic_cast<__vpiSignal*>(cb_data.obj);
      assert(pobj || sobj);

      vvp_vpi_callback*sig_fil;
      vvp_net_t*net = pobj ? pobj->net : sobj->node;
      sig_fil = dynamic_cast<vvp_vpi_callback*>(net->fil);
      assert(sig_fil);

	// Get a reference value that can be used to compare with an
	// updated value.
      s_vpi_value tmp_value;
      tmp_value.format = vpiBinStrVal;
      cb_data.obj->vpi_get_value(&tmp_value);

      unsigned width = ::vpi_get(vpiSize, cb_data.obj);
      if (memcmp(value_bits_, tmp_value.value.str, width) == 0)
	    return false;

      memcpy(value_bits_, tmp_value.value.str, width);
      return true;
}

/*
 * Attach the __vpiCallback to the object that this part select
 * selects from. The part select itself is not a vvp_vpi_callback
 * object, but it refers to a net that is a vvp_vpi_callback, so
 * add the callback to that object.
 */
static value_callback*make_value_change_part(p_cb_data data)
{
	/* Attach the __vpiCallback object to the signal. */
      value_callback*cbh = new value_part_callback(data);
      return cbh;
}

extern bool vvp_object_value_equal(const vvp_object_t&left,
                                  const vvp_object_t&right);

class object_value_callback : public value_callback {
    public:
      object_value_callback(p_cb_data data, vvp_fun_signal_object*signal)
      : value_callback(data), signal_(signal),
        previous_(signal->get_object().value_copy_element())
      {
      }

      bool test_value_callback_ready() override
      {
            vvp_object_t current = signal_->get_object();
            if (vvp_object_value_equal(previous_, current))
                  return false;

            previous_ = current.value_copy_element();
            return true;
      }

      PLI_INT32 remove() override
      {
            PLI_INT32 result = value_callback::remove();
            previous_.reset();
            return result;
      }

    private:
      vvp_fun_signal_object*const signal_;
      vvp_object_t previous_;
};

/*
 * A value change callback is tripped when a bit of a signal
 * changes. This function creates that value change callback and
 * attaches it to the relevant vpiSignal object. Also, if the signal
 * does not already have them, create some callback functors to do the
 * actual value change detection.
 */
/*
 * M12: value-change callback storage for SystemVerilog variables
 * (string/class/container vars), carried on the signal functor since
 * those nets have no vvp_net_fil_t filter. The value payload is
 * fetched through the callback's own object handle.
 */
void vvp_fun_signal_base::add_vpi_callback(value_callback*cb)
{
      cb->next = sv_vpi_callbacks_;
      sv_vpi_callbacks_ = cb;
}

void vvp_fun_signal_base::run_sv_vpi_callbacks()
{
      value_callback*next = sv_vpi_callbacks_;
      value_callback*prev = 0;

      while (next) {
	    value_callback*cur = next;
	    next = dynamic_cast<value_callback*>(cur->next);

	    if (cur->cb_data.cb_rtn != 0) {
		  if (cur->test_value_callback_ready()) {
			if (cur->cb_data.value
			    && cur->cb_data.value->format != vpiSuppressVal
			    && cur->cb_data.obj)
			      cur->cb_data.obj->vpi_get_value(cur->cb_data.value);
			callback_execute(cur);
		  }
		  prev = cur;

	    } else if (prev == 0) {
		  sv_vpi_callbacks_ = dynamic_cast<value_callback*>(cur->next);
		  cur->next = 0;
		  delete cur;

	    } else {
		  prev->next = next;
		  cur->next = 0;
		  delete cur;
	    }
      }
}

/*
 * M12B-fr: register a cbForce/cbRelease callback (IEEE 1800-2017
 * 38.36.1). The callback attaches to the target signal's filter (the
 * same list value-change callbacks use; the walkers discriminate by
 * reason) and fires whenever a force or release lands on that signal
 * -- from the compiled %force/%release opcodes or from
 * vpi_put_value(vpiForceFlag/vpiReleaseFlag), whole-signal or
 * part/bit-select. A callback registered on a vpiPartSelect handle
 * attaches to the parent signal and reports any force on it.
 */
static value_callback* make_force_release(p_cb_data data)
{
      value_callback*obj = new value_callback(data);

      assert(data->obj);

      if (__vpiArrayPackedView*packed =
            dynamic_cast<__vpiArrayPackedView*>(data->obj)) {
            if (packed->get_type_code() == vpiRegBit) {
                  fprintf(stderr, "vpi error: cbForce/cbRelease callback on an "
                          "object that cannot carry a force (type=%d)\n",
                          packed->get_type_code());
                  delete obj;
                  return 0;
            }
            packed->array->add_packed_force_callback(
                  obj, packed->word, packed->base, packed->width);
            return obj;
      }

      vvp_net_t*use_net = 0;
      if (__vpiSignal*sig = dynamic_cast<__vpiSignal*>(data->obj)) {
            /* Packed scalar views deliberately expose vpiNetBit/vpiRegBit,
               but remain signal views so they can retain their largest
               containing packed parent. Do not reinterpret them as the
               legacy __vpiBit layout. */
            if (sig->packed_parent) {
                  if (sig->get_type_code() == vpiRegBit) {
                        fprintf(stderr, "vpi error: cbForce/cbRelease callback "
                                "on an object that cannot carry a force "
                                "(type=%d)\n", sig->get_type_code());
                        delete obj;
                        return 0;
                  }
                  use_net = sig->node;
                  obj->force_range_valid = true;
                  obj->force_base = sig->value_base;
                  obj->force_width = sig->width();
            }
      }
      if (!use_net)
      switch (data->obj->get_type_code()) {
	  case vpiBitSelect:
	  case vpiPartSelect:
	  case vpiIndexedPartSelect: {
		struct __vpiPV*pobj = dynamic_cast<__vpiPV*>(data->obj);
		assert(pobj);
		use_net = pobj->net;
		break;
	  }
	  case vpiNetBit: {
		  // A net bit-select handle is legacy __vpiBit::as_bit_t and
		  // attaches to the parent net's filter. Variable bit-selects
		  // are rejected by the default case below.
		struct __vpiBit*bobj = reinterpret_cast<__vpiBit*>(data->obj);
		struct __vpiSignal*parent = bobj->get_parent();
		if (parent)
		      use_net = parent->node;
		break;
	  }
	  case vpiReg:
	  case vpiNet:
	  case vpiIntegerVar:
	  case vpiEnumVar:
	  case vpiTimeVar:
	  case vpiPackedArrayVar:
	  case vpiBitVar:
	  case vpiByteVar:
	  case vpiShortIntVar:
	  case vpiIntVar:
	  case vpiLongIntVar:
	  case vpiRealVar: {
		struct __vpiSignal*sig = dynamic_cast<__vpiSignal*>(data->obj);
		if (sig) {
		      use_net = sig->node;
		      break;
		}
		  // vpiRealVar objects are __vpiRealVar, not __vpiSignal.
		if (struct __vpiRealVar*rv = dynamic_cast<__vpiRealVar*>(data->obj)) {
		      use_net = rv->net;
		      break;
		}
		break;
	  }
	  default:
	    break;
      }

      if (use_net == 0 || use_net->fil == 0) {
	    fprintf(stderr, "vpi error: cbForce/cbRelease callback on an "
		    "object that cannot carry a force (type=%d)\n",
		    data->obj->get_type_code());
	    delete obj;
	    return 0;
      }

      vvp_vpi_callback*sig_fil = dynamic_cast<vvp_vpi_callback*>(use_net->fil);
      assert(sig_fil);
      sig_fil->add_vpi_callback(obj);
      return obj;
}

static value_callback* make_value_change(p_cb_data data)
{
      if (!check_callback_time(data, true))
	    return 0;

      if (vpi_get(vpiAutomatic, data->obj)) {
            fprintf(stderr, "vpi error: cannot place value change "
                            "callback on automatically allocated "
                            "variable '%s'\n",
                            vpi_get_str(vpiName, data->obj));
            return 0;
      }

	/* A static class-member handle is a view of its declaring class-scope
	 * signal/array. Attach scheduling to that one canonical object while
	 * retaining data->obj in value_callback so the VPI client receives the
	 * exact member view it registered. */
      vpiHandle target = vpip_class_member_static_storage(data->obj);
      if (!target)
	      target = data->obj;

      if (dynamic_cast<__vpiArrayPackedView*>(target))
            return vpip_array_word_change_target(data, target);

      if (__vpiSignal*sig = dynamic_cast<__vpiSignal*>(target))
            if (sig->packed_parent)
                  return make_value_change_part(data);

	// Special case: the target object is a vpiPartSelect
	if (target->get_type_code() == vpiBitSelect ||
	    target->get_type_code() == vpiPartSelect ||
	    target->get_type_code() == vpiIndexedPartSelect) {
	      if (target->vpi_handle(vpiArray))
	        return vpip_array_word_change_target(data, target);
	      else
	        return make_value_change_part(data);
      }

	if (target->get_type_code() == vpiMemoryWord)
	    return vpip_array_word_change_target(data, target);

	if (target->get_type_code() == vpiMemory
	    || target->get_type_code() == vpiNetArray)
	    return vpip_array_change_target(data, target);

	if (value_callback*prop_cb =
	    vpip_class_property_change_target(data, target))
	    return prop_cb;

      assert(data->obj);
	/* A continuous assignment reports its driver's output (37.47). */
      if (target->get_type_code() == vpiContAssign) {
	    extern value_callback* vpip_contassign_add_bit_callback(vpiHandle,
									 p_cb_data);
	    if (value_callback*bit_cb =
		  vpip_contassign_add_bit_callback(target, data))
		  return bit_cb;
	    value_callback*obj = new value_callback(data);
	    if (vpip_contassign_add_callback(target, obj))
		  return obj;
	    fprintf(stderr, "vpi error: the continuous assignment at %s:%d "
		    "has no driver output to watch\n",
		    vpi_get_str(vpiFile, target), vpi_get(vpiLineNo, target));
	    delete obj;
	    return 0;
      }
	/* Scalar members of object-backed structs are variable views over the
	 * owning object signal, not standalone __vpiSignal instances. Attach
	 * their callbacks to that signal while retaining the member handle for
	 * value comparison and callback delivery. A member mutation republishes
	 * the owning object through this signal. */
	if (__vpiBaseVar*var = dynamic_cast<__vpiBaseVar*>(target)) {
	      if (!dynamic_cast<__vpiSignal*>(target)) {
		    vvp_net_t*net = var->get_net();
		    vvp_fun_signal_base*fun = net
			  ? dynamic_cast<vvp_fun_signal_base*>(net->fun) : 0;
		    if (!fun && net)
			  fun = dynamic_cast<vvp_fun_signal_base*>(net->fil);
		    if (fun) {
			  vvp_fun_signal_object*signal = fun->as_signal_object();
			  const class_type*type = signal ? signal->declared_type() : 0;
			  value_callback*obj;
			  if (target->get_type_code() == vpiVirtualInterfaceVar
			      || target->get_type_code() == vpiClassVar
			      || target->get_type_code() == vpiArrayVar
			      || (dynamic_cast<__vpiCobjectVar*>(target)
				  && type && (type->is_tagged_union_type()
					      || type->is_struct_type())))
				obj = new object_value_callback(data, signal);
			  else
				obj = new value_callback(data);
			  fun->add_vpi_callback(obj);
			  return obj;
		    }
	      }
	}
	value_callback*obj = new value_callback(data);
	 switch (target->get_type_code()) {

	  case vpiReg:
	  case vpiNet:
	  case vpiIntegerVar:
	  case vpiEnumVar:
	  case vpiTimeVar:
	  case vpiPackedArrayVar:
	  case vpiBitVar:
	  case vpiByteVar:
	  case vpiShortIntVar:
	  case vpiIntVar:
	  case vpiLongIntVar:
	      /* Attach the callback to the vvp_fun_signal node by
		 putting it in the vpi_callbacks list. */
	    struct __vpiSignal*sig;
	    sig = dynamic_cast<__vpiSignal*>(target);
	    if (!sig || !sig->node) {
		  fprintf(stderr, "make_value_change: invalid integral callback "
			  "target for '%s'.\n",
			  vpi_get_str(vpiName, data->obj));
		  delete obj;
		  return 0;
	    }

	    vvp_net_fil_t*sig_fil;
	    sig_fil = dynamic_cast<vvp_net_fil_t*>(sig->node->fil);
	    if (!sig_fil) {
		  fprintf(stderr, "make_value_change: integral callback target "
			  "for '%s' has no filter.\n",
			  vpi_get_str(vpiName, data->obj));
		  delete obj;
		  return 0;
	    }

	      /* Attach the __vpiCallback object to the signal. */
	    sig_fil->add_vpi_callback(obj);
	    break;

	  case vpiRealVar:
	    if (!vpip_real_value_change(obj, target)) {
		  fprintf(stderr, "make_value_change: invalid real callback "
			  "target for '%s'.\n",
			  vpi_get_str(vpiName, data->obj));
		  delete obj;
		  return 0;
	    }
	    break;

	  case vpiNamedEvent:
	    __vpiNamedEvent*nev;
	    nev = dynamic_cast<__vpiNamedEvent*>(data->obj);
	    nev->add_vpi_callback(obj);
	    break;

	  case vpiModule:
	  case vpiConstant:
	  case vpiParameter:
	      /* These are constant, so there are no value change
		 lists to put them in. */
	    break;

	      /* M12: SystemVerilog variables — the callback list lives
		 on the signal functor (no filter node exists). String
		 writes fire on every value change; class/container
		 vars fire on handle assignment (element/property
		 mutation in place is a recorded corner). */
	  case vpiStringVar:
	  case vpiClassVar:
	  case vpiVirtualInterfaceVar:
	  case vpiArrayVar: {
		__vpiBaseVar*var = dynamic_cast<__vpiBaseVar*>(target);
		vvp_net_t*net = var ? var->get_net() : 0;
		vvp_fun_signal_base*fun = net
		      ? dynamic_cast<vvp_fun_signal_base*>(net->fun) : 0;
		if (!fun && net)
		      fun = dynamic_cast<vvp_fun_signal_base*>(net->fil);
		if (!fun) {
		      fprintf(stderr, "make_value_change: sorry: cannot "
			      "attach a value-change callback to '%s'.\n",
			      vpi_get_str(vpiName, data->obj));
		      delete obj;
		      return 0;
		}
		if (vvp_fun_signal_object*signal = fun->as_signal_object()) {
		      if (target->get_type_code() != vpiStringVar) {
			    delete obj;
			    obj = new object_value_callback(data, signal);
		      }
		}
		fun->add_vpi_callback(obj);
		break;
	  }

	  default:
	    fprintf(stderr, "make_value_change: sorry: I cannot callback "
		    "values on type code=%d\n",
		    target->get_type_code());
	    delete obj;
	    return 0;
      }

      return obj;
}

class sync_callback : public __vpiCallback {
    public:
      explicit sync_callback(p_cb_data data);
      ~sync_callback() override;

      sync_callback(const sync_callback&) = delete;
      sync_callback& operator=(const sync_callback&) = delete;

    public:
	// scheduled event
      struct sync_cb* cb_sync;
	// user supplied callback data
      struct t_vpi_time cb_time;

    private:
};

inline sync_callback::sync_callback(p_cb_data data)
{
      cb_sync = 0;

      cb_data = *data;
      assert(data->time);
      cb_time = *(data->time);
      cb_data.time = &cb_time;
}

sync_callback::~sync_callback()
{
      delete cb_sync;
}

void sync_cb::run_run()
{
      if (handle == 0)
	    return;

      sync_callback*cur = handle;

	/* Run the callback. If the cb_rtn function pointer is set to
	   null, then just skip the whole thing and free it. This is
	   the usual way to cancel one-time callbacks of this sort. */
      if (cur->cb_data.cb_rtn != 0) {
	    set_callback_time(&cur->cb_data);
	    assert(vpi_mode_flag == VPI_MODE_NONE);
	    vpi_mode_flag = sync_flag? VPI_MODE_ROSYNC : VPI_MODE_RWSYNC;
	    (cur->cb_data.cb_rtn)(&cur->cb_data);
	    vpi_mode_flag = VPI_MODE_NONE;
      }

      delete cur;
}

static vvp_time64_t get_sync_cb_time(sync_callback*obj)
{
      vvp_time64_t tv = 0;
      switch (obj->cb_time.type) {
	  case vpiSimTime:
	    tv = vpip_timestruct_to_time(&obj->cb_time);
	    break;

	  case vpiScaledRealTime:
	    tv = vpip_scaled_real_to_time64(obj->cb_time.real,
		     vpip_timescale_scope_from_handle(obj->cb_data.obj));
	    break;

	  default:
	    fprintf(stderr, "get_sync_cb_time: Unsupported time type %d.\n",
	            (int)obj->cb_time.type);
	    assert(0);
	    break;
      }
      return tv;
}

static sync_callback* make_sync(p_cb_data data, bool readonly_flag)
{
      if (!check_callback_time(data, false))
	    return 0;

      sync_callback*obj = new sync_callback(data);

      struct sync_cb*cb = new sync_cb;
      cb->sync_flag = readonly_flag? true : false;
      cb->handle = obj;
      obj->cb_sync = cb;

      vvp_time64_t tv = get_sync_cb_time(obj);
      schedule_generic(cb, tv, true, readonly_flag);

      return obj;
}

static struct __vpiCallback* make_afterdelay(p_cb_data data)
{
      if (!check_callback_time(data, false))
	    return 0;

      sync_callback*obj = new sync_callback(data);
      struct sync_cb*cb = new sync_cb;
      cb->sync_flag = false;
      cb->handle = obj;
      obj->cb_sync = cb;

      vvp_time64_t tv = get_sync_cb_time(obj);
      schedule_generic(cb, tv, false);

      return obj;
}

static struct __vpiCallback* make_at_start_of_sim_time(p_cb_data data)
{
      if (!check_callback_time(data, false))
	    return 0;

      sync_callback*obj = new sync_callback(data);
      struct sync_cb*cb = new sync_cb;
      cb->sync_flag = false;
      cb->handle = obj;
      obj->cb_sync = cb;

      vvp_time64_t tv = get_sync_cb_time(obj);
      vvp_time64_t cur = schedule_simtime();
	  if (tv == 0 && schedule_in_start_of_simtime()) {
	    // IEEE 1800-2017/2023 38.36.2 permits zero-delay recursion
	    // from cbAtStartOfSimTime during the same time slice.
	    tv = 0;
	  } else if (cur > tv) {
	    fprintf(stderr, "VPI error: cbAtStartOfSimTime callback time has already passed\n");
	    delete obj;
	    return 0;
      } else if (cur == tv) {
	    if (!schedule_in_start_of_simtime()) {
		  fprintf(stderr, "VPI error: zero-delay cbAtStartOfSimTime callback is only valid from cbAtStartOfSimTime\n");
		  delete obj;
		  return 0;
	    }
	    tv = 0;
      } else {
	    tv -= cur;
      }
      schedule_at_start_of_simtime(cb, tv);

      return obj;
}

/* cbNBASynch (IEEE 1800 4.4.3.3/4.10 and 38.36.2): fires immediately
   before the nonblocking assignments of the target time slot. */
static struct __vpiCallback* make_nba_sync(p_cb_data data)
{
      if (!check_callback_time(data, false))
	    return 0;

      sync_callback*obj = new sync_callback(data);
      struct sync_cb*cb = new sync_cb;
      cb->sync_flag = false;
      cb->handle = obj;
      obj->cb_sync = cb;

      vvp_time64_t tv = get_sync_cb_time(obj);
      vvp_time64_t cur = schedule_simtime();
      if (cur > tv) {
	    tv = 0;
	    assert(0);
      } else if (cur == tv) {
	    tv = 0;
      } else {
	    tv -= cur;
      }
      schedule_at_nba_sync(cb, tv);

      return obj;
}

static struct __vpiCallback* make_at_end_of_sim_time(p_cb_data data)
{
      if (!check_callback_time(data, false))
	    return 0;

      sync_callback*obj = new sync_callback(data);
      struct sync_cb*cb = new sync_cb;
      cb->sync_flag = false;
      cb->handle = obj;
      obj->cb_sync = cb;

      vvp_time64_t tv = get_sync_cb_time(obj);
      vvp_time64_t cur = schedule_simtime();
      if (cur > tv) {
	    tv = 0;
	    assert(0);
      } else if (cur == tv) {
	    tv = 0;
      } else {
	    tv -= cur;
      }
      schedule_at_end_of_simtime(cb, tv);

      return obj;
}

/*
 * The following functions are the used for pre and post simulation
 * callbacks.
 */

class simulator_callback : public __vpiCallback {
    public:
      explicit simulator_callback(const struct t_cb_data*data);

    public:
      struct t_vpi_time cb_time;
};

inline simulator_callback::simulator_callback(const struct t_cb_data*data)
{
      cb_data = *data;
      if ((data->reason == cbNextSimTime) && data->time) {
	    cb_time = *(data->time);
      } else if (data->reason == cbEndOfSimulation) {
	    cb_time.type = vpiSimTime;
      } else {
	    cb_time.type = vpiSuppressTime;
      }
      cb_data.time = &cb_time;
}

static simulator_callback*NextSimTime = 0;
static simulator_callback*EndOfCompile = 0;
static simulator_callback*StartOfSimulation = 0;
static simulator_callback*EndOfSimulation = 0;
/* cbError and cbPLIError (IEEE 1800-2023 38.36.3) stay registered: an
   error can occur any number of times. */
static simulator_callback*ErrorCallbacks = 0;
static simulator_callback*PLIErrorCallbacks = 0;

/*
 * cbSignal (IEEE 1800-2023 38.36.3): "When this signal occurs, the
 * simulator will trap the signal, proceed to a safe point (if possible),
 * and then call the callback routine." The signal handler only marks the
 * signal pending; the scheduler runs the callbacks between events.
 */
static simulator_callback*SignalCallbacks = 0;
static bool signal_trapped_[NSIG];
static volatile sig_atomic_t signal_pending_[NSIG];
static volatile sig_atomic_t any_signal_pending_ = 0;

bool vpip_signal_trapped(int signum)
{
      return signum > 0 && signum < NSIG && signal_trapped_[signum];
}

/* Called from the signal handler: async-signal-safe stores only. */
void vpip_note_signal(int signum)
{
      signal_pending_[signum] = 1;
      any_signal_pending_ = 1;
}

bool vpip_signal_pending(void)
{
      return any_signal_pending_ != 0;
}

void vpip_run_signal_callbacks(void)
{
      any_signal_pending_ = 0;
      for (int signum = 1; signum < NSIG; signum += 1) {
	    if (!signal_pending_[signum]) continue;
	    signal_pending_[signum] = 0;
	    for (simulator_callback*cur = SignalCallbacks ; cur
		       ; cur = dynamic_cast<simulator_callback*>(cur->next))
		  if (cur->cb_data.cb_rtn && cur->cb_data.index == signum)
			(cur->cb_data.cb_rtn)(&cur->cb_data);
      }
}

void vpip_run_error_callbacks(s_vpi_error_info& last_error)
{
	/* An error raised inside one of these callbacks does not recurse. */
      static bool running = false;
      if (running) return;
      running = true;
      const s_vpi_error_info error = last_error;
      if (error.state == vpiPLI) {
	    for (simulator_callback*cur = PLIErrorCallbacks ; cur
		       ; cur = dynamic_cast<simulator_callback*>(cur->next))
		  if (cur->cb_data.cb_rtn) (cur->cb_data.cb_rtn)(&cur->cb_data);
      }
      for (simulator_callback*cur = ErrorCallbacks ; cur
		 ; cur = dynamic_cast<simulator_callback*>(cur->next)) {
	    if (!cur->cb_data.cb_rtn) continue;
	    // A VPI call in one subscriber can replace the active error.
	    if (error.state == vpiRun) last_error = error;
	    (cur->cb_data.cb_rtn)(&cur->cb_data);
      }
      running = false;
}

/* IEEE 1800-2023 39.4.1 assertion system callbacks. */
static bool is_assertion_sys_reason_(PLI_INT32 reason)
{
      switch (reason) {
	  case cbAssertionSysInitialized:
	  case cbAssertionSysOn:
	  case cbAssertionSysOff:
	  case cbAssertionSysEnd:
	  case cbAssertionSysReset:
	  case cbAssertionSysKill:
	  case cbAssertionSysEnablePassAction:
	  case cbAssertionSysEnableFailAction:
	  case cbAssertionSysDisablePassAction:
	  case cbAssertionSysDisableFailAction:
	  case cbAssertionSysEnableNonvacuousAction:
	  case cbAssertionSysDisableVacuousAction:
	  case cbAssertionSysLock:
	  case cbAssertionSysUnlock:
	    return true;
	  default:
	    return false;
      }
}

static std::vector<simulator_callback*> assertion_sys_callbacks;
static bool assertion_sys_ended = false;

/* Run every live callback registered for this assertion system event.
   After cbAssertionSysEnd "no more assertion-related callbacks shall
   occur". */
void vpip_fire_assertion_sys_cb(PLI_INT32 reason)
{
      if (assertion_sys_ended) return;
      if (reason == cbAssertionSysEnd) assertion_sys_ended = true;
      for (size_t i = 0 ; i < assertion_sys_callbacks.size() ; i += 1) {
	    simulator_callback*cur = assertion_sys_callbacks[i];
	    if (cur->cb_data.reason != reason || !cur->cb_data.cb_rtn)
		  continue;
	    cur->cb_time.type = vpiSimTime;
	    vpip_time_to_timestruct(&cur->cb_time, schedule_simtime());
	    (cur->cb_data.cb_rtn)(&cur->cb_data);
      }
}

#ifdef CHECK_WITH_VALGRIND
/* This is really only needed if the simulator aborts before starting the
 * main event loop. For that reason we can skip the next sim time queue. */
void simulator_cb_delete(void)
{
      simulator_callback* cur;

	/* Delete all the end of compile callbacks. */
      while (EndOfCompile) {
	    cur = EndOfCompile;
	    EndOfCompile = dynamic_cast<simulator_callback*>(cur->next);
	    delete cur;
      }

	/* Delete all the start of simulation callbacks. */
      while (StartOfSimulation) {
	    cur = StartOfSimulation;
	    StartOfSimulation = dynamic_cast<simulator_callback*>(cur->next);
	    delete cur;
      }

	/* Delete all the end of simulation callbacks. */
      while (EndOfSimulation) {
	    cur = EndOfSimulation;
	    EndOfSimulation = dynamic_cast<simulator_callback*>(cur->next);
	    delete cur;
      }
}
#endif

void vpiEndOfCompile(void) {
      simulator_callback* cur;

      /*
       * Walk the list of register callbacks, executing them and
       * freeing them when done.
       */
      assert(vpi_mode_flag == VPI_MODE_NONE);
      vpi_mode_flag = VPI_MODE_RWSYNC;

      while (EndOfCompile) {
	    cur = EndOfCompile;
	    EndOfCompile = dynamic_cast<simulator_callback*>(cur->next);
	    if (cur->cb_data.cb_rtn != 0) {
		  (cur->cb_data.cb_rtn)(&cur->cb_data);
	    }
	    delete cur;
      }

      vpi_mode_flag = VPI_MODE_NONE;
}

void vpiStartOfSim(void) {
      simulator_callback* cur;

      vvp_vpi_callback::sample_fsm_initial_states();

      /*
       * Walk the list of register callbacks, executing them and
       * freeing them when done.
       */
      assert(vpi_mode_flag == VPI_MODE_NONE);
      vpi_mode_flag = VPI_MODE_RWSYNC;

      while (StartOfSimulation) {
	    cur = StartOfSimulation;
	    StartOfSimulation = dynamic_cast<simulator_callback*>(cur->next);
	    if (cur->cb_data.cb_rtn != 0) {
		  (cur->cb_data.cb_rtn)(&cur->cb_data);
	    }
	    delete cur;
      }

	/* 39.4.1: the assertion system initializes, then is "started" on
	   simulation startup. Firing after cbStartOfSimulation lets those
	   callbacks register for these events. */
      vpip_fire_assertion_sys_cb(cbAssertionSysInitialized);
      vpip_fire_assertion_sys_cb(cbAssertionSysOn);

      vpi_mode_flag = VPI_MODE_NONE;
}

void vpiPostsim(void) {
      simulator_callback* cur;

      /*
       * Walk the list of register callbacks
       */
      assert(vpi_mode_flag == VPI_MODE_NONE);
      vpi_mode_flag = VPI_MODE_ROSYNC;

      while (EndOfSimulation) {
	    cur = EndOfSimulation;
	    EndOfSimulation = dynamic_cast<simulator_callback*>(cur->next);
	    if (cur->cb_data.cb_rtn != 0) {
		  set_callback_time(&cur->cb_data);
		  (cur->cb_data.cb_rtn)(&cur->cb_data);
	    }
	    delete cur;
      }

	/* 39.4.1: cbAssertionSysEnd "typically occurs after the end of
	   simulation" (unless vpiAssertionSysEnd already ended the system). */
      vpip_fire_assertion_sys_cb(cbAssertionSysEnd);

      vpi_mode_flag = VPI_MODE_NONE;
}

/*
 * The scheduler invokes this to clear out callbacks for the next
 * simulation time.
 */
void vpiNextSimTime(void)
{
      simulator_callback* cur;
      simulator_callback* next = NextSimTime;
      NextSimTime = 0;

      assert(vpi_mode_flag == VPI_MODE_NONE);
      vpi_mode_flag = VPI_MODE_RWSYNC;

      while (next) {
            cur = next;
            next = dynamic_cast<simulator_callback*>(cur->next);
            if (cur->cb_data.cb_rtn != 0) {
                  set_callback_time(&cur->cb_data);
                  (cur->cb_data.cb_rtn)(&cur->cb_data);
            }
            delete cur;
      }

      vpi_mode_flag = VPI_MODE_NONE;
}

/*
 * cbTchkViolation (IEEE 1800-2023 38.36.3) is an action callback: it
 * stays registered until vpi_remove_cb, which clears cb_rtn, and runs on
 * every timing-check violation with obj set to the violated timing
 * check.
 */
static std::vector<simulator_callback*> tchk_violation_callbacks;

static simulator_callback* make_tchk_violation(p_cb_data data)
{
      if (!data->cb_rtn) {
	    fprintf(stderr, "VPI error: cbTchkViolation callback has no "
		    "callback routine\n");
	    return 0;
      }
      simulator_callback*obj = new simulator_callback(data);
      if (data->time) obj->cb_time.type = data->time->type;
      tchk_violation_callbacks.push_back(obj);
      return obj;
}

void vpip_tchk_violation(vpiHandle tchk)
{
	/* A callback may register another; run the ones present now. */
      std::vector<simulator_callback*> run = tchk_violation_callbacks;
      for (simulator_callback*cur : run) {
	    if (!cur->cb_data.cb_rtn) continue;
	    cur->cb_data.obj = tchk;
	    callback_execute(cur);
      }
}

static simulator_callback* make_prepost(p_cb_data data)
{
      if ((data->reason == cbNextSimTime) && !check_callback_time(data, true))
	    return 0;
      if (data->reason == cbSignal
	  && (data->index <= 0 || data->index >= NSIG)) {
	    fprintf(stderr, "vpi error: cbSignal index %d is not a signal "
		    "number\n", (int)data->index);
	    return 0;
      }

      simulator_callback*obj = new simulator_callback(data);

      /* Insert at head of list */
      switch (data->reason) {
	  case cbEndOfCompile:
	    obj->next = EndOfCompile;
	    EndOfCompile = obj;
	    break;
	  case cbStartOfSimulation:
	    obj->next = StartOfSimulation;
	    StartOfSimulation = obj;
	    break;
	  case cbEndOfSimulation:
	    obj->next = EndOfSimulation;
	    EndOfSimulation = obj;
	    break;
	  case cbNextSimTime:
	    obj->next = NextSimTime;
	    NextSimTime = obj;
	    break;
	  case cbError:
	    obj->next = ErrorCallbacks;
	    ErrorCallbacks = obj;
	    break;
	  case cbPLIError:
	    obj->next = PLIErrorCallbacks;
	    PLIErrorCallbacks = obj;
	    break;
	  case cbSignal:
	    obj->next = SignalCallbacks;
	    SignalCallbacks = obj;
	    signal_trapped_[data->index] = true;
	    signal(data->index, &signals_handler);
	    break;
      }

      return obj;
}

static statement_callback* make_statement_callback(p_cb_data data)
{
      __vpiScope*module = dynamic_cast<__vpiScope*>(data->obj);
      __vpiStmtNode*statement = dynamic_cast<__vpiStmtNode*>(data->obj);
      if (!data->cb_rtn) {
	    fprintf(stderr, "VPI error: cbStmt callback has no callback routine\n");
	    return 0;
      }
      if (!data->time) {
	    fprintf(stderr, "VPI error: null value passed in cb_data.time "
		    "when registering cbStmt callback\n");
	    return 0;
      }
      if (!check_callback_time(data, true)) return 0;

      if (module && module->get_type_code() == vpiModule) {
	    statement = 0;
      } else if (statement && stmt_callback_capable_(
			  statement->get_type_code())) {
	    module = 0;
      } else {
	    fprintf(stderr, "VPI error: cbStmt requires a statement or module "
		    "object\n");
	    return 0;
      }

      statement_callback*callback = new statement_callback(data, module,
							  statement);
      statement_callbacks.push_back(callback);
      vpip_statement_callbacks_active = true;

      if (statement) {
	    for (size_t idx = 0; idx < statement->code_addresses_.size(); idx += 1)
		  append_statement_dispatch_(statement->code_addresses_[idx],
					     callback, statement);
      } else {
	    for (std::unordered_map<vvp_code_t,
			     std::vector<__vpiStmtNode*> >::const_iterator cur =
			     statement_code_nodes.begin();
		 cur != statement_code_nodes.end(); ++cur) {
		  for (size_t idx = 0; idx < cur->second.size(); idx += 1) {
			__vpiStmtNode*node = cur->second[idx];
			if (!stmt_callback_capable_(node->get_type_code())
			    || stmt_module_scope_(node->scope_) != module)
			      continue;
			append_statement_dispatch_(cur->first, callback, node);
		  }
	    }
      }

      return callback;
}

static void execute_statement_callback_(statement_callback*callback,
					__vpiStmtNode*statement, vthread_t thr)
{
      if (!callback->cb_data.cb_rtn) return;

      struct t_cb_data call_data = callback->cb_data;
      call_data.reason = cbStmt;
      call_data.obj = statement;
      call_data.value = 0;
      call_data.index = 0;

      if (callback->cb_time.type == vpiSuppressTime) {
	    call_data.time = 0;
      } else {
	    callback->cb_time.low = 0;
	    callback->cb_time.high = 0;
	    callback->cb_time.real = 0.0;
	    if (callback->cb_time.type == vpiSimTime)
		  vpip_time_to_timestruct(&callback->cb_time,
					  schedule_simtime());
	    else if (callback->cb_time.type == vpiScaledRealTime)
		  callback->cb_time.real = vpip_scaled_time_from_handle(
				schedule_simtime(), statement);
	    call_data.time = &callback->cb_time;
      }

      const vpi_mode_t save_mode = vpi_mode_flag;
      vthread_t save_thread = vpip_lazy_callback_vthread;
      vpi_mode_flag = VPI_MODE_RWSYNC;
      vpip_lazy_callback_vthread = thr;
      callback->cb_data.cb_rtn(&call_data);
      vpip_lazy_callback_vthread = save_thread;
      vpi_mode_flag = save_mode;
}

void vpip_run_statement_callbacks(vvp_code_t code, vthread_t thr)
{
      if (!vpip_statement_callbacks_active) return;
      std::unordered_map<vvp_code_t,
	    std::vector<statement_dispatch_s> >::const_iterator found =
	    statement_dispatch.find(code);
      if (found == statement_dispatch.end()) return;

	  /* A callback may add or remove registrations; retain this PC's original
	     entries while that callback runs. */
      std::vector<statement_dispatch_s> dispatch = found->second;
      for (size_t idx = 0; idx < dispatch.size(); idx += 1)
	    if (dispatch[idx].callback->cb_data.cb_rtn)
		            execute_statement_callback_(dispatch[idx].callback,
					      dispatch[idx].statement, thr);
}

vpiHandle vpi_register_cb(p_cb_data data)
{
      struct __vpiCallback*obj = 0;

      assert(data);
      switch (data->reason) {

	  case cbValueChange:
	    if (data->obj && data->obj->class_member_declaration_scope())
		  return 0;
	    obj = make_value_change(data);
	    break;

	  case cbStmt:
	    obj = make_statement_callback(data);
	    break;

	  case cbForce:
	  case cbRelease:
	    obj = make_force_release(data);
	    break;

	  case cbReadOnlySynch:
	    obj = make_sync(data, true);
	    break;

	  case cbReadWriteSynch:
	    obj = make_sync(data, false);
	    break;

	  case cbAtStartOfSimTime:
	    obj = make_at_start_of_sim_time(data);
	    break;

	  case cbNBASynch:
	    obj = make_nba_sync(data);
	    break;

	  case cbAtEndOfSimTime:
	    obj = make_at_end_of_sim_time(data);
	    break;

	  case cbAfterDelay:
	    obj = make_afterdelay(data);
	    break;

	  case cbEndOfCompile:
	  case cbStartOfSimulation:
	  case cbEndOfSimulation:
	  case cbNextSimTime:
	  case cbError:
	  case cbPLIError:
	  case cbSignal:
	    obj = make_prepost(data);
	    break;

	  case cbTchkViolation:
	    obj = make_tchk_violation(data);
	    break;

	  default:
	    if (is_assertion_sys_reason_(data->reason)) {
		  simulator_callback*cb = new simulator_callback(data);
		  assertion_sys_callbacks.push_back(cb);
		  obj = cb;
		  break;
	    }
	    fprintf(stderr, "vpi error: vpi_register_cb invalid or "
		    "unsupported callback reason: %d\n",
		    (int)data->reason);
	    break;
      }

      return obj;
}

/*
 * Removing a callback doesn't really delete it right away. Instead,
 * it clears the reference to the user callback function. This causes
 * the callback to quietly reap itself.
 */
PLI_INT32 vpi_remove_cb(vpiHandle ref)
{
      struct __vpiCallback*obj = dynamic_cast<__vpiCallback*>(ref);
      assert(obj);
      return obj->remove();
}

void vpi_get_cb_info(vpiHandle ref, p_cb_data data)
{
      struct __vpiCallback*obj = dynamic_cast<__vpiCallback*>(ref);
      assert(obj && data);
      *data = obj->cb_data;
}

void callback_execute(struct __vpiCallback*cur)
{
      const vpi_mode_t save_mode = vpi_mode_flag;
      vpi_mode_flag = VPI_MODE_RWSYNC;

      assert(cur->cb_data.cb_rtn);
      set_callback_time(&cur->cb_data);
      (cur->cb_data.cb_rtn)(&cur->cb_data);

      vpi_mode_flag = save_mode;
}

/*
 * Usually there is at most one array word associated with a vvp signal, but
 * due to port collapsing, there may be more. Using a linked list to record
 * the array words minimises memory use for the most common case (no array
 * words) or next most common case (one array word).
 */
struct __vpi_array_word {
      struct __vpi_array_word* next;
      struct __vpiArray* array;
      unsigned long word;
};

struct vvp_vpi_callback::fsm_watch_s {
      explicit fsm_watch_s(vvp_signal_value&source)
      : signal(source), last_value(source.value_size(), '\0') { }

      bool read_value()
      {
	    bool changed = false;
	    for (unsigned idx = 0; idx < last_value.size(); ++idx) {
		  char bit = vvp_bit4_to_ascii(signal.value(idx));
		  char&stored = last_value[last_value.size() - 1 - idx];
		  changed |= stored != bit;
		  stored = bit;
	    }
	    return changed;
      }

      void sample(bool initial = false)
      {
	    if (!read_value() && !initial)
		  return;
	    pending_initial = false;
	    for (auto*fsm : observers) {
		  if (!fsm->enabled)
			continue;
		  auto state = fsm->states.find(last_value);
		  if (state != fsm->states.end() && !state->second) {
			state->second = true;
			++fsm->hits;
		  }
	    }
      }

      vvp_signal_value& signal;
      std::string last_value;
      std::vector<fsm_state_coverage*> observers;
      bool pending_initial = false;
};

static std::vector<vvp_vpi_callback*> fsm_initial_observers;

vvp_vpi_callback::vvp_vpi_callback()
{
      vpi_callbacks_ = 0;
      driver_activity_callbacks_ = 0;
      array_words_ = 0;
}

vvp_vpi_callback::~vvp_vpi_callback()
{
      delete fsm_watch_;
      assert(vpi_callbacks_ == 0);
      assert(driver_activity_callbacks_ == 0);
      assert(array_words_ == 0);
}

void vvp_vpi_callback::attach_as_word(vvp_array_t arr, unsigned long addr)
{
      struct __vpi_array_word*tmp = new __vpi_array_word;
      tmp->array = arr;
      tmp->word = addr;
      tmp->next = array_words_;
      array_words_ = tmp;
}

void vvp_vpi_callback::add_vpi_callback(value_callback*cb)
{
      cb->next = vpi_callbacks_;
      vpi_callbacks_ = cb;
}

void vvp_vpi_callback::add_fsm_state_observer(fsm_state_coverage*fsm,
                                             bool has_initializer)
{
      if (!fsm_watch_) {
	    auto*signal = dynamic_cast<vvp_signal_value*>(this);
	    assert(signal);
	    fsm_watch_ = new fsm_watch_s(*signal);
      }
      if (has_initializer && !fsm_watch_->pending_initial) {
	    /* Detect changes from the storage default without recording it
	       as the initial state of a variable with an initializer. */
	    fsm_watch_->read_value();
	    fsm_watch_->pending_initial = true;
	    fsm_initial_observers.push_back(this);
      }
      fsm_watch_->observers.push_back(fsm);
}

void vvp_vpi_callback::sample_fsm_initial_states()
{
      for (auto*filter : fsm_initial_observers)
	    if (filter->fsm_watch_->pending_initial)
		  filter->fsm_watch_->sample(true);
      fsm_initial_observers.clear();
}

void vvp_vpi_callback::add_driver_activity_callback(value_callback*cb)
{
      cb->next = driver_activity_callbacks_;
      driver_activity_callbacks_ = cb;
}

#ifdef CHECK_WITH_VALGRIND
void vvp_vpi_callback::clear_all_callbacks()
{
      while (vpi_callbacks_) {
	    value_callback *tmp = dynamic_cast<value_callback*>
	                            (vpi_callbacks_->next);
	    delete vpi_callbacks_;
	    vpi_callbacks_ = tmp;
      }
      while (driver_activity_callbacks_) {
            value_callback *tmp = dynamic_cast<value_callback*>(
                  driver_activity_callbacks_->next);
            delete driver_activity_callbacks_;
            driver_activity_callbacks_ = tmp;
      }
      while (array_words_) {
	    struct __vpi_array_word*tmp = array_words_->next;
	    delete array_words_;
	    array_words_ = tmp;
      }
}
#endif

void vvp_net_fil_t::attach_toggle_point(vvp_toggle_point&point)
{
      point.next = toggle_points_;
      toggle_points_ = &point;
      const vvp_signal_value&signal = *as_signal_value();
      for (unsigned bit = 0; bit < point.seen_zero.size(); ++bit)
	    point.sample(bit, signal.value(bit));
}

void vvp_net_fil_t::sample_toggle_value(unsigned base, unsigned width,
				       const vvp_vector4_t&value)
{
      if (!toggle_points_) return;
      for (auto*point = toggle_points_; point; point = point->next) {
	    if (!point->collecting)
		  continue;
	    for (unsigned bit = base; bit < base + width; ++bit) {
		  if (bit < value.size() && bit < point->seen_zero.size())
			point->sample(bit, value.value(bit));
	    }
      }
}

void vvp_net_fil_t::run_vector_callbacks(unsigned base, unsigned width,
					const vvp_vector2_t*force_write)
{
      if (toggle_points_) {
	    const vvp_signal_value&signal = *as_signal_value();
	    for (auto*point = toggle_points_; point; point = point->next) {
		  if (!point->collecting)
			continue;
		  for (unsigned bit = base; bit < base + width; ++bit) {
			if (force_write ? force_write->value(bit) : !test_force_mask(bit))
			      point->sample(bit, signal.value(bit));
		  }
	    }
      }
      run_vpi_callbacks_in_boundary();
}

void vvp_vpi_callback::run_vpi_callbacks_in_boundary()
{
      /* Sample the effective value before user callbacks can change it. */
      if (fsm_watch_)
	    fsm_watch_->sample();
      if (vpi_callbacks_ == 0 && array_words_ == 0)
	    return;

      struct boundary_s {
	    boundary_s() { vvp_event_callback_begin(); }
	    ~boundary_s() { vvp_event_callback_end(); }
      } boundary;
      run_vpi_callbacks();
}

/*
 * A vvp_fun_signal uses this method to run its callbacks whenever it
 * has a value change. If the cb_rtn is non-nil, then call the
 * callback function. If the cb_rtn pointer is nil, then the object
 * has been marked for deletion. Free it.
 */
void vvp_vpi_callback::run_vpi_callbacks()
{
      struct __vpi_array_word*array_word = array_words_;
      while (array_word) {
	    array_word->array->word_change(array_word->word);
	    array_word = array_word->next;
      }

      value_callback *next = vpi_callbacks_;
      value_callback *prev = 0;

      while (next) {
	    value_callback*cur = next;
	    next = dynamic_cast<value_callback*>(cur->next);

	    if (cur->cb_data.cb_rtn != 0) {
		    // M12B-fr: force/release callbacks share this
		    // attachment list but fire only from
		    // run_force_callbacks(), never on value changes.
		  if (cur->cb_data.reason == cbForce
		      || cur->cb_data.reason == cbRelease) {
			prev = cur;
			continue;
		  }
		  if (cur->test_value_callback_ready()) {
			if (cur->cb_data.value &&
			    cur->cb_data.value->format != vpiSuppressVal) {
			      __vpiSignal*view = dynamic_cast<__vpiSignal*>(
			            cur->cb_data.obj);
			      if (cur->cb_data.obj &&
			          (cur->cb_data.obj->get_type_code() == vpiBitSelect ||
			           cur->cb_data.obj->get_type_code() == vpiPartSelect ||
			           cur->cb_data.obj->get_type_code() == vpiIndexedPartSelect ||
			           (view && view->packed_parent)))
			            cur->cb_data.obj->vpi_get_value(cur->cb_data.value);
			      else
			            get_value(cur->cb_data.value);
			}

			callback_execute(cur);
		  }
		  prev = cur;

	    } else if (prev == 0) {

		  vpi_callbacks_ = next;
		  cur->next = 0;
		  delete cur;

	    } else {
		  assert(prev->next == cur);
		  prev->next = next;
		  cur->next = 0;
		  delete cur;
	    }
      }
}

/* EVCD observes resolver input activity because its state alphabet encodes
 * the number and hierarchy side of active drivers. Keep this private list
 * separate from ordinary cbValueChange callbacks: a driver-count-only
 * transition is not a value change for general VPI clients. */
void vvp_vpi_callback::run_driver_activity_callbacks()
{
      value_callback *next = driver_activity_callbacks_;
      value_callback *prev = 0;

      while (next) {
            value_callback *cur = next;
            next = dynamic_cast<value_callback*>(cur->next);

            if (cur->cb_data.cb_rtn != 0) {
                  if (cur->test_value_callback_ready()) {
                        if (cur->cb_data.value) get_value(cur->cb_data.value);
                        callback_execute(cur);
                  }
                  prev = cur;
            } else if (prev == 0) {
                  driver_activity_callbacks_ = next;
                  cur->next = 0;
                  delete cur;
            } else {
                  assert(prev->next == cur);
                  prev->next = next;
                  cur->next = 0;
                  delete cur;
            }
      }
}

extern "C" vpiHandle vpip_register_driver_activity_cb(p_cb_data data)
{
      struct __vpiSignal *sig;
      vvp_net_fil_t *filter;
      resolv_core *resolver;
      value_callback *obj;

      if (!data || data->reason != cbValueChange ||
          !check_callback_time(data, true) || !data->obj)
            return 0;
      sig = dynamic_cast<__vpiSignal*>(data->obj);
      if (!sig || !sig->node) return 0;
      filter = dynamic_cast<vvp_net_fil_t*>(sig->node->fil);
      resolver = dynamic_cast<resolv_core*>(sig->node->fun);
      auto*endpoint = dynamic_cast<vvp_island_port*>(sig->node->fun);
      if (!filter || (!resolver && (!endpoint || !endpoint->evcd))) return 0;

      obj = new value_callback(data);
      filter->add_driver_activity_callback(obj);
      if (resolver)
	    resolver->enable_driver_activity_notifications();
      else
	    endpoint->island()->watch_evcd(sig->node);
      return obj;
}

/*
 * M12B-fr: fire cbForce/cbRelease callbacks attached to this object.
 * Walks the same list as run_vpi_callbacks() but selects only entries
 * registered with the matching reason, and fires them unconditionally
 * (IEEE 1800-2017 38.36.1: the callback occurs at the time the force
 * or release is applied; a re-force of an identical value still
 * reports). Cancelled entries (nil cb_rtn) are reaped exactly like
 * the value-change walker does.
 */
void vvp_vpi_callback::run_force_callbacks(int reason)
{
      run_force_callbacks_(reason, 0, false, 0, 0);
}

void vvp_vpi_callback::run_force_callbacks(int reason,
                                            const vvp_vector2_t&mask)
{
      run_force_callbacks_(reason, &mask, false, 0, 0);
}

void vvp_vpi_callback::run_force_callbacks(int reason, unsigned base,
                                            unsigned width)
{
      run_force_callbacks_(reason, 0, true, base, width);
}

void vvp_vpi_callback::run_force_callbacks_(int reason,
                                             const vvp_vector2_t*mask,
                                             bool have_range, unsigned base,
                                             unsigned width)
{
      value_callback *next = vpi_callbacks_;
      value_callback *prev = 0;

      while (next) {
	    value_callback*cur = next;
	    next = dynamic_cast<value_callback*>(cur->next);

	    if (cur->cb_data.cb_rtn != 0) {
		  bool overlaps = true;
		  if (cur->force_range_valid && mask) {
			overlaps = false;
			uint64_t end = static_cast<uint64_t>(cur->force_base)
			      + cur->force_width;
			for (uint64_t idx = cur->force_base;
			     idx < end && idx < mask->size(); idx += 1) {
			      if (mask->value(static_cast<unsigned>(idx))) {
				    overlaps = true;
				    break;
			      }
			}
		  } else if (cur->force_range_valid && have_range) {
			uint64_t cb_end = static_cast<uint64_t>(cur->force_base)
			      + cur->force_width;
			uint64_t use_end = static_cast<uint64_t>(base) + width;
			overlaps = cur->force_base < use_end && base < cb_end;
		  }
		  if (cur->cb_data.reason == reason && overlaps) {
			if (cur->cb_data.value &&
			    cur->cb_data.value->format != vpiSuppressVal) {
			      __vpiSignal*view = dynamic_cast<__vpiSignal*>(
			            cur->cb_data.obj);
			      if (view && view->packed_parent)
			            view->vpi_get_value(cur->cb_data.value);
			      else
			            get_value(cur->cb_data.value);
			}
			vpiHandle saved_obj = cur->cb_data.obj;
			if (current_force_statement)
			      cur->cb_data.obj = current_force_statement;
			callback_execute(cur);
			cur->cb_data.obj = saved_obj;
		  }
		  prev = cur;

	    } else if (prev == 0) {
		  vpi_callbacks_ = next;
		  cur->next = 0;
		  delete cur;

	    } else {
		  assert(prev->next == cur);
		  prev->next = next;
		  cur->next = 0;
		  delete cur;
	    }
      }
}

void vvp_signal_value::get_signal_value(struct t_vpi_value*vp)
{
      switch (vp->format) {
	  case vpiScalarVal:
	    // This works because vvp_bit4_t has the same encoding
	    // as a scalar value! See vpip_vec4_get_value() for a
	    // more robust method.
	    vp->value.scalar = value(0);
	    break;

	  case vpiBinStrVal:
	  case vpiOctStrVal:
	  case vpiDecStrVal:
	  case vpiHexStrVal:
	  case vpiIntVal:
	  case vpiVectorVal:
	  case vpiStringVal:
	  case vpiRealVal: {
	    unsigned wid = value_size();
	    vvp_vector4_t vec4(wid);
	    for (unsigned idx = 0; idx < wid; idx += 1) {
		  vec4.set_bit(idx, value(idx));
	    }
	    vpip_vec4_get_value(vec4, wid, false, vp);
	    break;
	  }

	  case vpiSuppressVal:
	    break;

	  default:
	    fprintf(stderr, "vpi_callback: value "
		    "format %d not supported (fun_signal)\n",
		    (int)vp->format);
      }
}

static void real_signal_value(struct t_vpi_value*vp, double rval)
{
      static const size_t RBUF_SIZE = 64 + 1;
      char*rbuf = static_cast<char *>(need_result_buf(RBUF_SIZE, RBUF_VAL));

      switch (vp->format) {
	  case vpiObjTypeVal:
	    vp->format = vpiRealVal;
	    // fallthrough
	  case vpiRealVal:
	    vp->value.real = rval;
	    break;

	  case vpiIntVal:
	      /* NaN or +/- infinity are translated as 0. */
	    if (rval != rval || (rval && (rval == 0.5*rval))) {
		  rval = 0.0;
	    } else {
		  rval = std::round(rval);
	    }
	    vp->value.integer = (PLI_INT32)rval;
	    break;

	  case vpiDecStrVal:
	    if (std::isnan(rval))
		  snprintf(rbuf, RBUF_SIZE, "%s", "nan");
	    else
		  snprintf(rbuf, RBUF_SIZE, "%0.0f", std::round(rval));
	    vp->value.str = rbuf;
	    break;

	  case vpiHexStrVal:
	    snprintf(rbuf, RBUF_SIZE, "%" PRIx64, vlg_round_to_u64(rval));
	    vp->value.str = rbuf;
	    break;

	  case vpiOctStrVal:
	    snprintf(rbuf, RBUF_SIZE, "%" PRIo64, vlg_round_to_u64(rval));
	    vp->value.str = rbuf;
	    break;

	  case vpiBinStrVal: {
		uint64_t val = vlg_round_to_u64(rval);
		unsigned len = 0;

		while (val > 0) {
		      len += 1;
		      val /= 2;
		}

		val = vlg_round_to_u64(rval);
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

	  case vpiSuppressVal:
	    break;

	  case vpiStringVal:
	  case vpiStrengthVal:
	  case vpiVectorVal:
	    /* String, strength and vector formats are not defined for a real
	       value; report them as suppressed so callers such as $display can
	       warn instead of returning the raw default buffer. */
	    vp->format = vpiSuppressVal;
	    vp->value.str = 0;
	    break;

	  default:
	    fprintf(stderr, "vpi_callback: value "
		    "format %d not supported (fun_signal_real)\n",
		    (int)vp->format);
      }
}

void vvp_fun_signal_real_aa::get_signal_value(struct t_vpi_value*vp)
{
      real_signal_value(vp, real_value());
}

void vvp_wire_real::get_signal_value(struct t_vpi_value*vp)
{
      real_signal_value(vp, real_value());
}

void vvp_fun_signal_string_aa::get_signal_value(struct t_vpi_value*)
{
      assert(0);
}
#if 0
void vvp_wire_string::get_signal_value(struct t_vpi_value*vp)
{
      assert(0);
}
#endif
void vvp_wire_vec4::get_value(struct t_vpi_value*val)
{
      get_signal_value(val);
}

void vvp_wire_vec8::get_value(struct t_vpi_value*val)
{
      get_signal_value(val);
}

void vvp_wire_real::get_value(struct t_vpi_value*val)
{
      get_signal_value(val);
}
#if 0
void vvp_wire_string::get_value(struct t_vpi_value*val)
{
      assert(0);
}
#endif
