/* IEEE 1800-2017 37.47 / 1800-2023 37.49 and 39.3.2. */
#include <vpi_user.h>
#include <sv_vpi_user.h>
#include <stdio.h>
#include <string.h>

#ifndef vpiStartLine
#define vpiStartLine 661
#define vpiColumn 662
#define vpiEndLine 663
#define vpiEndColumn 664
#endif

static int failures;

/* One expected result: lookup key, vpiType, vpiLineNo, and the one-based
   inclusive source range of the assertion construct. */
struct expected_range {
      const char*name;
      int type;
      int lineno;
      int start_line;
      int start_column;
      int end_line;
      int end_column;
};

static void check_range(const struct expected_range*exp, vpiHandle h)
{
      static const int codes[4] = {vpiStartLine, vpiColumn, vpiEndLine,
                                   vpiEndColumn};
      static const char*names[4] = {"vpiStartLine", "vpiColumn",
                                    "vpiEndLine", "vpiEndColumn"};
      int expected[4] = {exp->start_line, exp->start_column,
                         exp->end_line, exp->end_column};
      int i;
      if (!h) {
            vpi_printf("FAIL %s: assertion handle missing\n", exp->name);
            failures++;
            return;
      }
      for (i = 0; i < 4; ++i) {
            int got = (int)vpi_get(codes[i], h);
            if (got != expected[i]) {
                  vpi_printf("FAIL %s: %s expected %d got %d\n",
                             exp->name, names[i], expected[i], got);
                  failures++;
            }
      }
      if ((int)vpi_get(vpiLineNo, h) != exp->lineno) {
            vpi_printf("FAIL %s: vpiLineNo expected %d got %d\n",
                       exp->name, exp->lineno, (int)vpi_get(vpiLineNo, h));
            failures++;
      }
      if ((int)vpi_get(vpiType, h) != exp->type) {
            vpi_printf("FAIL %s: vpiType expected %d got %d\n",
                       exp->name, exp->type, (int)vpi_get(vpiType, h));
            failures++;
      }
}

/* The fixture lines are fixed by issue3092_assertion_vpi_source_range_test.sv.
   The UTF-8 comment checks a multibyte character before the assertion label;
   the action checks one inside the assertion's source range. */
static const struct expected_range fixture[] = {
      /* name,                  type, lineno, sl,  sc, el,  ec */
      {"top.a",               vpiAssert,   3,   3,   3,   3, 40},
      {"top.utf8_before",     vpiAssert,  50,  50,  11,  50, 58},
      {"top.utf8_action",     vpiAssert,  51,  51,   3,  51, 64},
};

static void check_child_instances(void)
{
      static const struct expected_range children[] = {
            {"top.left_child.child_check", vpiAssert, 7, 7, 3, 7, 50},
            {"top.right_child.child_check", vpiAssert, 7, 7, 3, 7, 50},
      };
      static const char spelling[] = "child_check: assert property (@(posedge clk) x);";
      vpiHandle handles[2];
      for (unsigned i = 0; i < 2; ++i) {
            const struct expected_range*exp = &children[i];
            handles[i] = vpi_handle_by_name((PLI_BYTE8*)exp->name, 0);
            check_range(exp, handles[i]);
            if (!handles[i]) continue;
            const char*file = vpi_get_str(vpiFile, handles[i]);
            FILE*source = file ? fopen(file, "r") : NULL;
            char line[256];
            int n = 0;
            while (source && n < exp->start_line && fgets(line, sizeof line, source)) ++n;
            if (n != exp->start_line ||
                strlen(line) < (size_t)exp->end_column ||
                memcmp(line + exp->start_column - 1, spelling, sizeof spelling - 1)) {
                  vpi_printf("FAIL %s: source range does not locate assertion in %s\n",
                             exp->name, file ? file : "<missing>");
                  ++failures;
            }
            if (source) fclose(source);
      }
      if (handles[0] && handles[1] && vpi_compare_objects(handles[0], handles[1])) {
            vpi_printf("FAIL two elaborated instances share an assertion handle\n");
            ++failures;
      }
}

/* The owner ruling uses parser columns after expansion. The physical end
   columns for macro_short and macro_long are 54 and 50. The expansion of
   FULL_ASSERT also moves the following assertion's label from column 16. */
static const struct expected_range mapped[] = {
      {"top.macro_short",     vpiAssert, 300, 300,   3, 300, 50},
      {"top.macro_long",      vpiAssert, 301, 301,   3, 301, 64},
      {"top.macro_whole",     vpiAssert, 302, 302,   3, 302, 50},
      {"top.macro_tail",      vpiAssert, 302, 302,  52, 302, 98},
      {"top.split_label",     vpiAssert, 304, 303,   3, 304, 39},
};

