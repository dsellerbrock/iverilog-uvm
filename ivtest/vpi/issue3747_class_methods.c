#include <string.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

/* Allow the same probe to run on the pre-fix VPI headers. */
#ifndef vpiMethods
# define vpiMethods 730
#endif

static int failures;

static void check(int condition, const char *message)
{
    if (!condition) {
        vpi_printf("FAIL: %s\n", message);
        ++failures;
    }
}

static vpiHandle find_definition(const char *name)
{
    vpiHandle iter = vpi_iterate(vpiClassDefn, 0);
    vpiHandle defn;

    while (iter && (defn = vpi_scan(iter))) {
        const char *actual = vpi_get_str(vpiName, defn);
        if (actual && strcmp(actual, name) == 0)
            return defn;
    }
    return 0;
}

struct expected_method {
    const char *name;
    PLI_INT32 type;
};

/* Each declaration appears once, with its declared kind. A compiler-made
   constructor or an undeclared built-in would show up as an extra name. */
static void check_methods(vpiHandle defn, const struct expected_method *expected,
                          unsigned count, const char *message)
{
    unsigned seen = 0, actual = 0;
    vpiHandle iter = vpi_iterate(vpiMethods, defn);
    vpiHandle item;

    check((iter != 0) == (count != 0), message);
    if (!iter)
        return;
    while ((item = vpi_scan(iter))) {
        const char *name = vpi_get_str(vpiName, item);
        unsigned i;
        for (i = 0; i < count; ++i)
            if (name && strcmp(name, expected[i].name) == 0)
                break;
        check(i < count && !(seen & (1u << i)), message);
        if (i < count) {
            seen |= 1u << i;
            check(vpi_get(vpiType, item) == expected[i].type, expected[i].name);
        }
        ++actual;
    }
    check(actual == count && seen == (1u << count) - 1, message);
}

/* The immediate internal scopes are the declared method scopes, so a
   method local must not be reachable there. */
static void check_internal_scopes(vpiHandle defn,
                                  const struct expected_method *expected,
                                  unsigned count, const char *message)
{
    unsigned seen = 0, actual = 0;
    vpiHandle iter = vpi_iterate(vpiInternalScope, defn);
    vpiHandle item;

    check((iter != 0) == (count != 0), message);
    if (!iter)
        return;
    while ((item = vpi_scan(iter))) {
        const char *name = vpi_get_str(vpiName, item);
        unsigned i;
        check(vpi_get(vpiType, item) == vpiTask ||
              vpi_get(vpiType, item) == vpiFunction, "internal scope kind");
        for (i = 0; i < count; ++i)
            if (name && strcmp(name, expected[i].name) == 0)
                break;
        check(i < count && !(seen & (1u << i)), message);
        if (i < count)
            seen |= 1u << i;
        ++actual;
    }
    check(actual == count && seen == (1u << count) - 1, message);
}

static PLI_INT32 check_at_start(p_cb_data data)
{
    static const struct expected_method methods[] = {
        {"ext", vpiFunction},
        {"get_prop", vpiFunction},
        {"new", vpiFunction},
        {"sf", vpiFunction},
        {"t", vpiTask},
    };
    vpiHandle defn = find_definition("C");
    vpiHandle implicit = find_definition("E");

    (void)data;
    check(defn != 0, "definition C");
    check(implicit != 0, "definition E");
    if (defn) {
        check_methods(defn, methods, 5, "declared methods of C");
        check_internal_scopes(defn, methods, 5, "internal scopes of C");
        check(vpi_get(vpiType, vpi_handle(vpiScope, defn)) == vpiPackage,
              "definition lexical owner");
    }
    if (implicit) {
        check_methods(implicit, 0, 0, "generated constructor is not a method");
        check_internal_scopes(implicit, 0, 0, "no internal scopes of E");
    }
    if (!failures)
        vpi_printf("PASSED (14 checks)\n");
    return 0;
}

static void register_probe(void)
{
    s_cb_data cb = {0};
    cb.reason = cbStartOfSimulation;
    cb.cb_rtn = check_at_start;
    vpi_register_cb(&cb);
}

void (*vlog_startup_routines[])(void) = { register_probe, 0 };
