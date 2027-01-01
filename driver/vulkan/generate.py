#!/usr/bin/env python3
"""Writes gen/*: Vulkan's types, and the code that carries every structure and call between a Windows program and the host.

    python3 driver/vulkan/generate.py path/to/vk.xml

vk.xml is Khronos' description of Vulkan (https://github.com/KhronosGroup/Vulkan-Headers, registry/vk.xml, v1.4.329). It is only
needed to write these files anew, for an extension to be added to EXTENSIONS: what is written is in the repository.
"""
import os
import re
import sys
import xml.etree.ElementTree as ET

FEATURES = ["VK_BASE_VERSION_1_0", "VK_COMPUTE_VERSION_1_0", "VK_GRAPHICS_VERSION_1_0", "VK_BASE_VERSION_1_1", "VK_COMPUTE_VERSION_1_1",
            "VK_GRAPHICS_VERSION_1_1", "VK_BASE_VERSION_1_2", "VK_COMPUTE_VERSION_1_2", "VK_GRAPHICS_VERSION_1_2", "VK_BASE_VERSION_1_3",
            "VK_COMPUTE_VERSION_1_3", "VK_GRAPHICS_VERSION_1_3", "VK_VERSION_1_0", "VK_VERSION_1_1", "VK_VERSION_1_2", "VK_VERSION_1_3"]