/* Find procedural assertions by their unique keyword line, including unnamed
   assertions and deferred assertions whose handles have no name. */
static const struct expected_range procedural[] = {
      {"immediate pass", vpiImmediateAssert, 100, 100, 5, 100, 79},
      {"immediate fail", vpiImmediateAssert, 101, 101, 5, 101, 80},
      {"unnamed pass", vpiImmediateAssert, 102, 102, 5, 102, 49},
      {"unnamed fail", vpiImmediateAssert, 103, 103, 5, 103, 50},
      {"deferred pass", vpiImmediateAssert, 104, 104, 5, 104, 78},
      {"deferred fail", vpiImmediateAssert, 105, 105, 5, 105, 79},
      {"deferred task pass", vpiImmediateAssert, 106, 106, 5, 106, 48},
      {"deferred task fail", vpiImmediateAssert, 107, 107, 5, 107, 49},
      {"final tasks", vpiImmediateAssert, 108, 108, 5, 108, 64},
      {"multiline", vpiImmediateAssert, 109, 109, 5, 115, 7},
      {"procedural concurrent", vpiAssert, 116, 116, 5, 116, 45},
};

enum { deferred_assume_line = 416, final_cover_line = 417 };

static const struct expected_range forms[] = {
      {"top.ca", vpiAssume, 400, 400, 3, 401, 83},
      {"top.cp", vpiCover, 402, 402, 3, 402, 87},
      {"top.cs", vpiCover, 403, 403, 3, 403, 92},
      {"expect pass", vpiAssert, 405, 405, 5, 405, 82},
      {"expect fail", vpiAssert, 406, 406, 5, 406, 64},
      {"immediate assume", vpiImmediateAssume, 414, 414, 7, 414, 72},
      {"immediate cover", vpiImmediateCover, 415, 415, 7, 415, 45},
      {"deferred assume", vpiImmediateAssume, deferred_assume_line, 416, 7, 416, 62},
      {"final cover", vpiImmediateCover, final_cover_line, 417, 7, 417, 49},
      {"inside labeled if", vpiImmediateAssert, 423, 423, 31, 423, 41},
};

static vpiHandle find_unique(const char*filename, const struct expected_range*exp)
{
      vpiHandle it = vpi_iterate(vpiAssertion, 0), h, found = 0;
      int count = 0;
      while (it && (h = vpi_scan(it))) {
            const char*file = vpi_get_str(vpiFile, h);
            if (file && !strcmp(file, filename) && vpi_get(vpiLineNo, h) == exp->lineno) {
                  found = h;
                  ++count;
            }
      }
      if (count == 1) return found;
      vpi_printf("FAIL %s: expected one handle, got %d\n", exp->name, count);
      ++failures;
      return 0;
}

struct observation {
      vpiHandle handle;
      int passes, fails;
};

static struct observation watched[sizeof forms / sizeof forms[0]];

static PLI_INT32 observe(PLI_INT32 reason, p_vpi_time time, vpiHandle h,
                         p_vpi_attempt_info info, PLI_BYTE8*data)
{
      struct observation*slot = (struct observation*)data;
      (void)time;
      (void)info;
      if (!h || !vpi_compare_objects(slot->handle, h)) {
            vpi_printf("FAIL deferred callback reported a different assertion\n");
            ++failures;
      }
      if (reason == cbAssertionSuccess) ++slot->passes;
      if (reason == cbAssertionFailure) ++slot->fails;
      return 0;
}

static PLI_INT32 watch_handles(ICARUS_VPI_CONST PLI_BYTE8*unused)
{
      (void)unused;
      for (unsigned i = 0; i < sizeof forms / sizeof forms[0]; ++i) {
            const struct expected_range*exp = &forms[i];
            struct observation*slot = &watched[i];
            slot->handle = find_unique("issue3092_forms.sv", exp);
            if (!slot->handle) continue;
            if (exp->type == vpiAssume || exp->type == vpiCover) {
                  vpiHandle named = vpi_handle_by_name((PLI_BYTE8*)exp->name, 0);
                  if (!named || !vpi_compare_objects(slot->handle, named)) {
                        vpi_printf("FAIL %s: lookup and iteration disagree\n", exp->name);
                        ++failures;
                  }
            }
            if (exp->lineno == deferred_assume_line || exp->lineno == final_cover_line) {
                  if (!vpi_register_assertion_cb(slot->handle, cbAssertionSuccess,
                                                 observe, (PLI_BYTE8*)slot) ||
                      !vpi_register_assertion_cb(slot->handle, cbAssertionFailure,
                                                 observe, (PLI_BYTE8*)slot)) {
                        vpi_printf("FAIL %s: callback registration\n", exp->name);
                        ++failures;
                  }
            }
      }
      return 0;
}

