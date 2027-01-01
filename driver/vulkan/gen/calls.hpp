// Written by driver/vulkan/generate.py from Khronos' vk.xml: do not change it by hand.
// Copyright 2015-2025 The Khronos Group Inc.
// SPDX-License-Identifier: Apache-2.0 OR MIT

// The number that each call goes under, its host function, and the names it has.
#pragma once

#include "types.hpp"

namespace pntvk {
enum class Call : uint32_t {
    None,
    CreateInstance,
    DestroyInstance,
    EnumeratePhysicalDevices,
    GetPhysicalDeviceFeatures,
    GetPhysicalDeviceFormatProperties,
    GetPhysicalDeviceImageFormatProperties,
    GetPhysicalDeviceProperties,
    GetPhysicalDeviceQueueFamilyProperties,
    GetPhysicalDeviceMemoryProperties,
    GetInstanceProcAddr,
    GetDeviceProcAddr,
    CreateDevice,
    DestroyDevice,
    EnumerateInstanceExtensionProperties,
    EnumerateDeviceExtensionProperties,
    EnumerateInstanceLayerProperties,
    EnumerateDeviceLayerProperties,
    GetDeviceQueue,
    QueueSubmit,
    QueueWaitIdle,
    DeviceWaitIdle,
    AllocateMemory,
    FreeMemory,
    MapMemory,
    UnmapMemory,
    FlushMappedMemoryRanges,
    InvalidateMappedMemoryRanges,
    GetDeviceMemoryCommitment,
    BindBufferMemory,
    BindImageMemory,
    GetBufferMemoryRequirements,
    GetImageMemoryRequirements,
    GetImageSparseMemoryRequirements,
    GetPhysicalDeviceSparseImageFormatProperties,
    QueueBindSparse,
    CreateFence,
    DestroyFence,
    ResetFences,
    GetFenceStatus,
    WaitForFences,
    CreateSemaphore,
    DestroySemaphore,
    CreateEvent,
    DestroyEvent,
    GetEventStatus,
    SetEvent,
    ResetEvent,
    CreateQueryPool,
    DestroyQueryPool,
    GetQueryPoolResults,
    CreateBuffer,
    DestroyBuffer,
    CreateBufferView,
    DestroyBufferView,
    CreateImage,
    DestroyImage,
    GetImageSubresourceLayout,
    CreateImageView,
    DestroyImageView,
    CreateShaderModule,
    DestroyShaderModule,
    CreatePipelineCache,
    DestroyPipelineCache,
    GetPipelineCacheData,
    MergePipelineCaches,
    CreateGraphicsPipelines,
    CreateComputePipelines,
    DestroyPipeline,
    CreatePipelineLayout,
    DestroyPipelineLayout,
    CreateSampler,
    DestroySampler,
    CreateDescriptorSetLayout,
    DestroyDescriptorSetLayout,
    CreateDescriptorPool,
    DestroyDescriptorPool,
    ResetDescriptorPool,
    AllocateDescriptorSets,
    FreeDescriptorSets,
    UpdateDescriptorSets,
    CreateFramebuffer,
    DestroyFramebuffer,
    CreateRenderPass,
    DestroyRenderPass,
    GetRenderAreaGranularity,
    CreateCommandPool,
    DestroyCommandPool,
    ResetCommandPool,
    AllocateCommandBuffers,
    FreeCommandBuffers,
    BeginCommandBuffer,
    EndCommandBuffer,
    ResetCommandBuffer,
    CmdBindPipeline,
    CmdSetViewport,
    CmdSetScissor,
    CmdSetLineWidth,
    CmdSetDepthBias,
    CmdSetBlendConstants,
    CmdSetDepthBounds,
    CmdSetStencilCompareMask,
    CmdSetStencilWriteMask,
    CmdSetStencilReference,
    CmdBindDescriptorSets,
    CmdBindIndexBuffer,
    CmdBindVertexBuffers,
    CmdDraw,
    CmdDrawIndexed,
    CmdDrawIndirect,
    CmdDrawIndexedIndirect,
    CmdDispatch,
    CmdDispatchIndirect,
    CmdCopyBuffer,
    CmdCopyImage,
    CmdBlitImage,
    CmdCopyBufferToImage,
    CmdCopyImageToBuffer,
    CmdUpdateBuffer,
    CmdFillBuffer,
    CmdClearColorImage,
    CmdClearDepthStencilImage,
    CmdClearAttachments,
    CmdResolveImage,
    CmdSetEvent,
    CmdResetEvent,
    CmdWaitEvents,
    CmdPipelineBarrier,
    CmdBeginQuery,
    CmdEndQuery,
    CmdResetQueryPool,
    CmdWriteTimestamp,
    CmdCopyQueryPoolResults,
    CmdPushConstants,
    CmdBeginRenderPass,
    CmdNextSubpass,
    CmdEndRenderPass,
    CmdExecuteCommands,
    EnumerateInstanceVersion,
    BindBufferMemory2,
    BindImageMemory2,
    GetDeviceGroupPeerMemoryFeatures,
    CmdSetDeviceMask,
    CmdDispatchBase,
    EnumeratePhysicalDeviceGroups,
    GetImageMemoryRequirements2,
    GetBufferMemoryRequirements2,
    GetImageSparseMemoryRequirements2,
    GetPhysicalDeviceFeatures2,
    GetPhysicalDeviceProperties2,
    GetPhysicalDeviceFormatProperties2,
    GetPhysicalDeviceImageFormatProperties2,
    GetPhysicalDeviceQueueFamilyProperties2,
    GetPhysicalDeviceMemoryProperties2,
    GetPhysicalDeviceSparseImageFormatProperties2,
    TrimCommandPool,
    GetDeviceQueue2,
    CreateSamplerYcbcrConversion,
    DestroySamplerYcbcrConversion,
    CreateDescriptorUpdateTemplate,
    DestroyDescriptorUpdateTemplate,
    UpdateDescriptorSetWithTemplate,
    GetPhysicalDeviceExternalBufferProperties,
    GetPhysicalDeviceExternalFenceProperties,
    GetPhysicalDeviceExternalSemaphoreProperties,
    GetDescriptorSetLayoutSupport,
    CmdDrawIndirectCount,
    CmdDrawIndexedIndirectCount,
    CreateRenderPass2,
    CmdBeginRenderPass2,
    CmdNextSubpass2,
    CmdEndRenderPass2,
    ResetQueryPool,
    GetSemaphoreCounterValue,
    WaitSemaphores,
    SignalSemaphore,
    GetBufferDeviceAddress,
    GetBufferOpaqueCaptureAddress,
    GetDeviceMemoryOpaqueCaptureAddress,
    GetPhysicalDeviceToolProperties,
    CreatePrivateDataSlot,
    DestroyPrivateDataSlot,
    SetPrivateData,
    GetPrivateData,
    CmdSetEvent2,
    CmdResetEvent2,
    CmdWaitEvents2,
    CmdPipelineBarrier2,
    CmdWriteTimestamp2,
    QueueSubmit2,
    CmdCopyBuffer2,
    CmdCopyImage2,
    CmdCopyBufferToImage2,
    CmdCopyImageToBuffer2,
    CmdBlitImage2,
    CmdResolveImage2,
    CmdBeginRendering,
    CmdEndRendering,
    CmdSetCullMode,
    CmdSetFrontFace,
    CmdSetPrimitiveTopology,
    CmdSetViewportWithCount,
    CmdSetScissorWithCount,
    CmdBindVertexBuffers2,
    CmdSetDepthTestEnable,
    CmdSetDepthWriteEnable,
    CmdSetDepthCompareOp,
    CmdSetDepthBoundsTestEnable,
    CmdSetStencilTestEnable,
    CmdSetStencilOp,
    CmdSetRasterizerDiscardEnable,
    CmdSetDepthBiasEnable,
    CmdSetPrimitiveRestartEnable,
    GetDeviceBufferMemoryRequirements,
    GetDeviceImageMemoryRequirements,
    GetDeviceImageSparseMemoryRequirements,
    CmdPushDescriptorSetWithTemplate,
    GetDeviceGroupPresentCapabilitiesKHR,
    GetDeviceGroupSurfacePresentModesKHR,
    GetPhysicalDevicePresentRectanglesKHR,
    AcquireNextImage2KHR,
    CmdSetRenderingAttachmentLocations,
    CmdSetRenderingInputAttachmentIndices,
    GetPhysicalDeviceFragmentShadingRatesKHR,
    CmdSetFragmentShadingRateKHR,
    CmdSetLineStipple,
    CmdBindIndexBuffer2,
    GetRenderingAreaGranularity,
    GetDeviceImageSubresourceLayout,
    GetImageSubresourceLayout2,
    CmdBindDescriptorSets2,
    CmdPushConstants2,
    CmdPushDescriptorSet2,
    CmdPushDescriptorSetWithTemplate2,
    CmdPushDescriptorSet,
    CreateSwapchainKHR,
    DestroySwapchainKHR,
    GetSwapchainImagesKHR,
    AcquireNextImageKHR,
    QueuePresentKHR,
    CmdSetAttachmentFeedbackLoopEnableEXT,
    CmdSetColorWriteEnableEXT,
    CmdBeginConditionalRenderingEXT,
    CmdEndConditionalRenderingEXT,
    CmdSetDepthBias2EXT,
    CmdSetPatchControlPointsEXT,
    CmdSetLogicOpEXT,
    CmdSetDepthClampEnableEXT,
    CmdSetPolygonModeEXT,
    CmdSetRasterizationSamplesEXT,
    CmdSetSampleMaskEXT,
    CmdSetAlphaToCoverageEnableEXT,
    CmdSetAlphaToOneEnableEXT,
    CmdSetLogicOpEnableEXT,
    CmdSetColorBlendEnableEXT,
    CmdSetColorBlendEquationEXT,
    CmdSetColorWriteMaskEXT,
    CmdSetTessellationDomainOriginEXT,
    CmdSetRasterizationStreamEXT,
    CmdSetConservativeRasterizationModeEXT,
    CmdSetExtraPrimitiveOverestimationSizeEXT,
    CmdSetDepthClipEnableEXT,
    CmdSetSampleLocationsEnableEXT,
    CmdSetProvokingVertexModeEXT,
    CmdSetLineRasterizationModeEXT,
    CmdSetLineStippleEnableEXT,
    CmdSetDepthClipNegativeOneToOneEXT,
    CmdDrawMultiEXT,
    CmdDrawMultiIndexedEXT,
    SetDeviceMemoryPriorityEXT,
    CmdSetSampleLocationsEXT,
    GetPhysicalDeviceMultisamplePropertiesEXT,
    CmdBindTransformFeedbackBuffersEXT,
    CmdBeginTransformFeedbackEXT,
    CmdEndTransformFeedbackEXT,
    CmdBeginQueryIndexedEXT,
    CmdEndQueryIndexedEXT,
    CmdDrawIndirectByteCountEXT,
    CmdSetVertexInputEXT,
    GetPhysicalDeviceSurfaceCapabilities2KHR,
    GetPhysicalDeviceSurfaceFormats2KHR,
    DestroySurfaceKHR,
    GetPhysicalDeviceSurfaceSupportKHR,
    GetPhysicalDeviceSurfaceCapabilitiesKHR,
    GetPhysicalDeviceSurfaceFormatsKHR,
    GetPhysicalDeviceSurfacePresentModesKHR,
    CreateWin32SurfaceKHR,
    GetPhysicalDeviceWin32PresentationSupportKHR,
    SetDebugUtilsObjectNameEXT,
    SetDebugUtilsObjectTagEXT,
    QueueBeginDebugUtilsLabelEXT,
    QueueEndDebugUtilsLabelEXT,
    QueueInsertDebugUtilsLabelEXT,
    CmdBeginDebugUtilsLabelEXT,
    CmdEndDebugUtilsLabelEXT,
    CmdInsertDebugUtilsLabelEXT,
    CreateDebugUtilsMessengerEXT,
    DestroyDebugUtilsMessengerEXT,
    SubmitDebugUtilsMessageEXT,
    GetMemoryFdKHR,
    GetMemoryFdPropertiesKHR,
    GetMemoryHostPointerPropertiesEXT,
    Count,
};
}  // namespace pntvk

