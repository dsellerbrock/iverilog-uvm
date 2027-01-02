/*
 * Copyright (c) 2019-2026 Martin Whitaker (icarus@martin-whitaker.me.uk)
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

#include "vpi_user.h"
#include <assert.h>

static vpip_routines_s*vpip_routines = 0;

// callback related

vpiHandle vpi_register_cb(p_cb_data data)
{
      assert(vpip_routines);
      return vpip_routines->register_cb(data);
}
PLI_INT32 vpi_remove_cb(vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->remove_cb(ref);
}

vpiHandle vpi_register_systf(const struct t_vpi_systf_data*ss)
{
      assert(vpip_routines);
      return vpip_routines->register_systf(ss);
}
void vpi_get_systf_info(vpiHandle obj, p_vpi_systf_data data)
{
      assert(vpip_routines);
      vpip_routines->get_systf_info(obj, data);
}

// for obtaining handles

vpiHandle vpi_handle_by_name(const char*name, vpiHandle scope)
{
      assert(vpip_routines);
      return vpip_routines->handle_by_name(name, scope);
}
vpiHandle vpi_handle_by_index(vpiHandle ref, PLI_INT32 idx)
{
      assert(vpip_routines);
      return vpip_routines->handle_by_index(ref, idx);
}
vpiHandle vpi_handle_multi(PLI_INT32 type, vpiHandle ref1, vpiHandle ref2)
{
      assert(vpip_routines);
      return vpip_routines->handle_multi(type, ref1, ref2);
}

// for traversing relationships

vpiHandle vpi_handle(PLI_INT32 type, vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->handle(type, ref);
}
vpiHandle vpi_iterate(PLI_INT32 type, vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->iterate(type, ref);
}
vpiHandle vpi_scan(vpiHandle iter)
{
      assert(vpip_routines);
      return vpip_routines->scan(iter);
}

// for processing properties

PLI_INT32 vpi_get(int property, vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->get(property, ref);
}
PLI_INT64 vpi_get64(int property, vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->get64(property, ref);
}
char*vpi_get_str(PLI_INT32 property, vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->get_str(property, ref);
}

// delay processing

void vpi_get_delays(vpiHandle expr, p_vpi_delay delays)
{
      assert(vpip_routines);
      vpip_routines->get_delays(expr, delays);
}
void vpi_put_delays(vpiHandle expr, p_vpi_delay delays)
{
      assert(vpip_routines);
      vpip_routines->put_delays(expr, delays);
}

// value processing

void vpi_get_value(vpiHandle expr, p_vpi_value value)
{
      assert(vpip_routines);
      vpip_routines->get_value(expr, value);
}
vpiHandle vpi_put_value(vpiHandle obj, p_vpi_value value, p_vpi_time when, PLI_INT32 flags)
{
      assert(vpip_routines);
      return vpip_routines->put_value(obj, value, when, flags);
}

// time processing

void vpi_get_time(vpiHandle obj, s_vpi_time*t)
{
      assert(vpip_routines);
      vpip_routines->get_time(obj, t);
}

// data processing

void*vpi_get_userdata(vpiHandle obj)
{
      assert(vpip_routines);
      return vpip_routines->get_userdata(obj);
}
PLI_INT32 vpi_put_userdata(vpiHandle obj, void*data)
{
      assert(vpip_routines);
      return vpip_routines->put_userdata(obj, data);
}
PLI_INT32 vpi_get_data(PLI_INT32 id, PLI_BYTE8*dataLoc, PLI_INT32 numOfBytes)
{
      assert(vpip_routines);
      return vpip_routines->get_data(id, dataLoc, numOfBytes);
}
PLI_INT32 vpi_put_data(PLI_INT32 id, PLI_BYTE8*dataLoc, PLI_INT32 numOfBytes)
{
      assert(vpip_routines);
      return vpip_routines->put_data(id, dataLoc, numOfBytes);
}

// I/O routines

PLI_UINT32 vpi_mcd_open(char*name)
{
      assert(vpip_routines);
      return vpip_routines->mcd_open(name);
}
PLI_UINT32 vpi_mcd_close(PLI_UINT32 mcd)
{
      assert(vpip_routines);
      return vpip_routines->mcd_close(mcd);
}
PLI_INT32 vpi_mcd_flush(PLI_UINT32 mcd)
{
      assert(vpip_routines);
      return vpip_routines->mcd_flush(mcd);
}
char*vpi_mcd_name(PLI_UINT32 mcd)
{
      assert(vpip_routines);
      return vpip_routines->mcd_name(mcd);
}
PLI_INT32 vpi_mcd_printf(PLI_UINT32 mcd, const char*fmt, ...)
{
      va_list ap;
      va_start(ap, fmt);
      assert(vpip_routines);
      PLI_INT32 rv = vpip_routines->mcd_vprintf(mcd, fmt, ap);
      va_end(ap);
      return rv;
}
PLI_INT32 vpi_mcd_vprintf(PLI_UINT32 mcd, const char*fmt, va_list ap)
{
      assert(vpip_routines);
      return vpip_routines->mcd_vprintf(mcd, fmt, ap);
}

PLI_INT32 vpi_flush(void)
{
      assert(vpip_routines);
      return vpip_routines->flush();
}
PLI_INT32 vpi_printf(const char*fmt, ...)
{
      va_list ap;
      va_start(ap, fmt);
      assert(vpip_routines);
      PLI_INT32 rv = vpip_routines->vprintf(fmt, ap);
      va_end(ap);
      return rv;
}
PLI_INT32 vpi_vprintf(const char*fmt, va_list ap)
{
      assert(vpip_routines);
      return vpip_routines->vprintf(fmt, ap);
}

// utility routines

PLI_INT32 vpi_chk_error(p_vpi_error_info info)
{
      assert(vpip_routines);
      return vpip_routines->chk_error(info);
}
PLI_INT32 vpi_compare_objects(vpiHandle obj1, vpiHandle obj2)
{
      assert(vpip_routines);
      return vpip_routines->compare_objects(obj1, obj2);
}
PLI_INT32 vpi_free_object(vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->free_object(ref);
}
PLI_INT32 vpi_release_handle(vpiHandle ref)
{
      assert(vpip_routines);
      return vpip_routines->release_handle(ref);
}
PLI_INT32 vpi_get_vlog_info(p_vpi_vlog_info info)
{
      assert(vpip_routines);
      return vpip_routines->get_vlog_info(info);

}

// control routines

PLI_INT32 vpi_control(PLI_INT32 operation, ...)
{
      va_list ap;
      va_start(ap, operation);
      assert(vpip_routines);
      PLI_INT32 r = vpip_routines->vcontrol(operation, ap);
      va_end(ap);
      return r;
}
PLI_INT32 vpi_sim_control(PLI_INT32 operation, ...)
{
      va_list ap;
      va_start(ap, operation);
      assert(vpip_routines);
      PLI_INT32 r = vpip_routines->vcontrol(operation, ap);
      va_end(ap);
      return r;
}

vpiHandle vpi_handle_by_multi_index(vpiHandle ref, PLI_INT32 num_index,
                                    PLI_INT32 *index_array)
{
      if (num_index < 0 || (num_index && !index_array)) return 0;
      for (PLI_INT32 idx = 0; idx < num_index; idx++) {
            ref = vpi_handle_by_index(ref, index_array[idx]);
            if (!ref) return 0;
      }
      return ref;
}

/* The Annex L compatibility entry points (IEEE 1800-2023 36.12.2.1). MODE
   is the VPIP_COMPAT_* number of vvp/vpi_priv.h. Only vpi_get, vpi_get_str
   and vpi_iterate depend on the mode. */
