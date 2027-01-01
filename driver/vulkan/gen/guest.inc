// Written by driver/vulkan/generate.py from Khronos' vk.xml: do not change it by hand.
// Copyright 2015-2025 The Khronos Group Inc.
// SPDX-License-Identifier: Apache-2.0 OR MIT

// The Windows side of each call that is only carried. Included by guest.cpp.

void VKAPI_CALL pnt_vkGetPhysicalDeviceFeatures(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures* pFeatures) {
    Request c(Call::GetPhysicalDeviceFeatures);
    c.handle(physicalDevice);
    c.room(pFeatures, 1);
    if (!c.go()) return;
    c.back.list(pFeatures, 1);
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties) {
    Request c(Call::GetPhysicalDeviceFormatProperties);
    c.handle(physicalDevice);
    c.raw(format);
    c.room(pFormatProperties, 1);
    if (!c.go()) return;
    c.back.list(pFormatProperties, 1);
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* pImageFormatProperties) {
    Request c(Call::GetPhysicalDeviceImageFormatProperties);
    c.handle(physicalDevice);
    c.raw(format);
    c.raw(type);
    c.raw(tiling);
    c.raw(usage);
    c.raw(flags);
    c.room(pImageFormatProperties, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pImageFormatProperties, 1);
    return r;
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceQueueFamilyProperties(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties) {
    Request c(Call::GetPhysicalDeviceQueueFamilyProperties);
    c.handle(physicalDevice);
    c.count(pQueueFamilyPropertyCount);
    c.room(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
    if (!c.go()) return;
    c.back.count(pQueueFamilyPropertyCount);
    c.back.list(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceMemoryProperties(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties) {
    Request c(Call::GetPhysicalDeviceMemoryProperties);
    c.handle(physicalDevice);
    c.room(pMemoryProperties, 1);
    if (!c.go()) return;
    c.back.list(pMemoryProperties, 1);
}
VkResult VKAPI_CALL pnt_vkQueueSubmit(VkQueue queue, uint32_t submitCount, const VkSubmitInfo* pSubmits, VkFence fence) {
    Request c(Call::QueueSubmit);
    c.handle(queue);
    c.raw(submitCount);
    c.list(pSubmits, submitCount);
    c.raw(fence);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkQueueWaitIdle(VkQueue queue) {
    Request c(Call::QueueWaitIdle);
    c.handle(queue);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkDeviceWaitIdle(VkDevice device) {
    Request c(Call::DeviceWaitIdle);
    c.handle(device);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
void VKAPI_CALL pnt_vkGetDeviceMemoryCommitment(VkDevice device, VkDeviceMemory memory, VkDeviceSize* pCommittedMemoryInBytes) {
    Request c(Call::GetDeviceMemoryCommitment);
    c.handle(device);
    c.raw(memory);
    c.room(pCommittedMemoryInBytes, 1);
    if (!c.go()) return;
    c.back.list(pCommittedMemoryInBytes, 1);
}
VkResult VKAPI_CALL pnt_vkBindBufferMemory(VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    Request c(Call::BindBufferMemory);
    c.handle(device);
    c.raw(buffer);
    c.raw(memory);
    c.raw(memoryOffset);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkBindImageMemory(VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset) {
    Request c(Call::BindImageMemory);
    c.handle(device);
    c.raw(image);
    c.raw(memory);
    c.raw(memoryOffset);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
void VKAPI_CALL pnt_vkGetBufferMemoryRequirements(VkDevice device, VkBuffer buffer, VkMemoryRequirements* pMemoryRequirements) {
    Request c(Call::GetBufferMemoryRequirements);
    c.handle(device);
    c.raw(buffer);
    c.room(pMemoryRequirements, 1);
    if (!c.go()) return;
    c.back.list(pMemoryRequirements, 1);
}
void VKAPI_CALL pnt_vkGetImageMemoryRequirements(VkDevice device, VkImage image, VkMemoryRequirements* pMemoryRequirements) {
    Request c(Call::GetImageMemoryRequirements);
    c.handle(device);
    c.raw(image);
    c.room(pMemoryRequirements, 1);
    if (!c.go()) return;
    c.back.list(pMemoryRequirements, 1);
}
void VKAPI_CALL pnt_vkGetImageSparseMemoryRequirements(VkDevice device, VkImage image, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements* pSparseMemoryRequirements) {
    Request c(Call::GetImageSparseMemoryRequirements);
    c.handle(device);
    c.raw(image);
    c.count(pSparseMemoryRequirementCount);
    c.room(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    if (!c.go()) return;
    c.back.count(pSparseMemoryRequirementCount);
    c.back.list(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceSparseImageFormatProperties(VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples, VkImageUsageFlags usage, VkImageTiling tiling, uint32_t* pPropertyCount, VkSparseImageFormatProperties* pProperties) {
    Request c(Call::GetPhysicalDeviceSparseImageFormatProperties);
    c.handle(physicalDevice);
    c.raw(format);
    c.raw(type);
    c.raw(samples);
    c.raw(usage);
    c.raw(tiling);
    c.count(pPropertyCount);
    c.room(pProperties, (pPropertyCount ? *pPropertyCount : 0));
    if (!c.go()) return;
    c.back.count(pPropertyCount);
    c.back.list(pProperties, (pPropertyCount ? *pPropertyCount : 0));
}
VkResult VKAPI_CALL pnt_vkQueueBindSparse(VkQueue queue, uint32_t bindInfoCount, const VkBindSparseInfo* pBindInfo, VkFence fence) {
    Request c(Call::QueueBindSparse);
    c.handle(queue);
    c.raw(bindInfoCount);
    c.list(pBindInfo, bindInfoCount);
    c.raw(fence);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkCreateFence(VkDevice device, const VkFenceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence) {
    Request c(Call::CreateFence);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pFence, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pFence, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyFence(VkDevice device, VkFence fence, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyFence);
    c.handle(device);
    c.raw(fence);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkResetFences(VkDevice device, uint32_t fenceCount, const VkFence* pFences) {
    Request c(Call::ResetFences);
    c.handle(device);
    c.raw(fenceCount);
    c.list(pFences, fenceCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkGetFenceStatus(VkDevice device, VkFence fence) {
    Request c(Call::GetFenceStatus);
    c.handle(device);
    c.raw(fence);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkCreateSemaphore(VkDevice device, const VkSemaphoreCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSemaphore* pSemaphore) {
    Request c(Call::CreateSemaphore);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pSemaphore, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pSemaphore, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroySemaphore(VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroySemaphore);
    c.handle(device);
    c.raw(semaphore);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateEvent(VkDevice device, const VkEventCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkEvent* pEvent) {
    Request c(Call::CreateEvent);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pEvent, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pEvent, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyEvent(VkDevice device, VkEvent event, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyEvent);
    c.handle(device);
    c.raw(event);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkGetEventStatus(VkDevice device, VkEvent event) {
    Request c(Call::GetEventStatus);
    c.handle(device);
    c.raw(event);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkSetEvent(VkDevice device, VkEvent event) {
    Request c(Call::SetEvent);
    c.handle(device);
    c.raw(event);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkResetEvent(VkDevice device, VkEvent event) {
    Request c(Call::ResetEvent);
    c.handle(device);
    c.raw(event);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkCreateQueryPool(VkDevice device, const VkQueryPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkQueryPool* pQueryPool) {
    Request c(Call::CreateQueryPool);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pQueryPool, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pQueryPool, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyQueryPool(VkDevice device, VkQueryPool queryPool, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyQueryPool);
    c.handle(device);
    c.raw(queryPool);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkGetQueryPoolResults(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, size_t dataSize, void* pData, VkDeviceSize stride, VkQueryResultFlags flags) {
    Request c(Call::GetQueryPoolResults);
    c.handle(device);
    c.raw(queryPool);
    c.raw(firstQuery);
    c.raw(queryCount);
    c.size(dataSize);
    c.room(pData, dataSize);
    c.raw(stride);
    c.raw(flags);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.bytes(pData, dataSize);
    return r;
}
VkResult VKAPI_CALL pnt_vkCreateBuffer(VkDevice device, const VkBufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBuffer* pBuffer) {
    Request c(Call::CreateBuffer);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pBuffer, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pBuffer, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyBuffer(VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyBuffer);
    c.handle(device);
    c.raw(buffer);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateBufferView(VkDevice device, const VkBufferViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBufferView* pView) {
    Request c(Call::CreateBufferView);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pView, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pView, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyBufferView(VkDevice device, VkBufferView bufferView, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyBufferView);
    c.handle(device);
    c.raw(bufferView);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateImage(VkDevice device, const VkImageCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImage* pImage) {
    Request c(Call::CreateImage);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pImage, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pImage, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyImage(VkDevice device, VkImage image, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyImage);
    c.handle(device);
    c.raw(image);
    if (!c.go()) return;
}
void VKAPI_CALL pnt_vkGetImageSubresourceLayout(VkDevice device, VkImage image, const VkImageSubresource* pSubresource, VkSubresourceLayout* pLayout) {
    Request c(Call::GetImageSubresourceLayout);
    c.handle(device);
    c.raw(image);
    c.list(pSubresource, 1);
    c.room(pLayout, 1);
    if (!c.go()) return;
    c.back.list(pLayout, 1);
}
VkResult VKAPI_CALL pnt_vkCreateImageView(VkDevice device, const VkImageViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImageView* pView) {
    Request c(Call::CreateImageView);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pView, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pView, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyImageView(VkDevice device, VkImageView imageView, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyImageView);
    c.handle(device);
    c.raw(imageView);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateShaderModule(VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderModule* pShaderModule) {
    Request c(Call::CreateShaderModule);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pShaderModule, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pShaderModule, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyShaderModule(VkDevice device, VkShaderModule shaderModule, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyShaderModule);
    c.handle(device);
    c.raw(shaderModule);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreatePipelineCache(VkDevice device, const VkPipelineCacheCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineCache* pPipelineCache) {
    Request c(Call::CreatePipelineCache);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pPipelineCache, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pPipelineCache, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyPipelineCache(VkDevice device, VkPipelineCache pipelineCache, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyPipelineCache);
    c.handle(device);
    c.raw(pipelineCache);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkGetPipelineCacheData(VkDevice device, VkPipelineCache pipelineCache, size_t* pDataSize, void* pData) {
    Request c(Call::GetPipelineCacheData);
    c.handle(device);
    c.raw(pipelineCache);
    c.count(pDataSize);
    c.room(pData, (pDataSize ? *pDataSize : 0));
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.count(pDataSize);
    c.back.bytes(pData, (pDataSize ? *pDataSize : 0));
    return r;
}
VkResult VKAPI_CALL pnt_vkMergePipelineCaches(VkDevice device, VkPipelineCache dstCache, uint32_t srcCacheCount, const VkPipelineCache* pSrcCaches) {
    Request c(Call::MergePipelineCaches);
    c.handle(device);
    c.raw(dstCache);
    c.raw(srcCacheCount);
    c.list(pSrcCaches, srcCacheCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkCreateGraphicsPipelines(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkGraphicsPipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines) {
    Request c(Call::CreateGraphicsPipelines);
    c.handle(device);
    c.raw(pipelineCache);
    c.raw(createInfoCount);
    c.list(pCreateInfos, createInfoCount);
    c.room(pPipelines, createInfoCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pPipelines, createInfoCount);
    return r;
}
VkResult VKAPI_CALL pnt_vkCreateComputePipelines(VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkComputePipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines) {
    Request c(Call::CreateComputePipelines);
    c.handle(device);
    c.raw(pipelineCache);
    c.raw(createInfoCount);
    c.list(pCreateInfos, createInfoCount);
    c.room(pPipelines, createInfoCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pPipelines, createInfoCount);
    return r;
}
void VKAPI_CALL pnt_vkDestroyPipeline(VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyPipeline);
    c.handle(device);
    c.raw(pipeline);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreatePipelineLayout(VkDevice device, const VkPipelineLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineLayout* pPipelineLayout) {
    Request c(Call::CreatePipelineLayout);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pPipelineLayout, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pPipelineLayout, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyPipelineLayout(VkDevice device, VkPipelineLayout pipelineLayout, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyPipelineLayout);
    c.handle(device);
    c.raw(pipelineLayout);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateSampler(VkDevice device, const VkSamplerCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSampler* pSampler) {
    Request c(Call::CreateSampler);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pSampler, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pSampler, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroySampler(VkDevice device, VkSampler sampler, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroySampler);
    c.handle(device);
    c.raw(sampler);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateDescriptorSetLayout(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorSetLayout* pSetLayout) {
    Request c(Call::CreateDescriptorSetLayout);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pSetLayout, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pSetLayout, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyDescriptorSetLayout(VkDevice device, VkDescriptorSetLayout descriptorSetLayout, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyDescriptorSetLayout);
    c.handle(device);
    c.raw(descriptorSetLayout);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateDescriptorPool(VkDevice device, const VkDescriptorPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorPool* pDescriptorPool) {
    Request c(Call::CreateDescriptorPool);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pDescriptorPool, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pDescriptorPool, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyDescriptorPool(VkDevice device, VkDescriptorPool descriptorPool, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyDescriptorPool);
    c.handle(device);
    c.raw(descriptorPool);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkResetDescriptorPool(VkDevice device, VkDescriptorPool descriptorPool, VkDescriptorPoolResetFlags flags) {
    Request c(Call::ResetDescriptorPool);
    c.handle(device);
    c.raw(descriptorPool);
    c.raw(flags);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkAllocateDescriptorSets(VkDevice device, const VkDescriptorSetAllocateInfo* pAllocateInfo, VkDescriptorSet* pDescriptorSets) {
    Request c(Call::AllocateDescriptorSets);
    c.handle(device);
    c.list(pAllocateInfo, 1);
    c.room(pDescriptorSets, pAllocateInfo->descriptorSetCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pDescriptorSets, pAllocateInfo->descriptorSetCount);
    return r;
}
VkResult VKAPI_CALL pnt_vkFreeDescriptorSets(VkDevice device, VkDescriptorPool descriptorPool, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets) {
    Request c(Call::FreeDescriptorSets);
    c.handle(device);
    c.raw(descriptorPool);
    c.raw(descriptorSetCount);
    c.list(pDescriptorSets, descriptorSetCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
void VKAPI_CALL pnt_vkUpdateDescriptorSets(VkDevice device, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites, uint32_t descriptorCopyCount, const VkCopyDescriptorSet* pDescriptorCopies) {
    Request c(Call::UpdateDescriptorSets);
    c.handle(device);
    c.raw(descriptorWriteCount);
    c.list(pDescriptorWrites, descriptorWriteCount);
    c.raw(descriptorCopyCount);
    c.list(pDescriptorCopies, descriptorCopyCount);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateFramebuffer(VkDevice device, const VkFramebufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFramebuffer* pFramebuffer) {
    Request c(Call::CreateFramebuffer);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pFramebuffer, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pFramebuffer, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyFramebuffer(VkDevice device, VkFramebuffer framebuffer, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyFramebuffer);
    c.handle(device);
    c.raw(framebuffer);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateRenderPass(VkDevice device, const VkRenderPassCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass) {
    Request c(Call::CreateRenderPass);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pRenderPass, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pRenderPass, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroyRenderPass(VkDevice device, VkRenderPass renderPass, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroyRenderPass);
    c.handle(device);
    c.raw(renderPass);
    if (!c.go()) return;
}
void VKAPI_CALL pnt_vkGetRenderAreaGranularity(VkDevice device, VkRenderPass renderPass, VkExtent2D* pGranularity) {
    Request c(Call::GetRenderAreaGranularity);
    c.handle(device);
    c.raw(renderPass);
    c.room(pGranularity, 1);
    if (!c.go()) return;
    c.back.list(pGranularity, 1);
}
VkResult VKAPI_CALL pnt_vkCreateCommandPool(VkDevice device, const VkCommandPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCommandPool* pCommandPool) {
    Request c(Call::CreateCommandPool);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pCommandPool, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pCommandPool, 1);
    return r;
}
VkResult VKAPI_CALL pnt_vkResetCommandPool(VkDevice device, VkCommandPool commandPool, VkCommandPoolResetFlags flags) {
    Request c(Call::ResetCommandPool);
    c.handle(device);
    c.raw(commandPool);
    c.raw(flags);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkResetCommandBuffer(VkCommandBuffer commandBuffer, VkCommandBufferResetFlags flags) {
    Request c(Call::ResetCommandBuffer);
    c.handle(commandBuffer);
    c.raw(flags);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
void VKAPI_CALL pnt_vkCmdBindPipeline(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline) {
    Record c(commandBuffer, Call::CmdBindPipeline);
    c.raw(pipelineBindPoint);
    c.raw(pipeline);
}
void VKAPI_CALL pnt_vkCmdSetViewport(VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewport* pViewports) {
    Record c(commandBuffer, Call::CmdSetViewport);
    c.raw(firstViewport);
    c.raw(viewportCount);
    c.list(pViewports, viewportCount);
}
void VKAPI_CALL pnt_vkCmdSetScissor(VkCommandBuffer commandBuffer, uint32_t firstScissor, uint32_t scissorCount, const VkRect2D* pScissors) {
    Record c(commandBuffer, Call::CmdSetScissor);
    c.raw(firstScissor);
    c.raw(scissorCount);
    c.list(pScissors, scissorCount);
}
void VKAPI_CALL pnt_vkCmdSetLineWidth(VkCommandBuffer commandBuffer, float lineWidth) {
    Record c(commandBuffer, Call::CmdSetLineWidth);
    c.raw(lineWidth);
}
void VKAPI_CALL pnt_vkCmdSetDepthBias(VkCommandBuffer commandBuffer, float depthBiasConstantFactor, float depthBiasClamp, float depthBiasSlopeFactor) {
    Record c(commandBuffer, Call::CmdSetDepthBias);
    c.raw(depthBiasConstantFactor);
    c.raw(depthBiasClamp);
    c.raw(depthBiasSlopeFactor);
}
void VKAPI_CALL pnt_vkCmdSetBlendConstants(VkCommandBuffer commandBuffer, const float* blendConstants) {
    Record c(commandBuffer, Call::CmdSetBlendConstants);
    c.list(blendConstants, 4);
}
void VKAPI_CALL pnt_vkCmdSetDepthBounds(VkCommandBuffer commandBuffer, float minDepthBounds, float maxDepthBounds) {
    Record c(commandBuffer, Call::CmdSetDepthBounds);
    c.raw(minDepthBounds);
    c.raw(maxDepthBounds);
}
void VKAPI_CALL pnt_vkCmdSetStencilCompareMask(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t compareMask) {
    Record c(commandBuffer, Call::CmdSetStencilCompareMask);
    c.raw(faceMask);
    c.raw(compareMask);
}
void VKAPI_CALL pnt_vkCmdSetStencilWriteMask(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t writeMask) {
    Record c(commandBuffer, Call::CmdSetStencilWriteMask);
    c.raw(faceMask);
    c.raw(writeMask);
}
void VKAPI_CALL pnt_vkCmdSetStencilReference(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t reference) {
    Record c(commandBuffer, Call::CmdSetStencilReference);
    c.raw(faceMask);
    c.raw(reference);
}
void VKAPI_CALL pnt_vkCmdBindDescriptorSets(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets, uint32_t dynamicOffsetCount, const uint32_t* pDynamicOffsets) {
    Record c(commandBuffer, Call::CmdBindDescriptorSets);
    c.raw(pipelineBindPoint);
    c.raw(layout);
    c.raw(firstSet);
    c.raw(descriptorSetCount);
    c.list(pDescriptorSets, descriptorSetCount);
    c.raw(dynamicOffsetCount);
    c.list(pDynamicOffsets, dynamicOffsetCount);
}
void VKAPI_CALL pnt_vkCmdBindIndexBuffer(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkIndexType indexType) {
    Record c(commandBuffer, Call::CmdBindIndexBuffer);
    c.raw(buffer);
    c.raw(offset);
    c.raw(indexType);
}
void VKAPI_CALL pnt_vkCmdBindVertexBuffers(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets) {
    Record c(commandBuffer, Call::CmdBindVertexBuffers);
    c.raw(firstBinding);
    c.raw(bindingCount);
    c.list(pBuffers, bindingCount);
    c.list(pOffsets, bindingCount);
}
void VKAPI_CALL pnt_vkCmdDraw(VkCommandBuffer commandBuffer, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) {
    Record c(commandBuffer, Call::CmdDraw);
    c.raw(vertexCount);
    c.raw(instanceCount);
    c.raw(firstVertex);
    c.raw(firstInstance);
}
void VKAPI_CALL pnt_vkCmdDrawIndexed(VkCommandBuffer commandBuffer, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance) {
    Record c(commandBuffer, Call::CmdDrawIndexed);
    c.raw(indexCount);
    c.raw(instanceCount);
    c.raw(firstIndex);
    c.raw(vertexOffset);
    c.raw(firstInstance);
}
void VKAPI_CALL pnt_vkCmdDrawIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride) {
    Record c(commandBuffer, Call::CmdDrawIndirect);
    c.raw(buffer);
    c.raw(offset);
    c.raw(drawCount);
    c.raw(stride);
}
void VKAPI_CALL pnt_vkCmdDrawIndexedIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride) {
    Record c(commandBuffer, Call::CmdDrawIndexedIndirect);
    c.raw(buffer);
    c.raw(offset);
    c.raw(drawCount);
    c.raw(stride);
}
void VKAPI_CALL pnt_vkCmdDispatch(VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ) {
    Record c(commandBuffer, Call::CmdDispatch);
    c.raw(groupCountX);
    c.raw(groupCountY);
    c.raw(groupCountZ);
}
void VKAPI_CALL pnt_vkCmdDispatchIndirect(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset) {
    Record c(commandBuffer, Call::CmdDispatchIndirect);
    c.raw(buffer);
    c.raw(offset);
}
void VKAPI_CALL pnt_vkCmdCopyBuffer(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferCopy* pRegions) {
    Record c(commandBuffer, Call::CmdCopyBuffer);
    c.raw(srcBuffer);
    c.raw(dstBuffer);
    c.raw(regionCount);
    c.list(pRegions, regionCount);
}
void VKAPI_CALL pnt_vkCmdCopyImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageCopy* pRegions) {
    Record c(commandBuffer, Call::CmdCopyImage);
    c.raw(srcImage);
    c.layout(srcImageLayout);
    c.raw(dstImage);
    c.layout(dstImageLayout);
    c.raw(regionCount);
    c.list(pRegions, regionCount);
}
void VKAPI_CALL pnt_vkCmdBlitImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageBlit* pRegions, VkFilter filter) {
    Record c(commandBuffer, Call::CmdBlitImage);
    c.raw(srcImage);
    c.layout(srcImageLayout);
    c.raw(dstImage);
    c.layout(dstImageLayout);
    c.raw(regionCount);
    c.list(pRegions, regionCount);
    c.raw(filter);
}
void VKAPI_CALL pnt_vkCmdCopyBufferToImage(VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkBufferImageCopy* pRegions) {
    Record c(commandBuffer, Call::CmdCopyBufferToImage);
    c.raw(srcBuffer);
    c.raw(dstImage);
    c.layout(dstImageLayout);
    c.raw(regionCount);
    c.list(pRegions, regionCount);
}
void VKAPI_CALL pnt_vkCmdCopyImageToBuffer(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferImageCopy* pRegions) {
    Record c(commandBuffer, Call::CmdCopyImageToBuffer);
    c.raw(srcImage);
    c.layout(srcImageLayout);
    c.raw(dstBuffer);
    c.raw(regionCount);
    c.list(pRegions, regionCount);
}
void VKAPI_CALL pnt_vkCmdUpdateBuffer(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize dataSize, const void* pData) {
    Record c(commandBuffer, Call::CmdUpdateBuffer);
    c.raw(dstBuffer);
    c.raw(dstOffset);
    c.raw(dataSize);
    c.bytes(pData, dataSize);
}
void VKAPI_CALL pnt_vkCmdFillBuffer(VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize size, uint32_t data) {
    Record c(commandBuffer, Call::CmdFillBuffer);
    c.raw(dstBuffer);
    c.raw(dstOffset);
    c.raw(size);
    c.raw(data);
}
void VKAPI_CALL pnt_vkCmdClearColorImage(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearColorValue* pColor, uint32_t rangeCount, const VkImageSubresourceRange* pRanges) {
    Record c(commandBuffer, Call::CmdClearColorImage);
    c.raw(image);
    c.layout(imageLayout);
    c.list(pColor, 1);
    c.raw(rangeCount);
    c.list(pRanges, rangeCount);
}
void VKAPI_CALL pnt_vkCmdClearDepthStencilImage(VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearDepthStencilValue* pDepthStencil, uint32_t rangeCount, const VkImageSubresourceRange* pRanges) {
    Record c(commandBuffer, Call::CmdClearDepthStencilImage);
    c.raw(image);
    c.layout(imageLayout);
    c.list(pDepthStencil, 1);
    c.raw(rangeCount);
    c.list(pRanges, rangeCount);
}
void VKAPI_CALL pnt_vkCmdClearAttachments(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkClearAttachment* pAttachments, uint32_t rectCount, const VkClearRect* pRects) {
    Record c(commandBuffer, Call::CmdClearAttachments);
    c.raw(attachmentCount);
    c.list(pAttachments, attachmentCount);
    c.raw(rectCount);
    c.list(pRects, rectCount);
}
void VKAPI_CALL pnt_vkCmdResolveImage(VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageResolve* pRegions) {
    Record c(commandBuffer, Call::CmdResolveImage);
    c.raw(srcImage);
    c.layout(srcImageLayout);
    c.raw(dstImage);
    c.layout(dstImageLayout);
    c.raw(regionCount);
    c.list(pRegions, regionCount);
}
void VKAPI_CALL pnt_vkCmdSetEvent(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask) {
    Record c(commandBuffer, Call::CmdSetEvent);
    c.raw(event);
    c.raw(stageMask);
}
void VKAPI_CALL pnt_vkCmdResetEvent(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask) {
    Record c(commandBuffer, Call::CmdResetEvent);
    c.raw(event);
    c.raw(stageMask);
}
void VKAPI_CALL pnt_vkCmdWaitEvents(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers) {
    Record c(commandBuffer, Call::CmdWaitEvents);
    c.raw(eventCount);
    c.list(pEvents, eventCount);
    c.raw(srcStageMask);
    c.raw(dstStageMask);
    c.raw(memoryBarrierCount);
    c.list(pMemoryBarriers, memoryBarrierCount);
    c.raw(bufferMemoryBarrierCount);
    c.list(pBufferMemoryBarriers, bufferMemoryBarrierCount);
    c.raw(imageMemoryBarrierCount);
    c.list(pImageMemoryBarriers, imageMemoryBarrierCount);
}
void VKAPI_CALL pnt_vkCmdPipelineBarrier(VkCommandBuffer commandBuffer, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, VkDependencyFlags dependencyFlags, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers) {
    Record c(commandBuffer, Call::CmdPipelineBarrier);
    c.raw(srcStageMask);
    c.raw(dstStageMask);
    c.raw(dependencyFlags);
    c.raw(memoryBarrierCount);
    c.list(pMemoryBarriers, memoryBarrierCount);
    c.raw(bufferMemoryBarrierCount);
    c.list(pBufferMemoryBarriers, bufferMemoryBarrierCount);
    c.raw(imageMemoryBarrierCount);
    c.list(pImageMemoryBarriers, imageMemoryBarrierCount);
}
void VKAPI_CALL pnt_vkCmdBeginQuery(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags) {
    Record c(commandBuffer, Call::CmdBeginQuery);
    c.raw(queryPool);
    c.raw(query);
    c.raw(flags);
}
void VKAPI_CALL pnt_vkCmdEndQuery(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query) {
    Record c(commandBuffer, Call::CmdEndQuery);
    c.raw(queryPool);
    c.raw(query);
}
void VKAPI_CALL pnt_vkCmdResetQueryPool(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount) {
    Record c(commandBuffer, Call::CmdResetQueryPool);
    c.raw(queryPool);
    c.raw(firstQuery);
    c.raw(queryCount);
}
void VKAPI_CALL pnt_vkCmdWriteTimestamp(VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkQueryPool queryPool, uint32_t query) {
    Record c(commandBuffer, Call::CmdWriteTimestamp);
    c.raw(pipelineStage);
    c.raw(queryPool);
    c.raw(query);
}
void VKAPI_CALL pnt_vkCmdCopyQueryPoolResults(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize stride, VkQueryResultFlags flags) {
    Record c(commandBuffer, Call::CmdCopyQueryPoolResults);
    c.raw(queryPool);
    c.raw(firstQuery);
    c.raw(queryCount);
    c.raw(dstBuffer);
    c.raw(dstOffset);
    c.raw(stride);
    c.raw(flags);
}
void VKAPI_CALL pnt_vkCmdPushConstants(VkCommandBuffer commandBuffer, VkPipelineLayout layout, VkShaderStageFlags stageFlags, uint32_t offset, uint32_t size, const void* pValues) {
    Record c(commandBuffer, Call::CmdPushConstants);
    c.raw(layout);
    c.raw(stageFlags);
    c.raw(offset);
    c.raw(size);
    c.bytes(pValues, size);
}
void VKAPI_CALL pnt_vkCmdBeginRenderPass(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, VkSubpassContents contents) {
    Record c(commandBuffer, Call::CmdBeginRenderPass);
    c.list(pRenderPassBegin, 1);
    c.raw(contents);
}
void VKAPI_CALL pnt_vkCmdNextSubpass(VkCommandBuffer commandBuffer, VkSubpassContents contents) {
    Record c(commandBuffer, Call::CmdNextSubpass);
    c.raw(contents);
}
void VKAPI_CALL pnt_vkCmdEndRenderPass(VkCommandBuffer commandBuffer) {
    Record c(commandBuffer, Call::CmdEndRenderPass);
}
void VKAPI_CALL pnt_vkCmdExecuteCommands(VkCommandBuffer commandBuffer, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers) {
    Record c(commandBuffer, Call::CmdExecuteCommands);
    c.raw(commandBufferCount);
    c.list(pCommandBuffers, commandBufferCount);
}
VkResult VKAPI_CALL pnt_vkBindBufferMemory2(VkDevice device, uint32_t bindInfoCount, const VkBindBufferMemoryInfo* pBindInfos) {
    Request c(Call::BindBufferMemory2);
    c.handle(device);
    c.raw(bindInfoCount);
    c.list(pBindInfos, bindInfoCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkBindImageMemory2(VkDevice device, uint32_t bindInfoCount, const VkBindImageMemoryInfo* pBindInfos) {
    Request c(Call::BindImageMemory2);
    c.handle(device);
    c.raw(bindInfoCount);
    c.list(pBindInfos, bindInfoCount);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
void VKAPI_CALL pnt_vkGetDeviceGroupPeerMemoryFeatures(VkDevice device, uint32_t heapIndex, uint32_t localDeviceIndex, uint32_t remoteDeviceIndex, VkPeerMemoryFeatureFlags* pPeerMemoryFeatures) {
    Request c(Call::GetDeviceGroupPeerMemoryFeatures);
    c.handle(device);
    c.raw(heapIndex);
    c.raw(localDeviceIndex);
    c.raw(remoteDeviceIndex);
    c.room(pPeerMemoryFeatures, 1);
    if (!c.go()) return;
    c.back.list(pPeerMemoryFeatures, 1);
}
void VKAPI_CALL pnt_vkCmdSetDeviceMask(VkCommandBuffer commandBuffer, uint32_t deviceMask) {
    Record c(commandBuffer, Call::CmdSetDeviceMask);
    c.raw(deviceMask);
}
void VKAPI_CALL pnt_vkCmdDispatchBase(VkCommandBuffer commandBuffer, uint32_t baseGroupX, uint32_t baseGroupY, uint32_t baseGroupZ, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ) {
    Record c(commandBuffer, Call::CmdDispatchBase);
    c.raw(baseGroupX);
    c.raw(baseGroupY);
    c.raw(baseGroupZ);
    c.raw(groupCountX);
    c.raw(groupCountY);
    c.raw(groupCountZ);
}
void VKAPI_CALL pnt_vkGetImageMemoryRequirements2(VkDevice device, const VkImageMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements) {
    Request c(Call::GetImageMemoryRequirements2);
    c.handle(device);
    c.list(pInfo, 1);
    c.room(pMemoryRequirements, 1);
    if (!c.go()) return;
    c.back.list(pMemoryRequirements, 1);
}
void VKAPI_CALL pnt_vkGetBufferMemoryRequirements2(VkDevice device, const VkBufferMemoryRequirementsInfo2* pInfo, VkMemoryRequirements2* pMemoryRequirements) {
    Request c(Call::GetBufferMemoryRequirements2);
    c.handle(device);
    c.list(pInfo, 1);
    c.room(pMemoryRequirements, 1);
    if (!c.go()) return;
    c.back.list(pMemoryRequirements, 1);
}
void VKAPI_CALL pnt_vkGetImageSparseMemoryRequirements2(VkDevice device, const VkImageSparseMemoryRequirementsInfo2* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements) {
    Request c(Call::GetImageSparseMemoryRequirements2);
    c.handle(device);
    c.list(pInfo, 1);
    c.count(pSparseMemoryRequirementCount);
    c.room(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    if (!c.go()) return;
    c.back.count(pSparseMemoryRequirementCount);
    c.back.list(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceFeatures2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures2* pFeatures) {
    Request c(Call::GetPhysicalDeviceFeatures2);
    c.handle(physicalDevice);
    c.room(pFeatures, 1);
    if (!c.go()) return;
    c.back.list(pFeatures, 1);
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceFormatProperties2(VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties2* pFormatProperties) {
    Request c(Call::GetPhysicalDeviceFormatProperties2);
    c.handle(physicalDevice);
    c.raw(format);
    c.room(pFormatProperties, 1);
    if (!c.go()) return;
    c.back.list(pFormatProperties, 1);
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceImageFormatProperties2(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceImageFormatInfo2* pImageFormatInfo, VkImageFormatProperties2* pImageFormatProperties) {
    Request c(Call::GetPhysicalDeviceImageFormatProperties2);
    c.handle(physicalDevice);
    c.list(pImageFormatInfo, 1);
    c.room(pImageFormatProperties, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pImageFormatProperties, 1);
    return r;
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceQueueFamilyProperties2(VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties2* pQueueFamilyProperties) {
    Request c(Call::GetPhysicalDeviceQueueFamilyProperties2);
    c.handle(physicalDevice);
    c.count(pQueueFamilyPropertyCount);
    c.room(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
    if (!c.go()) return;
    c.back.count(pQueueFamilyPropertyCount);
    c.back.list(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceMemoryProperties2(VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties2* pMemoryProperties) {
    Request c(Call::GetPhysicalDeviceMemoryProperties2);
    c.handle(physicalDevice);
    c.room(pMemoryProperties, 1);
    if (!c.go()) return;
    c.back.list(pMemoryProperties, 1);
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceSparseImageFormatProperties2(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceSparseImageFormatInfo2* pFormatInfo, uint32_t* pPropertyCount, VkSparseImageFormatProperties2* pProperties) {
    Request c(Call::GetPhysicalDeviceSparseImageFormatProperties2);
    c.handle(physicalDevice);
    c.list(pFormatInfo, 1);
    c.count(pPropertyCount);
    c.room(pProperties, (pPropertyCount ? *pPropertyCount : 0));
    if (!c.go()) return;
    c.back.count(pPropertyCount);
    c.back.list(pProperties, (pPropertyCount ? *pPropertyCount : 0));
}
void VKAPI_CALL pnt_vkTrimCommandPool(VkDevice device, VkCommandPool commandPool, VkCommandPoolTrimFlags flags) {
    Request c(Call::TrimCommandPool);
    c.handle(device);
    c.raw(commandPool);
    c.raw(flags);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkCreateSamplerYcbcrConversion(VkDevice device, const VkSamplerYcbcrConversionCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSamplerYcbcrConversion* pYcbcrConversion) {
    Request c(Call::CreateSamplerYcbcrConversion);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pYcbcrConversion, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pYcbcrConversion, 1);
    return r;
}
void VKAPI_CALL pnt_vkDestroySamplerYcbcrConversion(VkDevice device, VkSamplerYcbcrConversion ycbcrConversion, const VkAllocationCallbacks* pAllocator) {
    Request c(Call::DestroySamplerYcbcrConversion);
    c.handle(device);
    c.raw(ycbcrConversion);
    if (!c.go()) return;
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceExternalBufferProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalBufferInfo* pExternalBufferInfo, VkExternalBufferProperties* pExternalBufferProperties) {
    Request c(Call::GetPhysicalDeviceExternalBufferProperties);
    c.handle(physicalDevice);
    c.list(pExternalBufferInfo, 1);
    c.room(pExternalBufferProperties, 1);
    if (!c.go()) return;
    c.back.list(pExternalBufferProperties, 1);
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceExternalFenceProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalFenceInfo* pExternalFenceInfo, VkExternalFenceProperties* pExternalFenceProperties) {
    Request c(Call::GetPhysicalDeviceExternalFenceProperties);
    c.handle(physicalDevice);
    c.list(pExternalFenceInfo, 1);
    c.room(pExternalFenceProperties, 1);
    if (!c.go()) return;
    c.back.list(pExternalFenceProperties, 1);
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceExternalSemaphoreProperties(VkPhysicalDevice physicalDevice, const VkPhysicalDeviceExternalSemaphoreInfo* pExternalSemaphoreInfo, VkExternalSemaphoreProperties* pExternalSemaphoreProperties) {
    Request c(Call::GetPhysicalDeviceExternalSemaphoreProperties);
    c.handle(physicalDevice);
    c.list(pExternalSemaphoreInfo, 1);
    c.room(pExternalSemaphoreProperties, 1);
    if (!c.go()) return;
    c.back.list(pExternalSemaphoreProperties, 1);
}
void VKAPI_CALL pnt_vkGetDescriptorSetLayoutSupport(VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, VkDescriptorSetLayoutSupport* pSupport) {
    Request c(Call::GetDescriptorSetLayoutSupport);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pSupport, 1);
    if (!c.go()) return;
    c.back.list(pSupport, 1);
}
void VKAPI_CALL pnt_vkCmdDrawIndirectCount(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride) {
    Record c(commandBuffer, Call::CmdDrawIndirectCount);
    c.raw(buffer);
    c.raw(offset);
    c.raw(countBuffer);
    c.raw(countBufferOffset);
    c.raw(maxDrawCount);
    c.raw(stride);
}
void VKAPI_CALL pnt_vkCmdDrawIndexedIndirectCount(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t maxDrawCount, uint32_t stride) {
    Record c(commandBuffer, Call::CmdDrawIndexedIndirectCount);
    c.raw(buffer);
    c.raw(offset);
    c.raw(countBuffer);
    c.raw(countBufferOffset);
    c.raw(maxDrawCount);
    c.raw(stride);
}
VkResult VKAPI_CALL pnt_vkCreateRenderPass2(VkDevice device, const VkRenderPassCreateInfo2* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass) {
    Request c(Call::CreateRenderPass2);
    c.handle(device);
    c.list(pCreateInfo, 1);
    c.room(pRenderPass, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pRenderPass, 1);
    return r;
}
void VKAPI_CALL pnt_vkCmdBeginRenderPass2(VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, const VkSubpassBeginInfo* pSubpassBeginInfo) {
    Record c(commandBuffer, Call::CmdBeginRenderPass2);
    c.list(pRenderPassBegin, 1);
    c.list(pSubpassBeginInfo, 1);
}
void VKAPI_CALL pnt_vkCmdNextSubpass2(VkCommandBuffer commandBuffer, const VkSubpassBeginInfo* pSubpassBeginInfo, const VkSubpassEndInfo* pSubpassEndInfo) {
    Record c(commandBuffer, Call::CmdNextSubpass2);
    c.list(pSubpassBeginInfo, 1);
    c.list(pSubpassEndInfo, 1);
}
void VKAPI_CALL pnt_vkCmdEndRenderPass2(VkCommandBuffer commandBuffer, const VkSubpassEndInfo* pSubpassEndInfo) {
    Record c(commandBuffer, Call::CmdEndRenderPass2);
    c.list(pSubpassEndInfo, 1);
}
void VKAPI_CALL pnt_vkResetQueryPool(VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount) {
    Request c(Call::ResetQueryPool);
    c.handle(device);
    c.raw(queryPool);
    c.raw(firstQuery);
    c.raw(queryCount);
    if (!c.go()) return;
}
VkResult VKAPI_CALL pnt_vkGetSemaphoreCounterValue(VkDevice device, VkSemaphore semaphore, uint64_t* pValue) {
    Request c(Call::GetSemaphoreCounterValue);
    c.handle(device);
    c.raw(semaphore);
    c.room(pValue, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.list(pValue, 1);
    return r;
}
VkResult VKAPI_CALL pnt_vkSignalSemaphore(VkDevice device, const VkSemaphoreSignalInfo* pSignalInfo) {
    Request c(Call::SignalSemaphore);
    c.handle(device);
    c.list(pSignalInfo, 1);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
VkDeviceAddress VKAPI_CALL pnt_vkGetBufferDeviceAddress(VkDevice device, const VkBufferDeviceAddressInfo* pInfo) {
    Request c(Call::GetBufferDeviceAddress);
    c.handle(device);
    c.list(pInfo, 1);
    if (!c.go()) return lost<VkDeviceAddress>();
    VkDeviceAddress r{};
    c.back.raw(r);
    return r;
}
uint64_t VKAPI_CALL pnt_vkGetBufferOpaqueCaptureAddress(VkDevice device, const VkBufferDeviceAddressInfo* pInfo) {
    Request c(Call::GetBufferOpaqueCaptureAddress);
    c.handle(device);
    c.list(pInfo, 1);
    if (!c.go()) return lost<uint64_t>();
    uint64_t r{};
    c.back.raw(r);
    return r;
}
uint64_t VKAPI_CALL pnt_vkGetDeviceMemoryOpaqueCaptureAddress(VkDevice device, const VkDeviceMemoryOpaqueCaptureAddressInfo* pInfo) {
    Request c(Call::GetDeviceMemoryOpaqueCaptureAddress);
    c.handle(device);
    c.list(pInfo, 1);
    if (!c.go()) return lost<uint64_t>();
    uint64_t r{};
    c.back.raw(r);
    return r;
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceToolProperties(VkPhysicalDevice physicalDevice, uint32_t* pToolCount, VkPhysicalDeviceToolProperties* pToolProperties) {
    Request c(Call::GetPhysicalDeviceToolProperties);
    c.handle(physicalDevice);
    c.count(pToolCount);
    c.room(pToolProperties, (pToolCount ? *pToolCount : 0));
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.count(pToolCount);
    c.back.list(pToolProperties, (pToolCount ? *pToolCount : 0));
    return r;
}
void VKAPI_CALL pnt_vkCmdSetEvent2(VkCommandBuffer commandBuffer, VkEvent event, const VkDependencyInfo* pDependencyInfo) {
    Record c(commandBuffer, Call::CmdSetEvent2);
    c.raw(event);
    c.list(pDependencyInfo, 1);
}
void VKAPI_CALL pnt_vkCmdResetEvent2(VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags2 stageMask) {
    Record c(commandBuffer, Call::CmdResetEvent2);
    c.raw(event);
    c.raw(stageMask);
}
void VKAPI_CALL pnt_vkCmdWaitEvents2(VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, const VkDependencyInfo* pDependencyInfos) {
    Record c(commandBuffer, Call::CmdWaitEvents2);
    c.raw(eventCount);
    c.list(pEvents, eventCount);
    c.list(pDependencyInfos, eventCount);
}
void VKAPI_CALL pnt_vkCmdPipelineBarrier2(VkCommandBuffer commandBuffer, const VkDependencyInfo* pDependencyInfo) {
    Record c(commandBuffer, Call::CmdPipelineBarrier2);
    c.list(pDependencyInfo, 1);
}
void VKAPI_CALL pnt_vkCmdWriteTimestamp2(VkCommandBuffer commandBuffer, VkPipelineStageFlags2 stage, VkQueryPool queryPool, uint32_t query) {
    Record c(commandBuffer, Call::CmdWriteTimestamp2);
    c.raw(stage);
    c.raw(queryPool);
    c.raw(query);
}
VkResult VKAPI_CALL pnt_vkQueueSubmit2(VkQueue queue, uint32_t submitCount, const VkSubmitInfo2* pSubmits, VkFence fence) {
    Request c(Call::QueueSubmit2);
    c.handle(queue);
    c.raw(submitCount);
    c.list(pSubmits, submitCount);
    c.raw(fence);
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    return r;
}
void VKAPI_CALL pnt_vkCmdCopyBuffer2(VkCommandBuffer commandBuffer, const VkCopyBufferInfo2* pCopyBufferInfo) {
    Record c(commandBuffer, Call::CmdCopyBuffer2);
    c.list(pCopyBufferInfo, 1);
}
void VKAPI_CALL pnt_vkCmdCopyImage2(VkCommandBuffer commandBuffer, const VkCopyImageInfo2* pCopyImageInfo) {
    Record c(commandBuffer, Call::CmdCopyImage2);
    c.list(pCopyImageInfo, 1);
}
void VKAPI_CALL pnt_vkCmdCopyBufferToImage2(VkCommandBuffer commandBuffer, const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo) {
    Record c(commandBuffer, Call::CmdCopyBufferToImage2);
    c.list(pCopyBufferToImageInfo, 1);
}
void VKAPI_CALL pnt_vkCmdCopyImageToBuffer2(VkCommandBuffer commandBuffer, const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo) {
    Record c(commandBuffer, Call::CmdCopyImageToBuffer2);
    c.list(pCopyImageToBufferInfo, 1);
}
void VKAPI_CALL pnt_vkCmdBlitImage2(VkCommandBuffer commandBuffer, const VkBlitImageInfo2* pBlitImageInfo) {
    Record c(commandBuffer, Call::CmdBlitImage2);
    c.list(pBlitImageInfo, 1);
}
void VKAPI_CALL pnt_vkCmdResolveImage2(VkCommandBuffer commandBuffer, const VkResolveImageInfo2* pResolveImageInfo) {
    Record c(commandBuffer, Call::CmdResolveImage2);
    c.list(pResolveImageInfo, 1);
}
void VKAPI_CALL pnt_vkCmdBeginRendering(VkCommandBuffer commandBuffer, const VkRenderingInfo* pRenderingInfo) {
    Record c(commandBuffer, Call::CmdBeginRendering);
    c.list(pRenderingInfo, 1);
}
void VKAPI_CALL pnt_vkCmdEndRendering(VkCommandBuffer commandBuffer) {
    Record c(commandBuffer, Call::CmdEndRendering);
}
void VKAPI_CALL pnt_vkCmdSetCullMode(VkCommandBuffer commandBuffer, VkCullModeFlags cullMode) {
    Record c(commandBuffer, Call::CmdSetCullMode);
    c.raw(cullMode);
}
void VKAPI_CALL pnt_vkCmdSetFrontFace(VkCommandBuffer commandBuffer, VkFrontFace frontFace) {
    Record c(commandBuffer, Call::CmdSetFrontFace);
    c.raw(frontFace);
}
void VKAPI_CALL pnt_vkCmdSetPrimitiveTopology(VkCommandBuffer commandBuffer, VkPrimitiveTopology primitiveTopology) {
    Record c(commandBuffer, Call::CmdSetPrimitiveTopology);
    c.raw(primitiveTopology);
}
void VKAPI_CALL pnt_vkCmdSetViewportWithCount(VkCommandBuffer commandBuffer, uint32_t viewportCount, const VkViewport* pViewports) {
    Record c(commandBuffer, Call::CmdSetViewportWithCount);
    c.raw(viewportCount);
    c.list(pViewports, viewportCount);
}
void VKAPI_CALL pnt_vkCmdSetScissorWithCount(VkCommandBuffer commandBuffer, uint32_t scissorCount, const VkRect2D* pScissors) {
    Record c(commandBuffer, Call::CmdSetScissorWithCount);
    c.raw(scissorCount);
    c.list(pScissors, scissorCount);
}
void VKAPI_CALL pnt_vkCmdBindVertexBuffers2(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes, const VkDeviceSize* pStrides) {
    Record c(commandBuffer, Call::CmdBindVertexBuffers2);
    c.raw(firstBinding);
    c.raw(bindingCount);
    c.list(pBuffers, bindingCount);
    c.list(pOffsets, bindingCount);
    c.list(pSizes, bindingCount);
    c.list(pStrides, bindingCount);
}
void VKAPI_CALL pnt_vkCmdSetDepthTestEnable(VkCommandBuffer commandBuffer, VkBool32 depthTestEnable) {
    Record c(commandBuffer, Call::CmdSetDepthTestEnable);
    c.raw(depthTestEnable);
}
void VKAPI_CALL pnt_vkCmdSetDepthWriteEnable(VkCommandBuffer commandBuffer, VkBool32 depthWriteEnable) {
    Record c(commandBuffer, Call::CmdSetDepthWriteEnable);
    c.raw(depthWriteEnable);
}
void VKAPI_CALL pnt_vkCmdSetDepthCompareOp(VkCommandBuffer commandBuffer, VkCompareOp depthCompareOp) {
    Record c(commandBuffer, Call::CmdSetDepthCompareOp);
    c.raw(depthCompareOp);
}
void VKAPI_CALL pnt_vkCmdSetDepthBoundsTestEnable(VkCommandBuffer commandBuffer, VkBool32 depthBoundsTestEnable) {
    Record c(commandBuffer, Call::CmdSetDepthBoundsTestEnable);
    c.raw(depthBoundsTestEnable);
}
void VKAPI_CALL pnt_vkCmdSetStencilTestEnable(VkCommandBuffer commandBuffer, VkBool32 stencilTestEnable) {
    Record c(commandBuffer, Call::CmdSetStencilTestEnable);
    c.raw(stencilTestEnable);
}
void VKAPI_CALL pnt_vkCmdSetStencilOp(VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, VkStencilOp failOp, VkStencilOp passOp, VkStencilOp depthFailOp, VkCompareOp compareOp) {
    Record c(commandBuffer, Call::CmdSetStencilOp);
    c.raw(faceMask);
    c.raw(failOp);
    c.raw(passOp);
    c.raw(depthFailOp);
    c.raw(compareOp);
}
void VKAPI_CALL pnt_vkCmdSetRasterizerDiscardEnable(VkCommandBuffer commandBuffer, VkBool32 rasterizerDiscardEnable) {
    Record c(commandBuffer, Call::CmdSetRasterizerDiscardEnable);
    c.raw(rasterizerDiscardEnable);
}
void VKAPI_CALL pnt_vkCmdSetDepthBiasEnable(VkCommandBuffer commandBuffer, VkBool32 depthBiasEnable) {
    Record c(commandBuffer, Call::CmdSetDepthBiasEnable);
    c.raw(depthBiasEnable);
}
void VKAPI_CALL pnt_vkCmdSetPrimitiveRestartEnable(VkCommandBuffer commandBuffer, VkBool32 primitiveRestartEnable) {
    Record c(commandBuffer, Call::CmdSetPrimitiveRestartEnable);
    c.raw(primitiveRestartEnable);
}
void VKAPI_CALL pnt_vkGetDeviceBufferMemoryRequirements(VkDevice device, const VkDeviceBufferMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements) {
    Request c(Call::GetDeviceBufferMemoryRequirements);
    c.handle(device);
    c.list(pInfo, 1);
    c.room(pMemoryRequirements, 1);
    if (!c.go()) return;
    c.back.list(pMemoryRequirements, 1);
}
void VKAPI_CALL pnt_vkGetDeviceImageMemoryRequirements(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, VkMemoryRequirements2* pMemoryRequirements) {
    Request c(Call::GetDeviceImageMemoryRequirements);
    c.handle(device);
    c.list(pInfo, 1);
    c.room(pMemoryRequirements, 1);
    if (!c.go()) return;
    c.back.list(pMemoryRequirements, 1);
}
void VKAPI_CALL pnt_vkGetDeviceImageSparseMemoryRequirements(VkDevice device, const VkDeviceImageMemoryRequirements* pInfo, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements2* pSparseMemoryRequirements) {
    Request c(Call::GetDeviceImageSparseMemoryRequirements);
    c.handle(device);
    c.list(pInfo, 1);
    c.count(pSparseMemoryRequirementCount);
    c.room(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    if (!c.go()) return;
    c.back.count(pSparseMemoryRequirementCount);
    c.back.list(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
}
void VKAPI_CALL pnt_vkCmdSetRenderingAttachmentLocations(VkCommandBuffer commandBuffer, const VkRenderingAttachmentLocationInfo* pLocationInfo) {
    Record c(commandBuffer, Call::CmdSetRenderingAttachmentLocations);
    c.list(pLocationInfo, 1);
}
void VKAPI_CALL pnt_vkCmdSetRenderingInputAttachmentIndices(VkCommandBuffer commandBuffer, const VkRenderingInputAttachmentIndexInfo* pInputAttachmentIndexInfo) {
    Record c(commandBuffer, Call::CmdSetRenderingInputAttachmentIndices);
    c.list(pInputAttachmentIndexInfo, 1);
}
VkResult VKAPI_CALL pnt_vkGetPhysicalDeviceFragmentShadingRatesKHR(VkPhysicalDevice physicalDevice, uint32_t* pFragmentShadingRateCount, VkPhysicalDeviceFragmentShadingRateKHR* pFragmentShadingRates) {
    Request c(Call::GetPhysicalDeviceFragmentShadingRatesKHR);
    c.handle(physicalDevice);
    c.count(pFragmentShadingRateCount);
    c.room(pFragmentShadingRates, (pFragmentShadingRateCount ? *pFragmentShadingRateCount : 0));
    if (!c.go()) return lost<VkResult>();
    VkResult r{};
    c.back.raw(r);
    c.back.count(pFragmentShadingRateCount);
    c.back.list(pFragmentShadingRates, (pFragmentShadingRateCount ? *pFragmentShadingRateCount : 0));
    return r;
}
void VKAPI_CALL pnt_vkCmdSetFragmentShadingRateKHR(VkCommandBuffer commandBuffer, const VkExtent2D* pFragmentSize, const VkFragmentShadingRateCombinerOpKHR* combinerOps) {
    Record c(commandBuffer, Call::CmdSetFragmentShadingRateKHR);
    c.list(pFragmentSize, 1);
    c.list(combinerOps, 2);
}
void VKAPI_CALL pnt_vkCmdSetLineStipple(VkCommandBuffer commandBuffer, uint32_t lineStippleFactor, uint16_t lineStipplePattern) {
    Record c(commandBuffer, Call::CmdSetLineStipple);
    c.raw(lineStippleFactor);
    c.raw(lineStipplePattern);
}
void VKAPI_CALL pnt_vkCmdBindIndexBuffer2(VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, VkIndexType indexType) {
    Record c(commandBuffer, Call::CmdBindIndexBuffer2);
    c.raw(buffer);
    c.raw(offset);
    c.raw(size);
    c.raw(indexType);
}
void VKAPI_CALL pnt_vkGetRenderingAreaGranularity(VkDevice device, const VkRenderingAreaInfo* pRenderingAreaInfo, VkExtent2D* pGranularity) {
    Request c(Call::GetRenderingAreaGranularity);
    c.handle(device);
    c.list(pRenderingAreaInfo, 1);
    c.room(pGranularity, 1);
    if (!c.go()) return;
    c.back.list(pGranularity, 1);
}
void VKAPI_CALL pnt_vkGetDeviceImageSubresourceLayout(VkDevice device, const VkDeviceImageSubresourceInfo* pInfo, VkSubresourceLayout2* pLayout) {
    Request c(Call::GetDeviceImageSubresourceLayout);
    c.handle(device);
    c.list(pInfo, 1);
    c.room(pLayout, 1);
    if (!c.go()) return;
    c.back.list(pLayout, 1);
}
void VKAPI_CALL pnt_vkGetImageSubresourceLayout2(VkDevice device, VkImage image, const VkImageSubresource2* pSubresource, VkSubresourceLayout2* pLayout) {
    Request c(Call::GetImageSubresourceLayout2);
    c.handle(device);
    c.raw(image);
    c.list(pSubresource, 1);
    c.room(pLayout, 1);
    if (!c.go()) return;
    c.back.list(pLayout, 1);
}
void VKAPI_CALL pnt_vkCmdBindDescriptorSets2(VkCommandBuffer commandBuffer, const VkBindDescriptorSetsInfo* pBindDescriptorSetsInfo) {
    Record c(commandBuffer, Call::CmdBindDescriptorSets2);
    c.list(pBindDescriptorSetsInfo, 1);
}
void VKAPI_CALL pnt_vkCmdPushConstants2(VkCommandBuffer commandBuffer, const VkPushConstantsInfo* pPushConstantsInfo) {
    Record c(commandBuffer, Call::CmdPushConstants2);
    c.list(pPushConstantsInfo, 1);
}
void VKAPI_CALL pnt_vkCmdPushDescriptorSet2(VkCommandBuffer commandBuffer, const VkPushDescriptorSetInfo* pPushDescriptorSetInfo) {
    Record c(commandBuffer, Call::CmdPushDescriptorSet2);
    c.list(pPushDescriptorSetInfo, 1);
}
void VKAPI_CALL pnt_vkCmdPushDescriptorSet(VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t set, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites) {
    Record c(commandBuffer, Call::CmdPushDescriptorSet);
    c.raw(pipelineBindPoint);
    c.raw(layout);
    c.raw(set);
    c.raw(descriptorWriteCount);
    c.list(pDescriptorWrites, descriptorWriteCount);
}
void VKAPI_CALL pnt_vkCmdSetAttachmentFeedbackLoopEnableEXT(VkCommandBuffer commandBuffer, VkImageAspectFlags aspectMask) {
    Record c(commandBuffer, Call::CmdSetAttachmentFeedbackLoopEnableEXT);
    c.raw(aspectMask);
}
void VKAPI_CALL pnt_vkCmdSetColorWriteEnableEXT(VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkBool32* pColorWriteEnables) {
    Record c(commandBuffer, Call::CmdSetColorWriteEnableEXT);
    c.raw(attachmentCount);
    c.list(pColorWriteEnables, attachmentCount);
}
void VKAPI_CALL pnt_vkCmdBeginConditionalRenderingEXT(VkCommandBuffer commandBuffer, const VkConditionalRenderingBeginInfoEXT* pConditionalRenderingBegin) {
    Record c(commandBuffer, Call::CmdBeginConditionalRenderingEXT);
    c.list(pConditionalRenderingBegin, 1);
}
void VKAPI_CALL pnt_vkCmdEndConditionalRenderingEXT(VkCommandBuffer commandBuffer) {
    Record c(commandBuffer, Call::CmdEndConditionalRenderingEXT);
}
void VKAPI_CALL pnt_vkCmdSetDepthBias2EXT(VkCommandBuffer commandBuffer, const VkDepthBiasInfoEXT* pDepthBiasInfo) {
    Record c(commandBuffer, Call::CmdSetDepthBias2EXT);
    c.list(pDepthBiasInfo, 1);
}
void VKAPI_CALL pnt_vkCmdSetPatchControlPointsEXT(VkCommandBuffer commandBuffer, uint32_t patchControlPoints) {
    Record c(commandBuffer, Call::CmdSetPatchControlPointsEXT);
    c.raw(patchControlPoints);
}
void VKAPI_CALL pnt_vkCmdSetLogicOpEXT(VkCommandBuffer commandBuffer, VkLogicOp logicOp) {
    Record c(commandBuffer, Call::CmdSetLogicOpEXT);
    c.raw(logicOp);
}
void VKAPI_CALL pnt_vkCmdSetDepthClampEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthClampEnable) {
    Record c(commandBuffer, Call::CmdSetDepthClampEnableEXT);
    c.raw(depthClampEnable);
}
void VKAPI_CALL pnt_vkCmdSetPolygonModeEXT(VkCommandBuffer commandBuffer, VkPolygonMode polygonMode) {
    Record c(commandBuffer, Call::CmdSetPolygonModeEXT);
    c.raw(polygonMode);
}
void VKAPI_CALL pnt_vkCmdSetRasterizationSamplesEXT(VkCommandBuffer commandBuffer, VkSampleCountFlagBits rasterizationSamples) {
    Record c(commandBuffer, Call::CmdSetRasterizationSamplesEXT);
    c.raw(rasterizationSamples);
}
void VKAPI_CALL pnt_vkCmdSetSampleMaskEXT(VkCommandBuffer commandBuffer, VkSampleCountFlagBits samples, const VkSampleMask* pSampleMask) {
    Record c(commandBuffer, Call::CmdSetSampleMaskEXT);
    c.raw(samples);
    c.list(pSampleMask, (samples + 31) / 32);
}
void VKAPI_CALL pnt_vkCmdSetAlphaToCoverageEnableEXT(VkCommandBuffer commandBuffer, VkBool32 alphaToCoverageEnable) {
    Record c(commandBuffer, Call::CmdSetAlphaToCoverageEnableEXT);
    c.raw(alphaToCoverageEnable);
}
void VKAPI_CALL pnt_vkCmdSetAlphaToOneEnableEXT(VkCommandBuffer commandBuffer, VkBool32 alphaToOneEnable) {
    Record c(commandBuffer, Call::CmdSetAlphaToOneEnableEXT);
    c.raw(alphaToOneEnable);
}
void VKAPI_CALL pnt_vkCmdSetLogicOpEnableEXT(VkCommandBuffer commandBuffer, VkBool32 logicOpEnable) {
    Record c(commandBuffer, Call::CmdSetLogicOpEnableEXT);
    c.raw(logicOpEnable);
}
void VKAPI_CALL pnt_vkCmdSetColorBlendEnableEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkBool32* pColorBlendEnables) {
    Record c(commandBuffer, Call::CmdSetColorBlendEnableEXT);
    c.raw(firstAttachment);
    c.raw(attachmentCount);
    c.list(pColorBlendEnables, attachmentCount);
}
void VKAPI_CALL pnt_vkCmdSetColorBlendEquationEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorBlendEquationEXT* pColorBlendEquations) {
    Record c(commandBuffer, Call::CmdSetColorBlendEquationEXT);
    c.raw(firstAttachment);
    c.raw(attachmentCount);
    c.list(pColorBlendEquations, attachmentCount);
}
void VKAPI_CALL pnt_vkCmdSetColorWriteMaskEXT(VkCommandBuffer commandBuffer, uint32_t firstAttachment, uint32_t attachmentCount, const VkColorComponentFlags* pColorWriteMasks) {
    Record c(commandBuffer, Call::CmdSetColorWriteMaskEXT);
    c.raw(firstAttachment);
    c.raw(attachmentCount);
    c.list(pColorWriteMasks, attachmentCount);
}
void VKAPI_CALL pnt_vkCmdSetTessellationDomainOriginEXT(VkCommandBuffer commandBuffer, VkTessellationDomainOrigin domainOrigin) {
    Record c(commandBuffer, Call::CmdSetTessellationDomainOriginEXT);
    c.raw(domainOrigin);
}
void VKAPI_CALL pnt_vkCmdSetRasterizationStreamEXT(VkCommandBuffer commandBuffer, uint32_t rasterizationStream) {
    Record c(commandBuffer, Call::CmdSetRasterizationStreamEXT);
    c.raw(rasterizationStream);
}
void VKAPI_CALL pnt_vkCmdSetConservativeRasterizationModeEXT(VkCommandBuffer commandBuffer, VkConservativeRasterizationModeEXT conservativeRasterizationMode) {
    Record c(commandBuffer, Call::CmdSetConservativeRasterizationModeEXT);
    c.raw(conservativeRasterizationMode);
}
void VKAPI_CALL pnt_vkCmdSetExtraPrimitiveOverestimationSizeEXT(VkCommandBuffer commandBuffer, float extraPrimitiveOverestimationSize) {
    Record c(commandBuffer, Call::CmdSetExtraPrimitiveOverestimationSizeEXT);
    c.raw(extraPrimitiveOverestimationSize);
}
void VKAPI_CALL pnt_vkCmdSetDepthClipEnableEXT(VkCommandBuffer commandBuffer, VkBool32 depthClipEnable) {
    Record c(commandBuffer, Call::CmdSetDepthClipEnableEXT);
    c.raw(depthClipEnable);
}
void VKAPI_CALL pnt_vkCmdSetSampleLocationsEnableEXT(VkCommandBuffer commandBuffer, VkBool32 sampleLocationsEnable) {
    Record c(commandBuffer, Call::CmdSetSampleLocationsEnableEXT);
    c.raw(sampleLocationsEnable);
}
void VKAPI_CALL pnt_vkCmdSetProvokingVertexModeEXT(VkCommandBuffer commandBuffer, VkProvokingVertexModeEXT provokingVertexMode) {
    Record c(commandBuffer, Call::CmdSetProvokingVertexModeEXT);
    c.raw(provokingVertexMode);
}
void VKAPI_CALL pnt_vkCmdSetLineRasterizationModeEXT(VkCommandBuffer commandBuffer, VkLineRasterizationModeEXT lineRasterizationMode) {
    Record c(commandBuffer, Call::CmdSetLineRasterizationModeEXT);
    c.raw(lineRasterizationMode);
}
void VKAPI_CALL pnt_vkCmdSetLineStippleEnableEXT(VkCommandBuffer commandBuffer, VkBool32 stippledLineEnable) {
    Record c(commandBuffer, Call::CmdSetLineStippleEnableEXT);
    c.raw(stippledLineEnable);
}
void VKAPI_CALL pnt_vkCmdSetDepthClipNegativeOneToOneEXT(VkCommandBuffer commandBuffer, VkBool32 negativeOneToOne) {
    Record c(commandBuffer, Call::CmdSetDepthClipNegativeOneToOneEXT);
    c.raw(negativeOneToOne);
}
void VKAPI_CALL pnt_vkCmdDrawMultiEXT(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawInfoEXT* pVertexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride) {
    Record c(commandBuffer, Call::CmdDrawMultiEXT);
    c.raw(drawCount);
    c.list(pVertexInfo, drawCount);
    c.raw(instanceCount);
    c.raw(firstInstance);
    c.raw(stride);
}
void VKAPI_CALL pnt_vkCmdDrawMultiIndexedEXT(VkCommandBuffer commandBuffer, uint32_t drawCount, const VkMultiDrawIndexedInfoEXT* pIndexInfo, uint32_t instanceCount, uint32_t firstInstance, uint32_t stride, const int32_t* pVertexOffset) {
    Record c(commandBuffer, Call::CmdDrawMultiIndexedEXT);
    c.raw(drawCount);
    c.list(pIndexInfo, drawCount);
    c.raw(instanceCount);
    c.raw(firstInstance);
    c.raw(stride);
    c.list(pVertexOffset, 1);
}
void VKAPI_CALL pnt_vkSetDeviceMemoryPriorityEXT(VkDevice device, VkDeviceMemory memory, float priority) {
    Request c(Call::SetDeviceMemoryPriorityEXT);
    c.handle(device);
    c.raw(memory);
    c.raw(priority);
    if (!c.go()) return;
}
void VKAPI_CALL pnt_vkCmdSetSampleLocationsEXT(VkCommandBuffer commandBuffer, const VkSampleLocationsInfoEXT* pSampleLocationsInfo) {
    Record c(commandBuffer, Call::CmdSetSampleLocationsEXT);
    c.list(pSampleLocationsInfo, 1);
}
void VKAPI_CALL pnt_vkGetPhysicalDeviceMultisamplePropertiesEXT(VkPhysicalDevice physicalDevice, VkSampleCountFlagBits samples, VkMultisamplePropertiesEXT* pMultisampleProperties) {
    Request c(Call::GetPhysicalDeviceMultisamplePropertiesEXT);
    c.handle(physicalDevice);
    c.raw(samples);
    c.room(pMultisampleProperties, 1);
    if (!c.go()) return;
    c.back.list(pMultisampleProperties, 1);
}
void VKAPI_CALL pnt_vkCmdBindTransformFeedbackBuffersEXT(VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets, const VkDeviceSize* pSizes) {
    Record c(commandBuffer, Call::CmdBindTransformFeedbackBuffersEXT);
    c.raw(firstBinding);
    c.raw(bindingCount);
    c.list(pBuffers, bindingCount);
    c.list(pOffsets, bindingCount);
    c.list(pSizes, bindingCount);
}
void VKAPI_CALL pnt_vkCmdBeginTransformFeedbackEXT(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets) {
    Record c(commandBuffer, Call::CmdBeginTransformFeedbackEXT);
    c.raw(firstCounterBuffer);
    c.raw(counterBufferCount);
    c.list(pCounterBuffers, counterBufferCount);
    c.list(pCounterBufferOffsets, counterBufferCount);
}
void VKAPI_CALL pnt_vkCmdEndTransformFeedbackEXT(VkCommandBuffer commandBuffer, uint32_t firstCounterBuffer, uint32_t counterBufferCount, const VkBuffer* pCounterBuffers, const VkDeviceSize* pCounterBufferOffsets) {
    Record c(commandBuffer, Call::CmdEndTransformFeedbackEXT);
    c.raw(firstCounterBuffer);
    c.raw(counterBufferCount);
    c.list(pCounterBuffers, counterBufferCount);
    c.list(pCounterBufferOffsets, counterBufferCount);
}
void VKAPI_CALL pnt_vkCmdBeginQueryIndexedEXT(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags, uint32_t index) {
    Record c(commandBuffer, Call::CmdBeginQueryIndexedEXT);
    c.raw(queryPool);
    c.raw(query);
    c.raw(flags);
    c.raw(index);
}
void VKAPI_CALL pnt_vkCmdEndQueryIndexedEXT(VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, uint32_t index) {
    Record c(commandBuffer, Call::CmdEndQueryIndexedEXT);
    c.raw(queryPool);
    c.raw(query);
    c.raw(index);
}
void VKAPI_CALL pnt_vkCmdDrawIndirectByteCountEXT(VkCommandBuffer commandBuffer, uint32_t instanceCount, uint32_t firstInstance, VkBuffer counterBuffer, VkDeviceSize counterBufferOffset, uint32_t counterOffset, uint32_t vertexStride) {
    Record c(commandBuffer, Call::CmdDrawIndirectByteCountEXT);
    c.raw(instanceCount);
    c.raw(firstInstance);
    c.raw(counterBuffer);
    c.raw(counterBufferOffset);
    c.raw(counterOffset);
    c.raw(vertexStride);
}
void VKAPI_CALL pnt_vkCmdSetVertexInputEXT(VkCommandBuffer commandBuffer, uint32_t vertexBindingDescriptionCount, const VkVertexInputBindingDescription2EXT* pVertexBindingDescriptions, uint32_t vertexAttributeDescriptionCount, const VkVertexInputAttributeDescription2EXT* pVertexAttributeDescriptions) {
    Record c(commandBuffer, Call::CmdSetVertexInputEXT);
    c.raw(vertexBindingDescriptionCount);
    c.list(pVertexBindingDescriptions, vertexBindingDescriptionCount);
    c.raw(vertexAttributeDescriptionCount);
    c.list(pVertexAttributeDescriptions, vertexAttributeDescriptionCount);
}
