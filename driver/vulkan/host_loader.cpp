#include "host_loader.hpp"

#ifdef __ANDROID__
#include "../common/vk_loader.hpp"
#else
#include <vulkan/vulkan.h>
#endif

#include <algorithm>
#include <cstdio>

static VkInstance g_instance = VK_NULL_HANDLE;

static bool make() {
    uint32_t version = VK_API_VERSION_1_0;
#ifdef __ANDROID__
    if (vkEnumerateInstanceVersion) vkEnumerateInstanceVersion(&version);
#else
    vkEnumerateInstanceVersion(&version);
#endif
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "PocketNT";
    app.apiVersion = std::min<uint32_t>(version, VK_API_VERSION_1_3);
    VkInstanceCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    if (vkCreateInstance(&ci, nullptr, &g_instance) != VK_SUCCESS || !g_instance) return false;
#ifdef __ANDROID__
    if (!pnt_vk_loader::load_instance(g_instance)) return false;
#endif
    uint32_t n = 0;
    return vkEnumeratePhysicalDevices(g_instance, &n, nullptr) == VK_SUCCESS && n;
}

bool host_start() {
#ifdef __ANDROID__
    if (!pnt_vk_loader::init(false, pnt_vk_loader::Use::Draw)) return false;
    if (make()) return true;
    // One that was put in place of the phone's own does not take this GPU.
    g_instance = VK_NULL_HANDLE;
    if (!pnt_vk_loader::fallback_to_system("it has no GPU for Windows' Vulkan programs")) return false;
#endif
    return make();
}
HostCall host_call(const char* name) { return reinterpret_cast<HostCall>(vkGetInstanceProcAddr(g_instance, name)); }
void* host_instance() { return g_instance; }
void host_describe() {
    uint32_t n = 1;
    VkPhysicalDevice d = VK_NULL_HANDLE;
    vkEnumeratePhysicalDevices(g_instance, &n, &d);
    VkPhysicalDeviceProperties p{};
    vkGetPhysicalDeviceProperties(d, &p);
    std::printf("gpu %s\nvulkan %u.%u.%u\n", p.deviceName, VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion),
                VK_API_VERSION_PATCH(p.apiVersion));
}
