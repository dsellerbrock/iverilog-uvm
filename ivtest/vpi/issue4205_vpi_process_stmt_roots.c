#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

#ifndef vpiAlways
#define vpiAlways 1
#endif
#ifndef vpiInitial
#define vpiInitial 24
#endif
#ifndef vpiProcess
#define vpiProcess 99
#endif
#ifndef vpiAlwaysType
#define vpiAlwaysType 624
#endif
#ifndef vpiAlwaysComb
#define vpiAlwaysComb 2
#endif
#ifndef vpiAlwaysFF
#define vpiAlwaysFF 3
#endif

#define MAX_PROCESSES 16
#define MAX_CHILDREN 16
#define ROLE_COUNT 7

enum role {
      ROLE_DELAY = 0,
      ROLE_FF,
      ROLE_COMB,
      ROLE_EMPTY_BEGIN,
      ROLE_SHORT_INIT,
      ROLE_MAIN_INIT,
      ROLE_AUTO
};

static int failures;
static int scan_number;
static int role_seen[ROLE_COUNT];
static vpiHandle saved_process[ROLE_COUNT];
static vpiHandle saved_root[ROLE_COUNT];

static void expect(int ok, const char *message, int scan)
{
      if (!ok) {
            vpi_printf("FAIL scan %d: %s\n", scan, message);
            failures++;
      }
}

static const char *role_name(int role)
{
      switch (role) {
        case ROLE_DELAY: return "always #5 delay control";
        case ROLE_FF: return "always_ff event control";
        case ROLE_COMB: return "always_comb singleton begin";
        case ROLE_EMPTY_BEGIN: return "empty initial begin";
        case ROLE_SHORT_INIT: return "short initial begin";
        case ROLE_MAIN_INIT: return "main initial begin";
        case ROLE_AUTO: return "named automatic begin";
        default: return "unknown";
      }
}

static int classify_process(vpiHandle process, vpiHandle root, int scan)
{
      int ptype = vpi_get(vpiType, process);
      int root_type = vpi_get(vpiType, root);
      int ctype[MAX_CHILDREN];
      int nchild = 0;
      vpiHandle iter, child;
      int role = -1;

      iter = vpi_iterate(vpiStmt, root);
      while (iter && (child = vpi_scan(iter)) != 0) {
            if (nchild < MAX_CHILDREN)
                  ctype[nchild] = vpi_get(vpiType, child);
            nchild++;
      }

      if (ptype == vpiAlways) {
            int subtype = vpi_get(vpiAlwaysType, process);
            if (subtype == 1) {
                  role = ROLE_DELAY;
                  expect(root_type == vpiDelayControl,
                         "always #5 root is vpiDelayControl", scan);
                  expect(nchild == 1 && ctype[0] == vpiAssignment,
                         "always #5 delay root has its assignment child", scan);
            } else if (subtype == vpiAlwaysFF) {
                  role = ROLE_FF;
                  expect(root_type == vpiEventControl,
                         "always_ff root is vpiEventControl", scan);
                  expect(nchild == 1 && ctype[0] == vpiAssignment,
                         "always_ff event root has its assignment child", scan);
            } else if (subtype == vpiAlwaysComb) {
                  role = ROLE_COMB;
                  expect(root_type == vpiBegin,
                         "always_comb singleton begin root is vpiBegin", scan);
                  expect(nchild == 1 && ctype[0] == vpiAssignment,
                         "always_comb begin root has one assignment child", scan);
            }
      } else if (ptype == vpiInitial) {
            if (root_type == vpiNamedBegin) {
                  const char *name = vpi_get_str(vpiName, root);
                  if (name && strstr(name, "auto_initial") != 0) {
                        role = ROLE_AUTO;
                        expect(nchild == 1 && ctype[0] == vpiAssignment,
                               "named automatic begin root has its child", scan);
                  }
            } else if (root_type == vpiBegin) {
                  if (nchild == 0) {
                        role = ROLE_EMPTY_BEGIN;
                  } else if (nchild == 2
                             && ctype[0] == vpiSysTaskCall
                             && ctype[1] == vpiDelayControl) {
                        role = ROLE_SHORT_INIT;
                  } else if (nchild == 7
                             && ctype[0] == vpiDelayControl
                             && ctype[1] == vpiSysTaskCall
                             && ctype[2] == vpiAssignment
                             && ctype[3] == vpiAssignment
                             && ctype[4] == vpiDelayControl
                             && ctype[5] == vpiSysTaskCall
                             && ctype[6] == vpiSysTaskCall) {
                        role = ROLE_MAIN_INIT;
                  }
            }
      }

      if (role >= 0)
            expect(nchild <= MAX_CHILDREN,
                   "root child count fits the test table", scan);
      return role;
}

