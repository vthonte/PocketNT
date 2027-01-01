#include "files.hpp"

#include "programs.hpp"
#include "texts.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>

namespace files {

static bool one_of(const wchar_t *file, const wchar_t *types) {
    const std::wstring dot = std::wstring(PathFindExtensionW(file)) + L" ";
    return dot.size() > 2 && StrStrIW(types, dot.c_str());
}

// Each type is followed by a space.
static constexpr wchar_t kPictures[] = L".jpg .jpeg .jpe .jfif .png .gif .bmp .dib .ico .tif .tiff .wdp .jxr ",
                         kMedia[] = L".mp4 .m4v .mp4v .mov .mkv .avi .wmv .asf .mpg .mpeg .mpe .m2v .mod .vob .ts .tts .m2t .m2ts .mts .3gp .3gpp .3g2 .flv .webm .ogv "
                                    L".mp3 .mp2 .m4a .aac .adt .adts .flac .wav .wma .aif .aiff .aifc .au .snd .mid .midi .rmi .mka .ogg .oga .opus .m3u .m3u8 .wpl .zpl .xspf ",
                         kBrowserMedia[] = L".mp4 .m4v .webm .mp3 .m4a .aac .flac .wav .ogg .oga .opus .ogv ",
                         kPages[] = L".htm .html .xhtml .xht .shtml .svg .webp .avif .mht .mhtml ",
                         kText[] = L".log .ini .inf .cfg .conf .csv .tsv .json .xml .yaml .yml .toml .md .srt .vtt .sub .nfo .c .h .cpp .hpp .cs .java .py .js .css .sh .sql .properties .gitignore ";

bool picture(const wchar_t *file) { return one_of(file, kPictures); }

// Windows takes paths of 260 characters and more only in this form. What is in an archive in an installer gets there soon.
static std::wstring long_path(const std::wstring &path) {
    return path.size() < 240 || path.rfind(L"\\\\", 0) == 0 ? path : L"\\\\?\\" + path;
}

static WORD pe_machine(const std::wstring &full) {
    HANDLE f = CreateFileW(long_path(full).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return 0;
    BYTE head[2048] = {};
    DWORD got = 0;
    ReadFile(f, head, sizeof head, &got, nullptr);
    CloseHandle(f);
    if (got < 0x40) return 0;
    const DWORD pe = *reinterpret_cast<DWORD *>(head + 0x3C);
    return pe < got - 6 ? *reinterpret_cast<WORD *>(head + pe + 4) : 0;
}

// Its path, if it is there and not a 32-bit program.
static std::wstring usable(const std::wstring &path) {
    wchar_t full[MAX_PATH] = L"";
    ExpandEnvironmentStringsW(path.c_str(), full, MAX_PATH);
    PathUnquoteSpacesW(full);
    const WORD machine = pe_machine(full);
    return machine == IMAGE_FILE_MACHINE_ARM64 || machine == IMAGE_FILE_MACHINE_AMD64 ? full : L"";
}

static std::wstring installed(const wchar_t *exe, std::initializer_list<const wchar_t *> places) {
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        wchar_t path[MAX_PATH] = L"";
        DWORD size = sizeof path;
        const std::wstring key = std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + exe;
        if (RegGetValueW(root, key.c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr, path, &size) == ERROR_SUCCESS)
            if (std::wstring p = usable(path); !p.empty()) return p;
    }
    for (const wchar_t *place : places)
        if (std::wstring p = usable(std::wstring(place) + L"\\" + exe); !p.empty()) return p;
    return {};
}

static std::wstring player() {
    std::wstring p = installed(L"vlc.exe", {L"%ProgramFiles%\\VideoLAN\\VLC"});
    if (p.empty()) p = installed(L"mpc-hc64.exe", {L"%ProgramFiles%\\MPC-HC"});
    if (p.empty()) p = installed(L"mpc-be64.exe", {L"%ProgramFiles%\\MPC-BE"});
    return p;
}

static std::wstring browser() {
    std::wstring p = installed(L"chrome.exe", {L"%ProgramFiles%\\Google\\Chrome\\Application", L"%LocalAppData%\\Google\\Chrome\\Application"});
    if (p.empty()) p = installed(L"msedge.exe", {L"%ProgramFiles(x86)%\\Microsoft\\Edge\\Application", L"%ProgramFiles%\\Microsoft\\Edge\\Application"});
    if (p.empty()) p = installed(L"firefox.exe", {L"%ProgramFiles%\\Mozilla Firefox"});
    return p;
}

static std::wstring editor() {
    std::wstring p = installed(L"notepad++.exe", {L"%ProgramFiles%\\Notepad++"});
    return p.empty() ? usable(L"%SystemRoot%\\System32\\notepad.exe") : p;
}

static std::wstring self() {
    wchar_t me[MAX_PATH];
    GetModuleFileNameW(nullptr, me, MAX_PATH);
    return me;
}

static bool start(const std::wstring &program, const std::wstring &args, const wchar_t *file) {
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOASYNC;
    info.lpFile = program.c_str();
    info.lpParameters = args.c_str();
    std::wstring folder(file);
    folder.resize(std::min(folder.rfind(L'\\') + 1, folder.size()));
    info.lpDirectory = folder.empty() ? nullptr : folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info);
}

static std::wstring quoted(const wchar_t *what) { return std::wstring(L"\"") + what + L"\""; }

// The type that the registry has for the file, if a program opens it. Windows itself leaves it to the user when more than one program
// has registered for a type since the last choice, and that comes here.
static std::wstring registered(const wchar_t *file) {
    const wchar_t *ext = PathFindExtensionW(file);
    if (!*ext) return {};
    auto opens = [](const std::wstring &type) {
        wchar_t command[1024] = L"";
        DWORD size = sizeof command;
        return !type.empty() && RegGetValueW(HKEY_CLASSES_ROOT, (type + L"\\shell\\open\\command").c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ, nullptr,
                                             command, &size) == ERROR_SUCCESS && *command && !StrStrIW(command, L"pntshell.exe\" open");
    };
    wchar_t type[256] = L"";
    DWORD size = sizeof type;
    RegGetValueW(HKEY_CLASSES_ROOT, ext, nullptr, RRF_RT_REG_SZ, nullptr, type, &size);
    if (opens(type)) return type;
    std::wstring found;
    HKEY more = nullptr;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, (std::wstring(ext) + L"\\OpenWithProgids").c_str(), 0, KEY_READ, &more) != ERROR_SUCCESS) return {};
    for (DWORD i = 0; found.empty(); i++) {
        DWORD n = ARRAYSIZE(type);
        if (RegEnumValueW(more, i, type, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        if (opens(type)) found = type;
    }
    RegCloseKey(more);
    return found;
}

static bool start_as(const std::wstring &type, const wchar_t *file) {
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof info;
    info.fMask = SEE_MASK_NOASYNC | SEE_MASK_CLASSNAME;
    info.lpVerb = L"open";
    info.lpClass = type.c_str();
    info.lpFile = file;
    info.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&info);
}

