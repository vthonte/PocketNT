// The Plug and Play manager: which devices there are, and what is known of each.
//
// The devices are few, and those that PocketNT gives programs anyway: the computer, the processors, the display adapter, the disk,
// the network and the sound; game controllers join them while they are there (nt/pad.cpp). They have no hardware identity that a driver
// would be looked for by. The registry has their keys (Enum\ROOT\... and Control\Class\{...}\0000), as programs read these, too; they
// are made when somebody first looks there.
//
// cfgmgr32.dll asks \Device\DeviceApi\CMApi. A request begins with its size, and names an object (a device, a class) by its kind and
// text. It always succeeds; how it went is in the answer.
#include "devices.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>

#include "../boot.hpp"
#include "../file.hpp"
#include "../fs.hpp"
#include "../hardware.hpp"
#include "../hostgpu.hpp"
#include "../image.hpp"
#include "../log.hpp"
#include "../syscall.hpp"
#include "../win32k/dxgk.hpp"
#include "../win32k/gpu.hpp"
#include "../win32k/session.hpp"
#include "../win32k/window.hpp"
#include "camera.hpp"
#include "drivers.hpp"
#include "nsi.hpp"
#include "pad.hpp"

namespace pn {

namespace {

constexpr const char16_t *kComputer = u"{4d36e966-e325-11ce-bfc1-08002be10318}", *kProcessor = u"{50127dc3-0f36-415e-a6cc-4cb3be910b65}",
                         *kDisplay = u"{4d36e968-e325-11ce-bfc1-08002be10318}", *kDisk = u"{4d36e967-e325-11ce-bfc1-08002be10318}",
                         *kNet = u"{4d36e972-e325-11ce-bfc1-08002be10318}", *kMedia = u"{4d36e96c-e325-11ce-bfc1-08002be10318}",
                         *kMonitor = u"{4d36e96e-e325-11ce-bfc1-08002be10318}",
                         *kCameraClass = u"{ca3e7ab9-b4c3-4ae6-8251-579ef933890f}";
constexpr const char16_t *kRoot = u"HTREE\\ROOT\\0", *kControlSet = u"\\REGISTRY\\MACHINE\\SYSTEM\\CurrentControlSet\\";

std::u16string number(size_t n) {
    char t[8];
    std::snprintf(t, sizeof t, "%04zu", n);
    return widen(t);
}

// What was removed or uninstalled: all programs do without it, like Windows with a device that it finds by itself, until the next scan.
// One that was only removed can be set up again before, which is how a device is started anew.
struct Removed {
    std::atomic<u64> names[64];  // their hashes, with kUninstalled; 0: none
};
constexpr u64 kUninstalled = 1;
Removed& removed() { return win32k::shared_state<Removed>(win32k::SLOT_DEVICES); }
u64 hash_of(const std::u16string& id) { return (std::hash<std::u16string>{}(upcase(id)) | 2) & ~kUninstalled; }
bool is_removed(const std::u16string& id) {
    if (!win32k::session_has(win32k::SLOT_DEVICES)) return false;  // nothing ever was
    return std::any_of(std::begin(removed().names), std::end(removed().names), [h = hash_of(id)](auto& n) { return (n & ~kUninstalled) == h; });
}
struct Found {
    std::u16string kind;  // ROOT\\kind is what programs know it by, or this itself with a \\ in it
    const char16_t *cls, *class_name;
    std::u16string name, friendly, maker = u"PocketNT", instance;  // instance: its number if it has none
    u32 index = 0;  // of one that comes and goes, so that the others keep their numbers
    std::u16string parent = kRoot;
};

std::vector<ListedDevice> find_devices() {
    std::vector<ListedDevice> all;
    all.push_back({kRoot, u"", {}, {}, u""});
    auto add = [&](const Found& f) -> ListedDevice& {
        const std::u16string of_class = number(f.index ? f.index : std::count_if(all.begin(), all.end(), [&](auto& d) { return d.cls == f.cls; }));
        const std::u16string hardware = (f.kind.find(u'\\') == f.kind.npos ? u"ROOT\\" : u"") + f.kind;
        ListedDevice d{hardware + u"\\" + (f.instance.empty() ? of_class : f.instance), f.cls, {}, {}, f.cls + (u"\\" + of_class), f.parent};
        d.values = {{u"HardwareID", hardware}, {u"DeviceDesc", f.name}, {u"ClassGUID", f.cls}, {u"Class", f.class_name}, {u"Driver", d.driver_key}};
        if (!f.maker.empty()) d.values.push_back({u"Mfg", f.maker});
        if (!f.friendly.empty()) d.values.push_back({u"FriendlyName", f.friendly});
        d.driver = {{u"DriverDesc", f.friendly.empty() ? f.name : f.friendly}, {u"ProviderName", u"PocketNT"}};
        all.push_back(std::move(d));
        return all.back();
    };
    const HostSystemInfo& sys = host_system();
    const HostCpuInfo& cpu = host_cpu();
    add({u"COMPUTER", kComputer, u"Computer", kX64 ? u"x64-based PC" : u"ARM64-based PC", widen(sys.model), widen(sys.manufacturer)});
    for (u32 i = 0; i < g_config.cpus; ++i) add({u"PROCESSOR", kProcessor, u"Processor", kX64 ? u"Intel Processor" : u"ARM64 Processor", widen(cpu.name), widen(cpu.vendor)});
    // The names that Direct3D has for the adapter, and EnumDisplayDevices.
    const auto [adapter, id] = win32k::dxgk::shown_adapter();
    ListedDevice& disp = add({id, kDisplay, u"Display", adapter, u"", u"PocketNT"});
    disp.values[0].second += u'\0' + std::u16string(u"ROOT\\DISPLAY");
    const std::u16string drv_ver = u"10." + widen(std::to_string(g_config.build)) + u".1.0";
    disp.driver.push_back({u"DriverVersion", drv_ver});
    disp.driver.push_back({u"DriverDate", u"1-1-2026"});
    if (win32k::gpu_enabled()) {
        const HostGpuInfo& hw = host_gpu_info();
        const u32 vid = hw.valid ? hw.vendor_id : 0x1010u, did = hw.valid ? hw.device_id : 0x4E54u;
        char id_buf[96], short_buf[64];
        std::snprintf(id_buf, sizeof id_buf, "PCI\\VEN_%04X&DEV_%04X&SUBSYS_00000000&REV_00", vid, did);
        std::snprintf(short_buf, sizeof short_buf, "PCI\\VEN_%04X&DEV_%04X", vid, did);
        const std::u16string match_id = widen(id_buf);
        disp.values[0].second = match_id + u'\0' + widen(short_buf) + u'\0' + u"ROOT\\DISPLAY";
        disp.values.push_back({u"CompatibleIDs", std::u16string(u"PCI\\CC_030000") + u'\0' + u"PCI\\CC_0300"});
        const std::u16string bios = hw.valid ? u"PocketNT Vulkan " + widen(hw.driver_name + (hw.driver_info.empty() ? "" : " " + hw.driver_info))
                                             : std::u16string(u"PocketNT");
        disp.values.push_back({u"LocationInformation", u"PCI bus 0, device 0, function 0"});
        disp.driver.push_back({u"MatchingDeviceId", match_id});
        disp.driver.push_back({u"HardwareInformation.AdapterString", adapter});
        disp.driver.push_back({u"HardwareInformation.ChipType", adapter});
        disp.driver.push_back({u"HardwareInformation.DacType", u"Integrated"});
        disp.driver.push_back({u"HardwareInformation.BiosString", bios});
        disp.driver.push_back({u"UserModeDriverName", u"C:\\Windows\\System32\\pntd3d.dll"});  // what DxDiag tells games as the driver
        disp.driver.push_back({u"UserModeDriverNameWow", u"C:\\Windows\\SysWOW64\\pntd3d.dll"});
        disp.driver.push_back({u"InstalledDisplayDrivers", u"pntd3d"});
    }
    const std::u16string shows = disp.id;
    add({u"DISPLAY\\PNT0001", kMonitor, u"Monitor", u"Generic PnP Monitor", u"", u"(Standard monitor types)", u"1&0&UID0", 0, shows}).values[0].second = u"MONITOR\\PNT0001";
    add({u"DISK", kDisk, u"DiskDrive", u"Disk drive", widen(host_name() + " Storage")});  // as nt/volume.cpp says
    for (const Interface& i : interfaces())
        if (i.type == 6 || i.type == 71 || i.type == 243)
            add({u"NET", kNet, u"Net", interface_description(i), u"", u"PocketNT", upcase(widen(i.name)), i.index}).driver.push_back({u"NetCfgInstanceId", i.guid});
    add({u"MEDIA", kMedia, u"MEDIA", widen(host_name() + " audio")});
    for (u32 i = 0; i < camera_count(); ++i)
        add({u"CAMERA", kCameraClass, u"Camera", camera_name(i), camera_name(i), u"PocketNT", widen(std::to_string(i)), i + 1u});
    const u32 pads = pads_there();  // once: one that goes meanwhile leaves no half behind
    for (int k = 0; pads >> k / 2; ++k) {  // game controllers are two devices each
        if (!(pads >> k / 2 & 1)) continue;
        const bool hid = k & 1;
        const std::u16string id = pad_id(k / 2, hid);
        const size_t end = id.rfind(u'\\');
        add({id.substr(0, end), hid ? kPadHidClass : kPadClass, hid ? u"HIDClass" : u"XnaComposite", hid ? u"HID-compliant game controller" : u"Xbox 360 Controller for Windows", u"",
             u"Microsoft", id.substr(end + 1), k / 2 + 1u, hid ? pad_id(k / 2, false) : kRoot});
    }
    std::erase_if(all, [](auto& d) { return is_removed(d.id) || is_removed(d.parent); });  // last, so that the others keep their numbers
    return all;
}

std::mutex g_mu;
Devices g_listed;

// Network cards come and go, and a program may have uninstalled something.
Devices look_again() {
    static std::mutex one_at_a_time;
    std::lock_guard looking(one_at_a_time);
    const Devices before = listed_devices();
    auto now = std::make_shared<const std::vector<ListedDevice>>(find_devices());
    if (*before == *now) return before;
    {
        std::lock_guard lk(g_mu);
        g_listed = now;
    }
    reg_devices_changed(*before);
    return now;
}

// Device Manager and others show the list anew when they are told. Who only asks for the list tells nobody: each would tell the others.
void look_and_tell(bool news = false) {
    const Devices before = listed_devices();
    if (look_again() != before || news) win32k::tell_of_devices();
}

bool remove_device(const std::u16string& id, bool uninstall) {
    const u64 h = hash_of(id), now = uninstall ? h | kUninstalled : h;
    bool done = false;
    for (auto& n : removed().names) {
        u64 was = h;
        done |= n.compare_exchange_strong(was, now) || was == (h | kUninstalled);
    }
    for (auto& n : removed().names)
        if (u64 none = 0; !done) done = n.compare_exchange_strong(none, now);
    look_and_tell();
    return done;
}
// What was removed is there again: all of it by a scan, or one that is set up. Whether there was any.
bool bring_back(const std::u16string* one = nullptr) {
    bool some = false;
    if (win32k::session_has(win32k::SLOT_DEVICES))
        for (auto& n : removed().names)
            if (u64 was = n; was && (!one || was == hash_of(*one))) some |= n.compare_exchange_strong(was, 0);
    return some;
}

const ListedDevice* find_device(const std::vector<ListedDevice>& all, const std::u16string& id) {
    for (const ListedDevice& d : all)
        if (upcase(d.id) == upcase(id)) return &d;
    return nullptr;
}

// ---- requests -------------------------------------------------------------------------------

// The fields of a request, one after the other. A 32-bit program's pointers are smaller.
class Fields {
public:
    Fields(u64 at, u32 len) : at_(at), base_(at), end_(at + len) {}
    u32 word() { return take<u32>(); }
    Guid guid() { return take<Guid>(); }
    u64 pointer() { return g_wow ? take<u32>() : take<u64>(); }
    // A pointer and, after it, how many bytes there are.
    std::u16string text() {
        const u64 p = pointer();
        const u32 bytes = word();
        std::u16string s;
        if (p && bytes < 0x10000) s.assign(gp<char16_t>(p), bytes / 2);
        return s.substr(0, s.find(u'\0'));
    }

private:
    template <class T>
    T take() {
        constexpr u32 align = alignof(T);
        at_ = base_ + ((at_ - base_ + align - 1) & ~u64{align - 1});
        T v{};
        if (at_ + sizeof v <= end_) std::memcpy(&v, gp<void>(at_), sizeof v);
        at_ += sizeof v;
        return v;
    }
    u64 at_, base_, end_;
};

constexpr u32 kNoDevice = 0xC000000E;  // STATUS_NO_SUCH_DEVICE
enum Kind : u32 { kDevice = 1, kClass = 2 };
using Answer = DeviceProperty;

Answer failed(NTSTATUS s) { return {s, 0, {}}; }
template <class T>
Answer value(u32 type, const T& v) {
    auto* p = reinterpret_cast<const u8*>(&v);
    return {st::SUCCESS, type, {p, p + sizeof v}};
}
Answer text(const std::u16string& s, u32 type = kString) {
    auto* p = reinterpret_cast<const u8*>(s.c_str());
    return {st::SUCCESS, type, {p, p + s.size() * 2 + 2}};
}
// Several, each with its end, and the end of all.
Answer list(const std::vector<std::u16string>& all) {
    std::u16string s;
    for (auto& one : all) s += one + u'\0';
    return text(s, kStrings);
}

Answer from_registry(const std::u16string& key, const std::u16string& name, u32 type) {
    RegistryLock lk;
    std::shared_ptr<RegNode> n;
    if (!nt_success(reg_open(kControlSet + key, false, n)) || !n) return failed(st::NOT_FOUND);
    const RegValue* v = reg_value(*n, name);
    if (!v) return failed(st::NOT_FOUND);
    if (type == kGuid) {
        Guid g;
        std::u16string s(reinterpret_cast<const char16_t*>(v->data.data()), v->data.size() / 2);
        return parse_guid(narrow(s), g) ? value(type, g) : failed(st::NOT_FOUND);
    }
    if (type == kBoolean) return value<u8>(type, 0xFF);
    if (type == kString && v->data.size() > 1 && v->data[0] == '@') type = kIndirect;
    return {st::SUCCESS, type ? type : v->type, v->data};
}

// A property, by the last part of its DEVPROPKEY and, below, its first.
struct Property {
    u32 pid;
    const char16_t* value;
    u32 type;
};
// The first parts, as in devpkey.h.
constexpr Guid kDeviceProps = {0xa45c254e, 0x4efddf1c, 0xd1672080, 0xe050a846};  // a45c254e-df1c-4efd-8020-67d146a850e0
constexpr Guid kStateProps = {0x4340a6c5, 0x470693fa, 0x647b2c97, 0xa7a50880};  // 4340a6c5-93fa-4706-972c-7b648008a5a7
constexpr Guid kIdProps = {0x78c34fc8, 0x4aca104a, 0x4d52a49e, 0x576e9952};  // 78c34fc8-104a-4aca-9ea4-524d52996e57
constexpr Guid kPresentProps = {0x540b947e, 0x45bc8b40, 0x0b6aa2a8, 0xa2bd4c89};  // 540b947e-8b40-45bc-a8a2-6a0b894cbda2
constexpr Guid kDriverProps = {0xa8b865dd, 0x40942e3d, 0x93e597ad, 0xd6750ca7};  // a8b865dd-2e3d-4094-ad97-e593a70c75d6
constexpr Guid kClassProps = {0x259abffc, 0x47ce50a7, 0xc96808af, 0x6633d7a7};  // 259abffc-50a7-47ce-af08-68c9a7d73366
constexpr Guid kDisplayProps = {0x60b193cb, 0x4d0f5276, 0x73f1fc96, 0xc63eadab};  // 60b193cb-5276-4d0f-96fc-f173abad3ec6
constexpr Guid kInterfaceProps = {0x026e516e, 0x414bb814, 0x6d85cd83, 0x2248ef6f};  // 026e516e-b814-414b-83cd-856d6fef4822
constexpr Guid kMonitorInterface = {0xe6f07b5f, 0x4a90ee97, 0xf53376b0, 0xa7eaf47b};  // e6f07b5f-ee97-4a90-b076-33f57bf4eaa7
constexpr Guid kDisplayArrival = {0x1ca05180, 0x450aa699, 0x4fde0c9a, 0x89dd3dbe};  // 1ca05180-a699-450a-9a0c-de4fbe3ddd89
constexpr Guid kDisplayAdapter = {0x5b45201d, 0x4f3bf2f2, 0xff30bb85, 0x9935951f};  // 5b45201d-f2f2-4f3b-85bb-30ff1f953599
constexpr Guid kVideoCamera = {0xe5323777, 0x4f5bf976, 0x46b9559b, 0x446ec499};     // e5323777-f976-4f5b-9b55-b94699c46e44 (KSCATEGORY_VIDEO_CAMERA)
constexpr Guid kVideoCapture = {0x65e8773d, 0x11d08f56, 0xa000b9a3, 0x963122c9};    // 65e8773d-8f56-11d0-a3b9-00a0c9223196 (KSCATEGORY_CAPTURE)
constexpr Guid kVideoCategory = {0x6994ad05, 0x11d093ef, 0xa000cca3, 0x963122c9};   // 6994ad05-93ef-11d0-a3cc-00a0c9223196 (KSCATEGORY_VIDEO)
constexpr Guid kName = {0xb725f130, 0x101a47ef, 0x6002f1a5, 0xaceb9e8c};  // b725f130-47ef-101a-a5f1-02608c9eebac

const char16_t* camera_category_suffix(const Guid& cls) {
    if (cls == kVideoCamera) return u"{e5323777-f976-4f5b-9b55-b94699c46e44}";
    if (cls == kVideoCapture) return u"{65e8773d-8f56-11d0-a3b9-00a0c9223196}";
    if (cls == kVideoCategory) return u"{6994ad05-93ef-11d0-a3cc-00a0c9223196}";
    return nullptr;
}

bool match_camera_interface(const std::u16string& name, u32& out_idx, Guid& out_cls) {
    const std::u16string up = upcase(name);
    for (u32 i = 0; i < camera_count(); ++i) {
        for (const Guid& cls : {kVideoCamera, kVideoCapture, kVideoCategory}) {
            const std::u16string p = upcase(camera_interface_path(i, camera_category_suffix(cls)));
            if (up == p || (p.size() > 4 && up == p.substr(4))) {
                out_idx = i;
                out_cls = cls;
                return true;
            }
        }
    }
    return false;
}

std::u16string display_interface_path(const Guid& cls) {
    const char16_t* suffix = cls == kDisplayArrival ? u"#{1ca05180-a699-450a-9a0c-de4fbe3ddd89}"
                             : cls == kDisplayAdapter ? u"#{5b45201d-f2f2-4f3b-85bb-30ff1f953599}"
                                                      : nullptr;
    if (!suffix) return {};
    if (win32k::gpu_enabled()) {
        const HostGpuInfo& hw = host_gpu_info();
        char buf[96];
        std::snprintf(buf, sizeof buf, "PCI#VEN_%04X&DEV_%04X&SUBSYS_00000000&REV_00#0000",
                      hw.valid ? hw.vendor_id : 0x1010u, hw.valid ? hw.device_id : 0x4E54u);
        return u"\\\\?\\" + widen(buf) + suffix;
    }
    return std::u16string(u"\\\\?\\ROOT#BASICRENDER#0000") + suffix;
}

bool match_display_interface(const std::u16string& name, Guid& out_cls) {
    const std::u16string up = upcase(name);
    for (const Guid& cls : {kDisplayArrival, kDisplayAdapter}) {
        const std::u16string p = upcase(display_interface_path(cls));
        if (!p.empty() && (up == p || (p.size() > 4 && up == p.substr(4)))) {
            out_cls = cls;
            return true;
        }
    }
    return false;
}
constexpr Property kOfDevice[] = {{2, u"DeviceDesc", kString}, {3, u"HardwareID", kStrings}, {4, u"CompatibleIDs", kStrings}, {6, u"Service", kString},
                                  {9, u"Class", kString}, {10, u"ClassGUID", kGuid}, {11, u"Driver", kString}, {12, u"ConfigFlags", kUint32},
                                  {13, u"Mfg", kString}, {14, u"FriendlyName", kString}, {15, u"LocationInformation", kString},
                                  {17, u"Capabilities", kUint32}, {19, u"UpperFilters", kStrings}, {20, u"LowerFilters", kStrings}},
                   kOfDriver[] = {{3, u"DriverVersion", kString}, {4, u"DriverDesc", kString}, {5, u"InfPath", kString}, {6, u"InfSection", kString},
                                  {8, u"MatchingDeviceId", kString}, {9, u"ProviderName", kString}},
                   kOfClass[] = {{2, u"ClassDesc", kString}, {3, u"Class", kString}, {4, u"Icon", kString}, {5, u"Installer32", kString},
                                 {6, u"EnumPropPages32", kString}, {7, u"NoInstallClass", kBoolean}, {8, u"NoDisplayClass", kBoolean},
                                 {9, u"SilentInstall", kBoolean}, {10, u"NoUseClass", kBoolean}, {12, u"IconPath", kStrings}};

constexpr u32 kEnumerator = 24;  // of kDeviceProps, the first part of the device's name

template <size_t N>
Answer known(const Property (&all)[N], u32 pid, const std::u16string& key) {
    for (const Property& p : all)
        if (p.pid == pid) return from_registry(key, p.value, p.type);
    return failed(st::NOT_FOUND);
}

// DN_DRIVER_LOADED, DN_STARTED, DN_NT_ENUMERATOR, DN_NT_DRIVER, and for the root of the tree DN_ROOT_ENUMERATED.
u32 status_of(const ListedDevice& d) { return 0x180000A | (d.cls.empty() ? 1 : 0); }

std::u16string enumerator(const ListedDevice& d) { return d.id.substr(0, d.id.find(u'\\')); }

Answer device_property(const ListedDevice& d, const Guid& set, u32 pid) {
    const std::u16string key = u"Enum\\" + d.id;
    if (set == kName && pid == 10) {
        Answer a = from_registry(key, u"FriendlyName", kString);
        return nt_success(a.status) ? a : from_registry(key, u"DeviceDesc", kString);
    }
    if (set == kDeviceProps && pid == kEnumerator) return text(enumerator(d));
    if (set == kDeviceProps) return known(kOfDevice, pid, key);
    if (set == kDriverProps) {
        if (pid == 2 && d.cls == kDisplay) return value<u64>(kFileTime, 134117088000000000ull);  // 2026-01-01 00:00:00 UTC
        return d.driver_key.empty() ? failed(st::NOT_FOUND) : known(kOfDriver, pid, u"Control\\Class\\" + d.driver_key);
    }
    if (set == kDisplayProps && d.cls == kDisplay) {
        if (pid == 2) {  // DEVPKEY_Display_AdapterLuid
            const u64 luid = win32k::gpu_enabled() ? (static_cast<u64>(win32k::gpu_luid_high()) << 32) | win32k::gpu_luid_low() : 0x9A5Eull;
            return value<u64>(kUint64, luid);
        }
        if (pid == 3) return value<u32>(kUint32, 0u);  // DEVPKEY_Display_PhysicalAdapterIndex
    }
    if (set == kIdProps && pid == 256) return text(d.id);
    if (set == kPresentProps && pid == 5) return value<u8>(kBoolean, 0xFF);  // IsPresent
    if (set == kPresentProps && pid == 6) return value<u8>(kBoolean, 0);     // HasProblem
    if (set == kStateProps) switch (pid) {
        case 2: return value(kUint32, status_of(d));
        case 3: return value(kUint32, 0u);  // no problem
        case 8:  // Parent
            if (!d.parent.empty()) return text(d.parent);
            break;
        case 9: {  // Children
            std::vector<std::u16string> all;
            for (const ListedDevice& c : *listed_devices())
                if (c.parent == d.id) all.push_back(c.id);
            if (all.empty()) break;
            return list(all);
        }
    }
    return failed(st::NOT_FOUND);
}

std::vector<PropertyKey> properties_of(const ListedDevice& d) {
    std::vector<PropertyKey> all;
    auto add = [&](const Guid& set, u32 pid) {
        if (nt_success(device_property(d, set, pid).status)) all.push_back({set, pid});
    };
    add(kName, 10), add(kDeviceProps, kEnumerator), add(kIdProps, 256), add(kPresentProps, 5), add(kPresentProps, 6);
    for (u32 pid : {2, 3, 8, 9}) add(kStateProps, pid);
    for (const Property& p : kOfDevice) add(kDeviceProps, p.pid);
    for (const Property& p : kOfDriver) add(kDriverProps, p.pid);
    if (d.cls == kDisplay) add(kDriverProps, 2), add(kDisplayProps, 2), add(kDisplayProps, 3);
    return all;
}

Answer class_property(const std::u16string& id, const Guid& set, u32 pid) {
    const std::u16string key = u"Control\\Class\\" + id;
    if (set == kName && pid == 10) pid = 2;
    else if (set != kClassProps) return failed(st::NOT_FOUND);
    return known(kOfClass, pid, key);
}

// The names of the keys below Control\Class.
std::vector<std::u16string> classes() {
    std::vector<std::u16string> all;
    RegistryLock lk;
    std::shared_ptr<RegNode> n;
    if (!nt_success(reg_open(std::u16string(kControlSet) + u"Control\\Class", false, n)) || !n) return all;
    reg_load(*n);
    for (auto& kid : reg_kids(*n)) all.push_back(kid->name);
    return all;
}

}  // namespace

std::vector<std::u16string> all_listed(Listed what) {
    if (what == Listed::Class) return classes();
    std::vector<std::u16string> all;
    for (const ListedDevice& d : *look_again()) all.push_back(d.id);
    return all;
}
DeviceProperty property_of(Listed what, const std::u16string& name, const PropertyKey& key) {
    if (what == Listed::Class) return class_property(name, key.set, key.pid);
    const Devices all = listed_devices();
    const ListedDevice* d = find_device(*all, name);
    return d ? device_property(*d, key.set, key.pid) : failed(st::NOT_FOUND);
}
std::vector<PropertyKey> properties_of(Listed what, const std::u16string& name) {
    if (what == Listed::Device) {
        const Devices all = listed_devices();
        const ListedDevice* d = find_device(*all, name);
        return d ? properties_of(*d) : std::vector<PropertyKey>{};
    }
    std::vector<PropertyKey> all{{kName, 10}};
    for (const Property& p : kOfClass) all.push_back({kClassProps, p.pid});
    std::erase_if(all, [&](auto& k) { return !nt_success(class_property(name, k.set, k.pid).status); });
    return all;
}

std::u16string monitor_path() {
    std::u16string s = kMonitorId;
    std::replace(s.begin(), s.end(), u'\\', u'#');
    return u"\\\\?\\" + s + u"#{e6f07b5f-ee97-4a90-b076-33f57bf4eaa7}";
}

// EDID 1.4, 128 bytes: who made it, how large it is, and one mode, that of the screen.
std::vector<u8> monitor_edid() {
    const u32 w = std::clamp<u32>(win32k::screen_w(), 1, 4095), h = std::clamp<u32>(win32k::screen_h(), 1, 4095), dpi = std::max<u32>(win32k::system_dpi(), 96);
    const u32 wide = std::min<u32>(w * 254 / dpi / 10, 4095), high = std::min<u32>(h * 254 / dpi / 10, 4095);  // mm, at the size things are shown in
    std::vector<u8> e(128);
    const u8 head[] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0, kMonitorMaker & 0xFF, kMonitorMaker >> 8, kMonitorProduct, 0, 0, 0, 0, 0, 1, 36, 1, 4,
                       0xA5, u8(std::min(wide / 10, 255u)), u8(std::min(high / 10, 255u)), 120, 0x06,  // digital, 8 bits, 2.2, sRGB
                       0xEE, 0x91, 0xA3, 0x54, 0x4C, 0x99, 0x26, 0x0F, 0x50, 0x54};
    std::copy(std::begin(head), std::end(head), e.begin());
    std::fill(e.begin() + 38, e.begin() + 54, u8{1});  // no standard modes
    const u32 blank_w = 160, blank_h = 30, clock = std::min<u32>((w + blank_w) * (h + blank_h) * 60ull / 10000, 0xFFFF);
    const u8 mode[] = {u8(clock), u8(clock >> 8), u8(w), u8(blank_w), u8(w >> 8 << 4), u8(h), u8(blank_h), u8(h >> 8 << 4), 48, 32, 0x35, 0,
                       u8(wide), u8(high), u8(wide >> 8 << 4 | high >> 8), 0, 0, 0x1A};
    std::copy(std::begin(mode), std::end(mode), e.begin() + 54);
    const u8 name[] = {0, 0, 0, 0xFC, 0, 'P', 'o', 'c', 'k', 'e', 't', 'N', 'T', '\n', ' ', ' ', ' ', ' '};
    std::copy(std::begin(name), std::end(name), e.begin() + 72);
    e[93] = e[111] = 0x10;  // nothing in the other two
    u8 sum = 0;
    for (const u8 b : e) sum += b;
    e[127] = u8(-sum);
    return e;
}

