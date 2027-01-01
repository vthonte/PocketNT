// OLE DB and ADO, by which programs reach their data: they are parts of Windows, but in a folder below Program Files. A small table that
// is only in memory needs all of them, and no database.
#include <windows.h>

#include <objbase.h>
#include <oleauto.h>

#include <cstdio>
#include <initializer_list>

static HRESULT failed;  // the first that did

// Calls a method, or gets or sets a property. The arguments come as they are written, and Windows wants them the other way round.
static VARIANT call(IDispatch* of, const wchar_t* name, WORD how, std::initializer_list<VARIANT> given = {}) {
    VARIANT result, args[4];
    VariantInit(&result);
    UINT n = static_cast<UINT>(given.size()), k = n;
    for (const VARIANT& v : given) args[--k] = v;
    DISPID id, put = DISPID_PROPERTYPUT;
    HRESULT hr = of ? of->GetIDsOfNames(IID_NULL, const_cast<wchar_t**>(&name), 1, LOCALE_USER_DEFAULT, &id) : E_POINTER;
    DISPPARAMS p = {args, how == DISPATCH_PROPERTYPUT ? &put : nullptr, n, how == DISPATCH_PROPERTYPUT ? 1u : 0u};
    if (SUCCEEDED(hr)) hr = of->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, how, &p, how == DISPATCH_PROPERTYPUT ? nullptr : &result, nullptr, nullptr);
    if (FAILED(hr) && SUCCEEDED(failed)) failed = hr, printf("%ls: %08lx\n", name, hr);
    return result;
}

static VARIANT number(LONG n) {
    VARIANT v;
    v.vt = VT_I4, v.lVal = n;
    return v;
}

static VARIANT text(const wchar_t* s) {
    VARIANT v;
    v.vt = VT_BSTR, v.bstrVal = SysAllocString(s);
    return v;
}

static IDispatch* object(const VARIANT& v) { return v.vt == VT_DISPATCH ? v.pdispVal : nullptr; }

static IUnknown* made(const char* what, const wchar_t* name, REFIID as) {
    CLSID id;
    HRESULT hr = CLSIDFromProgID(name, &id);
    void* it = nullptr;
    if (SUCCEEDED(hr)) hr = CoCreateInstance(id, nullptr, CLSCTX_INPROC_SERVER, as, &it);
    printf("%s: %08lx\n", what, hr);
    return static_cast<IUnknown*>(it);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    made("OLE DB", L"MSDASC.MSDAINITIALIZE", IID_IUnknown);
    IDispatch* set = static_cast<IDispatch*>(made("ADO", L"ADODB.Recordset", IID_IDispatch));
    call(set, L"CursorLocation", DISPATCH_PROPERTYPUT, {number(3)});  // adUseClient
    IDispatch* fields = object(call(set, L"Fields", DISPATCH_PROPERTYGET));
    call(fields, L"Append", DISPATCH_METHOD, {text(L"fruit"), number(202 /*adVarWChar*/), number(20)});
    call(set, L"Open", DISPATCH_METHOD);
    for (const wchar_t* fruit : {L"pears", L"apples", L"plums"}) {
        call(set, L"AddNew", DISPATCH_METHOD);
        call(object(call(fields, L"Item", DISPATCH_PROPERTYGET, {text(L"fruit")})), L"Value", DISPATCH_PROPERTYPUT, {text(fruit)});
        call(set, L"Update", DISPATCH_METHOD);
    }
    call(set, L"Sort", DISPATCH_PROPERTYPUT, {text(L"fruit")});
    call(set, L"MoveFirst", DISPATCH_METHOD);
    const VARIANT count = call(set, L"RecordCount", DISPATCH_PROPERTYGET);
    const VARIANT first = call(object(call(fields, L"Item", DISPATCH_PROPERTYGET, {text(L"fruit")})), L"Value", DISPATCH_PROPERTYGET);
    printf("records: %ld, the first in order: %ls\n", count.vt == VT_I4 ? count.lVal : -1, first.vt == VT_BSTR ? first.bstrVal : L"none");
}
