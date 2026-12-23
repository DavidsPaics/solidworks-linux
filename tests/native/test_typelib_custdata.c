/* Custom data on the functions, parameters, variables and interfaces of a new type library, before and after it
 * is saved.
 *
 * .NET stores such data when it describes a class to other programs, and gives up on the whole library if it
 * can't. The 3DEXPERIENCE Marketplace panel in SOLIDWORKS then stayed white.
 *
 * x86_64-w64-mingw32-gcc -O2 -o test_typelib_custdata.exe test_typelib_custdata.c -loleaut32 -lole32 -luuid
 */
#define COBJMACROS
#include <windows.h>
#include <oleauto.h>
#include <stdio.h>

static int failures, checks;

#define ok(condition, ...) do { \
    checks++; \
    if (!(condition)) { failures++; printf("line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } \
} while (0)

static const GUID guid_a = {0x54fc8f55, 0x38de, 0x4703, {0x9c, 0x4e, 0x25, 0x03, 0x51, 0x30, 0x2b, 0x1c}};
static const GUID guid_b = {0xdeadbeef, 0x1234, 0x5678, {1, 2, 3, 4, 5, 6, 7, 8}};
static const GUID guid_lib = {0x5b6c1c40, 0x7a1f, 0x4c3e, {0x91, 0x11, 1, 2, 3, 4, 5, 6}};
static WCHAR member_names[4][8] = {L"one", L"two", L"three", L"four"};
static WCHAR param_x[] = L"x", param_y[] = L"y";

static HRESULT set_func(ICreateTypeInfo2 *info, UINT index, const GUID *guid, int value)
{
    VARIANT var;
    V_VT(&var) = VT_I4;
    V_I4(&var) = value;
    return ICreateTypeInfo2_SetFuncCustData(info, index, guid, &var);
}

/* -1: no value; -2: error */
static int get_func(ITypeInfo2 *info, UINT index, const GUID *guid)
{
    VARIANT var;
    VariantInit(&var);
    if (FAILED(ITypeInfo2_GetFuncCustData(info, index, guid, &var))) return -2;
    return V_VT(&var) == VT_I4 ? V_I4(&var) : -1;
}

static HRESULT add_func(ICreateTypeInfo2 *info, UINT index, MEMBERID id)
{
    ELEMDESC params[2];
    FUNCDESC func;
    memset(&func, 0, sizeof(func));
    memset(params, 0, sizeof(params));
    params[0].tdesc.vt = VT_I4;
    params[1].tdesc.vt = VT_BSTR;
    params[0].paramdesc.wParamFlags = params[1].paramdesc.wParamFlags = PARAMFLAG_FIN;
    func.memid = id;
    func.funckind = FUNC_PUREVIRTUAL;
    func.invkind = INVOKE_FUNC;
    func.callconv = CC_STDCALL;
    func.cParams = 2;
    func.lprgelemdescParam = params;
    func.elemdescFunc.tdesc.vt = VT_HRESULT;
    return ICreateTypeInfo2_AddFuncDesc(info, index, &func);
}

static ICreateTypeInfo2 *create_info(ICreateTypeLib2 *lib, const WCHAR *name, TYPEKIND kind, ITypeInfo2 **reader)
{
    ICreateTypeInfo *info;
    ICreateTypeInfo2 *info2;
    ICreateTypeLib2_CreateTypeInfo(lib, (WCHAR *)name, kind, &info);
    ICreateTypeInfo_QueryInterface(info, &IID_ICreateTypeInfo2, (void **)&info2);
    ICreateTypeInfo_Release(info);
    ICreateTypeInfo2_QueryInterface(info2, &IID_ITypeInfo2, (void **)reader);
    return info2;
}

static void check_functions(ITypeInfo2 *info, const char *when)
{
    static const int expected[4] = {10, 20, 30, 40};
    CUSTDATA all;
    VARIANT var;
    HRESULT hr;
    UINT i;

    for (i = 0; i < 4; i++)
    {
        int value = get_func(info, i, &guid_a);
        ok(value == expected[i], "%s: function %u has %d instead of %d", when, i, value, expected[i]);
    }
    ok(get_func(info, 0, &guid_b) == 11, "%s: second value of function 0: %d", when, get_func(info, 0, &guid_b));
    ok(get_func(info, 1, &guid_b) == -1, "%s: function 1 has an unexpected second value", when);

    hr = ITypeInfo2_GetAllFuncCustData(info, 0, &all);
    ok(!hr && all.cCustData == 2, "%s: GetAllFuncCustData %lx, %lu values", when, hr, all.cCustData);
    if (!hr) ClearCustData(&all);

    VariantInit(&var);
    hr = ITypeInfo2_GetParamCustData(info, 2, 1, &guid_a, &var);
    ok(!hr && V_VT(&var) == VT_BSTR && !wcscmp(V_BSTR(&var), L"text"), "%s: parameter 1 of function 2: %lx, type %d",
       when, hr, V_VT(&var));
    VariantClear(&var);
    hr = ITypeInfo2_GetAllParamCustData(info, 2, 0, &all);
    ok(!hr && !all.cCustData, "%s: parameter 0 of function 2: %lx, %lu values", when, hr, all.cCustData);
    if (!hr) ClearCustData(&all);
}

static void check_variables(ITypeInfo2 *info, const char *when)
{
    VARIANT var;
    HRESULT hr;
    UINT i;
    for (i = 0; i < 3; i++)
    {
        VariantInit(&var);
        hr = ITypeInfo2_GetVarCustData(info, i, &guid_a, &var);
        ok(!hr && V_I4(&var) == 100 + i, "%s: variable %u: %lx, %ld", when, i, hr, V_I4(&var));
    }
}

static void check_interfaces(ITypeInfo2 *info, const char *when)
{
    VARIANT var;
    HRESULT hr;
    UINT i;
    for (i = 0; i < 3; i++)
    {
        VariantInit(&var);
        hr = ITypeInfo2_GetImplTypeCustData(info, i, &guid_a, &var);
        ok(!hr && V_I4(&var) == 200 + i, "%s: interface %u: %lx, %ld", when, i, hr, V_I4(&var));
    }
}

static void write_functions(ICreateTypeInfo2 *info, ITypeInfo2 *reader)
{
    LPOLESTR names[3];
    VARIANT var;
    HRESULT hr;
    UINT i;

    ok(set_func(info, 0, &guid_a, 1) == TYPE_E_ELEMENTNOTFOUND, "a function that doesn't exist was accepted");

    /* The order that .NET uses: add a function, describe it, add the next one. The last one goes in front. */
    for (i = 1; i < 4; i++)
    {
        hr = add_func(info, i - 1, 0x60010000 + i);
        ok(!hr, "AddFuncDesc %lx", hr);
        hr = set_func(info, i - 1, &guid_a, 10 * (i + 1));
        ok(!hr, "SetFuncCustData %lx", hr);
    }
    hr = add_func(info, 0, 0x60010000);
    ok(!hr, "AddFuncDesc in front %lx", hr);
    ok(get_func(reader, 0, &guid_a) == -1, "the new function took over a value: %d", get_func(reader, 0, &guid_a));
    set_func(info, 0, &guid_a, 9);
    set_func(info, 0, &guid_a, 10);
    set_func(info, 0, &guid_b, 11);

    V_VT(&var) = VT_BSTR;
    V_BSTR(&var) = SysAllocString(L"text");
    hr = ICreateTypeInfo2_SetParamCustData(info, 2, 1, &guid_a, &var);
    ok(!hr, "SetParamCustData %lx", hr);
    hr = ICreateTypeInfo2_SetParamCustData(info, 2, 2, &guid_a, &var);
    ok(hr == TYPE_E_ELEMENTNOTFOUND, "a parameter that doesn't exist: %lx", hr);
    VariantClear(&var);

    for (i = 0; i < 4; i++)
    {
        names[0] = member_names[i];
        names[1] = param_x;
        names[2] = param_y;
        ICreateTypeInfo2_SetFuncAndParamNames(info, i, names, 3);
    }
    check_functions(reader, "new");

    /* one more, deleted again: the entries move in both directions */
    add_func(info, 1, 0x60010010);
    set_func(info, 1, &guid_a, 99);
    hr = ICreateTypeInfo2_DeleteFuncDesc(info, 1);
    ok(!hr, "DeleteFuncDesc %lx", hr);
    check_functions(reader, "after a deletion");
}

static void write_variables(ICreateTypeInfo2 *info, ITypeInfo2 *reader)
{
    VARDESC desc;
    VARIANT var;
    HRESULT hr;
    UINT i;

    V_VT(&var) = VT_I4;
    for (i = 0; i < 3; i++)
    {
        memset(&desc, 0, sizeof(desc));
        desc.memid = 0x40000000 + i;
        desc.varkind = VAR_PERINSTANCE;
        desc.elemdescVar.tdesc.vt = VT_I4;
        hr = ICreateTypeInfo2_AddVarDesc(info, i, &desc);
        ok(!hr, "AddVarDesc %lx", hr);
        ICreateTypeInfo2_SetVarName(info, i, member_names[i]);
        V_I4(&var) = 100 + i;
        hr = ICreateTypeInfo2_SetVarCustData(info, i, &guid_a, &var);
        ok(!hr, "SetVarCustData %lx", hr);
    }
    hr = ICreateTypeInfo2_SetVarCustData(info, 3, &guid_a, &var);
    ok(hr == TYPE_E_ELEMENTNOTFOUND, "a variable that doesn't exist: %lx", hr);
    check_variables(reader, "new");
}

static void write_interfaces(ICreateTypeInfo2 *info, ITypeInfo2 *reader, ITypeInfo2 *interface_info)
{
    HREFTYPE ref;
    VARIANT var;
    HRESULT hr;
    UINT i;

    V_VT(&var) = VT_I4;
    for (i = 0; i < 3; i++)
    {
        ICreateTypeInfo2_AddRefTypeInfo(info, (ITypeInfo *)interface_info, &ref);
        hr = ICreateTypeInfo2_AddImplType(info, i, ref);
        ok(!hr, "AddImplType %lx", hr);
        V_I4(&var) = 200 + i;
        hr = ICreateTypeInfo2_SetImplTypeCustData(info, i, &guid_a, &var);
        ok(!hr, "SetImplTypeCustData %lx", hr);
    }
    hr = ICreateTypeInfo2_SetImplTypeCustData(info, 3, &guid_a, &var);
    ok(hr == TYPE_E_ELEMENTNOTFOUND, "an interface that doesn't exist: %lx", hr);
    check_interfaces(reader, "new");
}

static void check_file(const WCHAR *path)
{
    static void (*const check[3])(ITypeInfo2 *, const char *) = {check_functions, check_variables, check_interfaces};
    ITypeInfo2 *info2;
    ITypeInfo *info;
    ITypeLib *lib;
    HRESULT hr;
    UINT i;

    hr = LoadTypeLibEx(path, REGKIND_NONE, &lib);
    ok(!hr, "LoadTypeLibEx %lx", hr);
    if (hr) return;
    for (i = 0; i < 3; i++)
    {
        ITypeLib_GetTypeInfo(lib, i, &info);
        ITypeInfo_QueryInterface(info, &IID_ITypeInfo2, (void **)&info2);
        check[i](info2, "from the file");
        ITypeInfo2_Release(info2);
        ITypeInfo_Release(info);
    }
    ITypeLib_Release(lib);
}

int main(void)
{
    ICreateTypeInfo2 *functions, *variables, *coclass;
    ITypeInfo2 *functions_reader, *variables_reader, *coclass_reader;
    WCHAR dir[MAX_PATH], path[MAX_PATH];
    ICreateTypeLib2 *lib;
    HRESULT hr;

    CoInitialize(NULL);
    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"tlb", 0, path);
    hr = CreateTypeLib2(sizeof(void *) == 8 ? SYS_WIN64 : SYS_WIN32, path, &lib);
    ok(!hr, "CreateTypeLib2 %lx", hr);
    if (hr) return 1;
    ICreateTypeLib2_SetGuid(lib, &guid_lib);
    ICreateTypeLib2_SetName(lib, (WCHAR *)L"CustomData");

    functions = create_info(lib, L"ITest", TKIND_INTERFACE, &functions_reader);
    write_functions(functions, functions_reader);
    variables = create_info(lib, L"Record", TKIND_RECORD, &variables_reader);
    write_variables(variables, variables_reader);
    coclass = create_info(lib, L"Test", TKIND_COCLASS, &coclass_reader);
    write_interfaces(coclass, coclass_reader, functions_reader);

    hr = ICreateTypeLib2_SaveAllChanges(lib);
    ok(!hr, "SaveAllChanges %lx", hr);
    ITypeInfo2_Release(coclass_reader);
    ICreateTypeInfo2_Release(coclass);
    ITypeInfo2_Release(variables_reader);
    ICreateTypeInfo2_Release(variables);
    ITypeInfo2_Release(functions_reader);
    ICreateTypeInfo2_Release(functions);
    ICreateTypeLib2_Release(lib);

    check_file(path);
    DeleteFileW(path);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
