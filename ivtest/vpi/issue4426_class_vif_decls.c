/* IEEE 1800-2017/2023 37.30 detail 11 and 37.32 detail 11: a concrete class
 * typespec exposes one vpiVirtualInterfaceVar per declared interface member
 * slot, before any object exists. The declaration handles stay stable across
 * scans, carry the declared interface or modport typespec, and cannot read
 * or write a live object. */
#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int errors;

static void fail(const char *what, const char *path)
{
    vpi_printf("FAIL %s: %s\n", path, what);
    errors += 1;
}

static vpiHandle typespec_of(const char *path)
{
    vpiHandle var = vpi_handle_by_name((PLI_BYTE8 *)path, 0);
    vpiHandle typespec;
    if (!var) {
        fail("no variable", path);
        return 0;
    }
    typespec = vpi_handle(vpiClassTypespec, var);
    if (!typespec || vpi_get(vpiType, typespec) != vpiClassTypespec) {
        fail("no class typespec", path);
        return 0;
    }
    return typespec;
}

struct decl {
    const char *name;
    int index;
};

/* Scan one typespec, checking membership, names, fixed-array indices, the
 * declaration typespec, and handle stability between two scans. */
static void scan(const char *path, const struct decl *expect, unsigned n,
                 vpiHandle *first, int compare)
{
    vpiHandle typespec = typespec_of(path);
    vpiHandle iter, item;
    unsigned count = 0;

    if (!typespec) return;
    iter = vpi_iterate(vpiVirtualInterfaceVar, typespec);
    while (iter && (item = vpi_scan(iter))) {
        const char *name;
        vpiHandle spec, owner;
        if (count >= n) {
            fail("extra declaration", path);
            break;
        }
        name = vpi_get_str(vpiName, item);
        if (!name || strcmp(name, expect[count].name))
            fail("name mismatch", path);
        if (vpi_get(vpiIndex, item) != expect[count].index)
            fail("index mismatch", path);
        if (vpi_get(vpiType, item) != vpiVirtualInterfaceVar)
            fail("object type", path);
        spec = vpi_handle(vpiTypespec, item);
        if (!spec || vpi_get(vpiType, spec) != vpiInterfaceTypespec)
            fail("interface typespec", path);
        owner = vpi_handle(vpiScope, item);
        if (owner != typespec)
            fail("declaration scope", path);
        if (compare) {
            if (first[count] != item)
                fail("unstable declaration handle", path);
        } else if (first) {
            first[count] = item;
        }
        count += 1;
    }
    if (count != n)
        fail("membership count", path);
}

static void check_decls(void)
{
    static const struct decl class_c[] = {
        { "vif", -1 }, { "svif", -1 }, { "arr", 2 }, { "arr", 3 }
    };
    static const struct decl class_p2[] = { { "arr", 2 }, { "arr", 3 } };
    static const struct decl class_p5[] = { { "arr", 5 }, { "arr", 6 } };
    static vpiHandle c_first[4];
    vpiHandle typespec, iter, item, defn;

    /* Two scans: the same declaration handles must come back. */
    scan("top.c", class_c, 4, c_first, 0);
    scan("top.c", class_c, 4, c_first, 1);

    /* Parameter specializations keep their own bounds and resolved type. */
    scan("top.p2", class_p2, 2, 0, 0);
    scan("top.p5", class_p5, 2, 0, 0);

    /* An empty class has no dedicated iterator. */
    typespec = typespec_of("top.e");
    if (typespec && vpi_iterate(vpiVirtualInterfaceVar, typespec))
        fail("empty class iterator", "top.e");

    /* A modport declaration carries the modport typespec and its interface. */
    typespec = typespec_of("top.m");
    iter = typespec ? vpi_iterate(vpiVirtualInterfaceVar, typespec) : 0;
    item = iter ? vpi_scan(iter) : 0;
    if (!item) {
        fail("missing modport declaration", "top.m");
    } else {
        const char *name = vpi_get_str(vpiName, item);
        vpiHandle spec = vpi_handle(vpiTypespec, item);
        vpiHandle parent = spec ? vpi_handle(vpiParent, spec) : 0;
        const char *mp = spec ? vpi_get_str(vpiDefName, spec) : 0;
        const char *def = parent ? vpi_get_str(vpiDefName, parent) : 0;
        if (!name || strcmp(name, "mp_vif"))
            fail("modport name", "top.m");
        if (!spec || vpi_get(vpiType, spec) != vpiInterfaceTypespec
            || vpi_get(vpiIsModPort, spec) != 1
            || !mp || strcmp(mp, "master"))
            fail("modport typespec", "top.m");
        if (!parent || vpi_get(vpiIsModPort, parent)
            || !def || strcmp(def, "vif_t"))
            fail("modport parent interface", "top.m");
        if (vpi_scan(iter))
            fail("extra modport declaration", "top.m");
    }

    /* A lexical class definition has no dedicated virtual-interface
     * iterator; only a concrete typespec exposes declarations. */
    typespec = typespec_of("top.c");
    defn = typespec ? vpi_handle(vpiClassDefn, typespec) : 0;
    if (!defn)
        fail("no class definition", "top.c");
    else if (vpi_iterate(vpiVirtualInterfaceVar, defn))
        fail("lexical definition iterator", "top.c");

    /* A declaration handle must not read or write an arbitrary object. */
    if (c_first[0]) {
        s_vpi_value value;
        value.format = vpiStringVal;
        value.value.str = 0;
        vpi_get_value(c_first[0], &value);
        if (value.format != vpiSuppressVal)
            fail("declaration value is readable", "top.c");
        if (vpi_put_value(c_first[0], &value, 0, vpiNoDelay))
            fail("declaration is writable", "top.c");
    }
}

static PLI_INT32 before_construction(p_cb_data cb)
{
    (void)cb;
    check_decls();
    return 0;
}

static PLI_INT32 after_construction(p_cb_data cb)
{
    (void)cb;
    check_decls();
    if (!errors) vpi_printf("PASSED\n");
    return 0;
}

static void startup(void)
{
    s_cb_data cb = { 0 };
    struct t_vpi_time when = { vpiSimTime, 0, 1, 0.0 };

    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = before_construction;
    vpi_register_cb(&cb);

    cb.reason = cbReadWriteSynch;
    cb.time = &when;
    cb.cb_rtn = after_construction;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { startup, 0 };