#define VPIP_COMPAT_ENTRY_POINTS(SUFFIX, MODE)                                \
PLI_INT32 vpi_compare_objects_##SUFFIX(vpiHandle obj1, vpiHandle obj2)       \
{ return vpi_compare_objects(obj1, obj2); }                                   \
PLI_INT32 vpi_control_##SUFFIX(PLI_INT32 operation, ...)                     \
{                                                                             \
      va_list ap;                                                             \
      va_start(ap, operation);                                                \
      assert(vpip_routines);                                                  \
      PLI_INT32 r = vpip_routines->vcontrol(operation, ap);                   \
      va_end(ap);                                                             \
      return r;                                                               \
}                                                                             \
PLI_INT32 vpi_get_##SUFFIX(PLI_INT32 property, vpiHandle ref)                \
{                                                                             \
      assert(vpip_routines);                                                  \
      return vpip_routines->compat_get(MODE, property, ref);                  \
}                                                                             \
char* vpi_get_str_##SUFFIX(PLI_INT32 property, vpiHandle ref)                \
{                                                                             \
      assert(vpip_routines);                                                  \
      return vpip_routines->compat_get_str(MODE, property, ref);              \
}                                                                             \
void vpi_get_value_##SUFFIX(vpiHandle expr, p_vpi_value value)               \
{ vpi_get_value(expr, value); }                                               \
vpiHandle vpi_handle_##SUFFIX(PLI_INT32 type, vpiHandle ref)                 \
{ return vpi_handle(type, ref); }                                             \
vpiHandle vpi_handle_by_index_##SUFFIX(vpiHandle ref, PLI_INT32 idx)         \
{ return vpi_handle_by_index(ref, idx); }                                     \
vpiHandle vpi_handle_by_multi_index_##SUFFIX(vpiHandle ref,                  \
                                             PLI_INT32 num_index,            \
                                             PLI_INT32 *index_array)         \
{ return vpi_handle_by_multi_index(ref, num_index, index_array); }            \
vpiHandle vpi_handle_by_name_##SUFFIX(const char* name, vpiHandle scope)     \
{ return vpi_handle_by_name(name, scope); }                                   \
vpiHandle vpi_handle_multi_##SUFFIX(PLI_INT32 type, vpiHandle ref1,          \
                                    vpiHandle ref2)                          \
{ return vpi_handle_multi(type, ref1, ref2); }                                \
vpiHandle vpi_iterate_##SUFFIX(PLI_INT32 type, vpiHandle ref)                \
{                                                                             \
      assert(vpip_routines);                                                  \
      return vpip_routines->compat_iterate(MODE, type, ref);                  \
}                                                                             \
vpiHandle vpi_put_value_##SUFFIX(vpiHandle obj, p_vpi_value value,           \
                                 p_vpi_time when, PLI_INT32 flags)           \
{ return vpi_put_value(obj, value, when, flags); }                            \
vpiHandle vpi_register_cb_##SUFFIX(p_cb_data data)                           \
{ return vpi_register_cb(data); }                                             \
vpiHandle vpi_scan_##SUFFIX(vpiHandle iter)                                  \
{ return vpi_scan(iter); }

