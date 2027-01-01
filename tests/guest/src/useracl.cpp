// A file a program creates in the user's own folder: it belongs to the user, SYSTEM and Administrators, and to no one else
// (OpenSSH refuses a config or a key that others may read).
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <stdio.h>

int main() {
    const wchar_t* path = L"C:\\Users\\user\\pnt useracl.tmp";
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return printf("create: error %lu\n", GetLastError()), 1;
    CloseHandle(f);
    PSID owner = nullptr;
    PACL dacl = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (const DWORD e = GetNamedSecurityInfoW(path, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &dacl, nullptr, &sd)) {
        printf("security: error %lu\n", e);
        return 1;
    }
    LPWSTR text = nullptr;
    ConvertSidToStringSidW(owner, &text);
    printf("owner: %ls\n", text);
    LocalFree(text);
    ACL_SIZE_INFORMATION size{};
    GetAclInformation(dacl, &size, sizeof size, AclSizeInformation);
    for (DWORD i = 0; i < size.AceCount; ++i) {
        void* p = nullptr;
        GetAce(dacl, i, &p);
        const ACCESS_ALLOWED_ACE* ace = static_cast<const ACCESS_ALLOWED_ACE*>(p);
        text = nullptr;
        ConvertSidToStringSidW(reinterpret_cast<PSID>(const_cast<DWORD*>(&ace->SidStart)), &text);
        printf("ace: %d %d %lx %ls\n", ace->Header.AceType, ace->Header.AceFlags, ace->Mask, text);
        LocalFree(text);
    }
    LocalFree(sd);
    DeleteFileW(path);
    return 0;
}
