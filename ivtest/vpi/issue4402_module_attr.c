# include  <stdio.h>
# include  <string.h>
# include  <sv_vpi_user.h>

static int failures;

static void fail_(const char*what, const char*name)
{
      vpi_printf("FAILED: %s %s\n", what, name ? name : "");
      failures += 1;
}

static void check_text(const char*what, const char*got, const char*want)
{
      if (!got || strcmp(got, want) != 0) {
	    vpi_printf("FAILED: %s got \"%s\" want \"%s\"\n", what,
		       got ? got : "(null)", want);
	    failures += 1;
      }
}

static vpiHandle by_name(vpiHandle iter, const char*name)
{
      vpiHandle item;
      while ((item = vpi_scan(iter))) {
	    const char*base = vpi_get_str(vpiName, item);
	    if (base && strcmp(base, name) == 0)
		  return item;
      }
      return 0;
}

static void check_top(vpiHandle top)
{
      vpiHandle iter = vpi_iterate(vpiAttribute, top);
      vpiHandle attr[3];
      int seen_flag = 0, seen_byte = 0, seen_real = 0;
      int idx = 0;

      if (!iter) {
	    fail_("no attributes on", "top");
	    return;
      }

	// Release the iterator before the handles are read: the attribute
	// objects belong to the design, not to the iterator.
      while (idx < 3 && (attr[idx] = vpi_scan(iter)))
	    idx += 1;
      vpi_free_object(iter);

      if (idx != 3) {
	    vpi_printf("FAILED: top attribute count %d want 3\n", idx);
	    failures += 1;
	    return;
      }

      for (int i = 0; i < 3; i += 1) {
	    char name[32];
	    s_vpi_value value;
	    // vpi_get_str shares a result buffer, so keep a private copy.
	    snprintf(name, sizeof name, "%s", vpi_get_str(vpiName, attr[i]));

	    if (vpi_get(vpiType, attr[i]) != vpiAttribute)
		  fail_("wrong type for", name);
	    if (vpi_get(vpiDefAttribute, attr[i]) != 1)
		  fail_("not a definition attribute:", name);
	    if (vpi_handle(vpiParent, attr[i]) != top)
		  fail_("wrong parent for", name);
	    {
		  const char*file = vpi_get_str(vpiFile, attr[i]);
		  const char*base = "issue4402_module_attr.v";
		  size_t flen = file ? strlen(file) : 0;
		  size_t blen = strlen(base);
		  if (flen < blen || strcmp(file + flen - blen, base) != 0)
			fail_("wrong file for", name);
	    }
	    if (strcmp(vpi_get_str(vpiDefFile, attr[i]),
		       vpi_get_str(vpiFile, attr[i])) != 0)
		  fail_("definition file mismatch for", name);
	    if (vpi_get(vpiLineNo, attr[i]) != vpi_get(vpiDefLineNo, attr[i]))
		  fail_("definition line mismatch for", name);
	    if (vpi_get(vpiLineNo, attr[i]) != 5)
		  fail_("wrong line number for", name);

	    value.format = vpiObjTypeVal;
	    vpi_get_value(attr[i], &value);

	    if (strcmp(name, "flag") == 0) {
		  value.format = vpiIntVal;
		  vpi_get_value(attr[i], &value);
		  if (value.value.integer != 1)
			fail_("wrong value for", name);
		  seen_flag = 1;
	    } else if (strcmp(name, "byteattr") == 0) {
		  value.format = vpiBinStrVal;
		  vpi_get_value(attr[i], &value);
		  check_text("value of byteattr", value.value.str, "11110001");
		  seen_byte = 1;
	    } else if (strcmp(name, "rr") == 0) {
		  value.format = vpiRealVal;
		  vpi_get_value(attr[i], &value);
		  if (value.value.real != 2.5)
			fail_("wrong value for", name);
		  seen_real = 1;
	    } else {
		  fail_("unexpected attribute", name);
	    }
      }

      if (!seen_flag || !seen_byte || !seen_real)
	    fail_("missing attribute on", "top");
}

static void check_instance(vpiHandle module, int want)
{
      vpiHandle iter = vpi_iterate(vpiAttribute, module);
      vpiHandle attr;
      s_vpi_value value;

      if (!iter) {
	    fail_("no attributes on instance", vpi_get_str(vpiName, module));
	    return;
      }
      attr = vpi_scan(iter);
      vpi_free_object(iter);
      if (!attr) {
	    fail_("no attribute handle on", vpi_get_str(vpiName, module));
	    return;
      }
      check_text("instance attribute name", vpi_get_str(vpiName, attr), "wattr");
      value.format = vpiIntVal;
      vpi_get_value(attr, &value);
      if (value.value.integer != want) {
	    vpi_printf("FAILED: %s wattr %d want %d\n",
		       vpi_get_str(vpiName, module), (int)value.value.integer, want);
	    failures += 1;
      }
}

static PLI_INT32 check_calltf(PLI_BYTE8 *xx)
{
      (void)xx;
      vpiHandle top = by_name(vpi_iterate(vpiModule, NULL), "top");
      vpiHandle children, item;

      if (!top) {
	    vpi_printf("FAILED: no top module\n");
	    return 0;
      }

      check_top(top);

      if (vpi_iterate(vpiAttribute, 0) != 0)
	    fail_("global attribute iterate should be empty", 0);

      children = vpi_iterate(vpiModule, top);
      item = by_name(children, "p0");
      if (!item) {
	    fail_("no instance", "p0");
      } else if (vpi_iterate(vpiAttribute, item) != 0) {
	    fail_("unannotated module has attributes", "p0");
      }

      children = vpi_iterate(vpiModule, top);
      item = by_name(children, "u0");
      if (item) check_instance(item, 7);
      else fail_("no instance", "u0");

      children = vpi_iterate(vpiModule, top);
      item = by_name(children, "u1");
      if (item) check_instance(item, 7);
      else fail_("no instance", "u1");

      if (failures == 0)
	    vpi_printf("PASSED\n");
      else
	    vpi_printf("%d module attribute checks failed\n", failures);
      return 0;
}

static void check_register(void)
{
      s_vpi_systf_data tf;
      memset(&tf, 0, sizeof tf);
      tf.type = vpiSysTask;
      tf.tfname = "$check_module_attrs";
      tf.calltf = check_calltf;
      vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {
      check_register,
      0
};