VPIP_COMPAT_ENTRY_POINTS(1364v1995, 0)
VPIP_COMPAT_ENTRY_POINTS(1364v2001, 1)
VPIP_COMPAT_ENTRY_POINTS(1364v2005, 2)
VPIP_COMPAT_ENTRY_POINTS(1800v2005, 3)
VPIP_COMPAT_ENTRY_POINTS(1800v2009, 4)
VPIP_COMPAT_ENTRY_POINTS(1800v2012, 5)

// proposed standard extensions

PLI_INT32 vpi_fopen(const char*name, const char*mode)
{
      assert(vpip_routines);
      return vpip_routines->fopen(name, mode);
}
FILE*vpi_get_file(PLI_INT32 fd)
{
      assert(vpip_routines);
      return vpip_routines->get_file(fd);
}

// Icarus extensions

s_vpi_vecval vpip_calc_clog2(vpiHandle arg)
{
      assert(vpip_routines);
      return vpip_routines->calc_clog2(arg);
}
void vpip_count_drivers(vpiHandle ref, unsigned idx, unsigned counts[4])
{
      assert(vpip_routines);
      vpip_routines->count_drivers(ref, idx, counts);
}
vpiHandle vpip_register_driver_activity_cb(p_cb_data data)
{
      assert(vpip_routines);
      return vpip_routines->register_driver_activity_cb(data);
}
int vpip_get_port_component(vpiHandle ref, unsigned idx, const char **name,
                            unsigned *width, int *left, int *right,
                            vpiHandle *fixture, unsigned *fixture_base,
                            int *fixture_connected, vpiHandle *dut,
                            int *dut_connected)
{
      assert(vpip_routines);
      return vpip_routines->get_port_component(
            ref, idx, name, width, left, right, fixture, fixture_base,
            fixture_connected, dut, dut_connected);
}
int vpip_sample_evcd_inout(vpiHandle ref, unsigned component, unsigned bit,
                          s_vpi_strengthval strengths[2],
                          unsigned active[2], unsigned present[2])
{
      assert(vpip_routines);
      return vpip_routines->sample_evcd_inout(ref, component, bit, strengths,
                                             active, present);
}
void vpip_format_strength(char*str, s_vpi_value*value, unsigned bit)
{
      assert(vpip_routines);
      vpip_routines->format_strength(str, value, bit);
}
void vpip_make_systf_system_defined(vpiHandle ref)
{
      assert(vpip_routines);
      vpip_routines->make_systf_system_defined(ref);
}

