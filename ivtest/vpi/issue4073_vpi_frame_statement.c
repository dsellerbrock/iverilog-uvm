/* Probe frame vpiParent, vpiOrigin and active statement relations
   (IEEE 1800-2017 37.40-37.41, IEEE 1800-2023 37.42-37.43). */
#include <stdio.h>
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>
#ifndef vpiOrigin
#define vpiOrigin 713
#endif
static int checks = 0, fails = 0;
static vpiHandle outer_frame, outer_origin;
static vpiHandle outer_first_stmt, inner_call_stmt;
static vpiHandle leaf_call1, leaf_call2, leaf_origin;
static vpiHandle method_call;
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
      if (v.value.str) { strncpy(out, v.value.str, outsz-1); out[outsz-1] = 0; }
      return;
    }
  }
}
static int is_name(vpiHandle h, const char* expected) {
  const char* name = h ? vpi_get_str(vpiFullName, h) : 0;
  return name && strcmp(name, expected) == 0;
}
static int is_stmt_named(vpiHandle h, int type, const char* name) {
  const char* got = h ? vpi_get_str(vpiName, h) : 0;
  return h && vpi_get(vpiType, h) == type && got && strcmp(got, name) == 0;
}
static PLI_INT32 probe(PLI_BYTE8* u) {
  (void)u;
  vpiHandle call = vpi_handle(vpiSysTfCall, 0);
  char tag[80], expected[160];
  get_arg(call, 0, tag, sizeof tag);
  get_arg(call, 1, expected, sizeof expected);
  vpiHandle f = vpi_handle(vpiFrame, 0);
  check(f != 0, tag, "frame non-null");
  if (!f) return 0;
  check(vpi_get(vpiType, f) == vpiFrame, tag, "frame type");
  check(vpi_get(vpiActive, f) == 1, tag, "frame active");
  vpiHandle origin = vpi_handle(vpiOrigin, f);
  check(origin != 0, tag, "origin non-null");
  check(is_name(origin, expected), tag, "origin full name");
  check(is_name(origin, expected), tag, "origin is elaborated scope");
  if (origin && vpi_get(vpiType, origin) != vpiTask
      && vpi_get(vpiType, origin) != vpiFunction)
    check(0, tag, "origin type task or function");
  vpiHandle stmt = vpi_handle(vpiStmt, f);
  check(is_stmt_named(stmt, vpiSysTaskCall, "$vpi4073probe"),
        tag, "current system-call statement");
  vpiHandle parent = vpi_handle(vpiParent, f);

  if (!strcmp(tag, "outer_first")) {
    outer_frame = f;
    outer_origin = origin;
    outer_first_stmt = stmt;
    check(parent == 0, tag, "initial-called frame has no parent frame");
  } else if (!strcmp(tag, "outer_after_inner")) {
    check(f == outer_frame, tag, "outer frame identity restored");
    check(origin == outer_origin, tag, "outer origin identity");
    check(parent == 0, tag, "outer still has no parent frame");
    check(stmt != outer_first_stmt, tag, "caller statement advanced");
    check(stmt != inner_call_stmt, tag, "caller statement left call site");
  } else if (!strcmp(tag, "inner_probe")) {
    check(f != outer_frame, tag, "inner frame distinct from outer");
    check(parent == outer_frame, tag, "inner parent is outer frame");
    check(vpi_get(vpiActive, parent) == 1, tag, "outer active during nesting");
    check(is_name(parent, "issue4073_vpi_frame_statement.outer"),
          tag, "parent frame full name");
    vpiHandle pstmt = vpi_handle(vpiStmt, parent);
    inner_call_stmt = pstmt;
    check(vpi_get(vpiType, pstmt) == vpiTaskCall, tag, "parent stmt is task call");
    check(pstmt != outer_first_stmt, tag, "parent stmt is the inner call site");
  } else if (!strcmp(tag, "leaf_a")) {
    check(parent == outer_frame, tag, "leaf parent is outer frame");
    check(vpi_get(vpiActive, parent) == 1, tag, "outer active during leaf");
    leaf_origin = origin;
    vpiHandle pstmt = vpi_handle(vpiStmt, parent);
    leaf_call1 = pstmt;
    check(vpi_get(vpiType, pstmt) == vpiTaskCall, tag, "first leaf call stmt");
    check(pstmt != outer_first_stmt && pstmt != inner_call_stmt,
          tag, "first leaf call site is distinct");
  } else if (!strcmp(tag, "leaf_b")) {
    check(parent == outer_frame, tag, "second leaf parent is outer frame");
    check(vpi_get(vpiActive, parent) == 1, tag, "outer active during second leaf");
    check(origin == leaf_origin, tag, "leaf origin identity across activations");
    vpiHandle pstmt = vpi_handle(vpiStmt, parent);
    leaf_call2 = pstmt;
    check(vpi_get(vpiType, pstmt) == vpiTaskCall, tag, "second leaf call stmt");
    check(pstmt != leaf_call1, tag, "two leaf call sites have distinct stmts");
  } else if (!strcmp(tag, "function_expr")) {
    check(vpi_get(vpiType, origin) == vpiFunction, tag, "function origin type");
    check(parent == outer_frame, tag, "function parent is outer frame");
    check(vpi_get(vpiActive, parent) == 1, tag, "outer active during function");
    vpiHandle pstmt = vpi_handle(vpiStmt, parent);
    check(vpi_get(vpiType, pstmt) == vpiAssignment,
          tag, "function expression parent stmt is assignment");
    check(pstmt != leaf_call1 && pstmt != leaf_call2,
          tag, "function expression statement is distinct");
  } else if (!strcmp(tag, "after_function")) {
    check(f == outer_frame, tag, "outer frame restored after function");
    check(origin == outer_origin, tag, "outer origin after function");
    check(stmt != outer_first_stmt, tag, "caller statement changes back");
  } else if (!strcmp(tag, "method_D")) {
    check(vpi_get(vpiType, origin) == vpiTask, tag, "method origin type");
    check(parent == outer_frame, tag, "method parent is outer frame");
    check(vpi_get(vpiActive, parent) == 1, tag, "outer active during method");
    vpiHandle pstmt = vpi_handle(vpiStmt, parent);
    method_call = pstmt;
    check(vpi_get(vpiType, pstmt) == vpiTaskCall, tag, "method call stmt");
    check(pstmt != leaf_call1 && pstmt != leaf_call2,
          tag, "method call site is distinct from task calls");
  } else if (!strcmp(tag, "after_method")) {
    check(f == outer_frame, tag, "outer frame restored after method");
    check(origin == outer_origin, tag, "outer origin after method");
    check(stmt != outer_first_stmt && stmt != method_call,
          tag, "caller statement advanced after method");
  } else if (!strcmp(tag, "method_B")) {
    check(0, tag, "unexpected base method call");
  }
  return 0;
}
static PLI_INT32 report(PLI_BYTE8* u) {
  (void)u;
  check(outer_frame != 0 && outer_first_stmt != 0, "summary", "outer recorded");
  check(inner_call_stmt != 0 && inner_call_stmt != outer_first_stmt,
        "summary", "inner call site recorded");
  check(leaf_call1 != 0 && leaf_call2 != 0 && leaf_call1 != leaf_call2,
        "summary", "two task call sites recorded");
  check(method_call != 0 && method_call != leaf_call1 && method_call != leaf_call2,
        "summary", "method call site recorded");
  if (fails) vpi_printf("FAILED (%d checks, %d failures)\n", checks, fails);
  else vpi_printf("PASSED (%d checks)\nPASSED\n", checks);
  return 0;
}
static void reg(void) {
  s_vpi_systf_data d; memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4073probe"; d.calltf = probe;
  vpi_register_systf(&d);
  memset(&d, 0, sizeof d);
  d.type = vpiSysTask; d.tfname = "$vpi4073report"; d.calltf = report;
  vpi_register_systf(&d);
}
void (*vlog_startup_routines[])(void) = { reg, 0 };