// The same for a link: starts the program that has registered for its scheme. ShellExecute with a type would load the page itself first.
static bool start_link(const wchar_t *link) {
    const std::wstring scheme(link, wcscspn(link, L":"));
    wchar_t text[1024] = L"";
    DWORD n = ARRAYSIZE(text);
    if (FAILED(AssocQueryStringW(ASSOCF_IS_PROTOCOL, ASSOCSTR_COMMAND, scheme.c_str(), L"open", text, &n)) || StrStrIW(text, L"pntshell.exe\" ")) return false;
    // A quote would end the argument.
    std::wstring line = text, address;
    for (const wchar_t *c = link; *c; c++) address += *c == L'"' ? std::wstring(L"%22") : std::wstring(1, *c);
    size_t at = line.find(L"%1");
    if (at == std::wstring::npos) at = line.find(L"%L");
    if (at == std::wstring::npos) at = line.find(L"%l");
    if (at == std::wstring::npos) return false;  // it is told by DDE or by COM
    line.replace(at, 2, address);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_DEFAULT_ERROR_MODE, nullptr, nullptr, &si, &pi)) return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

int open(const wchar_t *what) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    std::wstring program, before;
    const bool address = StrStrIW(what, L"http://") == what || StrStrIW(what, L"https://") == what;
    const bool link = address || (wcscspn(what, L":\\/") > 1 && what[wcscspn(what, L":\\/")] == L':');
    if (link) {
        if (start_link(what)) {
            CoUninitialize();
            return 0;
        }
    } else if (const std::wstring type = registered(what); !type.empty() && start_as(type, what)) {
        CoUninitialize();
        return 0;
    }
    if (address) program = browser();
    else if (one_of(what, kPictures)) program = self(), before = L"view ";
    else if (one_of(what, kMedia)) {
        program = player();
        if (program.empty() && one_of(what, kBrowserMedia)) program = browser();
    } else if (one_of(what, kPages)) program = browser();
    else if (one_of(what, L".pdf ")) {
        program = installed(L"SumatraPDF.exe", {L"%ProgramFiles%\\SumatraPDF", L"%LocalAppData%\\SumatraPDF"});
        if (program.empty()) program = browser();
    } else if (one_of(what, L".rtf ")) program = usable(L"%ProgramFiles%\\Windows NT\\Accessories\\wordpad.exe");
    else if (one_of(what, kText)) program = editor();
    // Its first window is the page, not the one that asks to sign in.
    if (!lstrcmpiW(PathFindFileNameW(program.c_str()), L"chrome.exe")) before = L"--no-first-run --no-default-browser-check ";
    const bool ok = (!program.empty() && start(program, before + quoted(what), address ? L"" : what)) || ui::to_android(L"open", what);
    CoUninitialize();
    return ok ? 0 : 1;
}

// ---- Open with ----

struct Choice {
    std::wstring name, program, before;  // no program: Android
};

static std::vector<Choice> choices(const wchar_t *file) {
    std::vector<Choice> all;
    if (picture(file)) all.push_back({text_of(Text::Viewer), self(), L"view "});
    wchar_t windows[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(windows, MAX_PATH);
    std::vector<programs::Program> *found = programs::find();
    for (const programs::Program &p : *found) {
        std::wstring target = p.path;
        IShellLinkW *link = nullptr;
        IPersistFile *in = nullptr;
        if (!lstrcmpiW(PathFindExtensionW(target.c_str()), L".lnk") &&
            SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&link)))) {
            wchar_t path[MAX_PATH] = L"";
            if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&in))) && SUCCEEDED(in->Load(p.path.c_str(), STGM_READ)))
                link->GetPath(path, MAX_PATH, nullptr, 0);
            target = path;
            if (in) in->Release();
            link->Release();
        }
        // Of Windows' own, only the editor opens files.
        const wchar_t *name = PathFindFileNameW(target.c_str());
        if (!StrCmpNIW(target.c_str(), windows, static_cast<int>(n)) && lstrcmpiW(name, L"notepad.exe")) continue;
        if (StrStrIW(name, L"unins") || usable(target).empty()) continue;
        if (std::none_of(all.begin(), all.end(), [&](const Choice &c) { return !lstrcmpiW(c.program.c_str(), target.c_str()); }))
            all.push_back({p.name, target, L""});
    }
    all.push_back({text_of(Text::AndroidApp), L"", L""});
    return all;
}