void vpip_register_assertion(PLI_INT32 idx, const char*name, const char*file,
                             PLI_INT32 line, vpiHandle scope,
                             PLI_INT32 depth_arg, PLI_INT32 flags,
                             PLI_INT32 assertion_kind, PLI_INT32 inst_kind,
                             const char*inst_name, PLI_INT32 control_type,
                             const char*property_graph,
                             const char*source_graph)
{
      assert(vpip_routines);
      vpip_routines->register_assertion(idx, name, file, line, scope,
                                        depth_arg, flags, assertion_kind,
                                        inst_kind, inst_name, control_type,
                                        property_graph, source_graph);
}

void vpip_register_assertion_range(PLI_INT32 idx, PLI_INT32 start_line,
                                   PLI_INT32 start_column,
                                   PLI_INT32 end_line, PLI_INT32 end_column,
                                   vpiHandle scope)
{
      assert(vpip_routines);
      vpip_routines->register_assertion_range(idx, start_line, start_column,
                                              end_line, end_column, scope);
}

void vpip_assertion_report_all(PLI_INT32 reason)
{
      if (vpip_routines->assertion_report_all)
	    vpip_routines->assertion_report_all(reason);
}

void vpip_assertion_report(PLI_INT32 idx, PLI_INT32 reason, vpiHandle scope)
{
      assert(vpip_routines);
      vpip_routines->assertion_report(idx, reason, scope);
}

void vpip_assertion_clock(PLI_INT32 idx, vpiHandle scope)
{
      assert(vpip_routines);
      vpip_routines->assertion_clock(idx, scope);
}

void vpip_assertion_report_age(PLI_INT32 idx, PLI_INT32 reason,
                               vpiHandle scope, PLI_INT32 age, PLI_INT32 row)
{
      assert(vpip_routines);
      vpip_routines->assertion_report_age(idx, reason, scope, age, row);
}

PLI_UINT64 vpip_assertion_cohort(PLI_INT32 idx, vpiHandle scope,
                                PLI_INT32 op, PLI_INT32 reason)
{
      assert(vpip_routines);
      return vpip_routines->assertion_cohort(idx, scope, op, reason);
}

void vpip_assertion_report_at(PLI_INT32 idx, PLI_INT32 reason, vpiHandle scope,
			      const s_vpi_time*source)
{
      assert(vpip_routines);
      vpip_routines->assertion_report_at(idx, reason, scope, source);
}

