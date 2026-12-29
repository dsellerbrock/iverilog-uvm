/* Probe live VPI frames for scoped sequential blocks
   (IEEE 1800-2017 37.41-37.42, IEEE 1800-2023 37.43-37.44). */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>
#ifndef vpiAutomatics
#define vpiAutomatics 136
#endif
#ifndef vpiOrigin
#define vpiOrigin 713
#endif

static int checks = 0, fails = 0;
static vpiHandle inline_frame, block_frame, outer_frame, inner_frame;
static vpiHandle disabled_frame, task_frame, func_frame;
static vpiHandle entry_frame[2];
static int stmt_hits = 0, stmt_wrong = 0;
static s_vpi_time callback_time = { vpiSimTime, 0, 0, 0.0 };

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
static const char* full_name(vpiHandle h) {
  const char* s = h ? vpi_get_str(vpiFullName, h) : 0;
  return s ? s : "";
}
static const char* origin_name(vpiHandle f) {
  vpiHandle o = f ? vpi_handle(vpiOrigin, f) : 0;
  return full_name(o);
}
static const char* parent_origin_name(vpiHandle f) {
  vpiHandle p = f ? vpi_handle(vpiParent, f) : 0;
  return origin_name(p);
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
static int ends_with(const char* s, const char* suffix) {
  size_t ls = strlen(s), lf = strlen(suffix);
  return ls >= lf && strcmp(s + ls - lf, suffix) == 0;
}

static PLI_INT32 probe(PLI_BYTE8* u) {
  (void)u;
  vpiHandle call = vpi_handle(vpiSysTfCall, 0);
  char tag[80], sid[32];
  get_arg(call, 0, tag, sizeof tag);
  get_arg(call, 1, sid, sizeof sid);
  int id = atoi(sid);
  vpiHandle f = vpi_handle(vpiFrame, 0);
  vpiHandle stmt = f ? vpi_handle(vpiStmt, f) : 0;

  if (!strcmp(tag, "bare") || !strcmp(tag, "after_disable")
      || !strcmp(tag, "after_for") || !strcmp(tag, "after_foreach")
      || !strcmp(tag, "after_task") || !strcmp(tag, "after_func")
      || !strcmp(tag, "after_entries")) {
    check(f == 0, tag, "no frame after scope exit");
    if (!strcmp(tag, "after_disable"))
      check(disabled_frame && vpi_get(vpiActive, disabled_frame) == 0,
            tag, "disabled frame inactive");
    if (!strcmp(tag, "after_entries"))
      check(entry_frame[0] && entry_frame[1]
            && vpi_get(vpiActive, entry_frame[0]) == 0
            && vpi_get(vpiActive, entry_frame[1]) == 0,
            tag, "entry frames inactive after exit");
    return 0;
  }
  if (!strcmp(tag, "both_active")) {
    check(f == 0, tag, "parent initial has no frame");
    check(entry_frame[0] && entry_frame[1]
          && entry_frame[0] != entry_frame[1], tag, "simultaneous frames distinct");
    check(entry_frame[0] && vpi_get(vpiActive, entry_frame[0]) == 1
          && entry_frame[1] && vpi_get(vpiActive, entry_frame[1]) == 1,
          tag, "both simultaneous frames active");
    return 0;
  }
  if (!strcmp(tag, "after_inner")) {
    check(f != 0, tag, "outer frame restored after inner exit");
    check(f == outer_frame, tag, "restored frame is outer identity");
    check(inner_frame && vpi_get(vpiActive, inner_frame) == 0,
          tag, "inner frame inactive after exit");
    return 0;
  }

  check(f != 0, tag, "frame non-null");
  if (!f) return 0;
  check(vpi_get(vpiType, f) == vpiFrame, tag, "type vpiFrame");
  check(vpi_get(vpiActive, f) == 1, tag, "vpiActive=1");
  check(stmt != 0, tag, "active statement non-null");
  if (stmt) {
    const char* sn = vpi_get_str(vpiName, stmt);
    check(sn && strcmp(sn, "$vpi4077probe") == 0,
          tag, "active statement is probe call");
  }

  if (!strcmp(tag, "block")) {
    block_frame = f;
    check(ends_with(origin_name(f), "block_blk"), tag, "origin block_blk");
    vpiHandle av = find_auto(f, "auto_val");
    check(av != 0, tag, "explicit automatic local exposed");
    check(av && get_int(av) == 5, tag, "automatic local value is 5");
    check(find_auto(f, "static_val") == 0, tag, "static local excluded");
  } else if (!strcmp(tag, "block_delay")) {
    check(f == block_frame, tag, "identity across delay");
  } else if (!strcmp(tag, "decl")) {
    check(strcmp(origin_name(f), "issue4077_vpi_block_frames") != 0,
          tag, "unnamed begin has own frame scope");
    vpiHandle dv = find_auto(f, "decl_val");
    check(dv != 0 && get_int(dv) == 8, tag, "decl automatic value");
  } else if (!strcmp(tag, "outer")) {
    outer_frame = f;
    check(ends_with(origin_name(f), "outer_blk"), tag, "origin outer_blk");
  } else if (!strcmp(tag, "inner")) {
    inner_frame = f;
    check(f != outer_frame, tag, "inner frame distinct");
    check(vpi_get(vpiActive, outer_frame) == 1, tag, "outer active during inner");
    check(ends_with(origin_name(f), "inner_blk"), tag, "origin inner_blk");
    check(ends_with(parent_origin_name(f), "outer_blk"),
          tag, "parent frame origin outer_blk");
  } else if (!strcmp(tag, "disabled")) {
    disabled_frame = f;
    check(ends_with(origin_name(f), "disabled_blk"), tag, "origin disabled_blk");
  } else if (!strcmp(tag, "for")) {
    check(!ends_with(origin_name(f), "issue4077_vpi_block_frames"),
          tag, "declaring for has implicit frame scope");
  } else if (!strcmp(tag, "foreach")) {
    check(!ends_with(origin_name(f), "issue4077_vpi_block_frames"),
          tag, "foreach has implicit frame scope");
  } else if (!strcmp(tag, "task")) {
    task_frame = f;
    check(ends_with(origin_name(f), "task_blk"), tag, "origin task_blk");
    check(ends_with(parent_origin_name(f), "static_task"),
          tag, "parent is static task frame");
    check(find_auto(f, "tval") == 0, tag, "static block local excluded");
  } else if (!strcmp(tag, "task_delay")) {
    check(f == task_frame, tag, "static task block identity across delay");
  } else if (!strcmp(tag, "func")) {
    func_frame = f;
    check(ends_with(origin_name(f), "func_blk"), tag, "origin func_blk");
    check(ends_with(parent_origin_name(f), "static_func"),
          tag, "parent is static function frame");
    check(find_auto(f, "fval") == 0, tag, "static function local excluded");
  } else if (!strcmp(tag, "entry")) {
    check(id >= 0 && id < 2, tag, "entry id range");
    if (id >= 0 && id < 2) {
      entry_frame[id] = f;
      check(ends_with(origin_name(f), "entry_blk"), tag, "origin entry_blk");
      check(ends_with(parent_origin_name(f), "entry"),
            tag, "parent is automatic task frame");
      vpiHandle ev = find_auto(f, "eval");
      check(ev != 0 && get_int(ev) == 100 + id, tag, "entry automatic value");
    }
  } else if (!strcmp(tag, "entry_after")) {
    check(id >= 0 && id < 2, tag, "entry_after id range");
    if (id >= 0 && id < 2) {
      check(f == entry_frame[id], tag, "entry identity across delay");
      check(entry_frame[0] && entry_frame[1]
            && entry_frame[0] != entry_frame[1], tag, "simultaneous frames distinct");
    }
  } else {
    check(0, tag, "known probe tag");
  }
  return 0;
}

static PLI_INT32 on_stmt(p_cb_data cb) {
  stmt_hits++;
  vpiHandle f = vpi_handle(vpiFrame, 0);
  if (!f || vpi_get(vpiType, f) != vpiFrame || vpi_get(vpiActive, f) != 1
      || !ends_with(origin_name(f), "inline_blk")
      || vpi_handle(vpiStmt, f) != cb->obj)
    stmt_wrong++;
  else
    inline_frame = f;
  return 0;
}

static vpiHandle find_stmt(vpiHandle parent, int type, const char* name) {
  vpiHandle it, child;
  if (!parent) return 0;
  if (vpi_get(vpiType, parent) == type) {
    const char* nm = vpi_get_str(vpiName, parent);
    if (!name || (nm && (strcmp(nm, name) == 0 || ends_with(nm, name))))
      return parent;
  }
  it = vpi_iterate(vpiStmt, parent);
  while (it && (child = vpi_scan(it))) {
    if (vpi_get(vpiType, child) == type) {
      const char* nm = vpi_get_str(vpiName, child);
      if (!name || (nm && strcmp(nm, name) == 0)) return child;
    }
    vpiHandle found = find_stmt(child, type, name);
    if (found) return found;
  }
  return 0;
}

static PLI_INT32 start_sim(p_cb_data cb) {
  (void)cb;
  vpiHandle top = vpi_handle_by_name((PLI_BYTE8*)"issue4077_vpi_block_frames", 0);
  vpiHandle it = top ? vpi_iterate(vpiProcess, top) : 0, proc;
  while (it && (proc = vpi_scan(it))) {
    vpiHandle root = vpi_handle(vpiStmt, proc);
    vpiHandle blk = find_stmt(root, vpiNamedBegin, "inline_blk");
    if (blk) {
      vpiHandle assign = find_stmt(blk, vpiAssignment, 0);
      if (assign) {
        s_cb_data d; memset(&d, 0, sizeof d);
        d.reason = cbStmt; d.obj = assign; d.cb_rtn = on_stmt;
        d.time = &callback_time;
        vpi_register_cb(&d);
      }
    }
  }
  return 0;
}

static PLI_INT32 report(PLI_BYTE8* u) {
  (void)u;
  check(stmt_hits > 0, "cbStmt", "statement callback ran");
  check(stmt_wrong == 0, "cbStmt", "statement callback saw inline block frame");
  check(inline_frame != 0, "cbStmt", "frame saved");
  check(block_frame && outer_frame && inner_frame && disabled_frame
        && task_frame && func_frame && entry_frame[0] && entry_frame[1],
        "summary", "all block frames recorded");
  if (fails) vpi_printf("FAILED (%d checks, %d failures)\n", checks, fails);
  else vpi_printf("PASSED (%d checks)\nPASSED\n", checks);
  return 0;
}

static void reg(void) {
  s_vpi_systf_data d; memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4077probe"; d.calltf = probe;
  vpi_register_systf(&d);
  memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4077report"; d.calltf = report;
  vpi_register_systf(&d);
  s_cb_data cb; memset(&cb, 0, sizeof cb);
  cb.reason = cbStartOfSimulation; cb.cb_rtn = start_sim;
  vpi_register_cb(&cb);
}
void (*vlog_startup_routines[])(void) = { reg, 0 };
