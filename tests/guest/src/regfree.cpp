// COM without registration: the program's manifest names a private assembly, which names a second one, in a directory.
// The second one's manifest says which DLL has a class, what the class is called, which interface has a proxy and where
// a type library is. A third has a class for .NET (regfree.cs), which its runtime makes. None of it is in the registry.
#include <windows.h>

#include <objbase.h>
#include <oleauto.h>

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>

static const wchar_t kLibrary[] = L"{5F0B2D9A-0001-4C1B-9E57-706F636B6E74}";
static const wchar_t kInterface[] = L"{5F0B2D9A-0002-4C1B-9E57-706F636B6E74}";
static const wchar_t kProxy[] = L"{5F0B2D9A-0003-4C1B-9E57-706F636B6E74}";
static const wchar_t kLast[] = L"{5F0B2D9A-0004-4C1B-9E57-706F636B6E74}";

static void write(const wchar_t* path, const std::string& text) {
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n;
    WriteFile(f, text.data(), static_cast<DWORD>(text.size()), &n, nullptr);
    CloseHandle(f);
}

static void look() {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    CLSID id;
    HRESULT hr = CLSIDFromProgID(L"PocketNT.Words", &id);
    printf("the name: %08lx\n", hr);
    IDispatch* words = nullptr;
    if (SUCCEEDED(hr)) hr = CoCreateInstance(id, nullptr, CLSCTX_INPROC_SERVER, IID_IDispatch, reinterpret_cast<void**>(&words));
    printf("the class: %08lx, from %s\n", hr, GetModuleHandleW(L"pntwords.dll") ? "its assembly" : "elsewhere");
    if (words) words->Release();
    IDispatch* managed = nullptr;
    VARIANT answer{};
    hr = CLSIDFromProgID(L"PocketNT.Managed", &id);
    if (SUCCEEDED(hr)) hr = CoCreateInstance(id, nullptr, CLSCTX_INPROC_SERVER, IID_IDispatch, reinterpret_cast<void**>(&managed));
    if (managed) {
        wchar_t answers[] = L"Answer", *member = answers;
        DISPID number;
        DISPPARAMS none{};
        hr = managed->GetIDsOfNames(IID_NULL, &member, 1, LOCALE_USER_DEFAULT, &number);
        if (SUCCEEDED(hr)) hr = managed->Invoke(number, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &none, &answer, nullptr, nullptr);
        managed->Release();
    }
    printf("the class for .NET: %08lx, answers %ld\n", hr, answer.vt == VT_I4 ? answer.lVal : 0);
    for (const wchar_t* text : {kInterface, kLast}) {
        IID iid;
        CLSID proxy = {};
        IIDFromString(text, &iid);
        hr = CoGetPSClsid(iid, &proxy);
        wchar_t got[40] = L"";
        StringFromGUID2(proxy, got, 40);
        printf("the interface: %08lx, %s\n", hr, !wcscmp(got, kProxy) ? "its proxy" : "no proxy");
    }
    IIDFromString(kLibrary, &id);
    BSTR file = nullptr;
    hr = QueryPathOfRegTypeLib(id, 1, 0, 0, &file);
    printf("the type library: %08lx, in %s\n", hr, file && wcsstr(file, L"pntsecond\\pntwords.dll") ? "its assembly" : "no file");
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 1) {
        look();
        return 0;
    }
    wchar_t dir[MAX_PATH], from[MAX_PATH];
    GetModuleFileNameW(nullptr, dir, MAX_PATH);
    *wcsrchr(dir, L'\\') = 0;
    SetCurrentDirectoryW(dir);
    CreateDirectoryW(L"pntsecond", nullptr);
    GetSystemDirectoryW(from, MAX_PATH);
    wcscat(from, L"\\scrrun.dll");
    CopyFileW(from, L"pntsecond\\pntwords.dll", FALSE);
    const std::string head = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\r\n";
    write(L"pntfirst.manifest", head + "<!-- <file name=\"no.dll\"> --><assemblyIdentity type=\"win32\" name=\"pntfirst\" version=\"1.0.0.0\"/>\r\n"
          "<dependency optional=\"yes\"><dependentAssembly><assemblyIdentity type=\"win32\" name=\"pntmissing\" version=\"1.0.0.0\"/></dependentAssembly></dependency>\r\n"
          "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"pntmanaged\" version=\"1.0.0.0\"/></dependentAssembly></dependency>\r\n"
          "<dependency><dependentAssembly><assemblyIdentity type=\"win32\" name=\"pntsecond\\words\" version=\"1.0.0.0\"></assemblyIdentity></dependentAssembly></dependency></assembly>");
    write(L"pntmanaged.manifest", head + "<assemblyIdentity type=\"win32\" name=\"pntmanaged\" version=\"1.0.0.0\"/>\r\n"
          "<clrClass clsid=\"{5F0B2D9A-0005-4C1B-9E57-706F636B6E74}\" progid=\"PocketNT.Managed\" threadingModel=\"Both\" name=\"PocketNT.Managed\" runtimeVersion=\"v4.0.30319\"></clrClass></assembly>");
    std::string text = head + "<assemblyIdentity type=\"win32\" name=\"pntsecond\\words\" version=\"1.0.0.0\"/>\r\n<file name=\"pntwords.dll\">\r\n"
          "  <comClass clsid=\"{EE09B103-97E0-11CF-978F-00A02463E06F}\" threadingModel = 'Both'\r\n    description=\"a > dictionary\"><progid>PocketNT.Words</progid></comClass>\r\n"
          "  <typelib tlbid=\"{5F0B2D9A-0001-4C1B-9E57-706F636B6E74}\" version=\"1.0\" helpdir=\"\" resourceid=\"1\" flags=\"HASDISKIMAGE\"/>\r\n</file>\r\n";
    text += "<comInterfaceExternalProxyStub name=\"IFirst\" iid=\"{5F0B2D9A-0002-4C1B-9E57-706F636B6E74}\" numMethods=\"5\" proxyStubClsid32=\"{5F0B2D9A-0003-4C1B-9E57-706F636B6E74}\"/>\r\n";
    for (int i = 0; i < 1000; ++i) {  // more than fits in 64 KB
        char line[256];
        snprintf(line, sizeof line, "<comInterfaceExternalProxyStub name=\"I%d\" iid=\"{%08X-0002-4C1B-9E57-706F636B6E74}\" numMethods=\"3\" proxyStubClsid32=\"{00020424-0000-0000-C000-000000000046}\"/>\r\n", i, i * 0x01234567);
        text += line;
    }
    text += "<asmv1:comInterfaceExternalProxyStub xmlns:asmv1=\"urn:schemas-microsoft-com:asm.v1\" proxyStubClsid32=\"{5F0B2D9A-0003-4C1B-9E57-706F636B6E74}\" iid=\"{5F0B2D9A-0004-4C1B-9E57-706F636B6E74}\" name=\"ILast\"/>\r\n</assembly>\r\n";
    write(L"pntsecond\\words.manifest", text);
    char line[MAX_PATH * 2];
    snprintf(line, sizeof line, "\"%s\" look", argv[0]);
    STARTUPINFOA si{sizeof(si)};
    PROCESS_INFORMATION pi;
    if (CreateProcessA(nullptr, line, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) WaitForSingleObject(pi.hProcess, 20000);
    DeleteFileW(L"pntsecond\\pntwords.dll");
    DeleteFileW(L"pntsecond\\words.manifest");
    RemoveDirectoryW(L"pntsecond");
    DeleteFileW(L"pntfirst.manifest");
    DeleteFileW(L"pntmanaged.manifest");
}
