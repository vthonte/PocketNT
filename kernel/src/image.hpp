// PE images and section objects.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "object.hpp"

namespace pn {

constexpr u16 IMAGE_FILE_MACHINE_ARM64 = 0xAA64;
constexpr u16 IMAGE_FILE_MACHINE_I386 = 0x14C;
constexpr u16 IMAGE_FILE_MACHINE_AMD64 = 0x8664;
constexpr u16 IMAGE_FILE_DLL = 0x2000;

struct ImageInfo {
    u16 machine = 0;
    u16 characteristics = 0;
    u64 image_base = 0;
    u32 size_of_image = 0;
    u32 size_of_headers = 0;
    u32 entry_rva = 0;
    u16 subsystem = 0;
    u16 dll_characteristics = 0;
    u16 subsystem_major = 0, subsystem_minor = 0;
    u16 os_major = 0, os_minor = 0;
    u64 stack_reserve = 0, stack_commit = 0;
    u32 loader_flags = 0;
    u32 checksum = 0;
    u32 file_size = 0;
    bool contains_code = false;
    u32 reloc_rva = 0, reloc_size = 0;
    u32 functions_rva = 0, functions_size = 0;  // the exception directory
    u32 config_rva = 0, exports_rva = 0, imports_rva = 0;  // the load configuration, the directories of exports and imports
    struct Sec {
        char name[9];
        u32 va, vsize, raw_off, raw_size, chars;
    };
    std::vector<Sec> sections;
    // .NET code for any CPU: a 32-bit header, but no machine code. The loader in ntdll and the runtime do the rest.
    bool il_only = false;  // .NET code for any processor
    bool managed = false;  // .NET code and nothing else, perhaps for 32-bit processes alone
    bool wide = true;  // PE32+
    // "Prefer 32-bit", which Visual Studio sets for new programs with the .NET Framework: a program is started as a 32-bit one,
    // while its code can be loaded into any process.
    bool prefers_x86 = false;
    bool x86() const { return machine == 0x14C && (!il_only || prefers_x86); }
    // A file with two views, x64 as it is on disk and ARM64 with these changes made (ARM64X).
    struct Change {
        u32 rva;
        u8 size;
        bool add;   // to the 32-bit value there; else the bytes themselves
        u64 value;
    };
    std::vector<Change> changes;
    bool runs() const;
};

// SECTION_IMAGE_INFORMATION
struct SectionImageInformation {
    u64 TransferAddress;
    u32 ZeroBits;
    u32 pad;
    u64 MaximumStackSize;
    u64 CommittedStackSize;
    u32 SubSystemType;
    u16 SubSystemMinorVersion;
    u16 SubSystemMajorVersion;
    u16 MinorOperatingSystemVersion;
    u16 MajorOperatingSystemVersion;
    u16 ImageCharacteristics;
    u16 DllCharacteristics;
    u16 Machine;
    u8 ImageContainsCode;
    u8 ImageFlags;
    u32 LoaderFlags;
    u32 ImageFileSize;
    u32 CheckSum;
};
static_assert(sizeof(SectionImageInformation) == 0x40);

// SECTION_MAP_READ and the like: what the generic rights are for sections.
inline constexpr u32 kSectionRights[4] = {0x20005, 0x20002, 0x20008, 0xF001F};

struct Section : Object {
    Section() : Object(ObjType::Section) {}
    ~Section() override;
    bool image = false;
    bool last = false;  // an image that goes to the end of the addresses it may have
    bool translated = false;  // what Windows' translator kept of a program (XtaCache): its code, and not the program's
    u64 size = 0;
    u32 prot = 0;    // section page protection
    u32 attrs = 0;   // SEC_* flags
    int fd = -1;     // image: source file; data: memfd or file
    u64 fd_base = 0; // where in it the section starts
    ImageInfo img;
    std::string host_path;
    std::u16string nt_path;  // for images: \??\C:\... of the file
    void use_file(int file);  // takes it for its own; `image` is set already
};
int reopen_file(int fd);  // an open file of its own for fd's file: what it is marked with ends with it

// ---- x64 programs ---------------------------------------------------------------------------
// Windows brings their translator, xtajit64.dll; docs/architecture.md says what the kernel does for it. In the process of such
// a program system DLLs run in their x64 view, which is ARM64 code with x64's calling convention. The names of the fields are
// those in ntdll's public type information.
constexpr u32 kPebEcCodeBitMap = 0x368, kPebChpeV2ProcessInfo = 0x338, kTebChpeV2CpuAreaInfo = 0x1788;
#ifdef __x86_64__
inline constexpr bool g_ec = false;               // here they run as they are
#else
extern bool g_ec;                                // this is one
#endif
extern constinit thread_local bool t_arm64_view;           // this thread maps a DLL as ARM64 programs see it, all the same
inline bool ec_view() { return g_ec && !t_arm64_view; }
bool x64_allowed();                              // the translator is there
void ec_mark(u64 at, u64 size, bool native);     // in the map of what is ARM64 code
void ec_mark_image(u64 base);
bool ec_native(u64 at);

// ---- 32-bit programs ------------------------------------------------------------------------
// Windows brings what they need: their DLLs in SysWOW64, wow64.dll, which makes 64-bit system calls of theirs, and a translator,
// xtajit.dll. To the kernel such a process is an ARM64 one with more in the low 4 GB: a second ntdll, PEB, TEB and stack.
extern u64 g_ntdll32;  // the second ntdll.dll of a 32-bit program
extern bool g_wow;    // this is one
extern bool g_wow_up;  // and is set up: what has no wish for its address goes above 2 GB
bool x86_allowed();
constexpr u32 kWowTeb = 0x2000, kWowPeb = 0x1000;  // where the 32-bit ones are from the others
extern u64 g_translator, g_translator_end;  // where xtajit64 is
NTSTATUS read_image_info(int fd, ImageInfo& out);
std::vector<std::u16string> image_imports(int fd, const ImageInfo& img);
// Processes share the images of installed programs, by copies next to the root. tidy: throw away the outdated ones.
void images_init(const std::string& root, bool tidy);
// Maps an image section. base is in-out (0 = preferred base, then anywhere).
// zero_bits: as NtMapViewOfSection has it.
NTSTATUS map_image(const std::shared_ptr<Section>& sec, u64& base, u64 zero_bits = 0);
// A view of a section of either kind in this process. The size of 0 is all of it.
NTSTATUS map_section(const std::shared_ptr<Section>& sec, u64& base, u64 zero_bits, u64& offset, u64& size, u32 type, u32 prot);
SectionImageInformation image_information(const ImageInfo& img);
// Of a process that runs 32-bit code. .NET code for any CPU has the same machine in its header, but runs as ours; that for 32-bit
// processes alone does not.
inline bool runs_x64(const SectionImageInformation& i) { return i.Machine == IMAGE_FILE_MACHINE_AMD64 && !(i.ImageFlags & 1); }
inline bool runs_x86(const SectionImageInformation& i) { return i.Machine == IMAGE_FILE_MACHINE_I386 && !(i.ImageFlags & 1); }
// The last address of a 32-bit program: below 2 GB, or below 4 GB if it says that it can take that (LARGE_ADDRESS_AWARE).
inline u32 highest_x86_address(const SectionImageInformation& i) { return i.ImageCharacteristics & 0x20 ? 0xFFFEFFFF : 0x7FFEFFFF; }

u64 pe_export(u64 base, const char* name);
u64 pe_export(u64 base, u32 ordinal);  // 0: it has none, or that of another DLL
void pe_exports(u64 base, const std::function<void(const char* name, u64 va)>& fn);
// Where the program's loader has a DLL, by the name of its file in capitals; 0: nowhere. In a 32-bit program one of its 32-bit ones.
u64 loaded_dll(const char16_t* name);
// The raw bytes of a named section of a file on disk, e.g. ".apiset".
std::vector<u8> pe_section_bytes(const std::string& host_path, const char* section);

}  // namespace pn