static PLI_INT32 show_repro(ICARUS_VPI_CONST PLI_BYTE8*unused)
{
      vpiHandle h = vpi_handle_by_name("top.a", 0);
      (void)unused;
      vpi_printf("ASSERT=%d LINE=%d TYPE=%d\n", !!h,
                 h ? (int)vpi_get(vpiLineNo, h) : -1,
                 h ? (int)vpi_get(vpiType, h) : -1);
      vpi_printf("START=%d COLUMN=%d END=%d ENDCOL=%d\n",
                 h ? (int)vpi_get(vpiStartLine, h) : -1,
                 h ? (int)vpi_get(vpiColumn, h) : -1,
                 h ? (int)vpi_get(vpiEndLine, h) : -1,
                 h ? (int)vpi_get(vpiEndColumn, h) : -1);
      return 0;
}

/* An image emitted by the pre-range compiler still has all three assertion
   registrations. Its absent range fields must remain individually undefined. */
static PLI_INT32 check_old_image(ICARUS_VPI_CONST PLI_BYTE8*unused)
{
      static const struct expected_range legacy[] = {
            {"concurrent", vpiAssert, 20, -1, -1, -1, -1},
            {"immediate", vpiImmediateAssert, 22, -1, -1, -1, -1},
            {"deferred", vpiImmediateAssert, 23, -1, -1, -1, -1},
      };
      (void)unused;
      for (unsigned i = 0; i < sizeof legacy / sizeof legacy[0]; ++i)
            check_range(&legacy[i], find_unique("issue3092_legacy.sv", &legacy[i]));
      vpi_printf("%s legacy assertion image\n", failures ? "FAIL" : "PASS");
      return 0;
}

static PLI_INT32 check_fixture(ICARUS_VPI_CONST PLI_BYTE8*unused)
{
      unsigned i;
      s_vpi_value result = {0};
      (void)unused;
      vpiHandle args = vpi_iterate(vpiArgument, vpi_handle(vpiSysTfCall, 0));
      vpiHandle output = args ? vpi_scan(args) : 0;
      if (!output) {
            vpi_printf("FAIL expected an assertion-range verdict argument\n");
            return 0;
      }
      vpi_free_object(args);
      check_child_instances();
      for (i = 0; i < sizeof(fixture)/sizeof(fixture[0]); ++i) {
            const struct expected_range*exp = &fixture[i];
            vpiHandle h = vpi_handle_by_name(exp->name, 0);
            check_range(exp, h);
      }
      for (i = 0; i < sizeof(mapped)/sizeof(mapped[0]); ++i) {
            const struct expected_range*exp = &mapped[i];
            vpiHandle h = vpi_handle_by_name(exp->name, 0);
            check_range(exp, h);
            const char*file = h ? vpi_get_str(vpiFile, h) : 0;
            if (h && (!file || strcmp(file, "issue3092_macro.sv"))) {
                  vpi_printf("FAIL %s: vpiFile expected issue3092_macro.sv got %s\n",
                             exp->name, file ? file : "<missing>");
                  ++failures;
            }
      }
      for (i = 0; i < sizeof procedural / sizeof procedural[0]; ++i)
            check_range(&procedural[i], find_unique("issue3092_actions.sv", &procedural[i]));
      for (i = 0; i < sizeof forms / sizeof forms[0]; ++i) {
            const struct expected_range*exp = &forms[i];
            vpiHandle h = find_unique("issue3092_forms.sv", exp);
            check_range(exp, h);
            if (!h || !watched[i].handle || !vpi_compare_objects(h, watched[i].handle)) {
                  vpi_printf("FAIL %s: handle identity changed\n", exp->name);
                  ++failures;
            }
            if ((exp->lineno == deferred_assume_line || exp->lineno == final_cover_line) &&
                (watched[i].passes != 1 || watched[i].fails != (exp->lineno == deferred_assume_line))) {
                  vpi_printf("FAIL %s: got %d success and %d failure callbacks\n",
                             exp->name, watched[i].passes, watched[i].fails);
                  ++failures;
            }
      }
      result.format = vpiIntVal;
      result.value.integer = failures == 0;
      vpi_put_value(output, &result, 0, vpiNoDelay);
      return 0;
}

static void register_checks(void)
{
      s_vpi_systf_data task = {0};
      task.type = vpiSysTask;
      task.tfname = "$metadata";
      task.calltf = show_repro;
      vpi_register_systf(&task);
      task.tfname = "$watch_issue3092_handles";
      task.calltf = watch_handles;
      vpi_register_systf(&task);
      task.tfname = "$check_issue3092_ranges";
      task.calltf = check_fixture;
      vpi_register_systf(&task);
      task.tfname = "$check_issue3092_old_image";
      task.calltf = check_old_image;
      vpi_register_systf(&task);
}

void (*vlog_startup_routines[])(void) = {register_checks, 0};