// The host's functions.
struct HostFunctions {
    VkResult (VKAPI_PTR* CreateInstance)(const VkInstanceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkInstance* pInstance) = nullptr;
    void (VKAPI_PTR* DestroyInstance)(VkInstance instance, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* EnumeratePhysicalDevices)(VkInstance instance, uint32_t* pPhysicalDeviceCount, VkPhysicalDevice* pPhysicalDevices) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceFeatures)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures* pFeatures) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceFormatProperties)(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceImageFormatProperties)(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* pImageFormatProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceProperties)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties* pProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceQueueFamilyProperties)(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceMemoryProperties)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties) = nullptr;
    PFN_vkVoidFunction (VKAPI_PTR* GetInstanceProcAddr)(VkInstance instance, const char* pName) = nullptr;
    PFN_vkVoidFunction (VKAPI_PTR* GetDeviceProcAddr)(VkDevice device, const char* pName) = nullptr;
    VkResult (VKAPI_PTR* CreateDevice)(VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDevice* pDevice) = nullptr;
    void (VKAPI_PTR* DestroyDevice)(VkDevice device, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* EnumerateInstanceExtensionProperties)(const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties) = nullptr;
    VkResult (VKAPI_PTR* EnumerateDeviceExtensionProperties)(VkPhysicalDevice physicalDevice, const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties) = nullptr;
    VkResult (VKAPI_PTR* EnumerateInstanceLayerProperties)(uint32_t* pPropertyCount, VkLayerProperties* pProperties) = nullptr;
    VkResult (VKAPI_PTR* EnumerateDeviceLayerProperties)(VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkLayerProperties* pProperties) = nullptr;
    void (VKAPI_PTR* GetDeviceQueue)(VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue* pQueue) = nullptr;
    VkResult (VKAPI_PTR* QueueSubmit)(VkQueue queue, uint32_t submitCount, const VkSubmitInfo* pSubmits, VkFence fence) = nullptr;
    VkResult (VKAPI_PTR* QueueWaitIdle)(VkQueue queue) = nullptr;
    VkResult (VKAPI_PTR* DeviceWaitIdle)(VkDevice device) = nullptr;
    VkResult (VKAPI_PTR* AllocateMemory)(VkDevice device, const VkMemoryAllocateInfo* pAllocateInfo, const VkAllocationCallbacks* pAllocator, VkDeviceMemory* pMemory) = nullptr;
    void (VKAPI_PTR* FreeMemory)(VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* MapMemory)(VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void** ppData) = nullptr;
    void (VKAPI_PTR* UnmapMemory)(VkDevice device, VkDeviceMemory memory) = nullptr;
    VkResult (VKAPI_PTR* FlushMappedMemoryRanges)(VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges) = nullptr;
    VkResult (VKAPI_PTR* InvalidateMappedMemoryRanges)(VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges) = nullptr;
    void (VKAPI_PTR* GetDeviceMemoryCommitment)(VkDevice device, VkDeviceMemory memory, VkDeviceSize* pCommittedMemoryInBytes) = nullptr;
    VkResult (VKAPI_PTR* BindBufferMemory)(VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset) = nullptr;
    VkResult (VKAPI_PTR* BindImageMemory)(VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset) = nullptr;
    void (VKAPI_PTR* GetBufferMemoryRequirements)(VkDevice device, VkBuffer buffer, VkMemoryRequirements* pMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetImageMemoryRequirements)(VkDevice device, VkImage image, VkMemoryRequirements* pMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetImageSparseMemoryRequirements)(VkDevice device, VkImage image, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements* pSparseMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceSparseImageFormatProperties)(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples, VkImageUsageFlags usage, VkImageTiling tiling, uint32_t* pPropertyCount, VkSparseImageFormatProperties* pProperties) = nullptr;
    VkResult (VKAPI_PTR* QueueBindSparse)(VkQueue queue, uint32_t bindInfoCount, const VkBindSparseInfo* pBindInfo, VkFence fence) = nullptr;
    VkResult (VKAPI_PTR* CreateFence)(VkDevice device, const VkFenceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence) = nullptr;
    void (VKAPI_PTR* DestroyFence)(VkDevice device, VkFence fence, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* ResetFences)(VkDevice device, uint32_t fenceCount, const VkFence* pFences) = nullptr;
    VkResult (VKAPI_PTR* GetFenceStatus)(VkDevice device, VkFence fence) = nullptr;
    VkResult (VKAPI_PTR* WaitForFences)(VkDevice device, uint32_t fenceCount, const VkFence* pFences, VkBool32 waitAll, uint64_t timeout) = nullptr;
    VkResult (VKAPI_PTR* CreateSemaphore)(VkDevice device, const VkSemaphoreCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSemaphore* pSemaphore) = nullptr;
    void (VKAPI_PTR* DestroySemaphore)(VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateEvent)(VkDevice device, const VkEventCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkEvent* pEvent) = nullptr;
    void (VKAPI_PTR* DestroyEvent)(VkDevice device, VkEvent event, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* GetEventStatus)(VkDevice device, VkEvent event) = nullptr;
    VkResult (VKAPI_PTR* SetEvent)(VkDevice device, VkEvent event) = nullptr;
    VkResult (VKAPI_PTR* ResetEvent)(VkDevice device, VkEvent event) = nullptr;
    VkResult (VKAPI_PTR* CreateQueryPool)(VkDevice device, const VkQueryPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkQueryPool* pQueryPool) = nullptr;
    void (VKAPI_PTR* DestroyQueryPool)(VkDevice device, VkQueryPool queryPool, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* GetQueryPoolResults)(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, size_t dataSize, void* pData, VkDeviceSize stride, VkQueryResultFlags flags) = nullptr;
    VkResult (VKAPI_PTR* CreateBuffer)(VkDevice device, const VkBufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBuffer* pBuffer) = nullptr;
    void (VKAPI_PTR* DestroyBuffer)(VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateBufferView)(VkDevice device, const VkBufferViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBufferView* pView) = nullptr;
    void (VKAPI_PTR* DestroyBufferView)(VkDevice device, VkBufferView bufferView, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateImage)(VkDevice device, const VkImageCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImage* pImage) = nullptr;
    void (VKAPI_PTR* DestroyImage)(VkDevice device, VkImage image, const VkAllocationCallbacks* pAllocator) = nullptr;
    void (VKAPI_PTR* GetImageSubresourceLayout)(VkDevice device, VkImage image, const VkImageSubresource* pSubresource, VkSubresourceLayout* pLayout) = nullptr;
    VkResult (VKAPI_PTR* CreateImageView)(VkDevice device, const VkImageViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImageView* pView) = nullptr;
    void (VKAPI_PTR* DestroyImageView)(VkDevice device, VkImageView imageView, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateShaderModule)(VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderModule* pShaderModule) = nullptr;
    void (VKAPI_PTR* DestroyShaderModule)(VkDevice device, VkShaderModule shaderModule, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreatePipelineCache)(VkDevice device, const VkPipelineCacheCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineCache* pPipelineCache) = nullptr;
    void (VKAPI_PTR* DestroyPipelineCache)(VkDevice device, VkPipelineCache pipelineCache, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* GetPipelineCacheData)(VkDevice device, VkPipelineCache pipelineCache, size_t* pDataSize, void* pData) = nullptr;
    VkResult (VKAPI_PTR* MergePipelineCaches)(VkDevice device, VkPipelineCache dstCache, uint32_t srcCacheCount, const VkPipelineCache* pSrcCaches) = nullptr;
    VkResult (VKAPI_PTR* CreateGraphicsPipelines)(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkGraphicsPipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines) = nullptr;
    VkResult (VKAPI_PTR* CreateComputePipelines)(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkComputePipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines) = nullptr;
    void (VKAPI_PTR* DestroyPipeline)(VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreatePipelineLayout)(VkDevice device, const VkPipelineLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineLayout* pPipelineLayout) = nullptr;
    void (VKAPI_PTR* DestroyPipelineLayout)(VkDevice device, VkPipelineLayout pipelineLayout, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateSampler)(VkDevice device, const VkSamplerCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSampler* pSampler) = nullptr;
    void (VKAPI_PTR* DestroySampler)(VkDevice device, VkSampler sampler, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateDescriptorSetLayout)(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorSetLayout* pSetLayout) = nullptr;
    void (VKAPI_PTR* DestroyDescriptorSetLayout)(VkDevice device, VkDescriptorSetLayout descriptorSetLayout, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateDescriptorPool)(VkDevice device, const VkDescriptorPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorPool* pDescriptorPool) = nullptr;
    void (VKAPI_PTR* DestroyDescriptorPool)(VkDevice device, VkDescriptorPool descriptorPool, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* ResetDescriptorPool)(VkDevice device, VkDescriptorPool descriptorPool, VkDescriptorPoolResetFlags flags) = nullptr;
    VkResult (VKAPI_PTR* AllocateDescriptorSets)(VkDevice device, const VkDescriptorSetAllocateInfo* pAllocateInfo, VkDescriptorSet* pDescriptorSets) = nullptr;
    VkResult (VKAPI_PTR* FreeDescriptorSets)(VkDevice device, VkDescriptorPool descriptorPool, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets) = nullptr;
    void (VKAPI_PTR* UpdateDescriptorSets)(VkDevice device, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites, uint32_t descriptorCopyCount, const VkCopyDescriptorSet* pDescriptorCopies) = nullptr;
    VkResult (VKAPI_PTR* CreateFramebuffer)(VkDevice device, const VkFramebufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFramebuffer* pFramebuffer) = nullptr;
    void (VKAPI_PTR* DestroyFramebuffer)(VkDevice device, VkFramebuffer framebuffer, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateRenderPass)(VkDevice device, const VkRenderPassCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass) = nullptr;
    void (VKAPI_PTR* DestroyRenderPass)(VkDevice device, VkRenderPass renderPass, const VkAllocationCallbacks* pAllocator) = nullptr;
    void (VKAPI_PTR* GetRenderAreaGranularity)(VkDevice device, VkRenderPass renderPass, VkExtent2D* pGranularity) = nullptr;
    VkResult (VKAPI_PTR* CreateCommandPool)(VkDevice device, const VkCommandPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCommandPool* pCommandPool) = nullptr;
    void (VKAPI_PTR* DestroyCommandPool)(VkDevice device, VkCommandPool commandPool, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* ResetCommandPool)(VkDevice device, VkCommandPool commandPool, VkCommandPoolResetFlags flags) = nullptr;
    VkResult (VKAPI_PTR* AllocateCommandBuffers)(VkDevice device, const VkCommandBufferAllocateInfo* pAllocateInfo, VkCommandBuffer* pCommandBuffers) = nullptr;
    void (VKAPI_PTR* FreeCommandBuffers)(VkDevice device, VkCommandPool commandPool, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers) = nullptr;
    VkResult (VKAPI_PTR* BeginCommandBuffer)(VkCommandBuffer commandBuffer, const VkCommandBufferBeginInfo* pBeginInfo) = nullptr;
    VkResult (VKAPI_PTR* EndCommandBuffer)(VkCommandBuffer commandBuffer) = nullptr;
    VkResult (VKAPI_PTR* ResetCommandBuffer)(VkCommandBuffer commandBuffer, VkCommandBufferResetFlags flags) = nullptr;
    void (VKAPI_PTR* CmdBindPipeline)(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline) = nullptr;
    void (VKAPI_PTR* CmdSetViewport)(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewport* pViewports) = nullptr;
    void (VKAPI_PTR* CmdSetScissor)(VkCommandBuffer commandBuffer, uint32_t firstScissor, uint32_t scissorCount, const VkRect2D* pScissors) = nullptr;
    void (VKAPI_PTR* CmdSetLineWidth)(VkCommandBuffer commandBuffer, float lineWidth) = nullptr;
    void (VKAPI_PTR* CmdSetDepthBias)(VkCommandBuffer commandBuffer, float depthBiasConstantFactor, float depthBiasClamp, float depthBiasSlopeFactor) = nullptr;
    void (VKAPI_PTR* CmdSetBlendConstants)(VkCommandBuffer commandBuffer, const float* blendConstants) = nullptr;
    void (VKAPI_PTR* CmdSetDepthBounds)(VkCommandBuffer commandBuffer, float minDepthBounds, float maxDepthBounds) = nullptr;
    void (VKAPI_PTR* CmdSetStencilCompareMask)(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t compareMask) = nullptr;
    void (VKAPI_PTR* CmdSetStencilWriteMask)(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t writeMask) = nullptr;
    void (VKAPI_PTR* CmdSetStencilReference)(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t reference) = nullptr;
    void (VKAPI_PTR* CmdBindDescriptorSets)(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets, uint32_t dynamicOffsetCount, const uint32_t* pDynamicOffsets) = nullptr;
    void (VKAPI_PTR* CmdBindIndexBuffer)(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkIndexType indexType) = nullptr;
    void (VKAPI_PTR* CmdBindVertexBuffers)(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets) = nullptr;
    void (VKAPI_PTR* CmdDraw)(VkCommandBuffer commandBuffer, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) = nullptr;
    void (VKAPI_PTR* CmdDrawIndexed)(VkCommandBuffer commandBuffer, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance) = nullptr;
    void (VKAPI_PTR* CmdDrawIndirect)(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride) = nullptr;
    void (VKAPI_PTR* CmdDrawIndexedIndirect)(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride) = nullptr;
    void (VKAPI_PTR* CmdDispatch)(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ) = nullptr;
    void (VKAPI_PTR* CmdDispatchIndirect)(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset) = nullptr;
    void (VKAPI_PTR* CmdCopyBuffer)(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferCopy* pRegions) = nullptr;
    void (VKAPI_PTR* CmdCopyImage)(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageCopy* pRegions) = nullptr;
    void (VKAPI_PTR* CmdBlitImage)(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageBlit* pRegions, VkFilter filter) = nullptr;
    void (VKAPI_PTR* CmdCopyBufferToImage)(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkBufferImageCopy* pRegions) = nullptr;
    void (VKAPI_PTR* CmdCopyImageToBuffer)(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferImageCopy* pRegions) = nullptr;
    void (VKAPI_PTR* CmdUpdateBuffer)(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize dataSize, const void* pData) = nullptr;
    void (VKAPI_PTR* CmdFillBuffer)(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize size, uint32_t data) = nullptr;
    void (VKAPI_PTR* CmdClearColorImage)(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearColorValue* pColor, uint32_t rangeCount, const VkImageSubresourceRange* pRanges) = nullptr;
    void (VKAPI_PTR* CmdClearDepthStencilImage)(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearDepthStencilValue* pDepthStencil, uint32_t rangeCount, const VkImageSubresourceRange* pRanges) = nullptr;
    void (VKAPI_PTR* CmdClearAttachments)(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkClearAttachment* pAttachments, uint32_t rectCount, const VkClearRect* pRects) = nullptr;
    void (VKAPI_PTR* CmdResolveImage)(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageResolve* pRegions) = nullptr;
    void (VKAPI_PTR* CmdSetEvent)(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask) = nullptr;
    void (VKAPI_PTR* CmdResetEvent)(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask) = nullptr;
    void (VKAPI_PTR* CmdWaitEvents)(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers) = nullptr;
    void (VKAPI_PTR* CmdPipelineBarrier)(VkCommandBuffer commandBuffer, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, VkDependencyFlags dependencyFlags, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers) = nullptr;
    void (VKAPI_PTR* CmdBeginQuery)(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags) = nullptr;
    void (VKAPI_PTR* CmdEndQuery)(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query) = nullptr;
    void (VKAPI_PTR* CmdResetQueryPool)(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount) = nullptr;
    void (VKAPI_PTR* CmdWriteTimestamp)(VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkQueryPool queryPool, uint32_t query) = nullptr;
    void (VKAPI_PTR* CmdCopyQueryPoolResults)(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize stride, VkQueryResultFlags flags) = nullptr;
    void (VKAPI_PTR* CmdPushConstants)(VkCommandBuffer commandBuffer, VkPipelineLayout layout, VkShaderStageFlags stageFlags, uint32_t offset, uint32_t size, const void* pValues) = nullptr;
    void (VKAPI_PTR* CmdBeginRenderPass)(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, VkSubpassContents contents) = nullptr;
    void (VKAPI_PTR* CmdNextSubpass)(VkCommandBuffer commandBuffer, VkSubpassContents contents) = nullptr;
    void (VKAPI_PTR* CmdEndRenderPass)(VkCommandBuffer commandBuffer) = nullptr;
    void (VKAPI_PTR* CmdExecuteCommands)(VkCommandBuffer commandBuffer, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers) = nullptr;
    VkResult (VKAPI_PTR* EnumerateInstanceVersion)(uint32_t* pApiVersion) = nullptr;
    VkResult (VKAPI_PTR* BindBufferMemory2)(VkDevice device, uint32_t bindInfoCount, const VkBindBufferMemoryInfo* pBindInfos) = nullptr;
    VkResult (VKAPI_PTR* BindImageMemory2)(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos) = nullptr;
    void (VKAPI_PTR* GetDeviceGroupPeerMemoryFeatures)(VkDevice device, uint32_t heapIndex, uint32_t localDeviceIndex, uint32_t remoteDeviceIndex, VkPeerMemoryFeatureFlags* pPeerMemoryFeatures) = nullptr;
    void (VKAPI_PTR* CmdSetDeviceMask)(VkCommandBuffer commandBuffer, uint32_t deviceMask) = nullptr;
    void (VKAPI_PTR* CmdDispatchBase)(VkCommandBuffer commandBuffer, uint32_t baseGroupX, uint32_t baseGroupY, uint32_t baseGroupZ, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ) = nullptr;
    VkResult (VKAPI_PTR* EnumeratePhysicalDeviceGroups)(VkInstance instance, uint32_t* pPhysicalDeviceGroupCount, VkPhysicalDeviceGroupProperties* pPhysicalDeviceGroupProperties) = nullptr;
    void (VKAPI_PTR* GetImageMemoryRequirements2)(VkDevice device, const VkImageMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetBufferMemoryRequirements2)(VkDevice device, const VkBufferMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetImageSparseMemoryRequirements2)(VkDevice device, const VkImageSparseMemoryRequirementsInfo2* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceFeatures2)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceProperties2)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties2* pProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceFormatProperties2)(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties2* pFormatProperties) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceImageFormatProperties2)(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceImageFormatInfo2* pImageFormatInfo, VkImageFormatProperties2* pImageFormatProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceQueueFamilyProperties2)(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties2* pQueueFamilyProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceMemoryProperties2)(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties2* pMemoryProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceSparseImageFormatProperties2)(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSparseImageFormatInfo2* pFormatInfo, uint32_t* pPropertyCount, VkSparseImageFormatProperties2* pProperties) = nullptr;
    void (VKAPI_PTR* TrimCommandPool)(VkDevice device, VkCommandPool commandPool, VkCommandPoolTrimFlags flags) = nullptr;
    void (VKAPI_PTR* GetDeviceQueue2)(VkDevice device, const VkDeviceQueueInfo2* pQueueInfo, VkQueue* pQueue) = nullptr;
    VkResult (VKAPI_PTR* CreateSamplerYcbcrConversion)(VkDevice device, const VkSamplerYcbcrConversionCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSamplerYcbcrConversion* pYcbcrConversion) = nullptr;
    void (VKAPI_PTR* DestroySamplerYcbcrConversion)(VkDevice device, VkSamplerYcbcrConversion ycbcrConversion, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* CreateDescriptorUpdateTemplate)(VkDevice device, const VkDescriptorUpdateTemplateCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorUpdateTemplate* pDescriptorUpdateTemplate) = nullptr;
    void (VKAPI_PTR* DestroyDescriptorUpdateTemplate)(VkDevice device, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const VkAllocationCallbacks* pAllocator) = nullptr;
    void (VKAPI_PTR* UpdateDescriptorSetWithTemplate)(VkDevice device, VkDescriptorSet descriptorSet, VkDescriptorUpdateTemplate descriptorUpdateTemplate, const void* pData) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceExternalBufferProperties)(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalBufferInfo* pExternalBufferInfo, VkExternalBufferProperties* pExternalBufferProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceExternalFenceProperties)(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalFenceInfo* pExternalFenceInfo, VkExternalFenceProperties* pExternalFenceProperties) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceExternalSemaphoreProperties)(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalSemaphoreInfo* pExternalSemaphoreInfo, VkExternalSemaphoreProperties* pExternalSemaphoreProperties) = nullptr;
    void (VKAPI_PTR* GetDescriptorSetLayoutSupport)(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, VkDescriptorSetLayoutSupport* pSupport) = nullptr;
    void (VKAPI_PTR* CmdDrawIndirectCount)(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride) = nullptr;
    void (VKAPI_PTR* CmdDrawIndexedIndirectCount)(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride) = nullptr;
    VkResult (VKAPI_PTR* CreateRenderPass2)(VkDevice device, const VkRenderPassCreateInfo2* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass) = nullptr;
    void (VKAPI_PTR* CmdBeginRenderPass2)(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, const VkSubpassBeginInfo* pSubpassBeginInfo) = nullptr;
    void (VKAPI_PTR* CmdNextSubpass2)(VkCommandBuffer commandBuffer, const VkSubpassBeginInfo* pSubpassBeginInfo, const VkSubpassEndInfo* pSubpassEndInfo) = nullptr;
    void (VKAPI_PTR* CmdEndRenderPass2)(VkCommandBuffer commandBuffer, const VkSubpassEndInfo* pSubpassEndInfo) = nullptr;
    void (VKAPI_PTR* ResetQueryPool)(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount) = nullptr;
    VkResult (VKAPI_PTR* GetSemaphoreCounterValue)(VkDevice device, VkSemaphore semaphore, uint64_t* pValue) = nullptr;
    VkResult (VKAPI_PTR* WaitSemaphores)(VkDevice device, const VkSemaphoreWaitInfo* pWaitInfo, uint64_t timeout) = nullptr;
    VkResult (VKAPI_PTR* SignalSemaphore)(VkDevice device, const VkSemaphoreSignalInfo* pSignalInfo) = nullptr;
    VkDeviceAddress (VKAPI_PTR* GetBufferDeviceAddress)(VkDevice device, const VkBufferDeviceAddressInfo* pInfo) = nullptr;
    uint64_t (VKAPI_PTR* GetBufferOpaqueCaptureAddress)(VkDevice device, const VkBufferDeviceAddressInfo* pInfo) = nullptr;
    uint64_t (VKAPI_PTR* GetDeviceMemoryOpaqueCaptureAddress)(VkDevice device, const VkDeviceMemoryOpaqueCaptureAddressInfo* pInfo) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceToolProperties)(VkPhysicalDevice physicalDevice, uint32_t* pToolCount, VkPhysicalDeviceToolProperties* pToolProperties) = nullptr;
    VkResult (VKAPI_PTR* CreatePrivateDataSlot)(VkDevice device, const VkPrivateDataSlotCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPrivateDataSlot* pPrivateDataSlot) = nullptr;
    void (VKAPI_PTR* DestroyPrivateDataSlot)(VkDevice device, VkPrivateDataSlot privateDataSlot, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* SetPrivateData)(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t data) = nullptr;
    void (VKAPI_PTR* GetPrivateData)(VkDevice device, VkObjectType objectType, uint64_t objectHandle, VkPrivateDataSlot privateDataSlot, uint64_t* pData) = nullptr;
    void (VKAPI_PTR* CmdSetEvent2)(VkCommandBuffer commandBuffer, VkEvent event, const VkDependencyInfo* pDependencyInfo) = nullptr;
    void (VKAPI_PTR* CmdResetEvent2)(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags2 stageMask) = nullptr;
    void (VKAPI_PTR* CmdWaitEvents2)(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, const VkDependencyInfo* pDependencyInfos) = nullptr;
    void (VKAPI_PTR* CmdPipelineBarrier2)(VkCommandBuffer commandBuffer, const VkDependencyInfo* pDependencyInfo) = nullptr;
    void (VKAPI_PTR* CmdWriteTimestamp2)(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkQueryPool queryPool, uint32_t query) = nullptr;
    VkResult (VKAPI_PTR* QueueSubmit2)(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence) = nullptr;
    void (VKAPI_PTR* CmdCopyBuffer2)(VkCommandBuffer commandBuffer, const VkCopyBufferInfo2* pCopyBufferInfo) = nullptr;
    void (VKAPI_PTR* CmdCopyImage2)(VkCommandBuffer commandBuffer, const VkCopyImageInfo2* pCopyImageInfo) = nullptr;
    void (VKAPI_PTR* CmdCopyBufferToImage2)(VkCommandBuffer commandBuffer, const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo) = nullptr;
    void (VKAPI_PTR* CmdCopyImageToBuffer2)(VkCommandBuffer commandBuffer, const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo) = nullptr;
    void (VKAPI_PTR* CmdBlitImage2)(VkCommandBuffer commandBuffer, const VkBlitImageInfo2* pBlitImageInfo) = nullptr;
    void (VKAPI_PTR* CmdResolveImage2)(VkCommandBuffer commandBuffer, const VkResolveImageInfo2* pResolveImageInfo) = nullptr;
    void (VKAPI_PTR* CmdBeginRendering)(VkCommandBuffer commandBuffer, const VkRenderingInfo* pRenderingInfo) = nullptr;
    void (VKAPI_PTR* CmdEndRendering)(VkCommandBuffer commandBuffer) = nullptr;
    void (VKAPI_PTR* CmdSetCullMode)(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode) = nullptr;
    void (VKAPI_PTR* CmdSetFrontFace)(VkCommandBuffer commandBuffer, VkFrontFace frontFace) = nullptr;
    void (VKAPI_PTR* CmdSetPrimitiveTopology)(VkCommandBuffer commandBuffer, VkPrimitiveTopology primitiveTopology) = nullptr;
    void (VKAPI_PTR* CmdSetViewportWithCount)(VkCommandBuffer commandBuffer, uint32_t viewportCount, const VkViewport* pViewports) = nullptr;
    void (VKAPI_PTR* CmdSetScissorWithCount)(VkCommandBuffer commandBuffer, uint32_t scissorCount, const VkRect2D* pScissors) = nullptr;
    void (VKAPI_PTR* CmdBindVertexBuffers2)(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes, const VkDeviceSize* pStrides) = nullptr;
    void (VKAPI_PTR* CmdSetDepthTestEnable)(VkCommandBuffer commandBuffer, VkBool32 depthTestEnable) = nullptr;
    void (VKAPI_PTR* CmdSetDepthWriteEnable)(VkCommandBuffer commandBuffer, VkBool32 depthWriteEnable) = nullptr;
    void (VKAPI_PTR* CmdSetDepthCompareOp)(VkCommandBuffer commandBuffer, VkCompareOp depthCompareOp) = nullptr;
    void (VKAPI_PTR* CmdSetDepthBoundsTestEnable)(VkCommandBuffer commandBuffer, VkBool32 depthBoundsTestEnable) = nullptr;
    void (VKAPI_PTR* CmdSetStencilTestEnable)(VkCommandBuffer commandBuffer, VkBool32 stencilTestEnable) = nullptr;
    void (VKAPI_PTR* CmdSetStencilOp)(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, VkStencilOp failOp, VkStencilOp passOp, VkStencilOp depthFailOp, VkCompareOp compareOp) = nullptr;
    void (VKAPI_PTR* CmdSetRasterizerDiscardEnable)(VkCommandBuffer commandBuffer, VkBool32 rasterizerDiscardEnable) = nullptr;
    void (VKAPI_PTR* CmdSetDepthBiasEnable)(VkCommandBuffer commandBuffer, VkBool32 depthBiasEnable) = nullptr;
    void (VKAPI_PTR* CmdSetPrimitiveRestartEnable)(VkCommandBuffer commandBuffer, VkBool32 primitiveRestartEnable) = nullptr;
    void (VKAPI_PTR* GetDeviceBufferMemoryRequirements)(VkDevice device, const VkDeviceBufferMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetDeviceImageMemoryRequirements)(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements) = nullptr;
    void (VKAPI_PTR* GetDeviceImageSparseMemoryRequirements)(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements) = nullptr;
    void (VKAPI_PTR* CmdPushDescriptorSetWithTemplate)(VkCommandBuffer commandBuffer, VkDescriptorUpdateTemplate descriptorUpdateTemplate, VkPipelineLayout layout, uint32_t set, const void* pData) = nullptr;
    VkResult (VKAPI_PTR* GetDeviceGroupPresentCapabilitiesKHR)(VkDevice device, VkDeviceGroupPresentCapabilitiesKHR* pDeviceGroupPresentCapabilities) = nullptr;
    VkResult (VKAPI_PTR* GetDeviceGroupSurfacePresentModesKHR)(VkDevice device, VkSurfaceKHR surface, VkDeviceGroupPresentModeFlagsKHR* pModes) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDevicePresentRectanglesKHR)(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pRectCount, VkRect2D* pRects) = nullptr;
    VkResult (VKAPI_PTR* AcquireNextImage2KHR)(VkDevice device, const VkAcquireNextImageInfoKHR* pAcquireInfo, uint32_t* pImageIndex) = nullptr;
    void (VKAPI_PTR* CmdSetRenderingAttachmentLocations)(VkCommandBuffer commandBuffer, const VkRenderingAttachmentLocationInfo* pLocationInfo) = nullptr;
    void (VKAPI_PTR* CmdSetRenderingInputAttachmentIndices)(VkCommandBuffer commandBuffer, const VkRenderingInputAttachmentIndexInfo* pInputAttachmentIndexInfo) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceFragmentShadingRatesKHR)(VkPhysicalDevice physicalDevice, uint32_t* pFragmentShadingRateCount, VkPhysicalDeviceFragmentShadingRateKHR* pFragmentShadingRates) = nullptr;
    void (VKAPI_PTR* CmdSetFragmentShadingRateKHR)(VkCommandBuffer commandBuffer, const VkExtent2D* pFragmentSize, const VkFragmentShadingRateCombinerOpKHR* combinerOps) = nullptr;
    void (VKAPI_PTR* CmdSetLineStipple)(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern) = nullptr;
    void (VKAPI_PTR* CmdBindIndexBuffer2)(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkIndexType indexType) = nullptr;
    void (VKAPI_PTR* GetRenderingAreaGranularity)(VkDevice device, const VkRenderingAreaInfo* pRenderingAreaInfo, VkExtent2D* pGranularity) = nullptr;
    void (VKAPI_PTR* GetDeviceImageSubresourceLayout)(VkDevice device, const VkDeviceImageSubresourceInfo* pInfo, VkSubresourceLayout2* pLayout) = nullptr;
    void (VKAPI_PTR* GetImageSubresourceLayout2)(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout) = nullptr;
    void (VKAPI_PTR* CmdBindDescriptorSets2)(VkCommandBuffer commandBuffer, const VkBindDescriptorSetsInfo* pBindDescriptorSetsInfo) = nullptr;
    void (VKAPI_PTR* CmdPushConstants2)(VkCommandBuffer commandBuffer, const VkPushConstantsInfo* pPushConstantsInfo) = nullptr;
    void (VKAPI_PTR* CmdPushDescriptorSet2)(VkCommandBuffer commandBuffer, const VkPushDescriptorSetInfo* pPushDescriptorSetInfo) = nullptr;
    void (VKAPI_PTR* CmdPushDescriptorSetWithTemplate2)(VkCommandBuffer commandBuffer, const VkPushDescriptorSetWithTemplateInfo* pPushDescriptorSetWithTemplateInfo) = nullptr;
    void (VKAPI_PTR* CmdPushDescriptorSet)(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites) = nullptr;
    VkResult (VKAPI_PTR* CreateSwapchainKHR)(VkDevice device, const VkSwapchainCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSwapchainKHR* pSwapchain) = nullptr;
    void (VKAPI_PTR* DestroySwapchainKHR)(VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* GetSwapchainImagesKHR)(VkDevice device, VkSwapchainKHR swapchain, uint32_t* pSwapchainImageCount, VkImage* pSwapchainImages) = nullptr;
    VkResult (VKAPI_PTR* AcquireNextImageKHR)(VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* pImageIndex) = nullptr;
    VkResult (VKAPI_PTR* QueuePresentKHR)(VkQueue queue, const VkPresentInfoKHR* pPresentInfo) = nullptr;
    void (VKAPI_PTR* CmdSetAttachmentFeedbackLoopEnableEXT)(VkCommandBuffer commandBuffer, VkImageAspectFlags aspectMask) = nullptr;
    void (VKAPI_PTR* CmdSetColorWriteEnableEXT)(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkBool32* pColorWriteEnables) = nullptr;
    void (VKAPI_PTR* CmdBeginConditionalRenderingEXT)(VkCommandBuffer commandBuffer, const VkConditionalRenderingBeginInfoEXT* pConditionalRenderingBegin) = nullptr;
    void (VKAPI_PTR* CmdEndConditionalRenderingEXT)(VkCommandBuffer commandBuffer) = nullptr;
    void (VKAPI_PTR* CmdSetDepthBias2EXT)(VkCommandBuffer commandBuffer, const VkDepthBiasInfoEXT* pDepthBiasInfo) = nullptr;
    void (VKAPI_PTR* CmdSetPatchControlPointsEXT)(VkCommandBuffer commandBuffer, uint32_t patchControlPoints) = nullptr;
    void (VKAPI_PTR* CmdSetLogicOpEXT)(VkCommandBuffer commandBuffer, VkLogicOp logicOp) = nullptr;
    void (VKAPI_PTR* CmdSetDepthClampEnableEXT)(VkCommandBuffer commandBuffer, VkBool32 depthClampEnable) = nullptr;
    void (VKAPI_PTR* CmdSetPolygonModeEXT)(VkCommandBuffer commandBuffer, VkPolygonMode polygonMode) = nullptr;
    void (VKAPI_PTR* CmdSetRasterizationSamplesEXT)(VkCommandBuffer commandBuffer, VkSampleCountFlagBits rasterizationSamples) = nullptr;
    void (VKAPI_PTR* CmdSetSampleMaskEXT)(VkCommandBuffer commandBuffer, VkSampleCountFlagBits samples, const VkSampleMask* pSampleMask) = nullptr;
    void (VKAPI_PTR* CmdSetAlphaToCoverageEnableEXT)(VkCommandBuffer commandBuffer, VkBool32 alphaToCoverageEnable) = nullptr;
    void (VKAPI_PTR* CmdSetAlphaToOneEnableEXT)(VkCommandBuffer commandBuffer, VkBool32 alphaToOneEnable) = nullptr;
    void (VKAPI_PTR* CmdSetLogicOpEnableEXT)(VkCommandBuffer commandBuffer, VkBool32 logicOpEnable) = nullptr;
    void (VKAPI_PTR* CmdSetColorBlendEnableEXT)(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkBool32* pColorBlendEnables) = nullptr;
    void (VKAPI_PTR* CmdSetColorBlendEquationEXT)(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorBlendEquationEXT* pColorBlendEquations) = nullptr;
    void (VKAPI_PTR* CmdSetColorWriteMaskEXT)(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorComponentFlags* pColorWriteMasks) = nullptr;
    void (VKAPI_PTR* CmdSetTessellationDomainOriginEXT)(VkCommandBuffer commandBuffer, VkTessellationDomainOrigin domainOrigin) = nullptr;
    void (VKAPI_PTR* CmdSetRasterizationStreamEXT)(VkCommandBuffer commandBuffer, uint32_t rasterizationStream) = nullptr;
    void (VKAPI_PTR* CmdSetConservativeRasterizationModeEXT)(VkCommandBuffer commandBuffer, VkConservativeRasterizationModeEXT conservativeRasterizationMode) = nullptr;
    void (VKAPI_PTR* CmdSetExtraPrimitiveOverestimationSizeEXT)(VkCommandBuffer commandBuffer, float extraPrimitiveOverestimationSize) = nullptr;
    void (VKAPI_PTR* CmdSetDepthClipEnableEXT)(VkCommandBuffer commandBuffer, VkBool32 depthClipEnable) = nullptr;
    void (VKAPI_PTR* CmdSetSampleLocationsEnableEXT)(VkCommandBuffer commandBuffer, VkBool32 sampleLocationsEnable) = nullptr;
    void (VKAPI_PTR* CmdSetProvokingVertexModeEXT)(VkCommandBuffer commandBuffer, VkProvokingVertexModeEXT provokingVertexMode) = nullptr;
    void (VKAPI_PTR* CmdSetLineRasterizationModeEXT)(VkCommandBuffer commandBuffer, VkLineRasterizationModeEXT lineRasterizationMode) = nullptr;
    void (VKAPI_PTR* CmdSetLineStippleEnableEXT)(VkCommandBuffer commandBuffer, VkBool32 stippledLineEnable) = nullptr;
    void (VKAPI_PTR* CmdSetDepthClipNegativeOneToOneEXT)(VkCommandBuffer commandBuffer, VkBool32 negativeOneToOne) = nullptr;
    void (VKAPI_PTR* CmdDrawMultiEXT)(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawInfoEXT* pVertexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride) = nullptr;
    void (VKAPI_PTR* CmdDrawMultiIndexedEXT)(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawIndexedInfoEXT* pIndexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride, const int32_t* pVertexOffset) = nullptr;
    void (VKAPI_PTR* SetDeviceMemoryPriorityEXT)(VkDevice device, VkDeviceMemory memory, float priority) = nullptr;
    void (VKAPI_PTR* CmdSetSampleLocationsEXT)(VkCommandBuffer commandBuffer, const VkSampleLocationsInfoEXT* pSampleLocationsInfo) = nullptr;
    void (VKAPI_PTR* GetPhysicalDeviceMultisamplePropertiesEXT)(VkPhysicalDevice physicalDevice, VkSampleCountFlagBits samples, VkMultisamplePropertiesEXT* pMultisampleProperties) = nullptr;
    void (VKAPI_PTR* CmdBindTransformFeedbackBuffersEXT)(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes) = nullptr;
    void (VKAPI_PTR* CmdBeginTransformFeedbackEXT)(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets) = nullptr;
    void (VKAPI_PTR* CmdEndTransformFeedbackEXT)(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets) = nullptr;
    void (VKAPI_PTR* CmdBeginQueryIndexedEXT)(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags, uint32_t index) = nullptr;
    void (VKAPI_PTR* CmdEndQueryIndexedEXT)(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, uint32_t index) = nullptr;
    void (VKAPI_PTR* CmdDrawIndirectByteCountEXT)(VkCommandBuffer commandBuffer, uint32_t instanceCount, uint32_t firstInstance, VkBuffer counterBuffer, VkDeviceSize counterBufferOffset, uint32_t counterOffset, uint32_t vertexStride) = nullptr;
    void (VKAPI_PTR* CmdSetVertexInputEXT)(VkCommandBuffer commandBuffer, uint32_t vertexBindingDescriptionCount, const VkVertexInputBindingDescription2EXT* pVertexBindingDescriptions, uint32_t vertexAttributeDescriptionCount, const VkVertexInputAttributeDescription2EXT* pVertexAttributeDescriptions) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceSurfaceCapabilities2KHR)(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, VkSurfaceCapabilities2KHR* pSurfaceCapabilities) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceSurfaceFormats2KHR)(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR* pSurfaceInfo, uint32_t* pSurfaceFormatCount, VkSurfaceFormat2KHR* pSurfaceFormats) = nullptr;
    void (VKAPI_PTR* DestroySurfaceKHR)(VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks* pAllocator) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceSurfaceSupportKHR)(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32* pSupported) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceSurfaceCapabilitiesKHR)(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* pSurfaceCapabilities) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceSurfaceFormatsKHR)(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pSurfaceFormatCount, VkSurfaceFormatKHR* pSurfaceFormats) = nullptr;
    VkResult (VKAPI_PTR* GetPhysicalDeviceSurfacePresentModesKHR)(VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes) = nullptr;
    VkResult (VKAPI_PTR* CreateWin32SurfaceKHR)(VkInstance instance, const VkWin32SurfaceCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSurfaceKHR* pSurface) = nullptr;
    VkBool32 (VKAPI_PTR* GetPhysicalDeviceWin32PresentationSupportKHR)(VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex) = nullptr;
    VkResult (VKAPI_PTR* SetDebugUtilsObjectNameEXT)(VkDevice device, const VkDebugUtilsObjectNameInfoEXT* pNameInfo) = nullptr;
    VkResult (VKAPI_PTR* SetDebugUtilsObjectTagEXT)(VkDevice device, const VkDebugUtilsObjectTagInfoEXT* pTagInfo) = nullptr;
    void (VKAPI_PTR* QueueBeginDebugUtilsLabelEXT)(VkQueue queue, const VkDebugUtilsLabelEXT* pLabelInfo) = nullptr;
    void (VKAPI_PTR* QueueEndDebugUtilsLabelEXT)(VkQueue queue) = nullptr;
    void (VKAPI_PTR* QueueInsertDebugUtilsLabelEXT)(VkQueue queue, const VkDebugUtilsLabelEXT* pLabelInfo) = nullptr;
    void (VKAPI_PTR* CmdBeginDebugUtilsLabelEXT)(VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT* pLabelInfo) = nullptr;
    void (VKAPI_PTR* CmdEndDebugUtilsLabelEXT)(VkCommandBuffer commandBuffer) = nullptr;
    void (VKAPI_PTR* CmdInsertDebugUtilsLabelEXT)(VkCommandBuffer commandBuffer, const VkDebugUtilsLabelEXT* pLabelInfo) = nullptr;
    VkResult (VKAPI_PTR* CreateDebugUtilsMessengerEXT)(VkInstance instance, const VkDebugUtilsMessengerCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugUtilsMessengerEXT* pMessenger) = nullptr;
    void (VKAPI_PTR* DestroyDebugUtilsMessengerEXT)(VkInstance instance, VkDebugUtilsMessengerEXT messenger, const VkAllocationCallbacks* pAllocator) = nullptr;
    void (VKAPI_PTR* SubmitDebugUtilsMessageEXT)(VkInstance instance, VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity, VkDebugUtilsMessageTypeFlagsEXT messageTypes, const VkDebugUtilsMessengerCallbackDataEXT* pCallbackData) = nullptr;
    VkResult (VKAPI_PTR* GetMemoryFdKHR)(VkDevice device, const VkMemoryGetFdInfoKHR* pGetFdInfo, int* pFd) = nullptr;
    VkResult (VKAPI_PTR* GetMemoryFdPropertiesKHR)(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, int fd, VkMemoryFdPropertiesKHR* pMemoryFdProperties) = nullptr;
    VkResult (VKAPI_PTR* GetMemoryHostPointerPropertiesEXT)(VkDevice device, VkExternalMemoryHandleTypeFlagBits handleType, const void* pHostPointer, VkMemoryHostPointerPropertiesEXT* pMemoryHostPointerProperties) = nullptr;
};

