/* Probe activation-bound automatic objects returned by vpi_iterate
   (vpiAutomatics, frame) (IEEE 1800-2017 37.41, IEEE 1800-2023 37.43). */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>
#ifndef vpiAutomatics
#define vpiAutomatics 136
#endif
#ifndef vpiNamedEventArray
#define vpiNamedEventArray 129
#endif

static int checks = 0, fails = 0;
static vpiHandle outer_frame, outer_local, outer_arr_word, outer_iter;
static vpiHandle fresh_frame, fresh_local, fresh_arr_word;
static vpiHandle waiter_frame[2], waiter_event[2], waiter_arr_word[2];
static int recursive_seen = 0, fresh_seen = 0, retired_seen = 0;

static void check(int cond, const char* tag, const char* what) {
  checks++;
  if (!cond) { fails++; vpi_printf("FAIL %s: %s\n", tag, what); }
}
static void get_arg(vpiHandle call, unsigned n, char*out, size_t outsz) {
  out[0] = 0;
  vpiHandle it = vpi_iterate(vpiArgument, call), a;
  unsigned i = 0;
  while (it && (a = vpi_scan(it))) {
    if (i++ == n) {
      s_vpi_value v; v.format = vpiStringVal; vpi_get_value(a, &v);
      if (v.value.str) { strncpy(out, v.value.str, outsz - 1); out[outsz - 1] = 0; }
      return;
    }
  }
}
static int get_int(vpiHandle h) {
  s_vpi_value v; v.format = vpiIntVal; v.value.integer = -999;
  if (h) vpi_get_value(h, &v);
  return v.value.integer;
}
static void put_int(vpiHandle h, int value) {
  s_vpi_value v; v.format = vpiIntVal; v.value.integer = value;
  if (h) vpi_put_value(h, &v, 0, vpiNoDelay);
}
static vpiHandle find_auto(vpiHandle frame, const char* name) {
  vpiHandle it = frame ? vpi_iterate(vpiAutomatics, frame) : 0, h;
  if (!it) return 0;
  while ((h = vpi_scan(it))) {
    const char* got = vpi_get_str(vpiName, h);
    if (got && strcmp(got, name) == 0) return h;
  }
  return 0;
}
static int is_auto_type(vpiHandle h, int type, const char* name, const char* tag) {
  check(h != 0, tag, "declaration found");
  if (!h) return 0;
  check(vpi_get(vpiType, h) == type, tag, "declaration type");
  check(vpi_get(vpiAutomatic, h) == 1, tag, "declaration automatic");
  const char* got = vpi_get_str(vpiName, h);
  check(got && strcmp(got, name) == 0, tag, "declaration name");
  return 1;
}