// This user's programs for the type from now on, also instead of one that an installer registered.
static void always(const wchar_t *file, const Choice &c) {
    const wchar_t *ext = PathFindExtensionW(file);
    const std::wstring id = std::wstring(L"PocketNT") + ext, classes = L"Software\\Classes\\";
    const std::wstring command = c.program.empty() ? quoted(self().c_str()) + L" android open \"%1\"" : quoted(c.program.c_str()) + L" " + c.before + L"\"%1\"";
    auto set = [](const std::wstring &key, const std::wstring &text) {
        RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), nullptr, REG_SZ, text.c_str(), static_cast<DWORD>((text.size() + 1) * 2));
    };
    // The type keeps its name and picture.
    wchar_t text[MAX_PATH] = L"";
    DWORD n = MAX_PATH;
    if (AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_FRIENDLYDOCNAME, ext, nullptr, text, &n) == S_OK) set(classes + id, text);
    n = MAX_PATH;
    if (AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_DEFAULTICON, ext, nullptr, text, &n) == S_OK) set(classes + id + L"\\DefaultIcon", text);
    set(classes + id + L"\\shell\\open\\command", command);
    set(classes + ext, id);
    SHDeleteKeyW(HKEY_CURRENT_USER, (std::wstring(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\FileExts\\") + ext + L"\\UserChoice").c_str());
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

static std::wstring browse(const wchar_t *types, const wchar_t *folder) {
    using Ask = BOOL(WINAPI *)(OPENFILENAMEW *);
    HMODULE dialogs = LoadLibraryW(L"comdlg32.dll");
    auto ask = dialogs ? reinterpret_cast<Ask>(reinterpret_cast<void *>(GetProcAddress(dialogs, "GetOpenFileNameW"))) : nullptr;
    wchar_t path[MAX_PATH] = L"", from[MAX_PATH] = L"";
    ExpandEnvironmentStringsW(folder, from, MAX_PATH);
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.lpstrFilter = types;
    o.lpstrFile = path;
    o.nMaxFile = MAX_PATH;
    o.lpstrInitialDir = from;
    o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    return ask && ask(&o) ? path : L"";
}

int open_with(const wchar_t *file) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SetProcessDPIAware();
    // The task dialog is in the newer common controls only, which shell32's manifest asks for.
    wchar_t shell[MAX_PATH];
    GetSystemDirectoryW(shell, MAX_PATH);
    lstrcatW(shell, L"\\shell32.dll");
    ACTCTXW with{};
    with.cbSize = sizeof with;
    with.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID;
    with.lpSource = shell;
    with.lpResourceName = MAKEINTRESOURCEW(124);
    ULONG_PTR cookie = 0;
    HANDLE context = CreateActCtxW(&with);
    if (context != INVALID_HANDLE_VALUE) ActivateActCtx(context, &cookie);
    HMODULE controls = LoadLibraryW(L"comctl32.dll");
    using Dialog = HRESULT(WINAPI *)(const TASKDIALOGCONFIG *, int *, int *, BOOL *);
    auto dialog = controls ? reinterpret_cast<Dialog>(reinterpret_cast<void *>(GetProcAddress(controls, "TaskDialogIndirect"))) : nullptr;

    std::vector<Choice> all = choices(file);
    std::vector<TASKDIALOG_BUTTON> radio;
    for (size_t i = 0; i < all.size(); i++) radio.push_back({static_cast<int>(100 + i), all[i].name.c_str()});
    radio.push_back({99, text_of(Text::Other)});
    wchar_t keep[1100];  // wsprintfW writes 1024 at most
    const wchar_t *ext = PathFindExtensionW(file);
    wsprintfW(keep, text_of(Text::Always), ext);
    const wchar_t *name = PathFindFileNameW(file);
    TASKDIALOGCONFIG d{};
    d.cbSize = sizeof d;
    d.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | (right_to_left() ? TDF_RTL_LAYOUT : 0);
    d.dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
    d.pszWindowTitle = name;
    d.pszMainInstruction = text_of(Text::Ask);
    d.pRadioButtons = radio.data();
    d.cRadioButtons = static_cast<UINT>(radio.size());
    d.pszVerificationText = *ext ? keep : nullptr;
    int button = 0, chosen = 0;
    BOOL ever = FALSE;
    int result = 1;
    if (dialog && SUCCEEDED(dialog(&d, &button, &chosen, &ever)) && button == IDOK) {
        Choice c;
        if (chosen == 99) c.program = browse(L"*.exe\0*.exe\0", L"%ProgramFiles%");
        else if (chosen >= 100) c = all[static_cast<size_t>(chosen - 100)];
        if (chosen != 99 || !c.program.empty()) {
            if (ever) always(file, c);
            result = c.program.empty() ? !ui::to_android(L"open", file) : !start(c.program, c.before + quoted(file), file);
        }
    }
    if (cookie) DeactivateActCtx(0, cookie);
    CoUninitialize();
    return result;
}

// ---- Settings ----

int background(const wchar_t *file) {
    std::wstring path(file);
    return SystemParametersInfoW(SPI_SETDESKWALLPAPER, 0, path.data(), SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) ? 0 : 1;
}

static bool launch_modern_settings() {
    static const CLSID kClsidAam = {0x45BA127D, 0x10A8, 0x46EA, {0x8A, 0xB7, 0x56, 0xEA, 0x90, 0x78, 0x94, 0x3C}};
    static const IID kIidAam = {0x2E941141, 0x7F97, 0x4756, {0xBA, 0x1D, 0x9D, 0xEC, 0xDE, 0x89, 0x4A, 0x3D}};
    static const IID kIidCf = {0x00000001, 0, 0, {0xC0, 0, 0, 0, 0, 0, 0, 0x46}};
    HMODULE mod = LoadLibraryW(L"C:\\Windows\\System32\\twinui.appcore.dll");
    if (!mod) return false;
    using PfnDgco = HRESULT(WINAPI *)(REFCLSID, REFIID, void **);
    auto dgco = reinterpret_cast<PfnDgco>(GetProcAddress(mod, "DllGetClassObject"));
    if (!dgco) return false;
    IClassFactory *cf = nullptr;
    HRESULT hr = dgco(kClsidAam, kIidCf, reinterpret_cast<void **>(&cf));
    if (FAILED(hr) || !cf) return false;
    IApplicationActivationManager *aam = nullptr;
    hr = cf->CreateInstance(nullptr, kIidAam, reinterpret_cast<void **>(&aam));
    bool ok = false;
    if (SUCCEEDED(hr) && aam) {
        DWORD pid = 0;
        hr = aam->ActivateApplication(L"windows.immersivecontrolpanel_cw5n1h2txyewy!microsoft.windows.immersivecontrolpanel",
                                      nullptr, AO_NONE, &pid);
        ok = SUCCEEDED(hr);
        aam->Release();
    }
    cf->Release();
    return ok;
}

int settings(const wchar_t *uri) {
    // By how the page's name begins. "" is the menu of the app: it has the size of what is on the screen.
    static const struct { const wchar_t *page, *file, *args; } kPages[] = {
        {L"display", L"", nullptr}, {L"screenrotation", L"", nullptr}, {L"nightlight", L"", nullptr},
        {L"personalization", nullptr, nullptr}, {L"themes", nullptr, nullptr},  // the picture of the desktop
        {L"appsfeatures", L"control.exe", L"appwiz.cpl"}, {L"optionalfeatures", L"control.exe", L"appwiz.cpl"},
        {L"network", L"control.exe", L"ncpa.cpl"}, {L"sound", L"control.exe", L"mmsys.cpl"}, {L"apps-volume", L"control.exe", L"mmsys.cpl"},
        {L"dateandtime", L"control.exe", L"timedate.cpl"}, {L"region", L"control.exe", L"intl.cpl"},
        {L"mouse", L"control.exe", L"main.cpl"}, {L"about", L"control.exe", L"sysdm.cpl"}, {L"power", L"control.exe", L"powercfg.cpl"},
        {L"easeofaccess", L"control.exe", L"/name Microsoft.EaseOfAccessCenter"}, {L"fonts", L"control.exe", L"fonts"},
    };
    const wchar_t *page = StrChrW(uri, L':');
    page = page ? page + 1 : L"";
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (!*page && launch_modern_settings()) {
        CoUninitialize();
        return 0;
    }
    const wchar_t *file = L"control.exe", *args = L"";
    for (const auto &p : kPages)
        if (!StrCmpNIW(page, p.page, lstrlenW(p.page))) {
            file = p.file;
            args = p.args;
            break;
        }
    if (!file) {
        SetProcessDPIAware();
        std::wstring path = browse(L"*.jpg *.png *.bmp\0*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif;*.tiff\0", L"%SystemRoot%\\Web\\Wallpaper");
        CoUninitialize();
        return path.empty() ? 0 : background(path.c_str());
    }
    const bool ok = *file ? start(file, args, L"") : ui::to_android(L"menu", L"") || start(L"control.exe", L"", L"");
    CoUninitialize();
    return ok ? 0 : 1;
}

// ---- Universal ARM64 installer unpacker ----

namespace {

std::wstring lower_copy(std::wstring s) {
    for (wchar_t &ch : s) ch = static_cast<wchar_t>(towlower(ch));
    return s;
}

std::wstring env_path(const wchar_t *expr) {
    wchar_t buf[MAX_PATH] = L"";
    ExpandEnvironmentStringsW(expr, buf, MAX_PATH);
    return buf;
}

std::wstring dir_of(const std::wstring &path) {
    const size_t sep = path.find_last_of(L"\\/");
    return sep == std::wstring::npos ? L"" : path.substr(0, sep);
}

std::wstring stem_of(const std::wstring &path) {
    std::wstring name = PathFindFileNameW(path.c_str());
    const wchar_t *ext = PathFindExtensionW(name.c_str());
    if (ext && *ext) name.resize(static_cast<size_t>(ext - name.c_str()));
    return name;
}

std::wstring clean_app_name(const std::wstring &installer) {
    std::wstring s = stem_of(installer);
    static const wchar_t *const kSuffixes[] = {L"-arm64", L"_arm64", L"-aarch64", L"_aarch64", L"-setup",
                                               L"_setup", L"-installer", L"_installer", L"-win", L"-windows"};
    bool changed = true;
    while (changed && s.size() > 2) {
        changed = false;
        std::wstring low = lower_copy(s);
        for (const wchar_t *suf : kSuffixes) {
            const size_t len = wcslen(suf);
            if (low.size() > len && low.compare(low.size() - len, len, suf) == 0) {
                s.resize(s.size() - len);
                changed = true;
                break;
            }
        }
    }
    return s.empty() ? L"App" : s;
}

// Strips trailing version numbers and installer tags strictly for EXE name matching,
// without altering the folder name returned by clean_app_name().
std::wstring match_app_name(const std::wstring &installer) {
    std::wstring s = clean_app_name(installer);
    static const wchar_t *const kSuffixes[] = {L"setup", L"installer", L"arm64", L"aarch64", L"x64",
                                               L"win64", L"win32", L"windows", L"win", L"portable"};
    bool changed = true;
    while (changed && s.size() > 2) {
        changed = false;
        while (s.size() > 2 && (s.back() == L' ' || s.back() == L'-' || s.back() == L'_' || s.back() == L'.')) {
            s.pop_back();
            changed = true;
        }
        size_t end = s.size(), start = end;
        while (start > 0 && ((s[start - 1] >= L'0' && s[start - 1] <= L'9') || s[start - 1] == L'.')) --start;
        if (start > 0 && start < end && (s[start - 1] == L' ' || s[start - 1] == L'-' || s[start - 1] == L'_')) {
            if (start >= 2) {
                s.resize(start - 1);
                changed = true;
                continue;
            }
        }
        std::wstring low = lower_copy(s);
        for (const wchar_t *suf : kSuffixes) {
            const size_t len = wcslen(suf);
            if (low.size() > len && low.compare(low.size() - len, len, suf) == 0) {
                const wchar_t prev = low[low.size() - len - 1];
                if (prev == L' ' || prev == L'-' || prev == L'_' || prev == L'.') {
                    s.resize(low.size() - len - 1);
                    changed = true;
                    break;
                }
            }
        }
    }
    return lower_copy(s);
}

std::wstring relative_lower(const std::wstring &low_full, const std::wstring &low_root) {
    if (!low_root.empty() && low_full.rfind(low_root, 0) == 0) {
        size_t pos = low_root.size();
        while (pos < low_full.size() && (low_full[pos] == L'\\' || low_full[pos] == L'/')) ++pos;
        return low_full.substr(pos);
    }
    return low_full;
}

bool ensure_dir(const std::wstring &path) {
    if (path.empty()) return false;
    if (CreateDirectoryW(long_path(path).c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) return true;
    return SHCreateDirectoryExW(nullptr, path.c_str(), nullptr) == ERROR_SUCCESS || GetLastError() == ERROR_ALREADY_EXISTS ||
           GetLastError() == ERROR_FILE_EXISTS;
}

void remove_tree(const std::wstring &folder) {
    const std::wstring dir = long_path(folder);
    DWORD attrs = GetFileAttributesW(dir.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) {
        // Remove the symlink/junction itself without descending into its target.
        RemoveDirectoryW(dir.c_str());
        DeleteFileW(dir.c_str());
        return;
    }
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(long_path(folder + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            const std::wstring inner = folder + L"\\" + fd.cFileName, full = long_path(inner);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirectoryW(full.c_str());
                else DeleteFileW(full.c_str());
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                remove_tree(inner);
            } else {
                SetFileAttributesW(full.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SetFileAttributesW(dir.c_str(), FILE_ATTRIBUTE_NORMAL);
    RemoveDirectoryW(dir.c_str());
}

// What an installer has for itself, and not for the program.
constexpr const wchar_t *kInstallersOwn[] = {L"$PLUGINSDIR", L"$TEMP"};

bool copy_tree(const std::wstring &from, const std::wstring &to) {
    if (!ensure_dir(to)) return false;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(long_path(from + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        // Never follow symlinks or junctions during installation.
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (std::any_of(std::begin(kInstallersOwn), std::end(kInstallersOwn), [&](const wchar_t *own) { return !lstrcmpiW(own, fd.cFileName); })) continue;
        std::wstring src = from + L"\\" + fd.cFileName;
        std::wstring dst = to + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!copy_tree(src, dst)) ok = false;
        } else if (!CopyFileW(long_path(src).c_str(), long_path(dst).c_str(), FALSE)) {
            ok = false;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return ok;
}

constexpr ULONGLONG kMaxExtractBytes = 4ull * 1024 * 1024 * 1024;  // 4 GiB cumulative cap
constexpr size_t kMaxArchiveEntries = 50000;                       // 50,000 cumulative entries cap

// Holds a read-only handle without write/delete sharing so the archive cannot be swapped or altered
// between the safety scan (`7z l -slt`) and extraction (`7z x`).
HANDLE lock_archive_read(const std::wstring &path) {
    return CreateFileW(long_path(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool unsafe_archive_path(const std::string &path) {
    if (path.empty()) return false;
    if (path[0] == '\\' || path[0] == '/') return true;
    if (path.find(':') != std::string::npos) return true;  // drive letter or alternate data stream
    size_t i = 0;
    while (i < path.size()) {
        size_t j = path.find_first_of("\\/", i);
        size_t len = (j == std::string::npos ? path.size() : j) - i;
        if (len == 2 && path[i] == '.' && path[i + 1] == '.') return true;
        if (j == std::string::npos) break;
        i = j + 1;
    }
    return false;
}

// Inspects an archive via `7z l -slt` before extraction to block path traversal and zip bombs.
// Enforces both byte and entry budgets cumulatively across recursive archive passes.
bool check_archive_safe(const std::wstring &sevenz, const std::wstring &archive, const std::wstring &dest_dir,
                        ULONGLONG budget_left, size_t entries_left, ULONGLONG &out_bytes, size_t &out_entries,
                        std::wstring &out_reason) {
    out_bytes = 0;
    out_entries = 0;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rpipe = nullptr, wpipe = nullptr;
    if (!CreatePipe(&rpipe, &wpipe, &sa, 0)) {
        out_reason = L"Could not inspect this archive.";
        return false;
    }
    SetHandleInformation(rpipe, HANDLE_FLAG_INHERIT, 0);
    std::wstring cmd = quoted(sevenz.c_str()) + L" l -slt -p\"\" " + quoted(archive.c_str());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW | STARTF_USESTDHANDLES;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wpipe;
    si.hStdError = wpipe;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(sevenz.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(wpipe);
        CloseHandle(rpipe);
        out_reason = L"Could not start 7-Zip to inspect this archive.";
        return false;
    }
    CloseHandle(wpipe);

    std::string pending;
    char buf[4096];
    DWORD got = 0;
    bool in_entries = false;
    bool safe = true;
    while (safe && ReadFile(rpipe, buf, sizeof buf, &got, nullptr) && got > 0) {
        pending.append(buf, got);
        size_t nl;
        while ((nl = pending.find('\n')) != std::string::npos) {
            std::string line = pending.substr(0, nl);
            pending.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line == "----------") {
                in_entries = true;
                continue;
            }
            if (!in_entries) continue;
            if (line.rfind("Path = ", 0) == 0) {
                ++out_entries;
                if (out_entries > entries_left) {
                    out_reason = L"This archive contains too many files to extract safely.";
                    safe = false;
                    break;
                }
                if (unsafe_archive_path(line.substr(7))) {
                    out_reason = L"This archive contains an unsafe file path.";
                    safe = false;
                    break;
                }
            } else if (line.rfind("Size = ", 0) == 0 && line.size() > 7) {
                ULONGLONG sz = _strtoui64(line.c_str() + 7, nullptr, 10);
                if (sz > budget_left || out_bytes > budget_left - sz) {
                    out_reason = L"This archive is too large to extract safely.";
                    safe = false;
                    break;
                }
                out_bytes += sz;
            }
        }
    }
    CloseHandle(rpipe);
    if (!safe) TerminateProcess(pi.hProcess, 1);
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (!safe) return false;
    if (code != 0 && code != 1) {
        out_reason = L"7-Zip could not inspect this archive.";
        return false;
    }

    ULARGE_INTEGER free_bytes{};
    std::wstring root = dest_dir.size() >= 3 ? dest_dir.substr(0, 3) : L"C:\\";
    if (GetDiskFreeSpaceExW(root.c_str(), &free_bytes, nullptr, nullptr)) {
        constexpr ULONGLONG kMargin = 128ull * 1024 * 1024;
        if (free_bytes.QuadPart < out_bytes + kMargin) {
            out_reason = L"Not enough free storage to extract this archive safely.";
            return false;
        }
    }
    return true;
}

bool run_7z_extract(const std::wstring &sevenz, const std::wstring &archive, const std::wstring &dest) {
    if (!ensure_dir(dest)) return false;
    std::wstring cmd = quoted(sevenz.c_str()) + L" x -y -p\"\" -o" + quoted(dest.c_str()) + L" " + quoted(archive.c_str());
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(sevenz.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return false;
    WaitForSingleObject(pi.hProcess, INFINITE);  // a big program takes a phone many minutes; 7-Zip has nothing to ask
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0 || code == 1;  // 7-Zip exit code 1 is a non-fatal warning
}

bool has_archive_magic(const std::wstring &full) {
    HANDLE f = CreateFileW(long_path(full).c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    BYTE head[6] = {};
    DWORD got = 0;
    const BOOL ok = ReadFile(f, head, sizeof head, &got, nullptr);
    CloseHandle(f);
    if (!ok || got < 2) return false;
    if (got >= 6 && head[0] == 0x37 && head[1] == 0x7A && head[2] == 0xBC && head[3] == 0xAF && head[4] == 0x27 && head[5] == 0x1C)
        return true;  // 7z
    if (got >= 4 && head[0] == 0x50 && head[1] == 0x4B && head[2] == 0x03 && head[3] == 0x04) return true;  // zip
    if (got >= 4 && head[0] == 0x4D && head[1] == 0x53 && head[2] == 0x43 && head[3] == 0x46) return true;  // cab
    if (got >= 6 && head[0] == 0xFD && head[1] == 0x37 && head[2] == 0x7A && head[3] == 0x58 && head[4] == 0x5A && head[5] == 0x00)
        return true;  // xz
    if (head[0] == 0x1F && head[1] == 0x8B) return true;  // gzip
    return false;
}

// Inno Setup packs programs in a form of its own. 7-Zip takes only the installer itself apart, and reports no error.
bool made_with_inno(const std::wstring &full) {
    static constexpr char kMark[] = "Inno Setup Setup Data (";
    constexpr size_t kLen = sizeof kMark - 1;
    HANDLE f = CreateFileW(full.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::vector<char> buf(1 << 20);
    size_t kept = 0;  // the end of the last piece, since the mark may lie across two
    DWORD got = 0;
    bool found = false;
    while (!found && ReadFile(f, buf.data() + kept, static_cast<DWORD>(buf.size() - kept), &got, nullptr) && got) {
        const auto end = buf.begin() + static_cast<ptrdiff_t>(kept + got);
        found = std::search(buf.begin(), end, kMark, kMark + kLen) != end;
        const size_t keep = std::min(kept + got, kLen - 1);
        std::copy(end - static_cast<ptrdiff_t>(keep), end, buf.begin());
        kept = keep;
    }
    CloseHandle(f);
    return found;
}

struct ArchiveEntry {
    std::wstring path;
    int arch_tier = 1;     // 2 = arm64/aarch64, 1 = neutral, 0 = 32-bit x86
    int payload_tier = 1;  // 2 = core/app/extensionless, 1 = neutral, 0 = secondary (locale/doc/redist)
    ULONGLONG bytes = 0;
    int depth = 0;
    std::wstring sort_key;
};

int archive_arch_tier(const std::wstring &low_path) {
    if (low_path.find(L"arm64") != std::wstring::npos || low_path.find(L"aarch64") != std::wstring::npos) return 2;
    if (low_path.find(L"x86") != std::wstring::npos || low_path.find(L"ia32") != std::wstring::npos ||
        low_path.find(L"win32") != std::wstring::npos || low_path.find(L"i386") != std::wstring::npos ||
        low_path.find(L"i686") != std::wstring::npos)
        return 0;
    return 1;
}

int archive_payload_tier(const std::wstring &low_path, const wchar_t *file_name) {
    if (low_path.find(L"locale") != std::wstring::npos || low_path.find(L"lang") != std::wstring::npos ||
        low_path.find(L"doc") != std::wstring::npos || low_path.find(L"sample") != std::wstring::npos ||
        low_path.find(L"redist") != std::wstring::npos || low_path.find(L"debug") != std::wstring::npos ||
        low_path.find(L"pdb") != std::wstring::npos)
        return 0;
    if (!*PathFindExtensionW(file_name) || low_path.find(L"core") != std::wstring::npos ||
        low_path.find(L"app") != std::wstring::npos || low_path.find(L"program") != std::wstring::npos ||
        low_path.find(L"dist") != std::wstring::npos || low_path.find(L"release") != std::wstring::npos)
        return 2;
    return 1;
}

// The installers made with Squirrel have the program in a NuGet package, where names have %20 for a space and %40 for @.
void unescape_names(const std::wstring &dir) {
    std::vector<std::pair<std::wstring, bool>> names;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(long_path(dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        names.push_back({fd.cFileName, (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0});
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    for (const auto &[name, folder] : names) {
        if (folder) unescape_names(dir + L"\\" + name);
        std::wstring real;
        for (size_t i = 0; i < name.size(); ++i) {
            if (name[i] != L'%' || i + 2 >= name.size() || !iswxdigit(name[i + 1]) || !iswxdigit(name[i + 2])) {
                real += name[i];
                continue;
            }
            const wchar_t c = static_cast<wchar_t>(wcstoul(name.substr(i + 1, 2).c_str(), nullptr, 16));
            // Only what can be in a name: nothing may leave its folder this way.
            if (c < L' ' || c > L'~' || wcschr(L"\\/:*?\"<>|", c)) {
                real.clear();
                break;
            }
            real += c;
            i += 2;
        }
        if (!real.empty() && real != name && real != L"." && real != L"..")
            MoveFileExW(long_path(dir + L"\\" + name).c_str(), long_path(dir + L"\\" + real).c_str(), 0);
    }
}

// The folder that belongs to a program, at most `top`: with one in bin, what it needs is beside bin.
std::wstring program_folder(const std::wstring &exe, const std::wstring &top) {
    size_t from = top.size() + 1;
    for (size_t to; (to = exe.find(L'\\', from)) != std::wstring::npos; from = to + 1) {
        const std::wstring part = lower_copy(exe.substr(from, to - from));
        if (part == L"bin" || part == L"bin64" || part == L"binaries") return exe.substr(0, from - 1);
    }
    return dir_of(exe);
}

bool archive_better(const ArchiveEntry &a, const ArchiveEntry &b) {
    if (a.arch_tier != b.arch_tier) return a.arch_tier > b.arch_tier;
    if (a.payload_tier != b.payload_tier) return a.payload_tier > b.payload_tier;
    if (a.bytes != b.bytes) return a.bytes > b.bytes;
    if (a.depth != b.depth) return a.depth < b.depth;
    return a.sort_key < b.sort_key;
}

void find_archives(const std::wstring &dir, const std::wstring &low_root, int depth, std::vector<ArchiveEntry> &out) {
    if (depth > 4) return;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(long_path(dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        std::wstring full = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            find_archives(full, low_root, depth + 1, out);
        } else if (one_of(fd.cFileName, L".7z .zip .cab .tar .gz .xz .nupkg ") ||
                   (!*PathFindExtensionW(fd.cFileName) && has_archive_magic(full))) {
            // Also picks up extensionless embedded payloads (e.g. Firefox's `[0]` 7-Zip stream).
            std::wstring low = lower_copy(full);
            std::wstring rel = relative_lower(low, low_root);
            const ULONGLONG bytes = (ULONGLONG(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
            out.push_back({std::move(full), archive_arch_tier(rel), archive_payload_tier(rel, fd.cFileName), bytes, depth,
                           std::move(rel)});
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

bool is_helper_exe(const std::wstring &low_stem) {
    if (low_stem == L"setup" || low_stem == L"installer" || low_stem == L"install" || low_stem == L"stub") return true;
    static const wchar_t *const kSkip[] = {L"unins", L"uninstall", L"elevate", L"crashpad", L"update", L"squirrel",
                                           L"helper", L"vcredist", L"dxsetup", L"createdump", L"7z"};
    for (const wchar_t *tok : kSkip)
        if (low_stem.find(tok) != std::wstring::npos) return true;
    return false;
}

struct Candidate {
    std::wstring path;
    WORD machine = 0;
    int arch_tier = 0;   // 2 = native ARM64, 1 = x64 (Prism)
    int role_tier = 1;   // 1 = primary app binary, 0 = secondary helper/agent/service
    int name_tier = 0;   // 3 = exact match, 2 = prefix/word match, 1 = substring, 0 = none
    int layout_tier = 0; // +2 outside $PLUGINSDIR, +2 sibling DLLs, +1 payload dir (core/app/bin/program/release)
    ULONGLONG bytes = 0;
    int depth = 0;
    std::wstring sort_key;
};

bool candidate_better(const Candidate &a, const Candidate &b) {
    if (a.arch_tier != b.arch_tier) return a.arch_tier > b.arch_tier;
    if (a.role_tier != b.role_tier) return a.role_tier > b.role_tier;
    if (a.name_tier != b.name_tier) return a.name_tier > b.name_tier;
    if (a.layout_tier != b.layout_tier) return a.layout_tier > b.layout_tier;
    if (a.bytes != b.bytes) return a.bytes > b.bytes;
    if (a.depth != b.depth) return a.depth < b.depth;
    return a.sort_key < b.sort_key;
}

int name_match_tier(const std::wstring &low_stem, const std::wstring &low_app) {
    if (low_app.empty() || low_stem.empty()) return 0;
    if (low_stem == low_app) return 3;
    auto is_word_sep = [](wchar_t ch) { return ch == L' ' || ch == L'-' || ch == L'_' || ch == L'.'; };
    if (low_stem.rfind(low_app, 0) == 0 && low_stem.size() > low_app.size() && is_word_sep(low_stem[low_app.size()]))
        return 2;
    if (low_app.rfind(low_stem, 0) == 0 && low_app.size() > low_stem.size() && is_word_sep(low_app[low_stem.size()]))
        return 2;
    if (low_stem.find(low_app) != std::wstring::npos || low_app.find(low_stem) != std::wstring::npos) return 1;
    return 0;
}

bool is_secondary_exe(const std::wstring &low_stem) {
    static const wchar_t *const kSecondary[] = {L"-agent", L"-container", L"pingsender", L"service",
                                                L"proxy", L"reporter", L"broker", L"pwa_launcher", L"notification"};
    for (const wchar_t *tok : kSecondary)
        if (low_stem.find(tok) != std::wstring::npos) return true;
    return false;
}

void find_arm64_exes(const std::wstring &dir, const std::wstring &low_root, int depth, const std::wstring &low_app,
                     std::vector<Candidate> &out) {
    if (depth > 8) return;  // Squirrel's: .rsrc\\1033\\DATA\\131_unpacked\\NAME_unpacked\\lib\\net45
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(long_path(dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    const std::wstring parent = lower_copy(PathFindFileNameW(dir.c_str()));
    const bool payload_dir = parent == L"core" || parent == L"app" || parent == L"bin" ||
                             parent == L"program" || parent == L"release";
    bool dir_has_dll = false;
    std::vector<Candidate> here;
    do {
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        std::wstring full = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            find_arm64_exes(full, low_root, depth + 1, low_app, out);
            continue;
        }
        if (one_of(fd.cFileName, L".dll ")) {
            dir_has_dll = true;
            continue;
        }
        if (!one_of(fd.cFileName, L".exe ")) continue;
        const WORD machine = pe_machine(full);
        if (machine != IMAGE_FILE_MACHINE_ARM64 && machine != IMAGE_FILE_MACHINE_AMD64) continue;
        std::wstring low_stem = lower_copy(stem_of(full));
        if (is_helper_exe(low_stem)) continue;
        std::wstring rel = relative_lower(lower_copy(full), low_root);
        const bool in_pluginsdir = rel.rfind(L"$pluginsdir\\", 0) == 0 || rel.find(L"\\$pluginsdir\\") != std::wstring::npos;
        const int arch_tier = machine == IMAGE_FILE_MACHINE_ARM64 ? 2 : 1;
        const int role_tier = is_secondary_exe(low_stem) ? 0 : 1;
        const int name_tier = name_match_tier(low_stem, low_app);
        int layout_tier = 0;
        if (!in_pluginsdir) {
            layout_tier += 2;
            if (payload_dir) layout_tier += 1;
        }
        const ULONGLONG bytes = (ULONGLONG(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow;
        here.push_back({std::move(full), machine, arch_tier, role_tier, name_tier, layout_tier, bytes, depth,
                        std::move(rel)});
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    // Favor executables that sit beside runtime DLLs rather than isolated stub folders.
    if (dir_has_dll) {
        for (Candidate &c : here) c.layout_tier += 2;
    }
    for (Candidate &c : here) out.push_back(std::move(c));
}

struct PickerState {
    HWND list = nullptr;
    int choice = -1;
    bool done = false;
};

LRESULT CALLBACK picker_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto *st = reinterpret_cast<PickerState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams));
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || (LOWORD(wp) == 100 && HIWORD(wp) == LBN_DBLCLK)) {
            if (st && st->list) st->choice = static_cast<int>(SendMessageW(st->list, LB_GETCURSEL, 0, 0));
            if (st) st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        if (LOWORD(wp) == IDCANCEL) {
            if (st) st->choice = -1, st->done = true;
            DestroyWindow(hwnd);
            return 0;
        }
        break;
    case WM_CLOSE:
        if (st) st->choice = -1, st->done = true;
        DestroyWindow(hwnd);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int stop(const wchar_t *installer, const wchar_t *why) {
    MessageBoxW(nullptr, why, PathFindFileNameW(installer), MB_OK | MB_ICONINFORMATION);
    return 1;
}

int pick_candidate(const std::wstring &staging, const std::vector<Candidate> &found) {
    ui::init();
    WNDCLASSW wc{};
    wc.lpfnWndProc = picker_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"PocketNTPickExe";
    RegisterClassW(&wc);

    PickerState st;
    // Everything is measured within the frame, whose own size depends on the scale.
    const int w = ui::px(440), h = ui::px(260), edge = ui::px(12), button = ui::px(88), tall = ui::px(30);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT frame{0, 0, w, h}, work{};
    AdjustWindowRectExForDpi(&frame, style, FALSE, WS_EX_TOPMOST, GetDpiForSystem());
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int fw = frame.right - frame.left, fh = frame.bottom - frame.top;
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST | (right_to_left() ? WS_EX_LAYOUTRTL : 0), wc.lpszClassName, text_of(Text::Choose), style,
                                std::max(work.left, (work.left + work.right - fw) / 2),
                                std::max(work.top, (work.top + work.bottom - fh) / 2), fw, fh, nullptr, nullptr, wc.hInstance, &st);
    if (!hwnd) return 0;
    const auto child = [&](const wchar_t *kind, const wchar_t *text, DWORD more, DWORD ex, int x, int y, int cx, int cy, int id) {
        HWND c = CreateWindowExW(ex, kind, text, WS_CHILD | WS_VISIBLE | more, x, y, cx, cy, hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), wc.hInstance, nullptr);
        SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(ui::font(12)), FALSE);
        return c;
    };
    child(L"STATIC", text_of(Text::Choose), 0, 0, edge, edge, w - 2 * edge, ui::px(36), 0);
    st.list = child(L"LISTBOX", nullptr, WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, WS_EX_CLIENTEDGE, edge, edge + ui::px(40),
                    w - 2 * edge, h - 3 * edge - ui::px(40) - tall, 100);
    // Only where the paths differ: the folders of the archives they were in say nothing.
    std::wstring prefix = found.empty() ? staging + L"\\" : dir_of(found[0].path) + L"\\";
    for (const Candidate &c : found)
        while (prefix.size() > staging.size() + 1 && c.path.rfind(prefix, 0) != 0) prefix = dir_of(prefix.substr(0, prefix.size() - 1)) + L"\\";
    for (const Candidate &c : found) {
        const wchar_t *arch = c.machine == IMAGE_FILE_MACHINE_ARM64 ? L"[ARM64] " : L"[x64] ";
        std::wstring label = arch + (c.path.rfind(prefix, 0) == 0 ? c.path.substr(prefix.size()) : c.path);
        SendMessageW(st.list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    SendMessageW(st.list, LB_SETCURSEL, 0, 0);
    child(L"BUTTON", text_of(Text::Start), BS_DEFPUSHBUTTON, 0, w - 2 * (edge + button), h - edge - tall, button, tall, IDOK);
    child(L"BUTTON", text_of(Text::Cancel), 0, 0, w - edge - button, h - edge - tall, button, tall, IDCANCEL);
    ShowWindow(hwnd, SW_SHOW);
    MSG msg;
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return st.choice;
}

}  // namespace

// Extracts an x86/x64 installer (such as an NSIS/Electron package containing $PLUGINSDIR\app-arm64.7z)
// using 7-Zip for ARM64, recursively unpacks embedded archives with path/size checks, lets the user pick
// when multiple ARM64 executables exist, moves the full app folder (DLLs and resources), and runs it.
int unpack(const wchar_t *installer) {
    if (!installer || !*installer) return 1;
    SetProcessDPIAware();
    std::wstring app_name = clean_app_name(installer);
    const std::wstring low_app = match_app_name(installer);
    const std::wstring staging = env_path(L"%TEMP%") + L"\\PocketNT-Unpack\\" + app_name;
    const std::wstring low_staging = lower_copy(staging);
    remove_tree(staging);

    // Some installers are 64-bit programs that unpack themselves to a folder of their own in the temporary one, and start
    // a 32-bit setup.exe there: then the program is beside it already.
    std::vector<Candidate> found;
    const std::wstring own = dir_of(installer), low_own = lower_copy(own), low_temp = lower_copy(env_path(L"%TEMP%")) + L"\\";
    if (low_own.rfind(low_temp, 0) == 0) find_arm64_exes(own, low_own, 0, low_app, found);
    const bool unpacked_there = !found.empty();

    const auto find_7zip = [] { return installed(L"7z.exe", {L"%ProgramFiles%\\7-Zip"}); };
    std::wstring sevenz = find_7zip();
    if (sevenz.empty()) {
        // The app has downloaded it beside its other programs (Programs.java).
        std::wstring get = env_path(L"%ProgramData%\\PocketNT\\7zip.exe"), line = quoted(get.c_str()) + L" /S";
        STARTUPINFOW si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (PathFileExistsW(get.c_str()) && CreateProcessW(get.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            WaitForSingleObject(pi.hProcess, 120000);
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            DeleteFileW(get.c_str());
        }
        sevenz = find_7zip();
    }
    std::vector<std::wstring> made;  // folders for what was in archives
    if (!unpacked_there) {
        if (sevenz.empty()) return stop(installer, text_of(Text::NoZip));
        ULONGLONG budget = kMaxExtractBytes;
        size_t entries_left = kMaxArchiveEntries;
        ULONGLONG used = 0;
        size_t used_entries = 0;
        std::wstring reason;
        // Lock the outer installer against concurrent writes/deletes between inspection and extraction (TOCTOU).
        HANDLE lock = lock_archive_read(installer);
        if (lock == INVALID_HANDLE_VALUE) {
            return stop(installer, text_of(Text::NotRead));
        }
        const bool outer_safe = check_archive_safe(sevenz, installer, staging, budget, entries_left, used, used_entries, reason);
        if (!outer_safe) {
            CloseHandle(lock);
            return stop(installer, reason.c_str());
        }
        const bool outer_ok = run_7z_extract(sevenz, installer, staging);
        CloseHandle(lock);
        if (!outer_ok) {
            remove_tree(staging);
            return stop(installer, text_of(Text::NotUnpacked));
        }
        budget -= used;
        entries_left -= used_entries;

        // Recursively extract embedded archives (e.g. $PLUGINSDIR\app-arm64.7z), prioritizing arm64 names.
        std::vector<std::wstring> seen;
        int unpacked = 0;
        for (int pass = 0; pass < 3 && unpacked < 16; ++pass) {
            std::vector<ArchiveEntry> archives;
            find_archives(staging, low_staging, 0, archives);
            std::sort(archives.begin(), archives.end(), archive_better);
            bool progressed = false;
            for (const ArchiveEntry &entry : archives) {
                if (unpacked >= 16) break;
                if (std::find(seen.begin(), seen.end(), entry.sort_key) != seen.end()) continue;
                seen.push_back(entry.sort_key);
                std::wstring dest = dir_of(entry.path) + L"\\" + stem_of(entry.path) + L"_unpacked";
                HANDLE inner_lock = lock_archive_read(entry.path);
                if (inner_lock == INVALID_HANDLE_VALUE) continue;
                ULONGLONG inner_bytes = 0;
                size_t inner_entries = 0;
                std::wstring inner_reason;
                bool ok = check_archive_safe(sevenz, entry.path, dest, budget, entries_left, inner_bytes, inner_entries, inner_reason) &&
                          run_7z_extract(sevenz, entry.path, dest);
                CloseHandle(inner_lock);
                if (!ok) remove_tree(dest);  // half a program is none
                if (ok) {
                    if (one_of(entry.path.c_str(), L".nupkg ")) unescape_names(dest);
                    made.push_back(dest);
                    budget -= inner_bytes;
                    entries_left -= inner_entries;
                    ++unpacked;
                    progressed = true;
                }
            }
            if (!progressed) break;
        }

        find_arm64_exes(staging, low_staging, 0, low_app, found);
        if (found.empty()) {
            remove_tree(staging);
            return stop(installer, text_of(made_with_inno(installer) ? Text::Inno : Text::Nothing));
        }
    }
    std::sort(found.begin(), found.end(), candidate_better);
    // Services and crash reporters are not what anybody looks for, unless there is nothing else.
    if (found.front().role_tier)
        found.erase(std::remove_if(found.begin(), found.end(), [](const Candidate &c) { return !c.role_tier; }), found.end());

    int chosen = 0;
    if (found.size() > 1) {
        chosen = pick_candidate(unpacked_there ? own : staging, found);
        if (chosen < 0 || static_cast<size_t>(chosen) >= found.size()) {
            remove_tree(staging);
            return 0;
        }
    }

    const std::wstring best = found[static_cast<size_t>(chosen)].path;
    std::wstring top = unpacked_there ? own : staging;
    for (const std::wstring &dir : made)
        if (dir.size() > top.size() && best.rfind(dir + L"\\", 0) == 0) top = dir;
    const std::wstring app_src_dir = program_folder(best, top);
    if (is_helper_exe(lower_copy(app_name))) app_name = stem_of(best);  // "setup" says nothing
    const std::wstring programs_root = env_path(L"%LocalAppData%") + L"\\Programs";
    std::wstring install_dir = programs_root + L"\\" + app_name;
    // Never delete an existing %LocalAppData%\Programs\<name> folder — pick a free sibling name instead.
    if (GetFileAttributesW(install_dir.c_str()) != INVALID_FILE_ATTRIBUTES) {
        for (int n = 2; n < 1000; ++n) {
            std::wstring candidate = programs_root + L"\\" + app_name + L" (" + std::to_wstring(n) + L")";
            if (GetFileAttributesW(candidate.c_str()) == INVALID_FILE_ATTRIBUTES) {
                install_dir = std::move(candidate);
                break;
            }
        }
    }
    std::wstring target_exe = install_dir + best.substr(app_src_dir.size());
    bool moved = false;
    if (!unpacked_there) {
        // Archives stay with the program: they may be its own, such as Python's python312.zip. What was made of them goes.
        for (const std::wstring &dir : made)
            if (dir.rfind(app_src_dir + L"\\", 0) == 0) remove_tree(dir);
        for (const wchar_t *name : kInstallersOwn) remove_tree(app_src_dir + L"\\" + name);
        // Moved, it needs neither the time nor the space of a second copy.
        moved = ensure_dir(programs_root) && MoveFileExW(long_path(app_src_dir).c_str(), install_dir.c_str(), 0);
    }
    if (!moved) {
        // Stage the entire app directory (DLLs, resources, locales, runtimes) into a sibling temp folder first;
        // on failure, remove the partial copy so no broken installation is left behind.
        const std::wstring install_tmp = install_dir + L".installing";
        remove_tree(install_tmp);
        if (!copy_tree(app_src_dir, install_tmp)) {
            remove_tree(install_tmp);
            remove_tree(staging);
            return stop(installer, text_of(Text::NotCopied));
        }
        moved = MoveFileExW(install_tmp.c_str(), install_dir.c_str(), 0);
        if (!moved) remove_tree(install_tmp);
    }
    if (moved) remove_tree(staging);
    else target_exe = best;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    // Add a Start Menu shortcut so the user can launch the unpacked program again later.
    if (target_exe != best) {
        const std::wstring start_dir = env_path(L"%AppData%") + L"\\Microsoft\\Windows\\Start Menu\\Programs";
        SHCreateDirectoryExW(nullptr, start_dir.c_str(), nullptr);
        // Many browsers are a chrome.exe, so the name is what the program calls itself, where that can be one of a file.
        std::wstring name = programs::description(target_exe);
        while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) name.pop_back();
        if (name.empty() || name.size() > 60 || name.find_first_of(L"\\/:*?\"<>|\t\r\n") != std::wstring::npos) name = stem_of(target_exe);
        std::wstring lnk = start_dir + L"\\" + name + L".lnk";
        IShellLinkW *sl = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) {
            sl->SetPath(target_exe.c_str());
            sl->SetWorkingDirectory(dir_of(target_exe).c_str());
            IPersistFile *pf = nullptr;
            if (SUCCEEDED(sl->QueryInterface(IID_PPV_ARGS(&pf)))) {
                pf->Save(lnk.c_str(), TRUE);
                pf->Release();
            }
            sl->Release();
        }
    }
    const bool ok = start(target_exe, L"", target_exe.c_str());
    CoUninitialize();
    return ok ? 0 : 1;
}

// The drive that has a disc.
static std::wstring disc_drive() {
    const DWORD drives = GetLogicalDrives();
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter) {
        const std::wstring drive = std::wstring(1, letter) + L":\\";
        if ((drives >> (letter - L'A') & 1) && GetDriveTypeW(drive.c_str()) == DRIVE_CDROM) return drive;
    }
    return {};
}

void look_at_drives() {
    static DWORD before = GetLogicalDrives();
    const DWORD now = GetLogicalDrives(), changed = now ^ before;
    before = now;
    for (int i = 0; i < 26; ++i) {
        const wchar_t drive[] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
        if (changed >> i & 1) SHChangeNotify(now >> i & 1 ? SHCNE_DRIVEADD : SHCNE_DRIVEREMOVED, SHCNF_PATHW, drive, nullptr);
    }
}

int mount(const wchar_t *image) {
    SetProcessDPIAware();
    if (!ui::to_android(L"mount", image)) return stop(image, text_of(GetLastError() == ERROR_DISK_FULL ? Text::DiscFull : Text::NoDisc));
    const std::wstring drive = disc_drive();
    if (drive.empty()) return 1;
    SHChangeNotify(SHCNE_DRIVEADD, SHCNF_PATHW | SHCNF_FLUSH, drive.c_str(), nullptr);
    // Another disc was in the drive, perhaps.
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSH, drive.c_str(), nullptr);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool ok = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", drive.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    CoUninitialize();
    return ok ? 0 : 1;
}

}