static int signal_value(vpiHandle top, const char *name)
{
      char full[256];
      s_vpi_value value;
      vpiHandle sig;

      snprintf(full, sizeof full, "issue4205_vpi_process_stmt_roots.%s", name);
      sig = vpi_handle_by_name(full, top);
      if (!sig) return -1;
      memset(&value, 0, sizeof value);
      value.format = vpiIntVal;
      vpi_get_value(sig, &value);
      return value.value.integer;
}

static PLI_INT32 scan(PLI_BYTE8 *unused)
{
      vpiHandle top, iter, process, root;
      int count = 0;
      int scan = scan_number++;
      (void)unused;

      top = vpi_handle_by_name((PLI_BYTE8 *)"issue4205_vpi_process_stmt_roots", 0);
      expect(top != 0, "top scope handle missing", scan);
      if (!top) return 0;

      memset(role_seen, 0, sizeof role_seen);
      iter = vpi_iterate(vpiProcess, top);
      while (iter && (process = vpi_scan(iter)) != 0) {
            int role;
            count++;
            root = vpi_handle(vpiStmt, process);
            if (!root) {
                  expect(0, "process exposes a vpiStmt body root", scan);
                  continue;
            }
            expect(vpi_compare_objects(root, vpi_handle(vpiStmt, process)),
                   "repeated vpi_handle(vpiStmt) returns the same body", scan);
            role = classify_process(process, root, scan);
            if (role < 0) {
                  expect(0, "process classified by source body root", scan);
                  vpi_printf("unclassified process type=%d root type=%d\n",
                             vpi_get(vpiType, process),
                             vpi_get(vpiType, root));
                  continue;
            }
            expect(!role_seen[role], "each source body role appears once", scan);
            role_seen[role] = 1;
            if (scan == 0) {
                  saved_process[role] = process;
                  saved_root[role] = root;
            } else {
                  expect(vpi_compare_objects(saved_process[role], process),
                         "process object is stable across scans", scan);
                  expect(vpi_compare_objects(saved_root[role], root),
                         "body root identity is stable across scans", scan);
            }
      }

      expect(count == ROLE_COUNT, "total source process count is 7", scan);
      for (int role = 0; role < ROLE_COUNT; role++) {
            if (!role_seen[role]) {
                  vpi_printf("FAIL scan %d: missing %s\n",
                             scan, role_name(role));
                  failures++;
            }
      }

      if (scan >= 1) {
            expect(signal_value(top, "auto_marker") == 7,
                   "automatic local initializer ran", scan);
      }
      if (scan == 1) {
            expect(signal_value(top, "comb") == 0,
                   "combinational output is initially zero", scan);
            expect(signal_value(top, "ff") == 0,
                   "clocked output is initially zero", scan);
      }
      if (scan == 2) {
            expect(signal_value(top, "comb") == 1,
                   "combinational always_comb update is observable", scan);
            expect(signal_value(top, "ff") == 1,
                   "clocked always_ff update is observable", scan);
            if (failures == 0)
                  vpi_printf("PASS issue4205 VPI process statement roots\n");
      }
      return 0;
}

static void register_scan(void)
{
      s_vpi_systf_data data;
      memset(&data, 0, sizeof data);
      data.type = vpiSysTask;
      data.tfname = "$issue4205_scan";
      data.calltf = scan;
      data.compiletf = 0;
      data.sizetf = 0;
      data.user_data = 0;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_scan, 0 };
