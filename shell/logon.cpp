#include "logon.hpp"

#include <windows.h>
#include <lm.h>
#include <ntsecapi.h>

#include <vector>

static constexpr wchar_t kUser[] = L"user";

static void add_account() {
    USER_INFO_1 user{};
    user.usri1_name = const_cast<wchar_t *>(kUser);
    user.usri1_password = const_cast<wchar_t *>(L"");
    user.usri1_priv = USER_PRIV_USER;
    user.usri1_flags = UF_SCRIPT | UF_DONT_EXPIRE_PASSWD | UF_PASSWD_NOTREQD;
    if (NetUserAdd(nullptr, 1, reinterpret_cast<BYTE *>(&user), nullptr) != NERR_Success) return;  // there already
    // The groups have names in the language of the system.
    BYTE sid[SECURITY_MAX_SID_SIZE];
    for (auto kind : {WinBuiltinAdministratorsSid, WinBuiltinUsersSid}) {
        DWORD size = sizeof(sid), n = 256, m = 256;
        wchar_t name[256], domain[256];
        SID_NAME_USE use;
        if (!CreateWellKnownSid(kind, nullptr, sid, &size) || !LookupAccountSidW(nullptr, sid, name, &n, domain, &m, &use)) continue;
        LOCALGROUP_MEMBERS_INFO_3 member{const_cast<wchar_t *>(kUser)};
        NetLocalGroupAddMembers(nullptr, name, 3, reinterpret_cast<BYTE *>(&member), 1);
    }
}

static LSA_STRING ansi(const char *s) {
    USHORT n = static_cast<USHORT>(strlen(s));
    return {n, static_cast<USHORT>(n + 1), const_cast<char *>(s)};
}

static NTSTATUS log_on() {
    add_account();
    LSA_STRING me = ansi("PocketNT"), package = ansi("MICROSOFT_AUTHENTICATION_PACKAGE_V1_0");
    HANDLE lsa;
    LSA_OPERATIONAL_MODE mode;
    ULONG id;
    if (NTSTATUS s = LsaRegisterLogonProcess(&me, &lsa, &mode)) return s;
    if (NTSTATUS s = LsaLookupAuthenticationPackage(lsa, &package, &id)) return s;

    wchar_t machine[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD len = ARRAYSIZE(machine);
    GetComputerNameW(machine, &len);
    // The strings follow the structure.
    USHORT user_size = sizeof(kUser) - 2, machine_size = static_cast<USHORT>(2 * len);
    std::vector<BYTE> data(sizeof(MSV1_0_INTERACTIVE_LOGON) + machine_size + user_size + 2);
    auto *in = reinterpret_cast<MSV1_0_INTERACTIVE_LOGON *>(data.data());
    auto *text = reinterpret_cast<wchar_t *>(in + 1);
    in->MessageType = MsV1_0InteractiveLogon;
    memcpy(text, machine, machine_size);
    in->LogonDomainName = {machine_size, machine_size, text};
    memcpy(text + len, kUser, user_size);
    in->UserName = {user_size, user_size, text + len};
    in->Password = {0, 2, text + len + user_size / 2};

    TOKEN_SOURCE source{};
    memcpy(source.SourceName, "User32  ", 8);
    AllocateLocallyUniqueId(&source.SourceIdentifier);
    void *profile = nullptr;
    ULONG profile_size = 0;
    LUID session;
    HANDLE token;
    QUOTA_LIMITS quotas;
    NTSTATUS sub;
    return LsaLogonUser(lsa, &me, Interactive, id, in, static_cast<ULONG>(data.size()), nullptr, &source, &profile, &profile_size,
                        &session, &token, &quotas, &sub);
}

static void report(const wchar_t *what, LONG status) {
    wchar_t text[80];
    wsprintfW(text, L"pntshell: %s (%08x)\n", what, status);
    OutputDebugStringW(text);
}

int log_user_on() {
    NTSTATUS s = log_on();
    if (s) report(L"the user cannot log on", s);
    return s;
}

int present_user() {
    // The service takes the user to be in the session of who tells it.
    DWORD session = 1;
    HANDLE me, user;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_ADJUST_SESSIONID, &me) ||
        !SetTokenInformation(me, TokenSessionId, &session, sizeof(session)))
        return 1;
    auto find = [](const wchar_t *dll, const char *name) { return reinterpret_cast<void *>(GetProcAddress(LoadLibraryW(dll), name)); };
    auto query = reinterpret_cast<BOOL(WINAPI *)(ULONG, HANDLE *)>(find(L"wtsapi32.dll", "WTSQueryUserToken"));
    auto inform = reinterpret_cast<HRESULT(WINAPI *)(HANDLE)>(find(L"usermgrcli.dll", "UMgrInformUserLogon"));
    if (!query || !inform) return 1;
    HRESULT result = E_FAIL;
    for (int i = 0; i < 250 && FAILED(result); i++) {  // it has only begun to start
        if (i) Sleep(20);
        if (!query(session, &user)) {
            result = HRESULT_FROM_WIN32(GetLastError());
            continue;
        }
        result = inform(user);
        if (SUCCEEDED(result)) {
            // Start CoreMessagingRegistrar, sihost.exe, and ShellAppRuntime.exe so packaged apps (like Settings) can activate.
            if (SC_HANDLE scm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT)) {
                if (SC_HANDLE svc = OpenServiceW(scm, L"CoreMessagingRegistrar", SERVICE_START)) {
                    StartServiceW(svc, 0, nullptr);
                    CloseServiceHandle(svc);
                }
                CloseServiceHandle(scm);
            }
            BYTE buf[256] = {};
            DWORD len = 0;
            if (GetTokenInformation(user, TokenUser, buf, sizeof(buf), &len)) {
                auto launch_si = reinterpret_cast<HRESULT(WINAPI *)(PSID)>(find(L"usermgrcli.dll", "UMgrLaunchShellInfrastructureHost"));
                if (launch_si) launch_si(reinterpret_cast<TOKEN_USER *>(buf)->User.Sid);
            }
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            wchar_t rt_cmd[] = L"C:\\Windows\\System32\\ShellAppRuntime.exe";
            if (CreateProcessAsUserW(user, rt_cmd, rt_cmd, nullptr, nullptr, FALSE, 0, nullptr, L"C:\\Windows\\System32", &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
        CloseHandle(user);
    }
    if (FAILED(result)) report(L"the User Manager does not take the user", result);
    return FAILED(result);
}