# What a device may offer to Windows programs, when the host has it.
EXTENSIONS = """
VK_KHR_16bit_storage VK_KHR_8bit_storage VK_KHR_bind_memory2 VK_KHR_buffer_device_address VK_KHR_compute_shader_derivatives
VK_KHR_copy_commands2 VK_KHR_create_renderpass2 VK_KHR_dedicated_allocation VK_KHR_depth_clamp_zero_one VK_KHR_depth_stencil_resolve
VK_KHR_descriptor_update_template VK_KHR_device_group VK_KHR_draw_indirect_count VK_KHR_driver_properties VK_KHR_dynamic_rendering
VK_KHR_dynamic_rendering_local_read VK_KHR_format_feature_flags2 VK_KHR_fragment_shader_barycentric VK_KHR_fragment_shading_rate
VK_KHR_get_memory_requirements2 VK_KHR_global_priority VK_KHR_image_format_list VK_KHR_imageless_framebuffer VK_KHR_index_type_uint8
VK_KHR_line_rasterization VK_KHR_load_store_op_none VK_KHR_maintenance1 VK_KHR_maintenance2 VK_KHR_maintenance3 VK_KHR_maintenance4
VK_KHR_maintenance5 VK_KHR_maintenance6 VK_KHR_multiview VK_KHR_pipeline_library VK_KHR_push_descriptor VK_KHR_relaxed_block_layout
VK_KHR_robustness2 VK_KHR_sampler_mirror_clamp_to_edge VK_KHR_sampler_ycbcr_conversion VK_KHR_separate_depth_stencil_layouts
VK_KHR_shader_atomic_int64 VK_KHR_shader_clock VK_KHR_shader_draw_parameters VK_KHR_shader_expect_assume VK_KHR_shader_float16_int8
VK_KHR_shader_float_controls VK_KHR_shader_float_controls2 VK_KHR_shader_integer_dot_product VK_KHR_shader_maximal_reconvergence
VK_KHR_shader_non_semantic_info VK_KHR_shader_quad_control VK_KHR_shader_subgroup_extended_types VK_KHR_shader_subgroup_rotate
VK_KHR_shader_subgroup_uniform_control_flow VK_KHR_shader_terminate_invocation VK_KHR_spirv_1_4 VK_KHR_storage_buffer_storage_class
VK_KHR_swapchain VK_KHR_swapchain_mutable_format VK_KHR_synchronization2 VK_KHR_timeline_semaphore VK_KHR_uniform_buffer_standard_layout
VK_KHR_variable_pointers VK_KHR_vertex_attribute_divisor VK_KHR_vulkan_memory_model VK_KHR_workgroup_memory_explicit_layout
VK_KHR_zero_initialize_workgroup_memory
VK_EXT_4444_formats VK_EXT_attachment_feedback_loop_dynamic_state VK_EXT_attachment_feedback_loop_layout VK_EXT_border_color_swizzle
VK_EXT_color_write_enable VK_EXT_conditional_rendering VK_EXT_conservative_rasterization VK_EXT_custom_border_color
VK_EXT_depth_bias_control VK_EXT_depth_clamp_zero_one VK_EXT_depth_clip_control VK_EXT_depth_clip_enable VK_EXT_depth_range_unrestricted
VK_EXT_descriptor_indexing VK_EXT_dynamic_rendering_unused_attachments VK_EXT_extended_dynamic_state VK_EXT_extended_dynamic_state2
VK_EXT_extended_dynamic_state3 VK_EXT_fragment_shader_interlock VK_EXT_global_priority VK_EXT_global_priority_query
VK_EXT_graphics_pipeline_library VK_EXT_host_query_reset VK_EXT_image_2d_view_of_3d VK_EXT_image_robustness VK_EXT_image_sliced_view_of_3d
VK_EXT_image_view_min_lod VK_EXT_index_type_uint8 VK_EXT_inline_uniform_block VK_EXT_legacy_vertex_attributes VK_EXT_line_rasterization
VK_EXT_load_store_op_none VK_EXT_memory_budget VK_EXT_memory_priority VK_EXT_multi_draw VK_EXT_multisampled_render_to_single_sampled
VK_EXT_mutable_descriptor_type VK_EXT_nested_command_buffer VK_EXT_non_seamless_cube_map VK_EXT_pageable_device_local_memory
VK_EXT_pipeline_creation_cache_control VK_EXT_pipeline_library_group_handles VK_EXT_pipeline_protected_access VK_EXT_pipeline_robustness
VK_EXT_post_depth_coverage VK_EXT_primitive_topology_list_restart VK_EXT_primitives_generated_query VK_EXT_private_data
VK_EXT_provoking_vertex VK_EXT_robustness2 VK_EXT_sample_locations VK_EXT_sampler_filter_minmax VK_EXT_scalar_block_layout
VK_EXT_separate_stencil_usage VK_EXT_shader_atomic_float VK_EXT_shader_atomic_float2 VK_EXT_shader_demote_to_helper_invocation
VK_EXT_shader_image_atomic_int64 VK_EXT_shader_replicated_composites VK_EXT_shader_stencil_export VK_EXT_shader_subgroup_ballot
VK_EXT_shader_subgroup_vote VK_EXT_shader_viewport_index_layer VK_EXT_subgroup_size_control VK_EXT_subpass_merge_feedback
VK_EXT_texel_buffer_alignment VK_EXT_texture_compression_astc_hdr VK_EXT_tooling_info
VK_EXT_transform_feedback VK_EXT_vertex_attribute_divisor VK_EXT_vertex_attribute_robustness VK_EXT_vertex_input_dynamic_state
VK_EXT_ycbcr_2plane_444_formats VK_EXT_ycbcr_image_arrays
""".split()
# What the instance offers. The loader itself makes the messengers of debug_utils and debug_report.
INSTANCE = """
VK_KHR_device_group_creation VK_KHR_external_fence_capabilities VK_KHR_external_memory_capabilities VK_KHR_external_semaphore_capabilities
VK_KHR_get_physical_device_properties2 VK_KHR_get_surface_capabilities2 VK_KHR_surface VK_KHR_win32_surface VK_EXT_debug_utils
VK_EXT_swapchain_colorspace
""".split()
# Needed on the host's side alone.
HOST = "VK_KHR_external_memory VK_KHR_external_memory_fd VK_EXT_external_memory_dma_buf VK_EXT_external_memory_host".split()

# Structures that say nothing to the other side: they have callbacks, or places to write to for as long as an object lives.
LEFT_OUT = {"VkDebugUtilsMessengerCreateInfoEXT", "VkDebugUtilsMessengerCallbackDataEXT", "VkPipelineCreationFeedbackCreateInfo",
            "VkRenderPassSubpassFeedbackCreateInfoEXT", "VkWin32SurfaceCreateInfoKHR", "VkAllocationCallbacks", "VkBaseInStructure",
            "VkBaseOutStructure", "VkSwapchainCreateInfoKHR", "VkPresentInfoKHR", "VkImageSwapchainCreateInfoKHR",
            "VkBindImageMemorySwapchainInfoKHR", "VkAcquireNextImageInfoKHR", "VkMemoryGetFdInfoKHR"}
# Walked by hand (walk.hpp): some of their pointers may only be looked at when other members say so.
BY_HAND = {"VkWriteDescriptorSet", "VkGraphicsPipelineCreateInfo", "VkDescriptorSetLayoutBinding", "VkFramebufferCreateInfo",
           "VkBufferCreateInfo", "VkImageCreateInfo", "VkCommandBufferBeginInfo", "VkPipelineViewportStateCreateInfo"}
