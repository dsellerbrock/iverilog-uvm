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
		  "vpiStructUnionMember on container word member");
	    check(vpi_handle(vpiParent, m) == h, "member parent");
	    if (name && strcmp(name, "a") == 0) *has_a = 1;
	    if (name && strcmp(name, "b") == 0) *has_b = 1;
	    count += 1;
      }
      return count;
}

static PLI_BYTE8 full_name_copy[256];

static const char* full_name(vpiHandle h)
{
      const char*p = vpi_get_str(vpiFullName, h);
      if (!p) return "";
      strncpy(full_name_copy, p, sizeof full_name_copy - 1);
      full_name_copy[sizeof full_name_copy - 1] = 0;
      return full_name_copy;
}

static PLI_INT32 probe(PLI_BYTE8*ud)
{
      vpiHandle w, m, inner;
      int has_a, has_b, count;

      (void)ud;

      w = vpi_handle_by_name((PLI_BYTE8*)"top.da[0]", 0);
      check(w != 0, "dynamic array word");
      count = member_count(w, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "dynamic array struct members");

      m = vpi_handle_by_name((PLI_BYTE8*)"top.da[0].b", 0);
      check(m != 0, "lookup top.da[0].b");
      check(m && vpi_get(vpiType, m) == vpiBitVar,
	    "dynamic array bit member type vpiBitVar");
      check(m && vpi_get(vpiSize, m) == 1, "dynamic array member b size");
      check(m && vpi_handle(vpiParent, m) == w, "dynamic array member parent");
      check(m && strcmp(vpi_get_str(vpiName, m), "b") == 0,
	    "dynamic array member b name");
      check(m && get_int(m) == 1, "dynamic array member b value");
      {
	    const char*n = full_name(m);
	    check(strlen(n) >= 2 && strcmp(n + strlen(n) - 2, ".b") == 0,
		  "dynamic array member full name suffix");
      }

      m = vpi_handle_by_name((PLI_BYTE8*)"top.da[0].a", 0);
      check(m && vpi_get(vpiSize, m) == 2, "dynamic array member a size");
      check(m && get_int(m) == 2, "dynamic array member a value");

      /* Nested packed struct inside a dynamic array word. */
      inner = vpi_handle_by_name((PLI_BYTE8*)"top.dn[0].in", 0);
      check(inner != 0, "lookup dynamic nested struct member");
      count = member_count(inner, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "dynamic nested struct members");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.dn[0].in.a", 0);
      check(m && get_int(m) == 2, "dynamic nested member value");
      check(m && vpi_handle(vpiParent, m) == inner,
	    "dynamic nested member parent");

      /* Packed union word in a dynamic array and in a queue. */
      w = vpi_handle_by_name((PLI_BYTE8*)"top.du[0]", 0);
      count = member_count(w, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "dynamic union word members");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.du[0].b", 0);
      check(m && get_int(m) == 2, "dynamic union shared member value");

      w = vpi_handle_by_name((PLI_BYTE8*)"top.q[0]", 0);
      check(w != 0, "queue word");
      count = member_count(w, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "queue struct members");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.q[0].a", 0);
      check(m != 0, "lookup top.q[0].a");
      check(m && vpi_get(vpiSize, m) == 2, "queue member a size");
      check(m && vpi_handle(vpiParent, m) == w, "queue member parent");
      check(m && get_int(m) == 2, "queue member a value");

      w = vpi_handle_by_name((PLI_BYTE8*)"top.qn[0]", 0);
      m = vpi_handle_by_name((PLI_BYTE8*)"top.qn[0].in.a", 0);
      check(m && get_int(m) == 2, "queue nested member value");

      w = vpi_handle_by_name((PLI_BYTE8*)"top.qu[0]", 0);
      count = member_count(w, &has_a, &has_b);
      check(count == 2 && has_a && has_b, "queue union word members");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.qu[0].b", 0);
      check(m && get_int(m) == 2, "queue union shared member value");

      /* Writes through dynamic-array and queue member handles. */
      m = vpi_handle_by_name((PLI_BYTE8*)"top.da[0].a", 0);
      put_int(m, 3);
      check(m && get_int(m) == 3, "dynamic member write readback");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.q[0].a", 0);
      put_int(m, 3);
      check(m && get_int(m) == 3, "queue member write readback");
      m = vpi_handle_by_name((PLI_BYTE8*)"top.dn[0].in.b", 0);
      put_int(m, 0);
      m = vpi_handle_by_name((PLI_BYTE8*)"top.du[0].a", 0);
      put_int(m, 1);
      m = vpi_handle_by_name((PLI_BYTE8*)"top.qu[0].a", 0);
      put_int(m, 1);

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
      d.tfname = "$probe4689";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
