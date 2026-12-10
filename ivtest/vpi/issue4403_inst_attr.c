# include  <stdio.h>
# include  <string.h>
# include  <sv_vpi_user.h>

static int failures;

static void fail_(const char*what, const char*path, const char*name)
{
      vpi_printf("FAILED: %s %s%s%s\n", what, path,
		 name ? " " : "", name ? name : "");
      failures += 1;
}

static const char*base_name(const char*path)
{
      const char*slash = strrchr(path, '/');
      return slash ? slash + 1 : path;
}

struct expected_attr {
      const char*name;
      int origin;
      long value;
      int line;
};

static void check_owner(const char*path, const struct expected_attr*want,
			unsigned count, const char*file)
{
      vpiHandle owner = vpi_handle_by_name(path, 0);
      vpiHandle attrs[8];
      unsigned found_count = 0;
      unsigned used[8] = {0};

      if (!owner) {
	    fail_("no module", path, 0);
	    return;
      }
      if (vpi_get(vpiType, owner) != vpiModule) {
	    fail_("not a module", path, 0);
	    return;
      }

      vpiHandle iter = vpi_iterate(vpiAttribute, owner);
      if (iter) {
	    vpiHandle attr;
	    while (found_count < 8 && (attr = vpi_scan(iter))) {
		  attrs[found_count] = attr;
		  found_count += 1;
	    }
      }

      if (found_count != count) {
	    vpi_printf("FAILED: %s attribute count %u want %u\n", path,
		       found_count, count);
	    failures += 1;
      }

      for (unsigned i = 0; i < found_count; i += 1) {
	    if (vpi_handle(vpiParent, attrs[i]) != owner)
		  fail_("wrong parent on", path, vpi_get_str(vpiName, attrs[i]));
      }

      for (unsigned i = 0; i < count; i += 1) {
	    unsigned j;
	    for (j = 0; j < found_count; j += 1) {
		  char name[64];
		  s_vpi_value value;
		  if (used[j])
			continue;
		  const char*got = vpi_get_str(vpiName, attrs[j]);
		  snprintf(name, sizeof name, "%s", got ? got : "");
		  if (strcmp(name, want[i].name) != 0)
			continue;
		  if (vpi_get(vpiDefAttribute, attrs[j]) !=
		      (want[i].origin ? 1 : 0))
			continue;
		  value.format = vpiIntVal;
		  vpi_get_value(attrs[j], &value);
		  if (value.value.integer != want[i].value)
			continue;
		  used[j] = 1;
		  break;
	    }
	    if (j == found_count) {
		  char detail[96];
		  snprintf(detail, sizeof detail, "%s origin=%d value=%ld",
			   want[i].name, want[i].origin, want[i].value);
		  fail_("missing attribute on", path, detail);
		  continue;
	    }

	    vpiHandle match = attrs[j];
	    const char*gotfile = vpi_get_str(vpiFile, match);
	    if (!gotfile || strcmp(base_name(gotfile), file) != 0)
		  fail_("wrong file on", path, want[i].name);
	    if (vpi_get(vpiLineNo, match) != want[i].line) {
		  vpi_printf("FAILED: %s %s line %d want %d\n", path,
			     want[i].name, vpi_get(vpiLineNo, match),
			     want[i].line);
		  failures += 1;
	    }
	    if (want[i].origin) {
		  if (vpi_get(vpiDefLineNo, match) != want[i].line)
			fail_("wrong definition line on", path, want[i].name);
	    }
      }

      for (unsigned i = 0; i < found_count; i += 1) {
	    if (!used[i])
		  fail_("unexpected attribute on", path,
			vpi_get_str(vpiName, attrs[i]));
      }
}

static PLI_INT32 check_one_calltf(PLI_BYTE8 *xx)
{
      static const struct expected_attr u0[] = {
	    {"shared", 0, 7, 10},
	    {"val", 0, 1, 10},
	    {"defonly", 1, 2, 4},
	    {"shared", 1, 11, 4},
      };
      static const struct expected_attr plain[] = {
	    {"defonly", 1, 2, 4},
	    {"shared", 1, 11, 4},
      };
      (void)xx;

      check_owner("top.u0", u0, 4, "issue4403_inst_attr.v");
      check_owner("top.plain", plain, 2, "issue4403_inst_attr.v");
      if (vpi_iterate(vpiAttribute, vpi_handle_by_name("top", 0)) != 0)
	    fail_("unannotated top has attributes", "top", 0);

      if (failures == 0)
	    vpi_printf("PASSED\n");
      else
	    vpi_printf("FAILED: %d instantiation attribute checks\n", failures);
      return 0;
}

static PLI_INT32 check_multi_calltf(PLI_BYTE8 *xx)
{
      static const struct expected_attr declarators[] = {
	    {"tag", 0, 1, 9},
	    {"tag", 1, 10, 5},
      };
      static const struct expected_attr elements[] = {
	    {"tag", 0, 2, 10},
	    {"tag", 1, 10, 5},
      };
      static const struct expected_attr generated[] = {
	    {"tag", 0, 3, 12},
	    {"tag", 1, 10, 5},
      };
      static const struct expected_attr duplicate[] = {
	    {"dup", 0, 2, 14},
	    {"tag", 1, 10, 5},
      };
      static const struct expected_attr plain[] = {
	    {"tag", 1, 10, 5},
      };
      (void)xx;

      check_owner("top.a", declarators, 2, "issue4403_inst_attr_multi.v");
      check_owner("top.b", declarators, 2, "issue4403_inst_attr_multi.v");
      check_owner("top.arr[1]", elements, 2, "issue4403_inst_attr_multi.v");
      check_owner("top.arr[0]", elements, 2, "issue4403_inst_attr_multi.v");
      check_owner("top.g[0].ci", generated, 2,
		  "issue4403_inst_attr_multi.v");
      check_owner("top.g[1].ci", generated, 2,
		  "issue4403_inst_attr_multi.v");
      check_owner("top.d", duplicate, 2, "issue4403_inst_attr_multi.v");
      check_owner("top.plain", plain, 1, "issue4403_inst_attr_multi.v");

      if (failures == 0)
	    vpi_printf("PASSED\n");
      else
	    vpi_printf("FAILED: %d instantiation attribute checks\n", failures);
      return 0;
}

static void register_check(const char*name, PLI_INT32 (*calltf)(PLI_BYTE8*))
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = name;
      tf.calltf = calltf;
      vpi_register_systf(&tf);
}

static void check_register(void)
{
      register_check("$check_inst_attr1", check_one_calltf);
      register_check("$check_inst_attr2", check_multi_calltf);
}

void (*vlog_startup_routines[])(void) = {
      check_register,
      0
};
