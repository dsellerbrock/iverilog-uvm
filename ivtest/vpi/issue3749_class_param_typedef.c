#include <string.h>
#include <stdio.h>
#include <vpi_user.h>
#include <sv_vpi_user.h>

static int failures;
static const char *current_scope_name;

static void fail(const char *what, const char *name)
{
    vpi_printf("FAIL: %s (%s)\n", what, name ? name : "<null>");
    ++failures;
}

static void expect(int condition, const char *what, const char *name)
{
    if (!condition)
        fail(what, name);
}

static int get_int(vpiHandle obj)
{
    s_vpi_value value = {0};
    value.format = vpiIntVal;
    if (obj)
        vpi_get_value(obj, &value);
    return obj && value.format == vpiIntVal ? value.value.integer : -999;
}

static int default_value(vpiHandle param)
{
    return get_int(vpi_handle(vpiExpr, param));
}

static vpiHandle find_child_by_name(vpiHandle owner, int selector, const char *name)
{
    vpiHandle iter = vpi_iterate(selector, owner);
    vpiHandle item;
    while (iter && (item = vpi_scan(iter))) {
        const char *item_name = vpi_get_str(vpiName, item);
        if (item_name && !strcmp(item_name, name))
            return item;
    }
    return 0;
}

static void check_typeparam(vpiHandle owner, int expected_typespec, const char *name)
{
    vpiHandle param = find_child_by_name(owner, vpiTypeParameter, name);
    expect(param != 0, "missing type parameter", name);
    if (!param)
        return;
    expect(vpi_get(vpiType, param) == vpiTypeParameter, "type parameter kind", name);
    expect(vpi_get(vpiLocalParam, param) == 0, "type parameter local flag", name);
    vpiHandle ts = vpi_handle(vpiTypespec, param);
    expect(ts != 0, "type parameter typespec", name);
    if (ts)
        expect(vpi_get(vpiType, ts) == expected_typespec, "type parameter typespec kind", name);
}

static void check_typedefs(vpiHandle owner, vpiHandle box_defn,
                           vpiHandle alpha_defn, int scalar_type)
{
    static const char *expected_names[] = {"word_t", "self_t", "alpha_t", "scalar_t"};
    const unsigned expected_count = sizeof(expected_names) / sizeof(*expected_names);
    unsigned seen = 0, total = 0;
    vpiHandle iter = vpi_iterate(vpiTypedef, owner);
    vpiHandle item;
    while (iter && (item = vpi_scan(iter))) {
        ++total;
        const char *name = vpi_get_str(vpiName, item);
        unsigned idx;
        for (idx = 0; idx < expected_count; ++idx)
            if (name && !strcmp(name, expected_names[idx]))
                break;
        expect(idx < expected_count, "unexpected typedef", name);
        if (idx == expected_count)
            continue;
        expect(!(seen & (1u << idx)), "duplicate typedef", name);
        seen |= 1u << idx;
        if (!strcmp(expected_names[idx], "word_t")) {
            expect(vpi_get(vpiType, item) == vpiIntTypespec, "scalar typedef kind", "word_t");
        } else if (!strcmp(expected_names[idx], "scalar_t")) {
            expect(vpi_get(vpiType, item) == scalar_type, "type parameter typedef kind", "scalar_t");
        } else {
            expect(vpi_get(vpiType, item) == vpiClassTypespec, "class typedef kind", expected_names[idx]);
            vpiHandle alias = vpi_handle(vpiTypedefAlias, item);
            expect(alias != 0, "class typedef alias target", expected_names[idx]);
            if (alias)
                expect(vpi_get(vpiType, alias) == vpiClassTypespec,
                       "class typedef alias kind", expected_names[idx]);
            vpiHandle target = vpi_handle(vpiClassDefn, item);
            vpiHandle expected_target = !strcmp(expected_names[idx], "self_t")
                                        ? box_defn : alpha_defn;
            expect(target == expected_target, "lexical class alias target", expected_names[idx]);
            if (alias)
                expect(vpi_handle(vpiClassDefn, alias) == expected_target,
                       "class alias definition identity", expected_names[idx]);
        }
    }
    expect(total == expected_count && seen == (1u << expected_count) - 1,
           "exact source typedef set", current_scope_name);
}

