#include <stdio.h>
#include <string.h>
#include <vpi_user.h>

#ifndef vpiAlways
#define vpiAlways 1
#endif
#ifndef vpiInitial
#define vpiInitial 24
#endif
#ifndef vpiFinal
#define vpiFinal 676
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
#ifndef vpiAlwaysLatch
#define vpiAlwaysLatch 4
#endif

#define MAX_PROCESSES 32
#define EXPECTED_TOTAL 10
#define EXPECTED_INITIAL 2
#define EXPECTED_FINAL 1
#define EXPECTED_PLAIN 4
#define EXPECTED_COMB 1
#define EXPECTED_FF 1
#define EXPECTED_LATCH 1

static int failures;
static int scan_number;
static int saved_count;
static vpiHandle saved[MAX_PROCESSES];

static void expect(int ok, const char *message, int scan)
{
      if (!ok) {
            vpi_printf("FAIL scan %d: %s\n", scan, message);
            failures++;
      }
}

static const char *always_subtype_name(int subtype)
{
      switch (subtype) {
        case 1: return "vpiAlways";
        case vpiAlwaysComb: return "vpiAlwaysComb";
        case vpiAlwaysFF: return "vpiAlwaysFF";
        case vpiAlwaysLatch: return "vpiAlwaysLatch";
        default: return 0;
      }
}

static PLI_INT32 scan(PLI_BYTE8 *unused)
{
      vpiHandle top, iter, process;
      vpiHandle current[MAX_PROCESSES];
      int count = 0;
      int initial_count = 0, final_count = 0, always_count = 0;
      int plain_count = 0, comb_count = 0, ff_count = 0, latch_count = 0;
      int scan = scan_number++;
      (void)unused;

      top = vpi_handle_by_name((PLI_BYTE8 *)
            "issue4204_vpi_process_declarations", 0);
      expect(top != 0, "top scope handle missing", scan);
      if (!top) return 0;

      iter = vpi_iterate(vpiProcess, top);
      while (iter && (process = vpi_scan(iter)) != 0) {
            int type = vpi_get(vpiType, process);
            const char *type_name = vpi_get_str(vpiType, process);
            const char *full_name = vpi_get_str(vpiFullName, process);
            vpiHandle scope = vpi_handle(vpiScope, process);

            if (count < MAX_PROCESSES) current[count] = process;
            count++;

            expect(full_name &&
                   strcmp(full_name, "issue4204_vpi_process_declarations") == 0,
                   "process full name is the owning scope full name", scan);
            expect(scope && vpi_compare_objects(scope, top),
                   "process vpiScope is the owning scope", scan);
            expect(vpi_get(vpiAutomatic, process) == 0,
                   "source process has static lifetime", scan);

            if (type == vpiInitial) {
                  initial_count++;
                  expect(type_name && strcmp(type_name, "vpiInitial") == 0,
                         "initial type string is vpiInitial", scan);
            } else if (type == vpiFinal) {
                  final_count++;
                  expect(type_name && strcmp(type_name, "vpiFinal") == 0,
                         "final type string is vpiFinal", scan);
            } else if (type == vpiAlways) {
                  int subtype = vpi_get(vpiAlwaysType, process);
                  const char *subtype_name = vpi_get_str(vpiAlwaysType, process);
                  const char *expected_name = always_subtype_name(subtype);
                  always_count++;
                  expect(type_name && strcmp(type_name, "vpiAlways") == 0,
                         "always type string is vpiAlways", scan);
                  expect(expected_name != 0, "always subtype is valid", scan);
                  if (expected_name) {
                        expect(subtype_name &&
                               strcmp(subtype_name, expected_name) == 0,
                               "always subtype string matches numeric subtype",
                               scan);
                  }
                  switch (subtype) {
                    case 1: plain_count++; break;
                    case vpiAlwaysComb: comb_count++; break;
                    case vpiAlwaysFF: ff_count++; break;
                    case vpiAlwaysLatch: latch_count++; break;
                    default: break;
                  }
            } else {
                  vpi_printf("FAIL scan %d: unexpected process type %d\n",
                             scan, type);
                  failures++;
            }
      }

      expect(count == EXPECTED_TOTAL, "total source process count is 10", scan);
      expect(initial_count == EXPECTED_INITIAL,
             "explicit initial process count is 2", scan);
      expect(final_count == EXPECTED_FINAL,
             "final process count is 1", scan);
      expect(always_count == EXPECTED_PLAIN + EXPECTED_COMB +
             EXPECTED_FF + EXPECTED_LATCH,
             "always process count is 7", scan);
      expect(plain_count == EXPECTED_PLAIN,
             "plain always subtype count is 4", scan);
      expect(comb_count == EXPECTED_COMB,
             "always_comb subtype count is 1", scan);
      expect(ff_count == EXPECTED_FF,
             "always_ff subtype count is 1", scan);
      expect(latch_count == EXPECTED_LATCH,
             "always_latch subtype count is 1", scan);

      if (scan == 0) {
            saved_count = count < MAX_PROCESSES ? count : MAX_PROCESSES;
            for (int i = 0; i < saved_count; i++) saved[i] = current[i];
      } else {
            int used[MAX_PROCESSES];
            int matches = 0;
            memset(used, 0, sizeof used);
            expect(count == saved_count,
                   "second scan has the same process count", scan);
            for (int i = 0; i < saved_count; i++) {
                  for (int j = 0; j < count && j < MAX_PROCESSES; j++) {
                        if (!used[j] &&
                            vpi_compare_objects(saved[i], current[j])) {
                              used[j] = 1;
                              matches++;
                              break;
                        }
                  }
            }
            expect(matches == saved_count && matches == count,
                   "both scans return the same stable process objects", scan);
      }

      if (scan >= 1) {
            if (failures == 0)
                  vpi_printf("PASS issue4204 VPI process declarations\n");
      }
      return 0;
}

static void register_scan(void)
{
      s_vpi_systf_data data;
      memset(&data, 0, sizeof data);
      data.type = vpiSysTask;
      data.tfname = "$issue4204_scan";
      data.calltf = scan;
      data.compiletf = 0;
      data.sizetf = 0;
      data.user_data = 0;
      vpi_register_systf(&data);
}

void (*vlog_startup_routines[])(void) = { register_scan, 0 };
