#pragma once
#include <memory>
#include <string>

#include "../file.hpp"
#include "../nt.hpp"

namespace pn {

struct Call;

// The game controllers of the phone, for Windows' own XInput (nt/pad.cpp).
void pad_line(const char* a);  // "N BUTTONS LT RT LX LY RX RY", or "N" when it is gone; with the user lock
// The paths of those that are there, each with a zero after it, if the class of interfaces is that of controllers.
bool pad_motors(int i, u8& strong, u8& weak);  // how its motors shall turn; false if there is no such controller
bool pad_there(int i);
u32 pads_there();  // a bit for each
// The classes of the two devices that each is, as the keys below Control\Class are named: XnaComposite and HIDClass.
constexpr char16_t kPadClass[] = u"{d61ca365-5af4-4486-998b-9db4734c6ca3}", kPadHidClass[] = u"{745a17a0-74d3-11d0-b6fe-00a0c90f57da}";
std::u16string pad_id(int i, bool hid);  // below Enum, of the two devices that each is
u32 pad_reports();  // the size of a HID report
bool pad_report(int i, u32 seq, u8* out);
std::u16string pad_hid_path(int i);
const void* pad_preparsed(u32& bytes);
std::u16string pad_interfaces(const u8* guid);
// What the Plug and Play manager knows of one of them, by the name of its interface or of itself: {ULONG, status, bytes, type, value}.
// False if there is no such controller.
bool pad_property(const std::u16string& name, const u8* key, u32 id, u32* head, u32 room);
bool pad_open(const std::u16string& name, File& f);
// \Device\DeviceApi\CMNotify: programs that want to hear of devices that come and go. Controllers are all that do.
NTSTATUS cm_notify(File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info);
NTSTATUS pad_read(Call& c, const std::shared_ptr<File>& f, u64 to, u32 len);
constexpr u32 kPadWait = 0x8000E3AC;
NTSTATUS pad_wait(Call& c, const std::shared_ptr<File>& f, u64 to, u32 len);
NTSTATUS pad_ioctl(File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info);

}  // namespace pn