// What the host's functions are, and those that Windows programs get: 0 of no object, 1 of an instance, 2 of a physical device, 3 of others.
#define PNT_VK_HOST_CALLS(X) \
    X(CreateInstance, 0) \
    X(DestroyInstance, 1) \
    X(EnumeratePhysicalDevices, 1) \
    X(GetPhysicalDeviceFeatures, 2) \
    X(GetPhysicalDeviceFormatProperties, 2) \
    X(GetPhysicalDeviceImageFormatProperties, 2) \
    X(GetPhysicalDeviceProperties, 2) \
    X(GetPhysicalDeviceQueueFamilyProperties, 2) \
    X(GetPhysicalDeviceMemoryProperties, 2) \
    X(GetInstanceProcAddr, 1) \
    X(GetDeviceProcAddr, 3) \
    X(CreateDevice, 2) \
    X(DestroyDevice, 3) \
    X(EnumerateInstanceExtensionProperties, 0) \
    X(EnumerateDeviceExtensionProperties, 2) \
    X(EnumerateInstanceLayerProperties, 0) \
    X(EnumerateDeviceLayerProperties, 2) \
    X(GetDeviceQueue, 3) \
    X(QueueSubmit, 3) \
    X(QueueWaitIdle, 3) \
    X(DeviceWaitIdle, 3) \
    X(AllocateMemory, 3) \
    X(FreeMemory, 3) \
    X(MapMemory, 3) \
    X(UnmapMemory, 3) \
    X(FlushMappedMemoryRanges, 3) \
    X(InvalidateMappedMemoryRanges, 3) \
    X(GetDeviceMemoryCommitment, 3) \
    X(BindBufferMemory, 3) \
    X(BindImageMemory, 3) \
    X(GetBufferMemoryRequirements, 3) \
    X(GetImageMemoryRequirements, 3) \
    X(GetImageSparseMemoryRequirements, 3) \
    X(GetPhysicalDeviceSparseImageFormatProperties, 2) \
    X(QueueBindSparse, 3) \
    X(CreateFence, 3) \
    X(DestroyFence, 3) \
    X(ResetFences, 3) \
    X(GetFenceStatus, 3) \
    X(WaitForFences, 3) \
    X(CreateSemaphore, 3) \
    X(DestroySemaphore, 3) \
    X(CreateEvent, 3) \
    X(DestroyEvent, 3) \
    X(GetEventStatus, 3) \
    X(SetEvent, 3) \
    X(ResetEvent, 3) \
    X(CreateQueryPool, 3) \
    X(DestroyQueryPool, 3) \
    X(GetQueryPoolResults, 3) \
    X(CreateBuffer, 3) \
    X(DestroyBuffer, 3) \
    X(CreateBufferView, 3) \
    X(DestroyBufferView, 3) \
    X(CreateImage, 3) \
    X(DestroyImage, 3) \
    X(GetImageSubresourceLayout, 3) \
    X(CreateImageView, 3) \
    X(DestroyImageView, 3) \
    X(CreateShaderModule, 3) \
    X(DestroyShaderModule, 3) \
    X(CreatePipelineCache, 3) \
    X(DestroyPipelineCache, 3) \
    X(GetPipelineCacheData, 3) \
    X(MergePipelineCaches, 3) \
    X(CreateGraphicsPipelines, 3) \
    X(CreateComputePipelines, 3) \
    X(DestroyPipeline, 3) \
    X(CreatePipelineLayout, 3) \
    X(DestroyPipelineLayout, 3) \
    X(CreateSampler, 3) \
    X(DestroySampler, 3) \
    X(CreateDescriptorSetLayout, 3) \
    X(DestroyDescriptorSetLayout, 3) \
    X(CreateDescriptorPool, 3) \
    X(DestroyDescriptorPool, 3) \
    X(ResetDescriptorPool, 3) \
    X(AllocateDescriptorSets, 3) \
    X(FreeDescriptorSets, 3) \
    X(UpdateDescriptorSets, 3) \
    X(CreateFramebuffer, 3) \
    X(DestroyFramebuffer, 3) \
    X(CreateRenderPass, 3) \
    X(DestroyRenderPass, 3) \
    X(GetRenderAreaGranularity, 3) \
    X(CreateCommandPool, 3) \
    X(DestroyCommandPool, 3) \
    X(ResetCommandPool, 3) \
    X(AllocateCommandBuffers, 3) \
    X(FreeCommandBuffers, 3) \
    X(BeginCommandBuffer, 3) \
    X(EndCommandBuffer, 3) \
    X(ResetCommandBuffer, 3) \
    X(CmdBindPipeline, 3) \
    X(CmdSetViewport, 3) \
    X(CmdSetScissor, 3) \
    X(CmdSetLineWidth, 3) \
    X(CmdSetDepthBias, 3) \
    X(CmdSetBlendConstants, 3) \
    X(CmdSetDepthBounds, 3) \
    X(CmdSetStencilCompareMask, 3) \
    X(CmdSetStencilWriteMask, 3) \
    X(CmdSetStencilReference, 3) \
    X(CmdBindDescriptorSets, 3) \
    X(CmdBindIndexBuffer, 3) \
    X(CmdBindVertexBuffers, 3) \
    X(CmdDraw, 3) \
    X(CmdDrawIndexed, 3) \
    X(CmdDrawIndirect, 3) \
    X(CmdDrawIndexedIndirect, 3) \
    X(CmdDispatch, 3) \
    X(CmdDispatchIndirect, 3) \
    X(CmdCopyBuffer, 3) \
    X(CmdCopyImage, 3) \
    X(CmdBlitImage, 3) \
    X(CmdCopyBufferToImage, 3) \
    X(CmdCopyImageToBuffer, 3) \
    X(CmdUpdateBuffer, 3) \
    X(CmdFillBuffer, 3) \
    X(CmdClearColorImage, 3) \
    X(CmdClearDepthStencilImage, 3) \
    X(CmdClearAttachments, 3) \
    X(CmdResolveImage, 3) \
    X(CmdSetEvent, 3) \
    X(CmdResetEvent, 3) \
    X(CmdWaitEvents, 3) \
    X(CmdPipelineBarrier, 3) \
    X(CmdBeginQuery, 3) \
    X(CmdEndQuery, 3) \
    X(CmdResetQueryPool, 3) \
    X(CmdWriteTimestamp, 3) \
    X(CmdCopyQueryPoolResults, 3) \
    X(CmdPushConstants, 3) \
    X(CmdBeginRenderPass, 3) \
    X(CmdNextSubpass, 3) \
    X(CmdEndRenderPass, 3) \
    X(CmdExecuteCommands, 3) \
    X(EnumerateInstanceVersion, 0) \
    X(BindBufferMemory2, 3) \
    X(BindImageMemory2, 3) \
    X(GetDeviceGroupPeerMemoryFeatures, 3) \
    X(CmdSetDeviceMask, 3) \
    X(CmdDispatchBase, 3) \
    X(EnumeratePhysicalDeviceGroups, 1) \
    X(GetImageMemoryRequirements2, 3) \
    X(GetBufferMemoryRequirements2, 3) \
    X(GetImageSparseMemoryRequirements2, 3) \
    X(GetPhysicalDeviceFeatures2, 2) \
    X(GetPhysicalDeviceProperties2, 2) \
    X(GetPhysicalDeviceFormatProperties2, 2) \
    X(GetPhysicalDeviceImageFormatProperties2, 2) \
    X(GetPhysicalDeviceQueueFamilyProperties2, 2) \
    X(GetPhysicalDeviceMemoryProperties2, 2) \
    X(GetPhysicalDeviceSparseImageFormatProperties2, 2) \
    X(TrimCommandPool, 3) \
    X(GetDeviceQueue2, 3) \
    X(CreateSamplerYcbcrConversion, 3) \
    X(DestroySamplerYcbcrConversion, 3) \
    X(CreateDescriptorUpdateTemplate, 3) \
    X(DestroyDescriptorUpdateTemplate, 3) \
    X(UpdateDescriptorSetWithTemplate, 3) \
    X(GetPhysicalDeviceExternalBufferProperties, 2) \
    X(GetPhysicalDeviceExternalFenceProperties, 2) \
    X(GetPhysicalDeviceExternalSemaphoreProperties, 2) \
    X(GetDescriptorSetLayoutSupport, 3) \
    X(CmdDrawIndirectCount, 3) \
    X(CmdDrawIndexedIndirectCount, 3) \
    X(CreateRenderPass2, 3) \
    X(CmdBeginRenderPass2, 3) \
    X(CmdNextSubpass2, 3) \
    X(CmdEndRenderPass2, 3) \
    X(ResetQueryPool, 3) \
    X(GetSemaphoreCounterValue, 3) \
    X(WaitSemaphores, 3) \
    X(SignalSemaphore, 3) \
    X(GetBufferDeviceAddress, 3) \
    X(GetBufferOpaqueCaptureAddress, 3) \
    X(GetDeviceMemoryOpaqueCaptureAddress, 3) \
    X(GetPhysicalDeviceToolProperties, 2) \
    X(CreatePrivateDataSlot, 3) \
    X(DestroyPrivateDataSlot, 3) \
    X(SetPrivateData, 3) \
    X(GetPrivateData, 3) \
    X(CmdSetEvent2, 3) \
    X(CmdResetEvent2, 3) \
    X(CmdWaitEvents2, 3) \
    X(CmdPipelineBarrier2, 3) \
    X(CmdWriteTimestamp2, 3) \
    X(QueueSubmit2, 3) \
    X(CmdCopyBuffer2, 3) \
    X(CmdCopyImage2, 3) \
    X(CmdCopyBufferToImage2, 3) \
    X(CmdCopyImageToBuffer2, 3) \
    X(CmdBlitImage2, 3) \
    X(CmdResolveImage2, 3) \
    X(CmdBeginRendering, 3) \
    X(CmdEndRendering, 3) \
    X(CmdSetCullMode, 3) \
    X(CmdSetFrontFace, 3) \
    X(CmdSetPrimitiveTopology, 3) \
    X(CmdSetViewportWithCount, 3) \
    X(CmdSetScissorWithCount, 3) \
    X(CmdBindVertexBuffers2, 3) \
    X(CmdSetDepthTestEnable, 3) \
    X(CmdSetDepthWriteEnable, 3) \
    X(CmdSetDepthCompareOp, 3) \
    X(CmdSetDepthBoundsTestEnable, 3) \
    X(CmdSetStencilTestEnable, 3) \
    X(CmdSetStencilOp, 3) \
    X(CmdSetRasterizerDiscardEnable, 3) \
    X(CmdSetDepthBiasEnable, 3) \
    X(CmdSetPrimitiveRestartEnable, 3) \
    X(GetDeviceBufferMemoryRequirements, 3) \
    X(GetDeviceImageMemoryRequirements, 3) \
    X(GetDeviceImageSparseMemoryRequirements, 3) \
    X(CmdPushDescriptorSetWithTemplate, 3) \
    X(GetDeviceGroupPresentCapabilitiesKHR, 3) \
    X(GetDeviceGroupSurfacePresentModesKHR, 3) \
    X(GetPhysicalDevicePresentRectanglesKHR, 2) \
    X(AcquireNextImage2KHR, 3) \
    X(CmdSetRenderingAttachmentLocations, 3) \
    X(CmdSetRenderingInputAttachmentIndices, 3) \
    X(GetPhysicalDeviceFragmentShadingRatesKHR, 2) \
    X(CmdSetFragmentShadingRateKHR, 3) \
    X(CmdSetLineStipple, 3) \
    X(CmdBindIndexBuffer2, 3) \
    X(GetRenderingAreaGranularity, 3) \
    X(GetDeviceImageSubresourceLayout, 3) \
    X(GetImageSubresourceLayout2, 3) \
    X(CmdBindDescriptorSets2, 3) \
    X(CmdPushConstants2, 3) \
    X(CmdPushDescriptorSet2, 3) \
    X(CmdPushDescriptorSetWithTemplate2, 3) \
    X(CmdPushDescriptorSet, 3) \
    X(CreateSwapchainKHR, 3) \
    X(DestroySwapchainKHR, 3) \
    X(GetSwapchainImagesKHR, 3) \
    X(AcquireNextImageKHR, 3) \
    X(QueuePresentKHR, 3) \
    X(CmdSetAttachmentFeedbackLoopEnableEXT, 3) \
    X(CmdSetColorWriteEnableEXT, 3) \
    X(CmdBeginConditionalRenderingEXT, 3) \
    X(CmdEndConditionalRenderingEXT, 3) \
    X(CmdSetDepthBias2EXT, 3) \
    X(CmdSetPatchControlPointsEXT, 3) \
    X(CmdSetLogicOpEXT, 3) \
    X(CmdSetDepthClampEnableEXT, 3) \
    X(CmdSetPolygonModeEXT, 3) \
    X(CmdSetRasterizationSamplesEXT, 3) \
    X(CmdSetSampleMaskEXT, 3) \
    X(CmdSetAlphaToCoverageEnableEXT, 3) \
    X(CmdSetAlphaToOneEnableEXT, 3) \
    X(CmdSetLogicOpEnableEXT, 3) \
    X(CmdSetColorBlendEnableEXT, 3) \
    X(CmdSetColorBlendEquationEXT, 3) \
    X(CmdSetColorWriteMaskEXT, 3) \
    X(CmdSetTessellationDomainOriginEXT, 3) \
    X(CmdSetRasterizationStreamEXT, 3) \
    X(CmdSetConservativeRasterizationModeEXT, 3) \
    X(CmdSetExtraPrimitiveOverestimationSizeEXT, 3) \
    X(CmdSetDepthClipEnableEXT, 3) \
    X(CmdSetSampleLocationsEnableEXT, 3) \
    X(CmdSetProvokingVertexModeEXT, 3) \
    X(CmdSetLineRasterizationModeEXT, 3) \
    X(CmdSetLineStippleEnableEXT, 3) \
    X(CmdSetDepthClipNegativeOneToOneEXT, 3) \
    X(CmdDrawMultiEXT, 3) \
    X(CmdDrawMultiIndexedEXT, 3) \
    X(SetDeviceMemoryPriorityEXT, 3) \
    X(CmdSetSampleLocationsEXT, 3) \
    X(GetPhysicalDeviceMultisamplePropertiesEXT, 2) \
    X(CmdBindTransformFeedbackBuffersEXT, 3) \
    X(CmdBeginTransformFeedbackEXT, 3) \
    X(CmdEndTransformFeedbackEXT, 3) \
    X(CmdBeginQueryIndexedEXT, 3) \
    X(CmdEndQueryIndexedEXT, 3) \
    X(CmdDrawIndirectByteCountEXT, 3) \
    X(CmdSetVertexInputEXT, 3) \
    X(GetPhysicalDeviceSurfaceCapabilities2KHR, 2) \
    X(GetPhysicalDeviceSurfaceFormats2KHR, 2) \
    X(DestroySurfaceKHR, 1) \
    X(GetPhysicalDeviceSurfaceSupportKHR, 2) \
    X(GetPhysicalDeviceSurfaceCapabilitiesKHR, 2) \
    X(GetPhysicalDeviceSurfaceFormatsKHR, 2) \
    X(GetPhysicalDeviceSurfacePresentModesKHR, 2) \
    X(CreateWin32SurfaceKHR, 1) \
    X(GetPhysicalDeviceWin32PresentationSupportKHR, 2) \
    X(SetDebugUtilsObjectNameEXT, 3) \
    X(SetDebugUtilsObjectTagEXT, 3) \
    X(QueueBeginDebugUtilsLabelEXT, 3) \
    X(QueueEndDebugUtilsLabelEXT, 3) \
    X(QueueInsertDebugUtilsLabelEXT, 3) \
    X(CmdBeginDebugUtilsLabelEXT, 3) \
    X(CmdEndDebugUtilsLabelEXT, 3) \
    X(CmdInsertDebugUtilsLabelEXT, 3) \
    X(CreateDebugUtilsMessengerEXT, 1) \
    X(DestroyDebugUtilsMessengerEXT, 1) \
    X(SubmitDebugUtilsMessageEXT, 1) \
    X(GetMemoryFdKHR, 3) \
    X(GetMemoryFdPropertiesKHR, 3) \
    X(GetMemoryHostPointerPropertiesEXT, 3) \