static void check_scope(vpiHandle owner, int is_specialization,
                        int width_value, int scalar_type,
                        vpiHandle box_defn, vpiHandle alpha_defn)
{
    static const char *expected_params[] = {"W", "B", "X"};
    static const int expected_local[] = {0, 1, 1};
    static const int expected_values[] = {8, 3, 8};
    static const int expected_values_16[] = {16, 3, 16};
    unsigned count = 0;
    vpiHandle iter = vpi_iterate(vpiParameter, owner);
    vpiHandle item;
    while (iter && (item = vpi_scan(iter))) {
        ++count;
        const char *name = vpi_get_str(vpiName, item);
        unsigned idx;
        for (idx = 0; idx < 3; ++idx)
            if (name && !strcmp(name, expected_params[idx]))
                break;
        expect(idx < 3, "unexpected value parameter", name);
        if (idx == 3)
            continue;
        expect(vpi_get(vpiType, item) == vpiParameter, "value parameter kind", name);
        expect(vpi_get(vpiLocalParam, item) == expected_local[idx], "value parameter local flag", name);
        int expected = width_value == 16 ? expected_values_16[idx] : expected_values[idx];
        int actual = is_specialization ? get_int(item) : default_value(item);
        expect(actual == expected, is_specialization ? "specialization parameter value"
                                                     : "value parameter default", name);
    }
    expect(count == 3, "exact value parameter set", current_scope_name);
    check_typeparam(owner, scalar_type, "T");
    check_typedefs(owner, box_defn, alpha_defn, scalar_type);
}

static PLI_INT32 check_start(PLI_BYTE8 *data)
{
    (void)data;
    vpiHandle top = vpi_handle_by_name("top", 0);
    vpiHandle box_defn = 0, alpha_defn = 0;
    vpiHandle iter = vpi_iterate(vpiClassDefn, top);
    vpiHandle item;
    while (iter && (item = vpi_scan(iter))) {
        const char *name = vpi_get_str(vpiName, item);
        if (name && !strcmp(name, "Box"))
            box_defn = item;
        else if (name && !strcmp(name, "Alpha"))
            alpha_defn = item;
    }
    expect(box_defn != 0, "Box definition", "Box");
    expect(alpha_defn != 0, "Alpha definition", "Alpha");
    if (!box_defn || !alpha_defn)
        return 0;

    current_scope_name = "definition";
    check_scope(box_defn, 0, 8, vpiBitTypespec, box_defn, alpha_defn);

    vpiHandle spec_iter = vpi_iterate(vpiClassTypespec, box_defn);
    unsigned specializations = 0;
    int saw8 = 0, saw16 = 0;
    vpiHandle spec;
    while (spec_iter && (spec = vpi_scan(spec_iter))) {
        ++specializations;
        expect(vpi_get(vpiType, spec) == vpiClassTypespec, "specialization kind", "Box");
        expect(vpi_handle(vpiClassDefn, spec) == box_defn,
               "specialization definition identity", "Box");
        vpiHandle w = find_child_by_name(spec, vpiParameter, "W");
        int width = get_int(w);
        current_scope_name = width == 8 ? "specialization 8" :
                             width == 16 ? "specialization 16" : "specialization ?";
        expect(width == 8 || width == 16, "specialization width value", current_scope_name);
        if (width == 8)
            saw8 = 1;
        if (width == 16)
            saw16 = 1;
        check_scope(spec, 1, width == 16 ? 16 : 8,
                    width == 16 ? vpiLogicTypespec : vpiBitTypespec,
                    box_defn, alpha_defn);
    }
    expect(specializations == 2 && saw8 && saw16,
           "two distinct specializations", "Box");

    vpiHandle b0 = vpi_handle_by_name("top.b0", 0);
    vpiHandle b1 = vpi_handle_by_name("top.b1", 0);
    vpiHandle ts0 = b0 ? vpi_handle(vpiTypespec, b0) : 0;
    vpiHandle ts1 = b1 ? vpi_handle(vpiTypespec, b1) : 0;
    expect(ts0 && ts1 && ts0 != ts1, "distinct variable typespecs", "top.b0/b1");
    if (ts0 && ts1) {
        vpiHandle w0 = find_child_by_name(ts0, vpiParameter, "W");
        vpiHandle w1 = find_child_by_name(ts1, vpiParameter, "W");
        expect(w0 && w1 && get_int(w0) == 8 && get_int(w1) == 16,
               "variable specialization values", "top.b0/b1");
    }
    return 0;
}

static PLI_INT32 result(PLI_BYTE8 *data)
{
    (void)data;
    if (!failures)
        vpi_printf("PASSED\n");
    return 0;
}

static void register_probe(void)
{
    s_vpi_systf_data tf = {0};
    tf.type = vpiSysTask;
    tf.tfname = "$issue3749_check";
    tf.calltf = check_start;
    vpi_register_systf(&tf);
    tf.tfname = "$issue3749_result";
    tf.calltf = result;
    vpi_register_systf(&tf);
}

void (*vlog_startup_routines[])(void) = {register_probe, 0};
