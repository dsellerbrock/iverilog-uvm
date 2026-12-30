#include <sv_vpi_user.h>
#include <vpi_user.h>
#include <stdio.h>
#include <string.h>

static int fails;
static int phase;
static vpiHandle keep_w_f1;
static vpiHandle keep_n_a;
static vpiHandle keep_n_b;
static vpiHandle keep_u_a;
static vpiHandle keep_u_b;
static vpiHandle keep_w;
static vpiHandle keep_n;
static vpiHandle keep_u;
static vpiHandle keep_v;

static void fail(const char *what) {
  vpi_printf("FAILED: %s\n", what);
  fails++;
}

static vpiHandle get(const char *name, const char *what) {
  vpiHandle h = vpi_handle_by_name(name, 0);
  if (!h) fail(what);
  return h;
}

static void check_int_prop(vpiHandle h, int code, int want, const char *what) {
  int got = h ? vpi_get(code, h) : vpiUndefined;
  if (got != want) {
    vpi_printf("FAILED: %s got %d want %d\n", what, got, want);
    fails++;
  }
}

static void check_real(vpiHandle h, double want, const char *what) {
  s_vpi_value val;
  memset(&val, 0, sizeof(val));
  val.format = vpiRealVal;
  vpi_get_value(h, &val);
  if (val.format == vpiSuppressVal || val.value.real != want) {
    vpi_printf("FAILED: %s value %g want %g\n", what,
               val.format == vpiSuppressVal ? -1.0 : val.value.real, want);
    fails++;
  }
}

static void check_int(vpiHandle h, int want, const char *what) {
  s_vpi_value val;
  memset(&val, 0, sizeof(val));
  val.format = vpiIntVal;
  vpi_get_value(h, &val);
  if (val.format == vpiSuppressVal || val.value.integer != want) {
    vpi_printf("FAILED: %s value %d want %d\n", what,
               val.format == vpiSuppressVal ? -1 : val.value.integer, want);
    fails++;
  }
}

static void check_bin(vpiHandle h, const char *want, const char *what) {
  s_vpi_value val;
  memset(&val, 0, sizeof(val));
  val.format = vpiBinStrVal;
  vpi_get_value(h, &val);
  const char *got = val.value.str ? val.value.str : "?";
  if (val.format == vpiSuppressVal || strcmp(got, want) != 0) {
    vpi_printf("FAILED: %s value %s want %s\n", what, got, want);
    fails++;
  }
}

static void check_members(vpiHandle root, const char *want1, const char *want2,
                          vpiHandle *m1_out, vpiHandle *m2_out,
                          const char *what) {
  vpiHandle it = vpi_iterate(vpiMember, root);
  vpiHandle m1 = it ? vpi_scan(it) : 0;
  vpiHandle m2 = it ? vpi_scan(it) : 0;
  vpiHandle m3 = it ? vpi_scan(it) : 0;
  if (!m1 || !m2 || m3) {
    vpi_printf("FAILED: %s member count\n", what);
    fails++;
    if (m3) vpi_free_object(it);
    return;
  }
  const char *raw1 = vpi_get_str(vpiName, m1);
  char n1[64];
  snprintf(n1, sizeof(n1), "%s", raw1 ? raw1 : "?");
  const char *raw2 = vpi_get_str(vpiName, m2);
  char n2[64];
  snprintf(n2, sizeof(n2), "%s", raw2 ? raw2 : "?");
  if (strcmp(n1, want1) != 0 || strcmp(n2, want2) != 0) {
    vpi_printf("FAILED: %s member names %s,%s want %s,%s\n", what,
               n1, n2, want1, want2);
    fails++;
  }
  if (vpi_handle(vpiParent, m1) != root || vpi_handle(vpiParent, m2) != root) {
    fail(what);
  }
  check_int_prop(m1, vpiNetType, vpiNettypeNetSelect, what);
  check_int_prop(m2, vpiNetType, vpiNettypeNetSelect, what);
  *m1_out = m1;
  *m2_out = m2;
}

static void check_guard(vpiHandle root, const char *what) {
  s_vpi_value val;
  s_vpi_error_info err;
  memset(&val, 0, sizeof(val));
  val.format = vpiStringVal;
  vpi_get_value(root, &val);
  if (val.format != vpiSuppressVal || vpi_chk_error(&err) != vpiError)
    fail(what);

  memset(&val, 0, sizeof(val));
  val.format = vpiIntVal;
  val.value.integer = 0;
  if (vpi_put_value(root, &val, 0, vpiNoDelay) != 0 ||
      vpi_chk_error(&err) != vpiError)
    fail(what);

  s_vpi_time when;
  memset(&when, 0, sizeof(when));
  when.type = vpiSimTime;
  when.low = 2;
  if (vpi_put_value(root, &val, &when, 0) != 0 ||
      vpi_chk_error(&err) != vpiError)
    fail(what);
}