#define PNT_VK_CALLS(X) \
    X(CreateInstance, 0) \
    X(DestroyInstance, 1) \
    X(EnumeratePhysicalDevices, 1) \
    X(GetPhysicalDeviceFeatures, 2) \
    X(GetPhysicalDeviceFormatProperties, 2) \
    X(GetPhysicalDeviceImageFormatProperties, 2) \
    X(GetPhysicalDeviceProperties, 2) \
    X(GetPhysicalDeviceQueueFamilyProperties, 2) \
    X(GetPhysicalDeviceMemoryProperties, 2) \
    X(GetInstanceProcAddr, 1) \
    X(GetDeviceProcAddr, 3) \
    X(CreateDevice, 2) \
    X(DestroyDevice, 3) \
    X(EnumerateInstanceExtensionProperties, 0) \
    X(EnumerateDeviceExtensionProperties, 2) \
    X(EnumerateInstanceLayerProperties, 0) \
    X(EnumerateDeviceLayerProperties, 2) \
    X(GetDeviceQueue, 3) \
    X(QueueSubmit, 3) \
    X(QueueWaitIdle, 3) \
    X(DeviceWaitIdle, 3) \
    X(AllocateMemory, 3) \
    X(FreeMemory, 3) \
    X(MapMemory, 3) \
    X(UnmapMemory, 3) \
    X(FlushMappedMemoryRanges, 3) \
    X(InvalidateMappedMemoryRanges, 3) \
    X(GetDeviceMemoryCommitment, 3) \
    X(BindBufferMemory, 3) \
    X(BindImageMemory, 3) \
    X(GetBufferMemoryRequirements, 3) \
    X(GetImageMemoryRequirements, 3) \
    X(GetImageSparseMemoryRequirements, 3) \
    X(GetPhysicalDeviceSparseImageFormatProperties, 2) \
    X(QueueBindSparse, 3) \
    X(CreateFence, 3) \
    X(DestroyFence, 3) \
    X(ResetFences, 3) \
    X(GetFenceStatus, 3) \
    X(WaitForFences, 3) \
    X(CreateSemaphore, 3) \
    X(DestroySemaphore, 3) \
    X(CreateEvent, 3) \
    X(DestroyEvent, 3) \
    X(GetEventStatus, 3) \
    X(SetEvent, 3) \
    X(ResetEvent, 3) \
    X(CreateQueryPool, 3) \
    X(DestroyQueryPool, 3) \
    X(GetQueryPoolResults, 3) \
    X(CreateBuffer, 3) \
    X(DestroyBuffer, 3) \
    X(CreateBufferView, 3) \
    X(DestroyBufferView, 3) \
    X(CreateImage, 3) \
    X(DestroyImage, 3) \
    X(GetImageSubresourceLayout, 3) \
    X(CreateImageView, 3) \
    X(DestroyImageView, 3) \
    X(CreateShaderModule, 3) \
    X(DestroyShaderModule, 3) \
    X(CreatePipelineCache, 3) \
    X(DestroyPipelineCache, 3) \
    X(GetPipelineCacheData, 3) \
    X(MergePipelineCaches, 3) \
    X(CreateGraphicsPipelines, 3) \
    X(CreateComputePipelines, 3) \
    X(DestroyPipeline, 3) \
    X(CreatePipelineLayout, 3) \
    X(DestroyPipelineLayout, 3) \
    X(CreateSampler, 3) \
    X(DestroySampler, 3) \
    X(CreateDescriptorSetLayout, 3) \
    X(DestroyDescriptorSetLayout, 3) \
    X(CreateDescriptorPool, 3) \
    X(DestroyDescriptorPool, 3) \
    X(ResetDescriptorPool, 3) \
    X(AllocateDescriptorSets, 3) \
    X(FreeDescriptorSets, 3) \
    X(UpdateDescriptorSets, 3) \
    X(CreateFramebuffer, 3) \
    X(DestroyFramebuffer, 3) \
    X(CreateRenderPass, 3) \
    X(DestroyRenderPass, 3) \
    X(GetRenderAreaGranularity, 3) \
    X(CreateCommandPool, 3) \
    X(DestroyCommandPool, 3) \
    X(ResetCommandPool, 3) \
    X(AllocateCommandBuffers, 3) \
    X(FreeCommandBuffers, 3) \
    X(BeginCommandBuffer, 3) \
    X(EndCommandBuffer, 3) \
    X(ResetCommandBuffer, 3) \
    X(CmdBindPipeline, 3) \
    X(CmdSetViewport, 3) \
    X(CmdSetScissor, 3) \
    X(CmdSetLineWidth, 3) \
    X(CmdSetDepthBias, 3) \
    X(CmdSetBlendConstants, 3) \
    X(CmdSetDepthBounds, 3) \
    X(CmdSetStencilCompareMask, 3) \
    X(CmdSetStencilWriteMask, 3) \
    X(CmdSetStencilReference, 3) \
    X(CmdBindDescriptorSets, 3) \
    X(CmdBindIndexBuffer, 3) \
    X(CmdBindVertexBuffers, 3) \
    X(CmdDraw, 3) \
    X(CmdDrawIndexed, 3) \
    X(CmdDrawIndirect, 3) \
    X(CmdDrawIndexedIndirect, 3) \
    X(CmdDispatch, 3) \
    X(CmdDispatchIndirect, 3) \
    X(CmdCopyBuffer, 3) \
    X(CmdCopyImage, 3) \
    X(CmdBlitImage, 3) \
    X(CmdCopyBufferToImage, 3) \
    X(CmdCopyImageToBuffer, 3) \
    X(CmdUpdateBuffer, 3) \
    X(CmdFillBuffer, 3) \
    X(CmdClearColorImage, 3) \
    X(CmdClearDepthStencilImage, 3) \
    X(CmdClearAttachments, 3) \
    X(CmdResolveImage, 3) \
    X(CmdSetEvent, 3) \
    X(CmdResetEvent, 3) \
    X(CmdWaitEvents, 3) \
    X(CmdPipelineBarrier, 3) \
    X(CmdBeginQuery, 3) \
    X(CmdEndQuery, 3) \
    X(CmdResetQueryPool, 3) \
    X(CmdWriteTimestamp, 3) \
    X(CmdCopyQueryPoolResults, 3) \
    X(CmdPushConstants, 3) \
    X(CmdBeginRenderPass, 3) \
    X(CmdNextSubpass, 3) \
    X(CmdEndRenderPass, 3) \
    X(CmdExecuteCommands, 3) \
    X(EnumerateInstanceVersion, 0) \
    X(BindBufferMemory2, 3) \
    X(BindImageMemory2, 3) \
    X(GetDeviceGroupPeerMemoryFeatures, 3) \
    X(CmdSetDeviceMask, 3) \
    X(CmdDispatchBase, 3) \
    X(EnumeratePhysicalDeviceGroups, 1) \
    X(GetImageMemoryRequirements2, 3) \
    X(GetBufferMemoryRequirements2, 3) \
    X(GetImageSparseMemoryRequirements2, 3) \
    X(GetPhysicalDeviceFeatures2, 2) \
    X(GetPhysicalDeviceProperties2, 2) \
    X(GetPhysicalDeviceFormatProperties2, 2) \
    X(GetPhysicalDeviceImageFormatProperties2, 2) \
    X(GetPhysicalDeviceQueueFamilyProperties2, 2) \
    X(GetPhysicalDeviceMemoryProperties2, 2) \
    X(GetPhysicalDeviceSparseImageFormatProperties2, 2) \
    X(TrimCommandPool, 3) \
    X(GetDeviceQueue2, 3) \
    X(CreateSamplerYcbcrConversion, 3) \
    X(DestroySamplerYcbcrConversion, 3) \
    X(CreateDescriptorUpdateTemplate, 3) \
    X(DestroyDescriptorUpdateTemplate, 3) \
    X(UpdateDescriptorSetWithTemplate, 3) \
    X(GetPhysicalDeviceExternalBufferProperties, 2) \
    X(GetPhysicalDeviceExternalFenceProperties, 2) \
    X(GetPhysicalDeviceExternalSemaphoreProperties, 2) \
    X(GetDescriptorSetLayoutSupport, 3) \
    X(CmdDrawIndirectCount, 3) \
    X(CmdDrawIndexedIndirectCount, 3) \
    X(CreateRenderPass2, 3) \
    X(CmdBeginRenderPass2, 3) \
    X(CmdNextSubpass2, 3) \
    X(CmdEndRenderPass2, 3) \
    X(ResetQueryPool, 3) \
    X(GetSemaphoreCounterValue, 3) \
    X(WaitSemaphores, 3) \
    X(SignalSemaphore, 3) \
    X(GetBufferDeviceAddress, 3) \
    X(GetBufferOpaqueCaptureAddress, 3) \
    X(GetDeviceMemoryOpaqueCaptureAddress, 3) \
    X(GetPhysicalDeviceToolProperties, 2) \
    X(CreatePrivateDataSlot, 3) \
    X(DestroyPrivateDataSlot, 3) \
    X(SetPrivateData, 3) \
    X(GetPrivateData, 3) \
    X(CmdSetEvent2, 3) \
    X(CmdResetEvent2, 3) \
    X(CmdWaitEvents2, 3) \
    X(CmdPipelineBarrier2, 3) \
    X(CmdWriteTimestamp2, 3) \
    X(QueueSubmit2, 3) \
    X(CmdCopyBuffer2, 3) \
    X(CmdCopyImage2, 3) \
    X(CmdCopyBufferToImage2, 3) \
    X(CmdCopyImageToBuffer2, 3) \
    X(CmdBlitImage2, 3) \
    X(CmdResolveImage2, 3) \
    X(CmdBeginRendering, 3) \
    X(CmdEndRendering, 3) \
    X(CmdSetCullMode, 3) \
    X(CmdSetFrontFace, 3) \
    X(CmdSetPrimitiveTopology, 3) \
    X(CmdSetViewportWithCount, 3) \
    X(CmdSetScissorWithCount, 3) \
    X(CmdBindVertexBuffers2, 3) \
    X(CmdSetDepthTestEnable, 3) \
    X(CmdSetDepthWriteEnable, 3) \
    X(CmdSetDepthCompareOp, 3) \
    X(CmdSetDepthBoundsTestEnable, 3) \
    X(CmdSetStencilTestEnable, 3) \
    X(CmdSetStencilOp, 3) \
    X(CmdSetRasterizerDiscardEnable, 3) \
    X(CmdSetDepthBiasEnable, 3) \
    X(CmdSetPrimitiveRestartEnable, 3) \
    X(GetDeviceBufferMemoryRequirements, 3) \
    X(GetDeviceImageMemoryRequirements, 3) \
    X(GetDeviceImageSparseMemoryRequirements, 3) \
    X(CmdPushDescriptorSetWithTemplate, 3) \
    X(GetDeviceGroupPresentCapabilitiesKHR, 3) \
    X(GetDeviceGroupSurfacePresentModesKHR, 3) \
    X(GetPhysicalDevicePresentRectanglesKHR, 2) \
    X(AcquireNextImage2KHR, 3) \
    X(CmdSetRenderingAttachmentLocations, 3) \
    X(CmdSetRenderingInputAttachmentIndices, 3) \
    X(GetPhysicalDeviceFragmentShadingRatesKHR, 2) \
    X(CmdSetFragmentShadingRateKHR, 3) \
    X(CmdSetLineStipple, 3) \
    X(CmdBindIndexBuffer2, 3) \
    X(GetRenderingAreaGranularity, 3) \
    X(GetDeviceImageSubresourceLayout, 3) \
    X(GetImageSubresourceLayout2, 3) \
    X(CmdBindDescriptorSets2, 3) \
    X(CmdPushConstants2, 3) \
    X(CmdPushDescriptorSet2, 3) \
    X(CmdPushDescriptorSetWithTemplate2, 3) \
    X(CmdPushDescriptorSet, 3) \
    X(CreateSwapchainKHR, 3) \
    X(DestroySwapchainKHR, 3) \
    X(GetSwapchainImagesKHR, 3) \
    X(AcquireNextImageKHR, 3) \
    X(QueuePresentKHR, 3) \
    X(CmdSetAttachmentFeedbackLoopEnableEXT, 3) \
    X(CmdSetColorWriteEnableEXT, 3) \
    X(CmdBeginConditionalRenderingEXT, 3) \
    X(CmdEndConditionalRenderingEXT, 3) \
    X(CmdSetDepthBias2EXT, 3) \
    X(CmdSetPatchControlPointsEXT, 3) \
    X(CmdSetLogicOpEXT, 3) \
    X(CmdSetDepthClampEnableEXT, 3) \
    X(CmdSetPolygonModeEXT, 3) \
    X(CmdSetRasterizationSamplesEXT, 3) \
    X(CmdSetSampleMaskEXT, 3) \
    X(CmdSetAlphaToCoverageEnableEXT, 3) \
    X(CmdSetAlphaToOneEnableEXT, 3) \
    X(CmdSetLogicOpEnableEXT, 3) \
    X(CmdSetColorBlendEnableEXT, 3) \
    X(CmdSetColorBlendEquationEXT, 3) \
    X(CmdSetColorWriteMaskEXT, 3) \
    X(CmdSetTessellationDomainOriginEXT, 3) \
    X(CmdSetRasterizationStreamEXT, 3) \
    X(CmdSetConservativeRasterizationModeEXT, 3) \
    X(CmdSetExtraPrimitiveOverestimationSizeEXT, 3) \
    X(CmdSetDepthClipEnableEXT, 3) \
    X(CmdSetSampleLocationsEnableEXT, 3) \
    X(CmdSetProvokingVertexModeEXT, 3) \
    X(CmdSetLineRasterizationModeEXT, 3) \
    X(CmdSetLineStippleEnableEXT, 3) \
    X(CmdSetDepthClipNegativeOneToOneEXT, 3) \
    X(CmdDrawMultiEXT, 3) \
    X(CmdDrawMultiIndexedEXT, 3) \
    X(SetDeviceMemoryPriorityEXT, 3) \
    X(CmdSetSampleLocationsEXT, 3) \
    X(GetPhysicalDeviceMultisamplePropertiesEXT, 2) \
    X(CmdBindTransformFeedbackBuffersEXT, 3) \
    X(CmdBeginTransformFeedbackEXT, 3) \
    X(CmdEndTransformFeedbackEXT, 3) \
    X(CmdBeginQueryIndexedEXT, 3) \
    X(CmdEndQueryIndexedEXT, 3) \
    X(CmdDrawIndirectByteCountEXT, 3) \
    X(CmdSetVertexInputEXT, 3) \
    X(GetPhysicalDeviceSurfaceCapabilities2KHR, 2) \
    X(GetPhysicalDeviceSurfaceFormats2KHR, 2) \
    X(DestroySurfaceKHR, 1) \
    X(GetPhysicalDeviceSurfaceSupportKHR, 2) \
    X(GetPhysicalDeviceSurfaceCapabilitiesKHR, 2) \
    X(GetPhysicalDeviceSurfaceFormatsKHR, 2) \
    X(GetPhysicalDeviceSurfacePresentModesKHR, 2) \
    X(CreateWin32SurfaceKHR, 1) \
    X(GetPhysicalDeviceWin32PresentationSupportKHR, 2) \
    X(SetDebugUtilsObjectNameEXT, 3) \
    X(SetDebugUtilsObjectTagEXT, 3) \
    X(QueueBeginDebugUtilsLabelEXT, 3) \
    X(QueueEndDebugUtilsLabelEXT, 3) \
    X(QueueInsertDebugUtilsLabelEXT, 3) \
    X(CmdBeginDebugUtilsLabelEXT, 3) \
    X(CmdEndDebugUtilsLabelEXT, 3) \
    X(CmdInsertDebugUtilsLabelEXT, 3) \
    X(CreateDebugUtilsMessengerEXT, 1) \
    X(DestroyDebugUtilsMessengerEXT, 1) \
    X(SubmitDebugUtilsMessageEXT, 1) \