# Calls that the two sides do not have in common, or that need more than carrying: guest.cpp and host.cpp have them.
OWN = set("""
vkCreateInstance vkDestroyInstance vkEnumeratePhysicalDevices vkGetInstanceProcAddr vkGetDeviceProcAddr vkEnumerateInstanceVersion
vkEnumerateInstanceExtensionProperties vkEnumerateInstanceLayerProperties vkEnumerateDeviceExtensionProperties
vkEnumerateDeviceLayerProperties vkCreateDevice vkDestroyDevice vkGetDeviceQueue vkGetDeviceQueue2 vkAllocateMemory vkFreeMemory
vkMapMemory vkUnmapMemory vkMapMemory2 vkUnmapMemory2 vkFlushMappedMemoryRanges vkInvalidateMappedMemoryRanges vkAllocateCommandBuffers
vkFreeCommandBuffers vkBeginCommandBuffer vkEndCommandBuffer vkDestroyCommandPool vkCreateDescriptorUpdateTemplate
vkDestroyDescriptorUpdateTemplate vkUpdateDescriptorSetWithTemplate vkCmdPushDescriptorSetWithTemplate vkCmdPushDescriptorSetWithTemplate2
vkWaitForFences vkWaitSemaphores vkEnumeratePhysicalDeviceGroups vkCreatePrivateDataSlot vkDestroyPrivateDataSlot vkSetPrivateData
vkGetPrivateData vkSetDebugUtilsObjectNameEXT vkSetDebugUtilsObjectTagEXT vkQueueBeginDebugUtilsLabelEXT vkQueueEndDebugUtilsLabelEXT
vkQueueInsertDebugUtilsLabelEXT vkCmdBeginDebugUtilsLabelEXT vkCmdEndDebugUtilsLabelEXT vkCmdInsertDebugUtilsLabelEXT
vkCreateDebugUtilsMessengerEXT vkDestroyDebugUtilsMessengerEXT vkSubmitDebugUtilsMessageEXT
vkCreateWin32SurfaceKHR vkGetPhysicalDeviceWin32PresentationSupportKHR vkDestroySurfaceKHR vkGetPhysicalDeviceSurfaceSupportKHR
vkGetPhysicalDeviceSurfaceCapabilitiesKHR vkGetPhysicalDeviceSurfaceFormatsKHR vkGetPhysicalDeviceSurfacePresentModesKHR
vkGetPhysicalDeviceSurfaceCapabilities2KHR vkGetPhysicalDeviceSurfaceFormats2KHR vkCreateSwapchainKHR vkDestroySwapchainKHR
vkGetSwapchainImagesKHR vkAcquireNextImageKHR vkAcquireNextImage2KHR vkQueuePresentKHR vkGetDeviceGroupPresentCapabilitiesKHR
vkGetDeviceGroupSurfacePresentModesKHR vkGetPhysicalDevicePresentRectanglesKHR vkReleaseSwapchainImagesEXT
vkGetPhysicalDeviceProperties vkGetPhysicalDeviceProperties2
""".split())
# Called by host.cpp only.
HOST_ONLY = {"vkGetMemoryFdKHR", "vkGetMemoryFdPropertiesKHR", "vkGetMemoryHostPointerPropertiesEXT"}

NOTICE = """// Written by driver/vulkan/generate.py from Khronos' vk.xml: do not change it by hand.
// Copyright 2015-2025 The Khronos Group Inc.
// SPDX-License-Identifier: Apache-2.0 OR MIT
"""


def api_ok(e):
    a = e.get("api")
    return a is None or "vulkan" in a.split(",")


class Member:
    def __init__(self, e):
        for c in list(e):
            if c.tag == "comment":
                e.remove(c)  # drops its tail as well, which is white space
        self.type = e.find("type").text
        self.name = e.find("name").text
        self.len = e.get("altlen") or e.get("len")
        self.value = e.get("values")
        text = "".join(e.itertext())
        text = " ".join(text.split())
        before = text[:text.index(self.name)] if self.name in text else text
        # The name can be part of the type's own text; what counts is the last place of it.
        at = re.search(r"\b" + re.escape(self.name) + r"\b\s*(\[|:|$)", text)
        before, after = text[:at.start()], text[at.start() + len(self.name):].strip()
        self.before = before.strip()
        self.dims = re.findall(r"\[([^\]]+)\]", after)
        self.bits = after[1:].strip() if after.startswith(":") else None
        self.depth = before.count("*")
        self.const = bool(re.match(r"\s*(struct )?const\b|\s*const\b", before))
        self.optional = e.get("optional", "")
        self.decl = (self.before + " " + self.name + "".join("[%s]" % d for d in self.dims) + (" : " + self.bits if self.bits else ""))


