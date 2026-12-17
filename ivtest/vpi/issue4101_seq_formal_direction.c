#include <string.h>
#include "vpi_user.h"
#include "sv_vpi_user.h"

static int check_formal(vpiHandle seq, unsigned idx, const char *want_name,
                        int want_dir)
{
    vpiHandle iter = vpi_iterate(vpiSeqFormalDecl, seq);
    vpiHandle formal = 0;
    unsigned i;
    for (i = 0; iter && i <= idx; i += 1) {
        formal = vpi_scan(iter);
        if (!formal) {
            iter = 0;
            break;
        }
    }
    if (iter) vpi_free_object(iter);
    if (!formal) {
        vpi_printf("FAIL missing formal %u %s\n", idx, want_name);
        return 1;
    }
    if (strcmp(vpi_get_str(vpiName, formal), want_name) != 0 ||
        vpi_get(vpiType, formal) != vpiSeqFormalDecl ||
        vpi_handle(vpiParent, formal) != seq ||
        vpi_get(vpiDirection, formal) != want_dir) {
        vpi_printf("FAIL formal %u %s name=%s type=%d dir=%d want_dir=%d\n",
                   idx, want_name, vpi_get_str(vpiName, formal),
                   vpi_get(vpiType, formal),
                   vpi_get(vpiDirection, formal), want_dir);
        return 1;
    }
    return 0;
}

static int check_instance(const char *path)
{
    static const char *names[] =
        { "zeta", "alpha", "beta", "gamma", "delta", "epsilon" };
    static const int dirs[] =
        { vpiNoDirection, vpiInput, vpiInput,
          vpiNoDirection, vpiNoDirection, vpiNoDirection };
    vpiHandle seq = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
    int fail = 0;
    unsigned i;
    if (!seq || vpi_get(vpiType, seq) != vpiSequenceDecl) {
        vpi_printf("FAIL sequence declaration lookup %s\n", path);
        return 1;
    }
    for (i = 0; i < sizeof names / sizeof names[0]; i += 1)
        fail |= check_formal(seq, i, names[i], dirs[i]);

    {
        vpiHandle i1 = vpi_iterate(vpiSeqFormalDecl, seq);
        vpiHandle i2 = vpi_iterate(vpiSeqFormalDecl, seq);
        vpiHandle f1 = i1 ? vpi_scan(i1) : 0;
        vpiHandle f2 = i2 ? vpi_scan(i2) : 0;
        vpiHandle f3 = i1 ? vpi_scan(i1) : 0;
        if (!f1 || !f2 || !f3 || f1 != f2 || f3 == f1 ||
            strcmp(vpi_get_str(vpiName, f1), "zeta") != 0 ||
            strcmp(vpi_get_str(vpiName, f2), "zeta") != 0 ||
            strcmp(vpi_get_str(vpiName, f3), "alpha") != 0) {
            vpi_printf("FAIL repeated or interleaved iteration %s\n", path);
            fail = 1;
        }
        if (i1) vpi_free_object(i1);
        if (i2) vpi_free_object(i2);
    }
    {
        vpiHandle iter = vpi_iterate(vpiSeqFormalDecl, seq);
        vpiHandle f;
        unsigned count = 0;
        while (iter && (f = vpi_scan(iter))) count += 1;
        if (count != 6) {
            vpi_printf("FAIL count or exhaustion %s count=%u\n", path, count);
            fail = 1;
        }
    }
    return fail;
}

static PLI_INT32 probe(p_cb_data cb)
{
    vpiHandle empty, eg, empty_iter, seq0, seq1;
    vpiHandle it0, it1, f0, f1;
    int fail = 0;
    (void)cb;
    fail |= check_instance("top.u0.sq");
    fail |= check_instance("top.u1.sq");

    empty = vpi_handle_by_name((PLI_BYTE8 *)"top.u0.empty_sq", 0);
    empty_iter = empty ? vpi_iterate(vpiSeqFormalDecl, empty) : 0;
    if (!empty || empty_iter) {
        vpi_printf("FAIL zero-formal sequence iterator\n");
        fail = 1;
    }
    eg = vpi_handle_by_name((PLI_BYTE8 *)"top.g.sq", 0);
    fail |= check_formal(eg, 0, "x", vpiNoDirection);

    seq0 = vpi_handle_by_name((PLI_BYTE8 *)"top.u0.sq", 0);
    seq1 = vpi_handle_by_name((PLI_BYTE8 *)"top.u1.sq", 0);
    it0 = seq0 ? vpi_iterate(vpiSeqFormalDecl, seq0) : 0;
    it1 = seq1 ? vpi_iterate(vpiSeqFormalDecl, seq1) : 0;
    f0 = it0 ? vpi_scan(it0) : 0;
    f1 = it1 ? vpi_scan(it1) : 0;
    if (!f0 || !f1 || f0 == f1 ||
        vpi_handle(vpiParent, f0) == vpi_handle(vpiParent, f1)) {
        vpi_printf("FAIL distinct formal identity between instances\n");
        fail = 1;
    }
    if (it0) vpi_free_object(it0);
    if (it1) vpi_free_object(it1);

    if (!fail)
        vpi_printf("PASSED\n");
    return 0;
}

static void startup(void)
{
    s_cb_data cb = {0};
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = probe;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = {startup, 0};