void vpip_assertion_step_row(PLI_INT32 idx, vpiHandle scope, PLI_INT32 row,
                             PLI_INT32 reason, PLI_INT32 from, PLI_INT32 to,
                             PLI_INT32 n, const char*const*files,
                             const PLI_INT32*lines, const char*const*texts)
{
      assert(vpip_routines);
      vpip_routines->assertion_step_row(idx, scope, row, reason, from, to, n,
                                        files, lines, texts);
}

void vpip_assertion_step(PLI_INT32 idx, vpiHandle scope, PLI_INT32 row,
                         PLI_INT32 age, PLI_INT32 serial)
{
      assert(vpip_routines);
      vpip_routines->assertion_step(idx, scope, row, age, serial);
}

void vpip_assertion_step_row_expr(PLI_INT32 idx, vpiHandle scope,
                                  PLI_INT32 row, PLI_INT32 index,
                                  vpiHandle expr)
{
      assert(vpip_routines);
      if (!vpip_routines->assertion_step_row_expr) return;
      vpip_routines->assertion_step_row_expr(idx, scope, row, index, expr);
}

void vpip_assertion_nfa(PLI_INT32 idx, vpiHandle scope, PLI_INT32 nstates,
                        PLI_INT32 start, PLI_INT32 accept, PLI_INT32 nguards,
                        const char*const*files, const PLI_INT32*lines,
                        const char*const*texts, PLI_INT32 nwords,
                        const PLI_INT32*words)
{
      assert(vpip_routines);
      vpip_routines->assertion_nfa(idx, scope, nstates, start, accept,
                                   nguards, files, lines, texts, nwords,
                                   words);
}

void vpip_assertion_nfa_guard(PLI_INT32 idx, vpiHandle scope,
                              PLI_INT32 guard, vpiHandle expr)
{
      assert(vpip_routines);
      vpip_routines->assertion_nfa_guard(idx, scope, guard, expr);
}

void vpip_assertion_nfa_step(PLI_INT32 idx, vpiHandle scope, PLI_INT32 serial,
                             const char*pre, const char*nx, const char*guards,
                             PLI_INT32 ob)
{
      assert(vpip_routines);
      vpip_routines->assertion_nfa_step(idx, scope, serial, pre, nx, guards,
                                        ob);
}

void vpip_assertion_nfa_failure(PLI_INT32 idx, vpiHandle scope, PLI_INT32 record,
                                const char*pre, const char*guards,
                                const s_vpi_time*start)
{
      assert(vpip_routines);
      vpip_routines->assertion_nfa_failure(idx, scope, record, pre, guards, start);
}

void vpip_assertion_nexttime(vpiHandle callh, PLI_INT32 op)
{
      assert(vpip_routines);
      vpip_routines->assertion_nexttime(callh, op);
}

PLI_INT32 vpip_assertion_serial(PLI_INT32 idx, vpiHandle scope)
{
      assert(vpip_routines);
      return vpip_routines->assertion_serial(idx, scope);
}

PLI_INT32 vpip_assertion_cb_active(void)
{
      assert(vpip_routines);
      return vpip_routines->assertion_cb_active();
}