def main():
    root = ET.parse(sys.argv[1]).getroot()
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gen")
    types, order, alias = {}, [], {}
    for t in root.find("types"):
        if t.tag != "type" or not api_ok(t):
            continue
        name = t.get("name") or (t.find("name").text if t.find("name") is not None else None)
        if name is None and t.find("proto") is not None:
            name = t.find("proto/name").text
        if not name or name in types:
            continue
        types[name] = t
        order.append(name)
        if t.get("alias"):
            alias[name] = t.get("alias")
    commands, calias = {}, {}
    for c in root.find("commands"):
        if not api_ok(c):
            continue
        if c.get("alias"):
            calias[c.get("name")] = c.get("alias")
        else:
            commands[c.find("proto/name").text] = c

    want_t, want_c, constants, enumvals, by_ext = set(), [], {}, {}, {}

    values = {}
    for block in root.findall("feature") + list(root.find("extensions")):
        for x in block.iter("enum"):
            if x.get("extends") and api_ok(x) and (not x.get("alias") or x.get("name") not in values):
                values[x.get("name")] = (x, block.get("number") if block.tag == "extension" else 0)

    def value_of(x, extnum):
        if x.get("value"):
            return x.get("value")
        if x.get("bitpos"):
            return "1u << " + x.get("bitpos") if int(x.get("bitpos")) < 32 else "1ull << " + x.get("bitpos")
        num = int(x.get("extnumber") or extnum)
        return ("-" if x.get("dir") else "") + str(1000000000 + (num - 1) * 1000 + int(x.get("offset")))

    def require(block, extnum, who):
        for req in block.findall("require"):
            if not api_ok(req):
                continue
            dep = req.get("depends")
            if dep and who and not depends_ok(dep):
                continue
            for x in req:
                if not api_ok(x):
                    continue
                if x.tag == "type":
                    want_t.add(x.get("name"))
                elif x.tag == "command":
                    want_c.append(x.get("name"))
                    by_ext.setdefault(x.get("name"), who)
                elif x.tag == "enum" and x.get("extends"):
                    n = x.get("name")
                    while x.get("alias") and x.get("alias") in values:  # it goes by a newer name, which can be of a later version
                        x, extnum = values[x.get("alias")]
                        n = x.get("name")
                    if x.get("alias"):
                        continue
                    enumvals.setdefault(x.get("extends"), {}).setdefault(n, value_of(x, extnum))

    chosen = set(EXTENSIONS + INSTANCE + HOST)

    def depends_ok(dep):
        expr = re.sub(r"[A-Za-z_][A-Za-z0-9_:]*", lambda m: str(m.group() in chosen or m.group() in FEATURES), dep)
        return eval(expr.replace("+", " and ").replace(",", " or "))

    have = {f.get("name") for f in root.findall("feature")}
    for f in root.findall("feature"):
        if f.get("name") in FEATURES:
            require(f, 0, None)
    exts = {e.get("name"): e for e in root.find("extensions") if e.get("supported") and "vulkan" in e.get("supported").split(",")}
    for n in EXTENSIONS + INSTANCE + HOST:
        if n not in exts:
            sys.exit("no such extension: " + n)
        require(exts[n], int(exts[n].get("number")), n)

    def category(n):
        return types[n].get("category") if n in types else None

    def real(n):
        while n in alias:
            n = alias[n]
        return n

    members = {}

    def members_of(n):
        if n not in members:
            members[n] = [Member(m) for m in types[n].findall("member") if api_ok(m)]
        return members[n]

    # Everything that these name.
    need, stack = set(), []
    for n in want_t:
        stack.append(n)
    params = {}
    for c in list(want_c):
        r = calias.get(c, c)
        if r not in params:
            params[r] = [Member(p) for p in commands[r].findall("param") if api_ok(p)]
            stack.append(commands[r].find("proto/type").text)
            stack += [p.type for p in params[r]]
    while stack:
        n = stack.pop()
        if n in need or n not in types:
            continue
        need.add(n)
        t = types[n]
        if t.get("alias"):
            stack.append(t.get("alias"))
        if t.get("requires"):
            stack.append(t.get("requires"))
        if t.get("bitvalues"):
            stack.append(t.get("bitvalues"))
        if category(n) in ("struct", "union"):
            stack += [m.type for m in members_of(n)]
        elif category(n) == "funcpointer":
            stack += [x.text for x in t.iter("type")]

    enums = {}
    for e in root.findall("enums"):
        enums[e.get("name")] = e

    h = [NOTICE, "// Vulkan's types, as far as Windows programs get them here.", "#pragma once", "", "#include <stddef.h>", "#include <stdint.h>", "",
         "#ifdef _WIN32", "#define VKAPI_PTR __stdcall", "#else", "#define VKAPI_PTR", "#endif", "#define VKAPI_CALL VKAPI_PTR", ""]
    for x in enums["API Constants"]:
        if x.tag != "enum" or not x.get("value"):
            continue
        v = x.get("value").replace("~0U", "~0u").replace("~0ULL", "~0ull").replace("~1U", "~1u").replace("~2U", "~2u").strip("()")
        h.append("#define %s (%s)" % (x.get("name"), v))
    h += ["#define VK_NULL_HANDLE 0", ""]
    # Structures come after those that they contain, handles and enums first.
    dispatchable = set()
    done = set()
    hw = {"HINSTANCE": "void*", "HWND": "void*", "HANDLE": "void*", "LPCWSTR": "const wchar_t*", "DWORD": "unsigned long"}
    for n in order:
        cat = category(n)
        if n not in need:
            continue
        t = types[n]
        if cat == "basetype":
            under = {"VkFlags": "uint32_t", "VkFlags64": "uint64_t", "VkBool32": "uint32_t", "VkDeviceSize": "uint64_t",
                     "VkDeviceAddress": "uint64_t", "VkSampleMask": "uint32_t"}.get(n)
            if under:
                h.append("typedef %s %s;" % (under, n))
                done.add(n)
    for n in order:
        cat = category(n)
        if n not in need or cat not in ("bitmask", "enum", "handle") or t is None:
            continue
        t = types[n]
        if t.get("alias"):
            continue
        if cat == "bitmask":
            h.append("typedef %s %s;" % (t.find("type").text, n))
        elif cat == "handle":
            if t.find("type").text == "VK_DEFINE_HANDLE":
                dispatchable.add(n)
                h.append("typedef struct %s_T* %s;" % (n, n))
            else:
                h.append("typedef uint64_t %s;" % n)
        elif cat == "enum":
            e = enums.get(n)
            wide = e is not None and e.get("bitwidth") == "64"
            vals = []
            seen = set()
            if e is not None:
                for x in e.findall("enum"):
                    if not api_ok(x) or x.get("alias"):
                        continue
                    v = x.get("value") or (("1u << " if int(x.get("bitpos")) < 32 else "1ull << ") + x.get("bitpos"))
                    vals.append((x.get("name"), v))
                    seen.add(x.get("name"))
            for k, v in enumvals.get(n, {}).items():
                if k not in seen:
                    vals.append((k, v))
            if wide:
                h.append("typedef uint64_t %s;" % n)
                plain = [(k, v) for k, v in vals if not v.startswith("VK_")]
                h += ["constexpr uint64_t %s = %s;" % (k, v.replace("u << ", "ull << ").replace("ulll", "ull")) for k, v in plain]
            else:
                is_bits = e is not None and e.get("type") == "bitmask"
                plain = [(k, v) for k, v in vals if not v.startswith("VK_")]
                h.append("enum %s : %s {" % (n, "uint32_t" if is_bits else "int32_t"))
                h += ["    %s = %s," % (k, v) for k, v in plain]
                h.append("};")
    for n in order:
        if n in need and types[n].get("alias") and category(n) in ("bitmask", "enum", "handle"):
            h.append("typedef %s %s;" % (real(n), n))
    h += ["", "typedef void (VKAPI_PTR* PFN_vkVoidFunction)(void);"]
    funcs = [n for n in order if n in need and category(n) == "funcpointer" and n != "PFN_vkVoidFunction"]
    h += ["typedef void* %s;  // a callback: never called here" % n for n in funcs]
    emitted = set()

    def emit(n):
        n = real(n)
        if n in emitted or category(n) not in ("struct", "union"):
            return
        emitted.add(n)
        for m in members_of(n):
            if m.depth == 0 and category(real(m.type)) in ("struct", "union"):
                emit(m.type)
        h.append("%s %s {" % (category(n), n))
        for m in members_of(n):
            d = m.decl
            for k, v in hw.items():
                d = re.sub(r"\b%s\b" % k, v, d)
            if category(m.type) in ("struct", "union") and m.depth and "struct " not in d:
                d = re.sub(r"\b%s\b" % m.type, "struct " + real(m.type) if category(real(m.type)) == "struct" else "union " + real(m.type), d, count=1)
            h.append("    %s;" % d)
        h.append("};")

    structs = [n for n in order if n in need and category(n) in ("struct", "union") and not types[n].get("alias")]
    for n in structs:
        emit(n)
    for n in order:
        if n in need and types[n].get("alias") and category(n) in ("struct", "union"):
            h.append("typedef %s %s;" % (real(n), n))

    # ---- how each structure is carried ----
    stype = {}
    plain_memo = {}

    def plain(n):
        """Its bytes mean the same on both sides."""
        n = real(n)
        if n in plain_memo:
            return plain_memo[n]
        cat = category(n)
        if n == "size_t" or n in dispatchable or n in hw or cat == "funcpointer":
            r = False
        elif cat == "union":
            r = all(m.depth == 0 and plain(m.type) for m in members_of(n))
        elif n == "VkAttachmentDescription":
            r = False  # its layouts can be the one of a window's image
        elif cat == "struct":
            r = all(m.depth == 0 and plain(m.type) for m in members_of(n)) and n not in BY_HAND
        else:
            r = True
        plain_memo[n] = r
        return r

    bad = {}

    def expr(l, owner, names):
        l = re.sub(r"\b([a-z][A-Za-z0-9_]*)\b(?!\s*\()", lambda m: owner + m.group(1) if m.group(1) in names else m.group(1), l)
        return l

    def carry(m, owner, names, what):
        """The statement that carries a member or a parameter that is read."""
        v = owner + m.name
        t = real(m.type)
        if m.name == "pNext":
            return "c.chain(%s);" % v
        if m.depth == 0:
            if m.bits:
                bad[what] = "bits"
                return ""
            if m.dims:
                if plain(t):
                    return "c.raw(%s);" % v
                return "for (auto& x : %s) walk(c, x);" % v
            if t in dispatchable:
                return "c.handle(%s);" % v
            if t == "size_t":
                return "c.size(%s);" % v
            if t == "VkImageLayout":
                return "c.layout(%s);" % v
            if plain(t):
                return "c.raw(%s);" % v
            if category(t) == "struct":
                return "walk(c, %s);" % v
            bad[what] = m.decl
            return ""
        l = m.len
        if m.depth == 1:
            if t == "char" and l == "null-terminated":
                return "c.text(%s);" % v
            n = "1" if l is None else expr(l.replace("&gt;", ">"), owner, names)
            if t == "void":
                if l is None:
                    bad[what] = m.decl
                    return ""
                return "c.bytes(%s, %s);" % (v, n)
            if t in hw or category(t) == "funcpointer":
                bad[what] = m.decl
                return ""
            return "c.list(%s, %s);" % (v, n)
        if m.depth == 2 and t == "char" and l and l.endswith(",null-terminated"):
            return "c.texts(%s, %s);" % (v, expr(l.split(",")[0], owner, names))
        bad[what] = m.decl
        return ""

    w = [NOTICE, "// How each structure is carried: every coder in ../coder.hpp goes through its members in the same order.", "#pragma once", "",
         '#include "types.hpp"', ""]
    walked, chained = [], []
    for n in structs:
        if category(n) != "struct" or n in LEFT_OUT:
            continue
        for m in members_of(n):
            if m.name == "sType" and m.value:
                stype[n] = m.value
        if plain(n):
            continue
        walked.append(n)
    bodies = {}
    for n in walked:
        if n in BY_HAND:
            continue
        ms = members_of(n)
        names = {m.name for m in ms}
        lines = []
        for m in ms:
            if m.name == "sType":
                lines.append("    c.raw(v.sType);")
                continue
            lines.append("    " + carry(m, "v.", names, n))
        bodies[n] = lines
    # One that cannot be carried makes those with it by value or as an array so, too.
    changed = True
    while changed:
        changed = False
        for n in walked:
            if n in bad or n in BY_HAND:
                continue
            for m in members_of(n):
                t = real(m.type)
                if m.name != "pNext" and (t in bad or t in LEFT_OUT) and category(t) == "struct":
                    bad[n] = "has " + t
                    changed = True
                    break
    for n in walked:
        if n not in bad:
            w.append("template <class C> void walk(C& c, %s& v);" % n)
    w.append("")
    for n in walked:
        if n in bad or n in BY_HAND:
            continue
        w += ["template <class C>", "void walk(C& c, %s& v) {" % n] + bodies[n] + ["}"]
    w += ["", "// A structure in a chain of others, by its type. False: it is one that is not carried.", "template <class C>",
          "bool walk_any(C& c, VkStructureType type, void* p) {", "    switch (static_cast<int64_t>(type)) {"]
    known = []
    for n in walked:
        if n in stype and n not in bad and types[n].get("structextends"):
            w += ["    case %s: walk(c, *static_cast<%s*>(p)); return true;" % (stype[n], n)]
            known.append(n)
    w += ["    default: return false;", "    }", "}", "", "inline size_t size_of(VkStructureType type) {", "    switch (static_cast<int64_t>(type)) {"]
    w += ["    case %s: return sizeof(%s);" % (stype[n], n) for n in known]
    w += ["    default: return 0;", "    }", "}", ""]

    # ---- the calls ----
    calls, seen = [], set()
    for c in want_c:
        r = calias.get(c, c)
        if r not in seen:
            seen.add(r)
            calls.append(r)
    carried = [c for c in calls if c not in OWN and c not in HOST_ONLY]
    first = {c: params[c][0].type for c in calls if params[c]}
    e = [NOTICE, "// The number that each call goes under, its host function, and the names it has.", "#pragma once", "", '#include "types.hpp"', "",
         "namespace pntvk {", "enum class Call : uint32_t {", "    None,"]
    e += ["    %s," % c[2:] for c in calls]
    e += ["    Count,", "};", "}  // namespace pntvk", "", "// The host's functions.", "struct HostFunctions {"]

    def ret(c):
        return commands[c].find("proto/type").text

    def ptype(p):
        d = p.before
        for k, v in hw.items():
            d = re.sub(r"\b%s\b" % k, v, d)
        d = re.sub(r"\bstruct ", "", d)
        return d + ("*" if p.dims else "")

    for c in calls:
        e.append("    %s (VKAPI_PTR* %s)(%s) = nullptr;" % (ret(c), c[2:], ", ".join(ptype(p) + " " + p.name for p in params[c])))
    e += ["};", "", "// What the host's functions are, and those that Windows programs get: 0 of no object, 1 of an instance, 2 of a physical device, 3 of others.",
          "#define PNT_VK_HOST_CALLS(X) \\"]
    level = {"VkInstance": 1, "VkPhysicalDevice": 2}
    e += ["    X(%s, %d) \\" % (c[2:], level.get(first[c], 3 if first[c] in dispatchable else 0)) for c in calls]
    e += ["", "#define PNT_VK_CALLS(X) \\"]
    e += ["    X(%s, %d) \\" % (c[2:], level.get(first[c], 3 if first[c] in dispatchable else 0)) for c in calls if c not in HOST_ONLY]
    e += ["", "// The other names of calls, which they had before they came into Vulkan itself.", "#define PNT_VK_ALIASES(X) \\"]
    e += ["    X(%s, %s) \\" % (a[2:], calias[a][2:]) for a in dict.fromkeys(want_c) if a in calias]
    e.append("")
    e += ["inline const char* const kDeviceExtensions[] = {"] + ['    "%s",' % x for x in EXTENSIONS if x != "VK_KHR_swapchain"] + ["};"]
    e += ["inline const char* const kInstanceExtensions[] = {"] + ['    "%s",' % x for x in INSTANCE] + ["};"]
    

    g = [NOTICE, "// The Windows side of each call that is only carried. Included by guest.cpp.", ""]
    s = [NOTICE, "// The host's side of each call that is only carried. Included by host.cpp, in a switch over the calls.", ""]
    for c in carried:
        ps = params[c]
        names = {p.name for p in ps}
        rt = ret(c)
        record = c.startswith("vkCmd")
        sig = ", ".join(ptype(p) + " " + p.name for p in ps)
        gl = ["%s VKAPI_CALL pnt_%s(%s) {" % (rt, c, sig)]
        # An array that is written is as long as a number that it comes with: a parameter, a pointer to one, or a member of an earlier one.
        outs, ins = [], []
        counts = {p.len: p for p in ps if p.depth == 1 and not p.const and p.len and p.len in names}
        gl.append("    Record c(commandBuffer, Call::%s);" % c[2:] if record else "    Request c(Call::%s);" % c[2:])
        sl = ["case Call::%s: {" % c[2:]]
        reply = []
        for p in ps:
            if p.name == "pAllocator":
                continue
            t = real(p.type)
            if record and p is ps[0]:
                continue
            if p.depth == 0 and not p.dims:
                gl.append("    " + carry(p, "", names, c))
                sl.append("    %s %s{};" % (p.type, p.name))
                sl.append("    " + carry(p, "", names, c))
            elif p.dims:  # float blendConstants[4]
                k = p.dims[0]
                gl.append("    c.list(%s, %s);" % (p.name, k))
                sl.append("    const %s* %s = nullptr;" % (p.type, p.name))
                sl.append("    c.list(%s, %s);" % (p.name, k))
            elif p.const:
                gl.append("    " + carry(p, "", names, c))
                sl.append("    const %s%s %s = nullptr;" % (p.type, "*" * p.depth if p.depth == 1 else "* const*", p.name))
                sl.append("    " + carry(p, "", names, c))
            else:
                if p.depth != 1:
                    bad[c] = p.decl
                    continue
                n = p.len
                sl.append("    %s* %s = nullptr;" % (p.type, p.name))
                if p.name in counts:  # how many there may be, and how many there are
                    gl.append("    c.count(%s);" % p.name)
                    sl.append("    c.count(%s);" % p.name)
                    reply.append("count(%s)" % p.name)
                    continue
                if n is None:
                    k = "1"
                elif n in names and any(q.name == n and q.depth for q in ps):
                    k = "(%s ? *%s : 0)" % (n, n)
                else:
                    k = n.replace("&gt;", ">")
                if t == "void":
                    gl.append("    c.room(%s, %s);" % (p.name, k))
                    sl.append("    c.room(%s, %s);" % (p.name, k))
                    reply.append("bytes(%s, %s)" % (p.name, k))
                else:
                    if t in dispatchable:
                        bad[c] = p.decl
                    gl.append("    c.room(%s, %s);" % (p.name, k))
                    sl.append("    c.room(%s, %s);" % (p.name, k))
                    reply.append("list(%s, %s)" % (p.name, k))
        # The numbers come first in the answer, whatever their place.
        reply.sort(key=lambda x: not x.startswith("count"))
        args = ", ".join("cmd" if record and p is ps[0] else "nullptr" if p.name == "pAllocator" else p.name for p in ps)
        if record:
            gl += ["}"]
            sl += ["    if (!c.failed && vk.%s) vk.%s(%s);" % (c[2:], c[2:], args), "    break;", "}"]
        else:
            gl.append("    if (!c.go()) return%s;" % ("" if rt == "void" else " lost<%s>()" % rt))
            if rt != "void":
                gl += ["    %s r{};" % rt, "    c.back.raw(r);"]
            gl += ["    c.back.%s;" % x for x in reply]
            gl += ["    return r;"] if rt != "void" else []
            gl.append("}")
            sl.append("    if (c.failed || !vk.%s) return false;" % c[2:])
            if c.startswith("vkQueue") and c != "vkQueueWaitIdle":
                sl.append("    std::lock_guard turn(g_queue);")
            sl.append("    %svk.%s(%s);" % ("" if rt == "void" else "auto r = ", c[2:], args))
            if rt != "void":
                sl.append("    out.raw(said(r));")
            sl += ["    out.%s;" % x for x in reply]
            sl += ["    break;", "}"]
        for p in ps:
            t = real(p.type)
            if t in bad and category(t) == "struct":
                bad[c] = "has " + t
        if c in bad:
            sys.exit("%s cannot be carried: %s" % (c, bad[c]))
        g += gl
        s += sl
    os.makedirs(out, exist_ok=True)
    for name, lines in (("types.hpp", h), ("walk.hpp", w), ("calls.hpp", e), ("guest.inc", g), ("host.inc", s)):
        with open(os.path.join(out, name), "w") as f:
            f.write("\n".join(l for l in lines if l is not None) + "\n")
    print("%d structures, %d calls of which %d are only carried" % (len(walked), len(calls), len(carried)))
    for n, why in bad.items():
        print("not carried: %s (%s)" % (n, why))


main()
