#include <string.h>
#include "sv_vpi_user.h"

static int fails = 0;

static void check(int ok, const char *what)
{
      if (!ok) {
	    fails += 1;
	    vpi_printf("FAIL: %s\n", what);
      }
}

static vpiHandle by_name(const char *name)
{
      vpiHandle h = vpi_handle_by_name((PLI_BYTE8 *)name, NULL);
      check(h != NULL, name);
      return h;
}

static int index_value(vpiHandle obj)
{
      vpiHandle ix = vpi_handle(vpiIndex, obj);
      s_vpi_value val;
      if (!ix) return -1;
      val.format = vpiIntVal;
      vpi_get_value(ix, &val);
      return val.value.integer;
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
      (void)user_data;
      vpiHandle root = by_name("top.unpacked_links");
      vpiHandle packed = by_name("top.packed_links");
      vpiHandle it, elem;
      int seen[2] = {0, 0};
      int count = 0;

      if (root) {
	    check(vpi_get(vpiType, root) == vpiInterconnectArray,
	          "unpacked_links is an interconnect array");
	    it = vpi_iterate(vpiElement, root);
	    while (it && (elem = vpi_scan(it))) {
		  vpiHandle lit, leaf;
		  int leaf_count = 0;
		  int leaf_seen[2] = {0, 0};

		  check(count < 2, "unpacked_links element count bound");
		  check(vpi_get(vpiType, elem) == vpiInterconnectArray,
		        "unpacked_links element is an interconnect array");
		  check(vpi_get(vpiSize, elem) == 2,
		        "unpacked_links element size");
		  check(vpi_get(vpiPacked, elem) == 1,
		        "unpacked_links element is packed");
		  check(vpi_handle(vpiParent, elem) == root,
		        "unpacked_links element parent");
		  if (count < 2) {
			int idx = index_value(elem);
			check(idx >= 0 && idx < 2, "unpacked_links element index");
			if (idx >= 0 && idx < 2) seen[idx] += 1;
		  }

		  lit = vpi_iterate(vpiElement, elem);
		  while (lit && (leaf = vpi_scan(lit))) {
			int idx;
			check(leaf_count < 2, "unpacked_links leaf count bound");
			check(vpi_get(vpiType, leaf) == vpiInterconnectNet,
			      "unpacked_links leaf is an interconnect net");
			check(vpi_get(vpiSize, leaf) == 1,
			      "unpacked_links leaf size");
			check(vpi_get(vpiPacked, leaf) == 0,
			      "unpacked_links leaf is not packed");
			check(vpi_handle(vpiParent, leaf) == elem,
			      "unpacked_links leaf parent");
			idx = index_value(leaf);
			check(idx >= 0 && idx < 2, "unpacked_links leaf index");
			if (idx >= 0 && idx < 2) leaf_seen[idx] += 1;
			leaf_count += 1;
		  }
		  check(leaf_count == 2, "unpacked_links element has two leaves");
		  check(leaf_seen[0] == 1 && leaf_seen[1] == 1,
		        "unpacked_links leaf indices");
		  count += 1;
	    }
	    check(count == 2, "unpacked_links has two elements");
	    check(seen[0] == 1 && seen[1] == 1,
	          "unpacked_links element indices");
      }

      if (packed) {
	    int packed_seen[4] = {0, 0, 0, 0};
	    int packed_count = 0;
	    check(vpi_get(vpiType, packed) == vpiInterconnectArray,
	          "packed_links is an interconnect array");
	    it = vpi_iterate(vpiElement, packed);
	    while (it && (elem = vpi_scan(it))) {
		  int idx;
		  check(packed_count < 4, "packed_links element count bound");
		  check(vpi_get(vpiType, elem) == vpiInterconnectNet,
		        "packed_links element is an interconnect net");
		  check(vpi_get(vpiSize, elem) == 1,
		        "packed_links element size");
		  check(vpi_get(vpiPacked, elem) == 0,
		        "packed_links element is not packed");
		  check(vpi_handle(vpiParent, elem) == packed,
		        "packed_links element parent");
		  idx = index_value(elem);
		  check(idx >= 0 && idx < 4, "packed_links element index");
		  if (idx >= 0 && idx < 4) packed_seen[idx] += 1;
		  packed_count += 1;
	    }
	    check(packed_count == 4, "packed_links has four elements");
	    check(packed_seen[0] == 1 && packed_seen[1] == 1 &&
		  packed_seen[2] == 1 && packed_seen[3] == 1,
		  "packed_links element indices");
      }

      if (fails == 0) vpi_printf("VPI INTERCONNECT ELEMENT PASS\nPASSED\n");
      return 0;
}

static void reg(void)
{
      s_vpi_systf_data d;
      memset(&d, 0, sizeof d);
      d.type = vpiSysTask;
      d.tfname = "$probe_interconnect_elements";
      d.calltf = probe;
      vpi_register_systf(&d);
}

void (*vlog_startup_routines[])(void) = { reg, 0 };
