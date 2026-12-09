#include <string.h>
#include "vpi_user.h"

/* #4016: declared typespecs on ordinary scalar and vector nets
   (part 1 of #3566). The numeric code keeps this probe buildable
   against older headers. */
enum { logic_typespec = 641, typespec_relation = 605 };
static int failed;

static void check(int ok, const char *what)
{
    if (!ok) {
        vpi_printf("Failed: %s\n", what);
        failed = 1;
    }
}

static void check_spec(const char *name, const char *type_name, int left,
                       int right, int size, int signed_flag,
                       const char *typedef_name)
{
    vpiHandle net = vpi_handle_by_name(name, NULL);
    check(net != NULL, name);
    if (!net) return;
    /* An ordinary net is a plain wire, not a #3959 interconnect object. */
    if (vpi_get(vpiType, net) != vpiNet ||
        vpi_get(vpiNetType, net) != vpiWire) {
        vpi_printf("%s: not a plain wire\n", name);
        failed = 1;
    }
    vpiHandle spec = vpi_handle(typespec_relation, net);
    check(spec != NULL, name);
    if (!spec) return;
    int code = vpi_get(vpiType, spec);
    const char *actual = vpi_get_str(vpiType, spec);
    if (code != logic_typespec || !actual ||
        strcmp(actual, type_name) != 0 ||
        vpi_get(vpiLeftRange, spec) != left ||
        vpi_get(vpiRightRange, spec) != right ||
        vpi_get(vpiSize, spec) != size ||
        vpi_get(vpiSigned, spec) != signed_flag) {
        vpi_printf("%s: code=%d (%s) left=%d right=%d size=%d signed=%d\n",
                   name, code, actual ? actual : "(null)",
                   vpi_get(vpiLeftRange, spec), vpi_get(vpiRightRange, spec),
                   vpi_get(vpiSize, spec), vpi_get(vpiSigned, spec));
        failed = 1;
    }
    const char *tn = vpi_get_str(vpiName, spec);
    if (typedef_name ? !tn || strcmp(tn, typedef_name) != 0 : tn != NULL) {
        vpi_printf("%s: typespec name=%s\n", name, tn ? tn : "(null)");
        failed = 1;
    }
}

static PLI_INT32 probe(PLI_BYTE8 *user_data)
{
    (void)user_data;
    check_spec("top.implied", "vpiLogicTypespec", 0, 0, 1, 0, NULL);
    check_spec("top.signed_vec", "vpiLogicTypespec", 3, 2, 2, 1, NULL);
    check_spec("top.one_bit", "vpiLogicTypespec", 0, 0, 1, 0, NULL);
    check_spec("top.nib", "vpiLogicTypespec", 3, 0, 4, 0, "nibble_t");
    /* Collapsed-port control: the port net keeps its own declaration
       metadata and is not an interconnect object. */
    check_spec("top.u.collapsed", "vpiLogicTypespec", 0, 0, 1, 0, NULL);
    if (failed) vpip_set_return_value(1);
    else vpi_printf("PASSED\n");
    return 0;
}

static void setup(void)
{
    s_vpi_systf_data tf = {.type = vpiSysTask, .tfname = "$probe_net_typespec",
                          .calltf = probe};
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {setup, NULL};
