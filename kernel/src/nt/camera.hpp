// The camera device, \Device\PntCamera: driver/common/camera.hpp.
#pragma once
#include <string>

#include "../file.hpp"
#include "../nt.hpp"

namespace pn {

void camera_open(File& f);
NTSTATUS camera_ioctl(File& f, u32 code, u64 in, u32 in_len, u64 out, u32 out_len, u64& info);

// Plug and Play helpers (nt/devices.cpp).
u32 camera_count();
std::u16string camera_name(u32 index);
std::u16string camera_id(u32 index);
std::u16string camera_interface_path(u32 index, const std::u16string& category);

}  // namespace pn