static void check_scope_iteration(void) {
  vpiHandle scope = get("top", "top scope");
  int saw_w = 0, saw_u = 0, saw_n = 0, saw_v_net = 0;
  vpiHandle it = vpi_iterate(vpiNet, scope);
  vpiHandle h;
  while (it && (h = vpi_scan(it))) {
    const char *name = vpi_get_str(vpiName, h);
    if (!name) continue;
    if (strcmp(name, "w") == 0) saw_w++;
    else if (strcmp(name, "u") == 0) saw_u++;
    else if (strcmp(name, "n") == 0) saw_n++;
    else if (strcmp(name, "v") == 0) saw_v_net++;
  }
  if (!saw_w || !saw_u || !saw_n || saw_v_net)
    fail("vpiNet scope iteration");

  int saw_v = 0, saw_w_var = 0, saw_u_var = 0, saw_n_var = 0;
  it = vpi_iterate(vpiVariables, scope);
  while (it && (h = vpi_scan(it))) {
    const char *name = vpi_get_str(vpiName, h);
    if (!name) continue;
    if (strcmp(name, "v") == 0) saw_v++;
    else if (strcmp(name, "w") == 0) saw_w_var++;
    else if (strcmp(name, "u") == 0) saw_u_var++;
    else if (strcmp(name, "n") == 0) saw_n_var++;
  }
  if (!saw_v || saw_w_var || saw_u_var || saw_n_var)
    fail("vpiVariables scope iteration");
}

static void check_root(const char *name, vpiHandle *root_out,
                       const char *m1, const char *m2,
                       vpiHandle *m1_out, vpiHandle *m2_out) {
  char full[64];
  vpiHandle h = get(name, name);
  if (!h) return;
  check_int_prop(h, vpiType, vpiStructNet, name);
  check_int_prop(h, vpiNetType, vpiNettypeNet, name);
  check_int_prop(h, vpiIsStruct, 1, name);
  check_members(h, m1, m2, m1_out, m2_out, name);

  snprintf(full, sizeof(full), "%s.%s", name, m1);
  vpiHandle by1 = get(full, full);
  if (by1 != *m1_out) fail(full);
  snprintf(full, sizeof(full), "%s.%s", name, m2);
  vpiHandle by2 = get(full, full);
  if (by2 != *m2_out) fail(full);
  *root_out = h;
}

static PLI_INT32 probe(PLI_BYTE8 *u) {
  (void)u;
  if (phase == 0) {
    check_scope_iteration();
    check_root("top.w", &keep_w, "field1", "field2",
               &keep_w_f1, &(vpiHandle){0});
    check_root("top.u", &keep_u, "a", "b", &keep_u_a, &keep_u_b);
    check_root("top.n", &keep_n, "a", "b", &keep_n_a, &keep_n_b);

    keep_v = get("top.v", "top.v");
    if (keep_v) {
      if (vpi_get(vpiType, keep_v) != vpiStructVar) fail("top.v type");
      int before = fails;
      s_vpi_value val;
      memset(&val, 0, sizeof(val));
      val.format = vpiStringVal;
      vpi_get_value(keep_v, &val);
      if (val.format == vpiSuppressVal || !val.value.str ||
          !val.value.str[0] || vpi_chk_error(0))
        fail("top.v aggregate value");
      (void)before;
    }

    check_guard(keep_w, "w aggregate guard");
    check_guard(keep_u, "u aggregate guard");
    check_guard(keep_n, "n aggregate guard");

    check_real(keep_w_f1, 3.5, "w.field1 before");
    check_int(keep_n_a, 3, "n.a before");
    check_bin(keep_n_b, "01", "n.b before");
    check_int(keep_u_a, 5, "u.a");
    check_bin(keep_u_b, "xx", "u.b");
  } else if (phase == 1) {
    if (vpi_handle_by_name("top.w.field1", 0) != keep_w_f1 ||
        vpi_handle_by_name("top.n.a", 0) != keep_n_a ||
        vpi_handle_by_name("top.u.a", 0) != keep_u_a)
      fail("retained member identity");
    if (vpi_handle_by_name("top.w", 0) != keep_w ||
        vpi_handle_by_name("top.n", 0) != keep_n ||
        vpi_handle_by_name("top.u", 0) != keep_u)
      fail("retained root identity");
    check_real(keep_w_f1, 5.5, "w.field1 after");
    check_int(keep_n_a, 7, "n.a after");
    check_bin(keep_n_b, "10", "n.b after");
    check_int(keep_u_a, 5, "u.a after");
    check_bin(keep_u_b, "xx", "u.b after");
    check_guard(keep_w, "w aggregate guard after");
    if (!keep_v || vpi_handle_by_name("top.v", 0) != keep_v)
      fail("retained variable identity");
    vpi_printf(fails ? "FAILED\n" : "PASSED\n");
    if (fails) vpip_set_return_value(1);
  }
  phase++;
  return 0;
}

static void setup(void) {
  s_vpi_systf_data tf;
  memset(&tf, 0, sizeof(tf));
  tf.type = vpiSysTask;
  tf.tfname = "$probe4070";
  tf.calltf = probe;
  vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {setup, 0};
