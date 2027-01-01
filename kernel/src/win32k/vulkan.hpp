// Between the Vulkan driver in a Windows process (driver/vulkan/guest.cpp) and the program with the host's Vulkan (host.cpp).
#pragma once

#include "../../../driver/vulkan/protocol.hpp"
#include "../nt.hpp"

namespace pn::win32k {

NTSTATUS vulkan_escape(::pntvk::Escape& e);

}  // namespace pn::win32k
