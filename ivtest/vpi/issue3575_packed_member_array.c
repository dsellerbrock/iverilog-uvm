#include <string.h>
#include "sv_vpi_user.h"

static int fails = 0;
static int checks = 0;

static void check(int ok, const char*what)
{
      checks += 1;
      if (!ok) {
	    fails += 1;
	    vpi_printf("FAIL: %s\n", what);
      }
}

static int get_int(vpiHandle h)
{
      s_vpi_value v;
      v.format = vpiIntVal;
      vpi_get_value(h, &v);
      return v.value.integer;
}

static void put_int(vpiHandle h, int value)
{
      s_vpi_value v;
      v.format = vpiIntVal;
      v.value.integer = value;
      vpi_put_value(h, &v, 0, vpiNoDelay);
}

static int member_count(vpiHandle h, int*has_a, int*has_b)
{
      vpiHandle it = vpi_iterate(vpiMember, h);
      vpiHandle m;
      int count = 0;
      *has_a = *has_b = 0;
      while (it && (m = vpi_scan(it))) {
	    const char*name = vpi_get_str(vpiName, m);
	    check(vpi_get(vpiStructUnionMember, m) == 1,
		  "vpiStructUnionMember on packed array member");
	    check(vpi_handle(vpiParent, m) == h, "member parent");
	    if (name && strcmp(name, "a") == 0) *has_a = 1;
	    if (name && strcmp(name, "b") == 0) *has_b = 1;
	    count += 1;
      }
      return count;
}

static PLI_INT32 probe(PLI_BYTE8*ud)
{
      const char*names[] = {"a", "b"};
      vpiHandle w0, w1, m, inner, n, it;
      int has_a, has_b, count;

      (void)ud;

      w0 = vpi_handle_by_name((PLI_BYTE8*)"top.pa[0]", 0);
      w1 = vpi_handle_by_name((PLI_BYTE8*)"top.pa[1]", 0);
      check(w0 && w1, "array words");
      count = member_count(w0, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "struct array word members");

      m = vpi_handle_by_name((PLI_BYTE8*)"top.pa[0].b", 0);
      check(m != 0, "lookup top.pa[0].b");
      check(m && vpi_get(vpiType, m) == vpiBitVar,
	    "bit member type vpiBitVar");
      check(m && vpi_get(vpiSize, m) == 1, "member b size");
      check(m && vpi_handle(vpiParent, m) == w0, "lookup member parent");
      check(m && strcmp(vpi_get_str(vpiName, m), "b") == 0, "member b name");
      check(m && strcmp(vpi_get_str(vpiFullName, m), "top.pa[0].b") == 0,
	    "member b full name");
      check(m && get_int(m) == 1, "member b value");

      m = vpi_handle_by_name((PLI_BYTE8*)"top.pa[0].a", 0);
      check(m && vpi_get(vpiSize, m) == 2, "member a size");
      check(m && get_int(m) == 2, "member a value");

      inner = vpi_handle_by_name((PLI_BYTE8*)"top.na[0].in", 0);
      check(inner != 0, "lookup nested struct member");
      count = member_count(inner, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "nested struct members");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.na[0].in.a", 0);
      check(m && get_int(m) == 2, "nested member value");
      check(m && vpi_handle(vpiParent, m) == inner,
	    "nested member parent is in");
      check(m && strcmp(vpi_get_str(vpiFullName, m),
			"top.na[0].in.a") == 0,
	    "nested member full name");

      m = vpi_handle_by_name((PLI_BYTE8*)"top.ua[0]", 0);
      count = member_count(m, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "union array word members");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.ua[0].b", 0);
      check(m && get_int(m) == 2, "union shared member value");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.ua[1].b", 0);
      check(m && get_int(m) == 1, "second union word member value");

      m = vpi_handle_by_name((PLI_BYTE8*)"top.pa[1].a", 0);
      check(m != 0, "lookup write target");
      put_int(m, 3);
      check(m && get_int(m) == 3, "member write readback");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.na[0].in.b", 0);
      put_int(m, 0);
      m = vpi_handle_by_name((PLI_BYTE8*)"top.ua[0].a", 0);
      put_int(m, 1);

      /* Verify member iteration returns both fields and names are stable. */
      it = vpi_iterate(vpiMember, w0);
      check(it != 0, "member iterator");
      for (int idx = 0; idx < 2 && it && (n = vpi_scan(it)); idx += 1) {
	    const char*name = vpi_get_str(vpiName, n);
	    check(name && strcmp(name, names[idx]) == 0,
		  "member iteration order and name");
      }

      if (fails == 0) {
	    vpi_printf("PASSED (%d checks)\n", checks);
	    vpi_printf("PASSED\n");
      }
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$probe3575";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
