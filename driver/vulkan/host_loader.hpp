// The host's Vulkan, as host.cpp needs it. It is apart since that has types of its own (gen/types.hpp), and not those of the host's headers.
#pragma once

using HostCall = void (*)();

bool host_start();                       // finds a driver, and makes an instance that has a physical device
HostCall host_call(const char* name);    // of the instance
void* host_instance();
void host_describe();                    // for --probe