bool has_devices(const std::u16string& cls) {
    for (const char16_t* c : {kComputer, kProcessor, kDisplay, kMonitor, kDisk, kNet, kMedia, kCameraClass, +kPadClass, +kPadHidClass})
        if (upcase(cls) == upcase(c)) return true;
    return false;
}

Devices listed_devices() {
    static const Devices first = std::make_shared<const std::vector<ListedDevice>>(find_devices());
    std::lock_guard lk(g_mu);
    return g_listed ? g_listed : first;
}

NTSTATUS cmapi_ioctl(u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info) {
    if (!out || out_len < 8) return st::INVALID_PARAMETER;
    if (driver_database(code, in, in_len, out, out_len)) return info = out_len, st::SUCCESS;
    // An answer without data behind it: its size, the status, and up to three more.
    auto words = [&](std::initializer_list<u32> all) {
        info = std::min<u64>(all.size() * 4, out_len);
        std::memcpy(gp<void>(out), all.begin(), info);
        return st::SUCCESS;
    };
    // {its size with the first ULONG of the data; the status; how many bytes follow; their type; data}
    auto answer = [&](Answer& a) {
        const u32 bytes = static_cast<u32>(a.data.size());
        if (bytes > (out_len < 20 ? 0 : out_len - 20)) a.status = st::BUFFER_TOO_SMALL;
        const u32 head[4] = {20, static_cast<u32>(a.status), bytes, a.type};
        std::memset(gp<void>(out), 0, out_len);
        std::memcpy(gp<void>(out), head, std::min<u32>(sizeof head, out_len));
        if (bytes && a.status != st::BUFFER_TOO_SMALL) std::memcpy(gp<void>(out + sizeof head), a.data.data(), bytes);
        info = out_len;
        return st::SUCCESS;
    };
    Fields f(in, in_len);
    f.word();  // its size
    const u32 options = f.word();
    Answer a = failed(st::NOT_FOUND);
    static std::atomic<u32> pads;  // the controllers that were there last time
    if (const u32 now = pads_there(); pads.exchange(now) != now) look_again();
    if (code == 0x470803) {  // a list of devices: options are those of CM_Get_Device_ID_List; filter
        const std::u16string filter = upcase(f.text());
        std::vector<std::u16string> all;
        for (const ListedDevice& d : *look_again())
            if (options & 0x80 ? upcase(d.cls) == filter : options & 1 ? upcase(d.id).starts_with(filter + u"\\") : !(options & 0x7E)) all.push_back(d.id);
        a = list(all);
    } else if (code == 0x470807) {  // the interfaces of a class: the display, monitor, cameras, and controllers have any
        const Guid cls = f.guid();
        if (cls == kMonitorInterface) a = is_removed(kMonitorId) ? text(u"", kStrings) : list({monitor_path()});
        else if (const std::u16string disp_path = display_interface_path(cls); !disp_path.empty()) a = list({disp_path});
        else if (const char16_t* cam_suffix = camera_category_suffix(cls)) {
            std::vector<std::u16string> paths;
            for (u32 i = 0; i < camera_count(); ++i)
                if (!is_removed(camera_id(i))) paths.push_back(camera_interface_path(i, cam_suffix));
            a = paths.empty() ? text(u"", kStrings) : list(paths);
        }
        else a = text(pad_interfaces(reinterpret_cast<const u8*>(&cls)), kStrings);
    } else if (code == 0x47080B) {  // the names of all of a kind: options, kind, index
        const u32 kind = f.word(), index = f.word();
        RegistryLock lk;
        std::shared_ptr<RegNode> n;
        a = failed(st::NO_MORE_ENTRIES);
        if (kind == kDevice && index < 3) a = text(index == 2 ? u"DISPLAY" : index ? u"ROOT" : u"HTREE");  // what devices are named after
        if (kind == kClass && nt_success(reg_open(std::u16string(kControlSet) + u"Control\\Class", false, n))) {
            reg_load(*n);
            if (index < n->kids.size()) a = text(reg_kid(*n, index)->name);
        }
    } else {  // of one object: options, kind, name, and what is asked
        const u32 kind = f.word();
        const std::u16string name = f.text();
        if (code == 0x47084F) {  // 1 sets a device up, 2 looks for those below it
            const u32 how = f.word();
            look_and_tell(how == 1 ? bring_back(&name) : how == 2 && bring_back());
        }
        const Devices listed = listed_devices();
        const std::vector<ListedDevice>& all = *listed;  // the first is the root, and parents come before their children
        const ListedDevice* d = kind == kDevice ? find_device(all, name) : nullptr;
        Guid disp_iface{};
        const bool is_disp_iface = !d && kind != kClass && match_display_interface(name, disp_iface);
        if (is_disp_iface) {
            for (const ListedDevice& one : all)
                if (one.cls == kDisplay) { d = &one; break; }
            if (d && code == 0x470813) {
                const Guid set = f.guid();
                const u32 pid = f.word();
                if (set == kInterfaceProps && pid == 3) a = value<u8>(kBoolean, 0xFF);
                else if (set == kInterfaceProps && pid == 4) a = value(kGuid, disp_iface);
                else a = device_property(*d, set, pid);
                return answer(a);
            }
        }
        const std::u16string key = d ? u"Enum\\" + d->id : u"Control\\Class\\" + name;
        if (code == 0x47084B && d != &all[0] && (d || is_removed(name)))  // uninstall: most have removed it before
            return words({8, remove_device(name, true) ? 0 : static_cast<u32>(st::UNSUCCESSFUL)});
        if (kind != kClass && (code == 0x470813 || code == 0x47081B) && out_len >= 20) {  // of a controller or its interface: what is not known there may be here
            Fields more = f;
            const Guid set = code == 0x470813 ? more.guid() : Guid{};
            std::memset(gp<void>(out), 0, out_len);
            u32* head = gp<u32>(out);
            if (pad_property(name, code == 0x470813 ? reinterpret_cast<const u8*>(&set) : nullptr, more.word(), head, out_len) && (!d || head[1] != static_cast<u32>(st::NOT_FOUND)))
                return info = out_len, st::SUCCESS;
        }
        if (!d && code == 0x470813 && upcase(name) == upcase(monitor_path()) && !is_removed(kMonitorId)) {  // of the monitor's interface
            const Guid set = f.guid();
            const u32 pid = f.word();
            if (set == kIdProps && pid == 256) a = text(kMonitorId);
            else if (set == kInterfaceProps && pid == 3) a = value<u8>(kBoolean, 0xFF);  // it is on
            else if (set == kInterfaceProps && pid == 4) a = value(kGuid, kMonitorInterface);
            return answer(a);
        }
        if (!d && code == 0x470813) {
            u32 cam_idx = 0;
            Guid cam_cls{};
            if (match_camera_interface(name, cam_idx, cam_cls) && !is_removed(camera_id(cam_idx))) {
                const Guid set = f.guid();
                const u32 pid = f.word();
                if (set == kIdProps && pid == 256) a = text(camera_id(cam_idx));
                else if (set == kInterfaceProps && pid == 3) a = value<u8>(kBoolean, 0xFF);
                else if (set == kInterfaceProps && pid == 4) a = value(kGuid, cam_cls);
                else if (set == kName && pid == 10) a = text(camera_name(cam_idx));
                return answer(a);
            }
        }
        if (!d && kind != kClass) return words({8, kNoDevice});
        if (!d && code != 0x470813 && code != 0x47081B && code != 0x470863) return st::INVALID_DEVICE_REQUEST;
        const bool root = d == &all[0];
        switch (code) {
        case 0x470843: return words({8, 0});  // whether it is there
        case 0x470827: return words({20, 0, status_of(*d), 0, 0});  // its state: DN_*, CM_PROB_*
        case 0x47084F: return words({8, 0});  // done above
        case 0x47082B: {  // how deep in the tree
            u32 depth = 0;
            for (const ListedDevice* up = d; up && !up->parent.empty(); up = find_device(all, up->parent)) ++depth;
            return words({12, 0, depth});
        }
        case 0x470813: {  // a property: DEVPROPKEY
            const Guid set = f.guid();
            const u32 pid = f.word();
            a = d ? device_property(*d, set, pid) : class_property(name, set, pid);
            break;
        }
        case 0x47081B: {  // a value in the registry: CM_DRP_*, which are the numbers of the properties, less one
            const u32 pid = f.word() + 1;
            if (d && pid == kEnumerator) a = text(enumerator(*d), reg::REG_SZ);
            else for (const Property& p : kOfDevice)
                if (p.pid == pid) a = from_registry(key, p.value, 0);
            break;
        }
        case 0x47080F: {  // the keys of its properties: here the type is how many
            const std::vector<PropertyKey> keys = properties_of(*d);
            auto* p = reinterpret_cast<const u8*>(keys.data());
            a = {st::SUCCESS, static_cast<u32>(keys.size()), {p, p + keys.size() * sizeof keys[0]}};
            break;
        }
        case 0x470823: {  // a relative: 1 its parent, 2 its first child, 3 its next sibling
            const u32 which = f.word();
            const ListedDevice* to = which == 1 && !root ? find_device(all, d->parent) : nullptr;
            for (const ListedDevice* o = which == 2 ? &all[0] : which == 3 ? d + 1 : all.data() + all.size(); !to && o != all.data() + all.size(); ++o)
                if (o->parent == (which == 2 ? d->id : d->parent)) to = o;
            a = to ? text(to->id) : failed(kNoDevice);
            break;
        }
        case 0x470833:  // away with it: 1 remove, 3 disable, which none can be. Who objects is in the answer
            if (f.word() == 1 && !root && remove_device(d->id, false)) return words({20, 0, 0, 0, 0});
            a = text(d->id, 10);    // PNP_VetoNonDisableable
            a.status = 0x80000028;  // STATUS_PLUGPLAY_QUERY_VETOED
            break;
        case 0x47085B:    // the key of a device: access; options 0x11 its own, 0x12 its driver's
        case 0x470863: {  // the key of a class: access
            const u32 access = f.word();
            const bool drivers = options == 0x12;
            if (d && drivers && d->driver_key.empty()) return words({8, kNoDevice});
            std::shared_ptr<Object> k = open_key_path(kControlSet + (!d ? key : drivers ? u"Control\\Class\\" + d->driver_key : key + u"\\Device Parameters"));
            if (!k) return words({8, static_cast<u32>(st::OBJECT_NAME_NOT_FOUND)});
            const u64 handle = handles().insert(k, access);
            return words({16, 0, static_cast<u32>(handle), static_cast<u32>(handle >> 32)});
        }
        default:
            PN_INFO("[devices] request 0x%x not supported", code);
            return st::INVALID_DEVICE_REQUEST;
        }
    }
    return answer(a);
}

}  // namespace pn