// The other names of calls, which they had before they came into Vulkan itself.
#define PNT_VK_ALIASES(X) \
    X(BindBufferMemory2KHR, BindBufferMemory2) \
    X(BindImageMemory2KHR, BindImageMemory2) \
    X(GetBufferDeviceAddressKHR, GetBufferDeviceAddress) \
    X(GetBufferOpaqueCaptureAddressKHR, GetBufferOpaqueCaptureAddress) \
    X(GetDeviceMemoryOpaqueCaptureAddressKHR, GetDeviceMemoryOpaqueCaptureAddress) \
    X(CmdCopyBuffer2KHR, CmdCopyBuffer2) \
    X(CmdCopyImage2KHR, CmdCopyImage2) \
    X(CmdCopyBufferToImage2KHR, CmdCopyBufferToImage2) \
    X(CmdCopyImageToBuffer2KHR, CmdCopyImageToBuffer2) \
    X(CmdBlitImage2KHR, CmdBlitImage2) \
    X(CmdResolveImage2KHR, CmdResolveImage2) \
    X(CreateRenderPass2KHR, CreateRenderPass2) \
    X(CmdBeginRenderPass2KHR, CmdBeginRenderPass2) \
    X(CmdNextSubpass2KHR, CmdNextSubpass2) \
    X(CmdEndRenderPass2KHR, CmdEndRenderPass2) \
    X(CreateDescriptorUpdateTemplateKHR, CreateDescriptorUpdateTemplate) \
    X(DestroyDescriptorUpdateTemplateKHR, DestroyDescriptorUpdateTemplate) \
    X(UpdateDescriptorSetWithTemplateKHR, UpdateDescriptorSetWithTemplate) \
    X(CmdPushDescriptorSetWithTemplateKHR, CmdPushDescriptorSetWithTemplate) \
    X(GetDeviceGroupPeerMemoryFeaturesKHR, GetDeviceGroupPeerMemoryFeatures) \
    X(CmdSetDeviceMaskKHR, CmdSetDeviceMask) \
    X(CmdDispatchBaseKHR, CmdDispatchBase) \
    X(CmdDrawIndirectCountKHR, CmdDrawIndirectCount) \
    X(CmdDrawIndexedIndirectCountKHR, CmdDrawIndexedIndirectCount) \
    X(CmdBeginRenderingKHR, CmdBeginRendering) \
    X(CmdEndRenderingKHR, CmdEndRendering) \
    X(CmdSetRenderingAttachmentLocationsKHR, CmdSetRenderingAttachmentLocations) \
    X(CmdSetRenderingInputAttachmentIndicesKHR, CmdSetRenderingInputAttachmentIndices) \
    X(GetImageMemoryRequirements2KHR, GetImageMemoryRequirements2) \
    X(GetBufferMemoryRequirements2KHR, GetBufferMemoryRequirements2) \
    X(GetImageSparseMemoryRequirements2KHR, GetImageSparseMemoryRequirements2) \
    X(CmdSetLineStippleKHR, CmdSetLineStipple) \
    X(TrimCommandPoolKHR, TrimCommandPool) \
    X(GetDescriptorSetLayoutSupportKHR, GetDescriptorSetLayoutSupport) \
    X(GetDeviceBufferMemoryRequirementsKHR, GetDeviceBufferMemoryRequirements) \
    X(GetDeviceImageMemoryRequirementsKHR, GetDeviceImageMemoryRequirements) \
    X(GetDeviceImageSparseMemoryRequirementsKHR, GetDeviceImageSparseMemoryRequirements) \
    X(CmdBindIndexBuffer2KHR, CmdBindIndexBuffer2) \
    X(GetRenderingAreaGranularityKHR, GetRenderingAreaGranularity) \
    X(GetDeviceImageSubresourceLayoutKHR, GetDeviceImageSubresourceLayout) \
    X(GetImageSubresourceLayout2KHR, GetImageSubresourceLayout2) \
    X(CmdBindDescriptorSets2KHR, CmdBindDescriptorSets2) \
    X(CmdPushConstants2KHR, CmdPushConstants2) \
    X(CmdPushDescriptorSet2KHR, CmdPushDescriptorSet2) \
    X(CmdPushDescriptorSetWithTemplate2KHR, CmdPushDescriptorSetWithTemplate2) \
    X(CmdPushDescriptorSetKHR, CmdPushDescriptorSet) \
    X(CreateSamplerYcbcrConversionKHR, CreateSamplerYcbcrConversion) \
    X(DestroySamplerYcbcrConversionKHR, DestroySamplerYcbcrConversion) \
    X(CmdSetEvent2KHR, CmdSetEvent2) \
    X(CmdResetEvent2KHR, CmdResetEvent2) \
    X(CmdWaitEvents2KHR, CmdWaitEvents2) \
    X(CmdPipelineBarrier2KHR, CmdPipelineBarrier2) \
    X(CmdWriteTimestamp2KHR, CmdWriteTimestamp2) \
    X(QueueSubmit2KHR, QueueSubmit2) \
    X(GetSemaphoreCounterValueKHR, GetSemaphoreCounterValue) \
    X(WaitSemaphoresKHR, WaitSemaphores) \
    X(SignalSemaphoreKHR, SignalSemaphore) \
    X(CmdSetCullModeEXT, CmdSetCullMode) \
    X(CmdSetFrontFaceEXT, CmdSetFrontFace) \
    X(CmdSetPrimitiveTopologyEXT, CmdSetPrimitiveTopology) \
    X(CmdSetViewportWithCountEXT, CmdSetViewportWithCount) \
    X(CmdSetScissorWithCountEXT, CmdSetScissorWithCount) \
    X(CmdBindVertexBuffers2EXT, CmdBindVertexBuffers2) \
    X(CmdSetDepthTestEnableEXT, CmdSetDepthTestEnable) \
    X(CmdSetDepthWriteEnableEXT, CmdSetDepthWriteEnable) \
    X(CmdSetDepthCompareOpEXT, CmdSetDepthCompareOp) \
    X(CmdSetDepthBoundsTestEnableEXT, CmdSetDepthBoundsTestEnable) \
    X(CmdSetStencilTestEnableEXT, CmdSetStencilTestEnable) \
    X(CmdSetStencilOpEXT, CmdSetStencilOp) \
    X(CmdSetRasterizerDiscardEnableEXT, CmdSetRasterizerDiscardEnable) \
    X(CmdSetDepthBiasEnableEXT, CmdSetDepthBiasEnable) \
    X(CmdSetPrimitiveRestartEnableEXT, CmdSetPrimitiveRestartEnable) \
    X(ResetQueryPoolEXT, ResetQueryPool) \
    X(CmdSetLineStippleEXT, CmdSetLineStipple) \
    X(CreatePrivateDataSlotEXT, CreatePrivateDataSlot) \
    X(DestroyPrivateDataSlotEXT, DestroyPrivateDataSlot) \
    X(SetPrivateDataEXT, SetPrivateData) \
    X(GetPrivateDataEXT, GetPrivateData) \
    X(GetPhysicalDeviceToolPropertiesEXT, GetPhysicalDeviceToolProperties) \
    X(EnumeratePhysicalDeviceGroupsKHR, EnumeratePhysicalDeviceGroups) \
    X(GetPhysicalDeviceExternalFencePropertiesKHR, GetPhysicalDeviceExternalFenceProperties) \
    X(GetPhysicalDeviceExternalBufferPropertiesKHR, GetPhysicalDeviceExternalBufferProperties) \
    X(GetPhysicalDeviceExternalSemaphorePropertiesKHR, GetPhysicalDeviceExternalSemaphoreProperties) \
    X(GetPhysicalDeviceFeatures2KHR, GetPhysicalDeviceFeatures2) \
    X(GetPhysicalDeviceProperties2KHR, GetPhysicalDeviceProperties2) \
    X(GetPhysicalDeviceFormatProperties2KHR, GetPhysicalDeviceFormatProperties2) \
    X(GetPhysicalDeviceImageFormatProperties2KHR, GetPhysicalDeviceImageFormatProperties2) \
    X(GetPhysicalDeviceQueueFamilyProperties2KHR, GetPhysicalDeviceQueueFamilyProperties2) \
    X(GetPhysicalDeviceMemoryProperties2KHR, GetPhysicalDeviceMemoryProperties2) \
    X(GetPhysicalDeviceSparseImageFormatProperties2KHR, GetPhysicalDeviceSparseImageFormatProperties2) \