static PLI_INT32 probe(PLI_BYTE8* u) {
  (void)u;
  vpiHandle call = vpi_handle(vpiSysTfCall, 0);
  char tag[80], sid[32];
  get_arg(call, 0, tag, sizeof tag);
  get_arg(call, 1, sid, sizeof sid);
  int id = atoi(sid);
  vpiHandle f = vpi_handle(vpiFrame, 0);

  if (!strcmp(tag, "recurse")) {
    check(f != 0, tag, "current frame non-null");
    if (!f) return 0;
    check(vpi_get(vpiType, f) == vpiFrame, tag, "frame type");
    check(vpi_get(vpiActive, f) == 1, tag, "frame active");
    check(find_auto(f, "explicit_static") == 0, tag, "explicit static excluded");
    check(find_auto(f, "child_local") == 0, tag, "child scope declaration excluded");
    check(find_auto(f, "child_block") == 0, tag, "child scope excluded");
    vpiHandle local = find_auto(f, "local_value");
    vpiHandle arr = find_auto(f, "arr");
    check(is_auto_type(local, vpiIntVar, "local_value", tag),
          tag, "local_value is automatic int");
    check(arr != 0, tag, "arr found");
    if (arr) {
      int at = vpi_get(vpiType, arr);
      check(at == vpiMemory || at == vpiArrayVar, tag, "arr array type");
      check(vpi_get(vpiAutomatic, arr) == 1, tag, "arr automatic");
    }
    vpiHandle word = arr ? vpi_handle_by_index(arr, 0) : 0;
    check(word != 0, tag, "array element selected");
    if (id == 0 && !recursive_seen) {
      outer_frame = f;
      outer_local = local;
      outer_arr_word = word;
      outer_iter = vpi_iterate(vpiAutomatics, f);
      check(outer_iter != 0, tag, "automatics iterator non-null");
      if (outer_iter) {
        vpiHandle first = vpi_scan(outer_iter);
        check(first != 0, tag, "iterator produces item");
      }
      check(get_int(local) == 7, tag, "outer local_value reads 7");
      check(get_int(word) == 10, tag, "outer array element reads 10");
      recursive_seen = 1;
    } else if (id == 1) {
      check(f != (fresh_seen ? fresh_frame : outer_frame), tag,
            "inner frame distinct");
      check(get_int(local) == 8, tag, "inner local_value reads 8");
      check(get_int(word) == 20, tag, "inner array element reads 20");
      if (fresh_seen) {
        check(get_int(fresh_local) == 7, tag, "fresh outer local_value reads 7");
        check(get_int(fresh_arr_word) == 10, tag, "fresh outer array reads 10");
        put_int(fresh_local, 27);
        check(get_int(fresh_local) == 27, tag, "fresh outer local updated to 27");
        check(get_int(local) == 8, tag, "fresh inner local independent");
        put_int(fresh_arr_word, 14);
        check(get_int(fresh_arr_word) == 14, tag, "fresh outer array updated to 14");
        check(get_int(word) == 20, tag, "fresh inner array independent");
      } else {
        put_int(local, 18);
        check(get_int(local) == 18, tag, "inner local_value updated to 18");
        check(get_int(outer_local) == 7, tag, "saved outer local_value reads 7");
        put_int(outer_local, 17);
        check(get_int(outer_local) == 17, tag, "saved outer local_value updated to 17");
        check(get_int(local) == 18, tag, "inner local_value independent");
        check(get_int(outer_arr_word) == 10, tag, "saved outer array reads 10");
        put_int(outer_arr_word, 15);
        check(get_int(outer_arr_word) == 15, tag, "saved outer array updated to 15");
        check(get_int(word) == 20, tag, "inner array independent before write");
        put_int(word, 25);
        check(get_int(word) == 25, tag, "inner array updated to 25");
        check(get_int(outer_arr_word) == 15, tag, "saved outer array independent");
      }
    } else if (id == 0 && recursive_seen && !retired_seen) {
      check(1, tag, "unexpected revisit before retire");
    } else if (id == 0) {
      check(f != outer_frame, tag, "fresh frame distinct from retired frame");
      check(local != outer_local, tag, "fresh declaration handle");
      check(word != outer_arr_word, tag, "fresh selected element handle");
      check(get_int(local) == 7, tag, "fresh activation local_value reads 7");
      check(get_int(word) == 10, tag, "fresh activation array element reads 10");
      check(vpi_get_str(vpiName, outer_local) == 0,
            tag, "retired bound handle invalid");
      fresh_frame = f;
      fresh_local = local;
      fresh_arr_word = word;
      fresh_seen = 1;
    }
  } else if (!strcmp(tag, "after_recurse")) {
    if (fresh_seen) {
      check(f == fresh_frame, tag, "fresh frame restored after recursion");
      check(get_int(fresh_local) == 27, tag, "fresh local_value reads 27");
      check(get_int(fresh_arr_word) == 14, tag, "fresh array reads 14");
    } else {
      check(f == outer_frame, tag, "outer frame restored after recursion");
      check(vpi_get(vpiActive, outer_frame) == 1, tag, "outer frame active");
      check(get_int(outer_local) == 17, tag, "outer local_value write persisted");
      check(get_int(outer_arr_word) == 15, tag, "outer array write persisted");
      check(get_int(find_auto(f, "local_value")) == 17, tag, "fresh lookup sees write");
      check(get_int(vpi_handle_by_index(find_auto(f, "arr"), 0)) == 15,
            tag, "fresh element lookup sees write");
    }
  } else if (!strcmp(tag, "retired")) {
    retired_seen = 1;
    check(outer_frame && vpi_get(vpiActive, outer_frame) == 0,
          tag, "retired frame inactive");
    check(vpi_get_str(vpiName, outer_local) == 0,
          tag, "retired bound declaration invalid");
    check(outer_iter != 0, tag, "saved iterator exists");
    if (outer_iter) {
      check(vpi_scan(outer_iter) == 0, tag, "outstanding iterator retired");
      outer_iter = 0;
    }
  } else if (!strcmp(tag, "waiter_setup")) {
    check(f != 0, tag, "waiting frame non-null");
    check(id >= 0 && id < 2, tag, "waiter id range");
    if (!f || id < 0 || id >= 2) return 0;
    waiter_frame[id] = f;
    vpiHandle local = find_auto(f, "local_value");
    vpiHandle arr = find_auto(f, "arr");
    vpiHandle ev = find_auto(f, "ev");
    vpiHandle ev_single = find_auto(f, "ev_single");
    check(is_auto_type(local, vpiIntVar, "local_value", tag),
          tag, "waiter local_value automatic");
    check(arr != 0 && vpi_get(vpiAutomatic, arr) == 1, tag, "waiter arr automatic");
    check(is_auto_type(ev, vpiNamedEventArray, "ev", tag),
          tag, "waiter event array automatic");
    check(is_auto_type(ev_single, vpiNamedEvent, "ev_single", tag),
          tag, "waiter scalar event automatic");
    check(find_auto(f, "explicit_static") == 0, tag, "waiter static excluded");
    check(find_auto(f, "child_local") == 0, tag, "waiter child scope excluded");
    check(get_int(local) == 7 + id, tag, "waiter local_value initial");
    vpiHandle word = arr ? vpi_handle_by_index(arr, 0) : 0;
    check(word != 0 && get_int(word) == 10 + id, tag, "waiter array initial");
    if (word) {
      put_int(word, 30 + id);
      check(get_int(word) == 30 + id, tag, "waiter array updated");
    }
    waiter_arr_word[id] = word;
    waiter_event[id] = ev ? vpi_handle_by_index(ev, 0) : 0;
    check(waiter_event[id] != 0, tag, "waiter event element selected");
    const char* nm = waiter_event[id] ? vpi_get_str(vpiName, waiter_event[id]) : 0;
    check(nm && strcmp(nm, "ev[0]") == 0, tag, "indexed event name");
  } else if (!strcmp(tag, "trigger")) {
    check(id >= 0 && id < 2, tag, "trigger id range");
    if (id < 0 || id >= 2) return 0;
    check(waiter_frame[id] && vpi_get(vpiActive, waiter_frame[id]) == 1,
          tag, "target waiter frame active");
    s_vpi_value v; v.format = vpiIntVal; v.value.integer = 1;
    vpiHandle fired = waiter_event[id]
          ? vpi_put_value(waiter_event[id], &v, 0, vpiNoDelay) : (vpiHandle)1;
    check(fired == 0, tag, "indexed event trigger accepted");
    check(waiter_frame[id] && waiter_frame[id] != waiter_frame[1-id],
          tag, "waiting frames distinct");
  } else if (!strcmp(tag, "after_wait")) {
    check(id >= 0 && id < 2, tag, "after id range");
    if (id >= 0 && id < 2) {
      check(waiter_arr_word[id] && get_int(waiter_arr_word[id]) == 30 + id,
            tag, "bound array value survives wait");
    }
  } else {
    check(0, tag, "known probe tag");
  }
  return 0;
}

static PLI_INT32 report(PLI_BYTE8* u) {
  (void)u;
  check(recursive_seen && fresh_seen && retired_seen, "summary", "recursion phases ran");
  check(outer_frame != 0, "summary", "outer frame recorded");
  check(waiter_frame[0] && waiter_frame[1] && waiter_frame[0] != waiter_frame[1],
        "summary", "two overlapping waiter frames recorded");
  if (fails) vpi_printf("FAILED (%d checks, %d failures)\n", checks, fails);
  else vpi_printf("PASSED (%d checks)\nPASSED\n", checks);
  return 0;
}

static void reg(void) {
  s_vpi_systf_data d; memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4075probe"; d.calltf = probe;
  vpi_register_systf(&d);
  memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4075report"; d.calltf = report;
  vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = { reg, 0 };