vpiHandle vpi_register_assertion_cb(vpiHandle assertion, PLI_INT32 reason,
                                    vpi_assertion_cb_func cb_rtn,
                                    PLI_BYTE8*user_data)
{
      assert(vpip_routines);
      return vpip_routines->register_assertion_cb(assertion, reason,
                                                  cb_rtn, user_data);
}
void vpip_mcd_rawwrite(PLI_UINT32 mcd, const char*buf, size_t count)
{
      assert(vpip_routines);
      vpip_routines->mcd_rawwrite(mcd, buf, count);
}
int vpip_object_urandom(const PLI_INT32*seed, unsigned int*val)
{
      assert(vpip_routines);
      return vpip_routines->object_urandom(seed, val);
}
void vpip_print_stacktrace(const char*call_file, long call_line)
{
      assert(vpip_routines);
      vpip_routines->print_stacktrace(call_file, call_line);
}
void vpip_print_finish_stats(void)
{
      assert(vpip_routines);
      vpip_routines->print_finish_stats();
}
void vpip_register_immediate_cover(PLI_INT32 source_id, const char*name,
                                   const char*file, PLI_INT32 line,
                                   PLI_INT32 start_line,
                                   PLI_INT32 start_column,
                                   PLI_INT32 end_line,
                                   PLI_INT32 end_column,
                                   vpiHandle scope)
{
      assert(vpip_routines);
      vpip_routines->register_immediate_cover(source_id, name, file, line,
                                              start_line, start_column,
                                              end_line, end_column, scope);
}
void vpip_report_immediate_cover(PLI_INT32 source_id, PLI_INT32 success,
                                 vpiHandle scope)
{
      assert(vpip_routines);
      vpip_routines->report_immediate_cover(source_id, success, scope);
}
void vpip_report_immediate_assertion(PLI_INT32 source_id, PLI_INT32 success,
                                     vpiHandle scope, vpiHandle fail_expr)
{
      assert(vpip_routines);
      vpip_routines->report_immediate_assertion(source_id, success, scope,
                                               fail_expr);
}
PLI_INT32 vpip_assertion_control(PLI_INT32 ctl, PLI_INT32 atype,
                                 PLI_INT32 dtype, PLI_INT32 levels,
                                 const char*const*selectors, PLI_INT32 nsel)
{
      assert(vpip_routines);
      return vpip_routines->assertion_control(ctl, atype, dtype, levels,
                                              selectors, nsel);
}
PLI_INT32 vpip_assertion_state(vpiHandle scope, PLI_INT32 space,
                               PLI_INT32 id, PLI_INT32 what)
{
      assert(vpip_routines);
      return vpip_routines->assertion_state(scope, space, id, what);
}
void vpip_proc_assert_enqueue(PLI_INT32 pid, vpiHandle callh)
{
      assert(vpip_routines);
      vpip_routines->proc_assert_enqueue(pid, callh);
}
void vpip_proc_assert_cap(vpiHandle callh)
{
      assert(vpip_routines);
      vpip_routines->proc_assert_cap(callh);
}
void vpip_register_proc_assertion(PLI_INT32 idx, PLI_INT32 pid,
                                  PLI_INT32 each, vpiHandle scope)
{
      assert(vpip_routines);
      vpip_routines->register_proc_assertion(idx, pid, each, scope);
}
void vpip_set_return_value(int value)
{
      assert(vpip_routines);
      vpip_routines->set_return_value(value);
}
int vpip_covgrp_db(int op, const char*name)
{
      assert(vpip_routines);
      return vpip_routines->covgrp_db(op, name);
}

PLI_INT32 vpip_assertion_coverage(PLI_INT32 op, PLI_INT32 hierarchical,
				 vpiHandle instance, const char*definition)
{
      assert(vpip_routines);
      return vpip_routines->assertion_coverage(op, hierarchical, instance, definition);
}

PLI_INT32 vpip_coverage_snapshot(PLI_INT32 save, PLI_INT32 type, const char*name)
{
      assert(vpip_routines);
      return vpip_routines->coverage_snapshot(save, type, name);
}

int vpip_toggle_coverage(int op, int hierarchy, vpiHandle target,
                         const char*definition)
{
      assert(vpip_routines);
      return vpip_routines->toggle_coverage(op, hierarchy, target, definition);
}

int vpip_stmt_coverage(int op, int hierarchy, vpiHandle instance,
                       const char*definition)
{
      assert(vpip_routines);
      return vpip_routines->stmt_coverage(op, hierarchy, instance, definition);
}

DLLEXPORT PLI_UINT32 vpip_set_callback(vpip_routines_s*routines, PLI_UINT32 version)
{
      if (version != vpip_routines_version)
            return 0;

      vpip_routines = routines;
      return 1;
}

#else

void __libvpi_c_dummy_function(void)
{
}

#endif