inline const char* const kDeviceExtensions[] = {
    "VK_KHR_16bit_storage",
    "VK_KHR_8bit_storage",
    "VK_KHR_bind_memory2",
    "VK_KHR_buffer_device_address",
    "VK_KHR_compute_shader_derivatives",
    "VK_KHR_copy_commands2",
    "VK_KHR_create_renderpass2",
    "VK_KHR_dedicated_allocation",
    "VK_KHR_depth_clamp_zero_one",
    "VK_KHR_depth_stencil_resolve",
    "VK_KHR_descriptor_update_template",
    "VK_KHR_device_group",
    "VK_KHR_draw_indirect_count",
    "VK_KHR_driver_properties",
    "VK_KHR_dynamic_rendering",
    "VK_KHR_dynamic_rendering_local_read",
    "VK_KHR_format_feature_flags2",
    "VK_KHR_fragment_shader_barycentric",
    "VK_KHR_fragment_shading_rate",
    "VK_KHR_get_memory_requirements2",
    "VK_KHR_global_priority",
    "VK_KHR_image_format_list",
    "VK_KHR_imageless_framebuffer",
    "VK_KHR_index_type_uint8",
    "VK_KHR_line_rasterization",
    "VK_KHR_load_store_op_none",
    "VK_KHR_maintenance1",
    "VK_KHR_maintenance2",
    "VK_KHR_maintenance3",
    "VK_KHR_maintenance4",
    "VK_KHR_maintenance5",
    "VK_KHR_maintenance6",
    "VK_KHR_multiview",
    "VK_KHR_pipeline_library",
    "VK_KHR_push_descriptor",
    "VK_KHR_relaxed_block_layout",
    "VK_KHR_robustness2",
    "VK_KHR_sampler_mirror_clamp_to_edge",
    "VK_KHR_sampler_ycbcr_conversion",
    "VK_KHR_separate_depth_stencil_layouts",
    "VK_KHR_shader_atomic_int64",
    "VK_KHR_shader_clock",
    "VK_KHR_shader_draw_parameters",
    "VK_KHR_shader_expect_assume",
    "VK_KHR_shader_float16_int8",
    "VK_KHR_shader_float_controls",
    "VK_KHR_shader_float_controls2",
    "VK_KHR_shader_integer_dot_product",
    "VK_KHR_shader_maximal_reconvergence",
    "VK_KHR_shader_non_semantic_info",
    "VK_KHR_shader_quad_control",
    "VK_KHR_shader_subgroup_extended_types",
    "VK_KHR_shader_subgroup_rotate",
    "VK_KHR_shader_subgroup_uniform_control_flow",
    "VK_KHR_shader_terminate_invocation",
    "VK_KHR_spirv_1_4",
    "VK_KHR_storage_buffer_storage_class",
    "VK_KHR_swapchain_mutable_format",
    "VK_KHR_synchronization2",
    "VK_KHR_timeline_semaphore",
    "VK_KHR_uniform_buffer_standard_layout",
    "VK_KHR_variable_pointers",
    "VK_KHR_vertex_attribute_divisor",
    "VK_KHR_vulkan_memory_model",
    "VK_KHR_workgroup_memory_explicit_layout",
    "VK_KHR_zero_initialize_workgroup_memory",
    "VK_EXT_4444_formats",
    "VK_EXT_attachment_feedback_loop_dynamic_state",
    "VK_EXT_attachment_feedback_loop_layout",
    "VK_EXT_border_color_swizzle",
    "VK_EXT_color_write_enable",
    "VK_EXT_conditional_rendering",
    "VK_EXT_conservative_rasterization",
    "VK_EXT_custom_border_color",
    "VK_EXT_depth_bias_control",
    "VK_EXT_depth_clamp_zero_one",
    "VK_EXT_depth_clip_control",
    "VK_EXT_depth_clip_enable",
    "VK_EXT_depth_range_unrestricted",
    "VK_EXT_descriptor_indexing",
    "VK_EXT_dynamic_rendering_unused_attachments",
    "VK_EXT_extended_dynamic_state",
    "VK_EXT_extended_dynamic_state2",
    "VK_EXT_extended_dynamic_state3",
    "VK_EXT_fragment_shader_interlock",
    "VK_EXT_global_priority",
    "VK_EXT_global_priority_query",
    "VK_EXT_graphics_pipeline_library",
    "VK_EXT_host_query_reset",
    "VK_EXT_image_2d_view_of_3d",
    "VK_EXT_image_robustness",
    "VK_EXT_image_sliced_view_of_3d",
    "VK_EXT_image_view_min_lod",
    "VK_EXT_index_type_uint8",
    "VK_EXT_inline_uniform_block",
    "VK_EXT_legacy_vertex_attributes",
    "VK_EXT_line_rasterization",
    "VK_EXT_load_store_op_none",
    "VK_EXT_memory_budget",
    "VK_EXT_memory_priority",
    "VK_EXT_multi_draw",
    "VK_EXT_multisampled_render_to_single_sampled",
    "VK_EXT_mutable_descriptor_type",
    "VK_EXT_nested_command_buffer",
    "VK_EXT_non_seamless_cube_map",
    "VK_EXT_pageable_device_local_memory",
    "VK_EXT_pipeline_creation_cache_control",
    "VK_EXT_pipeline_library_group_handles",
    "VK_EXT_pipeline_protected_access",
    "VK_EXT_pipeline_robustness",
    "VK_EXT_post_depth_coverage",
    "VK_EXT_primitive_topology_list_restart",
    "VK_EXT_primitives_generated_query",
    "VK_EXT_private_data",
    "VK_EXT_provoking_vertex",
    "VK_EXT_robustness2",
    "VK_EXT_sample_locations",
    "VK_EXT_sampler_filter_minmax",
    "VK_EXT_scalar_block_layout",
    "VK_EXT_separate_stencil_usage",
    "VK_EXT_shader_atomic_float",
    "VK_EXT_shader_atomic_float2",
    "VK_EXT_shader_demote_to_helper_invocation",
    "VK_EXT_shader_image_atomic_int64",
    "VK_EXT_shader_replicated_composites",
    "VK_EXT_shader_stencil_export",
    "VK_EXT_shader_subgroup_ballot",
    "VK_EXT_shader_subgroup_vote",
    "VK_EXT_shader_viewport_index_layer",
    "VK_EXT_subgroup_size_control",
    "VK_EXT_subpass_merge_feedback",
    "VK_EXT_texel_buffer_alignment",
    "VK_EXT_texture_compression_astc_hdr",
    "VK_EXT_tooling_info",
    "VK_EXT_transform_feedback",
    "VK_EXT_vertex_attribute_divisor",
    "VK_EXT_vertex_attribute_robustness",
    "VK_EXT_vertex_input_dynamic_state",
    "VK_EXT_ycbcr_2plane_444_formats",
    "VK_EXT_ycbcr_image_arrays",
};
inline const char* const kInstanceExtensions[] = {
    "VK_KHR_device_group_creation",
    "VK_KHR_external_fence_capabilities",
    "VK_KHR_external_memory_capabilities",
    "VK_KHR_external_semaphore_capabilities",
    "VK_KHR_get_physical_device_properties2",
    "VK_KHR_get_surface_capabilities2",
    "VK_KHR_surface",
    "VK_KHR_win32_surface",
    "VK_EXT_debug_utils",
    "VK_EXT_swapchain_colorspace",
};
