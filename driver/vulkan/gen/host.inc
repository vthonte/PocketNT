// Written by driver/vulkan/generate.py from Khronos' vk.xml: do not change it by hand.
// Copyright 2015-2025 The Khronos Group Inc.
// SPDX-License-Identifier: Apache-2.0 OR MIT

// The host's side of each call that is only carried. Included by host.cpp, in a switch over the calls.

case Call::GetPhysicalDeviceFeatures: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkPhysicalDeviceFeatures* pFeatures = nullptr;
    c.room(pFeatures, 1);
    if (c.failed || !vk.GetPhysicalDeviceFeatures) return false;
    vk.GetPhysicalDeviceFeatures(physicalDevice, pFeatures);
    out.list(pFeatures, 1);
    break;
}
case Call::GetPhysicalDeviceFormatProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkFormat format{};
    c.raw(format);
    VkFormatProperties* pFormatProperties = nullptr;
    c.room(pFormatProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceFormatProperties) return false;
    vk.GetPhysicalDeviceFormatProperties(physicalDevice, format, pFormatProperties);
    out.list(pFormatProperties, 1);
    break;
}
case Call::GetPhysicalDeviceImageFormatProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkFormat format{};
    c.raw(format);
    VkImageType type{};
    c.raw(type);
    VkImageTiling tiling{};
    c.raw(tiling);
    VkImageUsageFlags usage{};
    c.raw(usage);
    VkImageCreateFlags flags{};
    c.raw(flags);
    VkImageFormatProperties* pImageFormatProperties = nullptr;
    c.room(pImageFormatProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceImageFormatProperties) return false;
    auto r = vk.GetPhysicalDeviceImageFormatProperties(physicalDevice, format, type, tiling, usage, flags, pImageFormatProperties);
    out.raw(said(r));
    out.list(pImageFormatProperties, 1);
    break;
}
case Call::GetPhysicalDeviceQueueFamilyProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    uint32_t* pQueueFamilyPropertyCount = nullptr;
    c.count(pQueueFamilyPropertyCount);
    VkQueueFamilyProperties* pQueueFamilyProperties = nullptr;
    c.room(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
    if (c.failed || !vk.GetPhysicalDeviceQueueFamilyProperties) return false;
    vk.GetPhysicalDeviceQueueFamilyProperties(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
    out.count(pQueueFamilyPropertyCount);
    out.list(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
    break;
}
case Call::GetPhysicalDeviceMemoryProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkPhysicalDeviceMemoryProperties* pMemoryProperties = nullptr;
    c.room(pMemoryProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceMemoryProperties) return false;
    vk.GetPhysicalDeviceMemoryProperties(physicalDevice, pMemoryProperties);
    out.list(pMemoryProperties, 1);
    break;
}
case Call::QueueSubmit: {
    VkQueue queue{};
    c.handle(queue);
    uint32_t submitCount{};
    c.raw(submitCount);
    const VkSubmitInfo* pSubmits = nullptr;
    c.list(pSubmits, submitCount);
    VkFence fence{};
    c.raw(fence);
    if (c.failed || !vk.QueueSubmit) return false;
    std::lock_guard turn(g_queue);
    auto r = vk.QueueSubmit(queue, submitCount, pSubmits, fence);
    out.raw(said(r));
    break;
}
case Call::QueueWaitIdle: {
    VkQueue queue{};
    c.handle(queue);
    if (c.failed || !vk.QueueWaitIdle) return false;
    auto r = vk.QueueWaitIdle(queue);
    out.raw(said(r));
    break;
}
case Call::DeviceWaitIdle: {
    VkDevice device{};
    c.handle(device);
    if (c.failed || !vk.DeviceWaitIdle) return false;
    auto r = vk.DeviceWaitIdle(device);
    out.raw(said(r));
    break;
}
case Call::GetDeviceMemoryCommitment: {
    VkDevice device{};
    c.handle(device);
    VkDeviceMemory memory{};
    c.raw(memory);
    VkDeviceSize* pCommittedMemoryInBytes = nullptr;
    c.room(pCommittedMemoryInBytes, 1);
    if (c.failed || !vk.GetDeviceMemoryCommitment) return false;
    vk.GetDeviceMemoryCommitment(device, memory, pCommittedMemoryInBytes);
    out.list(pCommittedMemoryInBytes, 1);
    break;
}
case Call::BindBufferMemory: {
    VkDevice device{};
    c.handle(device);
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceMemory memory{};
    c.raw(memory);
    VkDeviceSize memoryOffset{};
    c.raw(memoryOffset);
    if (c.failed || !vk.BindBufferMemory) return false;
    auto r = vk.BindBufferMemory(device, buffer, memory, memoryOffset);
    out.raw(said(r));
    break;
}
case Call::BindImageMemory: {
    VkDevice device{};
    c.handle(device);
    VkImage image{};
    c.raw(image);
    VkDeviceMemory memory{};
    c.raw(memory);
    VkDeviceSize memoryOffset{};
    c.raw(memoryOffset);
    if (c.failed || !vk.BindImageMemory) return false;
    auto r = vk.BindImageMemory(device, image, memory, memoryOffset);
    out.raw(said(r));
    break;
}
case Call::GetBufferMemoryRequirements: {
    VkDevice device{};
    c.handle(device);
    VkBuffer buffer{};
    c.raw(buffer);
    VkMemoryRequirements* pMemoryRequirements = nullptr;
    c.room(pMemoryRequirements, 1);
    if (c.failed || !vk.GetBufferMemoryRequirements) return false;
    vk.GetBufferMemoryRequirements(device, buffer, pMemoryRequirements);
    out.list(pMemoryRequirements, 1);
    break;
}
case Call::GetImageMemoryRequirements: {
    VkDevice device{};
    c.handle(device);
    VkImage image{};
    c.raw(image);
    VkMemoryRequirements* pMemoryRequirements = nullptr;
    c.room(pMemoryRequirements, 1);
    if (c.failed || !vk.GetImageMemoryRequirements) return false;
    vk.GetImageMemoryRequirements(device, image, pMemoryRequirements);
    out.list(pMemoryRequirements, 1);
    break;
}
case Call::GetImageSparseMemoryRequirements: {
    VkDevice device{};
    c.handle(device);
    VkImage image{};
    c.raw(image);
    uint32_t* pSparseMemoryRequirementCount = nullptr;
    c.count(pSparseMemoryRequirementCount);
    VkSparseImageMemoryRequirements* pSparseMemoryRequirements = nullptr;
    c.room(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    if (c.failed || !vk.GetImageSparseMemoryRequirements) return false;
    vk.GetImageSparseMemoryRequirements(device, image, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
    out.count(pSparseMemoryRequirementCount);
    out.list(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    break;
}
case Call::GetPhysicalDeviceSparseImageFormatProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkFormat format{};
    c.raw(format);
    VkImageType type{};
    c.raw(type);
    VkSampleCountFlagBits samples{};
    c.raw(samples);
    VkImageUsageFlags usage{};
    c.raw(usage);
    VkImageTiling tiling{};
    c.raw(tiling);
    uint32_t* pPropertyCount = nullptr;
    c.count(pPropertyCount);
    VkSparseImageFormatProperties* pProperties = nullptr;
    c.room(pProperties, (pPropertyCount ? *pPropertyCount : 0));
    if (c.failed || !vk.GetPhysicalDeviceSparseImageFormatProperties) return false;
    vk.GetPhysicalDeviceSparseImageFormatProperties(physicalDevice, format, type, samples, usage, tiling, pPropertyCount, pProperties);
    out.count(pPropertyCount);
    out.list(pProperties, (pPropertyCount ? *pPropertyCount : 0));
    break;
}
case Call::QueueBindSparse: {
    VkQueue queue{};
    c.handle(queue);
    uint32_t bindInfoCount{};
    c.raw(bindInfoCount);
    const VkBindSparseInfo* pBindInfo = nullptr;
    c.list(pBindInfo, bindInfoCount);
    VkFence fence{};
    c.raw(fence);
    if (c.failed || !vk.QueueBindSparse) return false;
    std::lock_guard turn(g_queue);
    auto r = vk.QueueBindSparse(queue, bindInfoCount, pBindInfo, fence);
    out.raw(said(r));
    break;
}
case Call::CreateFence: {
    VkDevice device{};
    c.handle(device);
    const VkFenceCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkFence* pFence = nullptr;
    c.room(pFence, 1);
    if (c.failed || !vk.CreateFence) return false;
    auto r = vk.CreateFence(device, pCreateInfo, nullptr, pFence);
    out.raw(said(r));
    out.list(pFence, 1);
    break;
}
case Call::DestroyFence: {
    VkDevice device{};
    c.handle(device);
    VkFence fence{};
    c.raw(fence);
    if (c.failed || !vk.DestroyFence) return false;
    vk.DestroyFence(device, fence, nullptr);
    break;
}
case Call::ResetFences: {
    VkDevice device{};
    c.handle(device);
    uint32_t fenceCount{};
    c.raw(fenceCount);
    const VkFence* pFences = nullptr;
    c.list(pFences, fenceCount);
    if (c.failed || !vk.ResetFences) return false;
    auto r = vk.ResetFences(device, fenceCount, pFences);
    out.raw(said(r));
    break;
}
case Call::GetFenceStatus: {
    VkDevice device{};
    c.handle(device);
    VkFence fence{};
    c.raw(fence);
    if (c.failed || !vk.GetFenceStatus) return false;
    auto r = vk.GetFenceStatus(device, fence);
    out.raw(said(r));
    break;
}
case Call::CreateSemaphore: {
    VkDevice device{};
    c.handle(device);
    const VkSemaphoreCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkSemaphore* pSemaphore = nullptr;
    c.room(pSemaphore, 1);
    if (c.failed || !vk.CreateSemaphore) return false;
    auto r = vk.CreateSemaphore(device, pCreateInfo, nullptr, pSemaphore);
    out.raw(said(r));
    out.list(pSemaphore, 1);
    break;
}
case Call::DestroySemaphore: {
    VkDevice device{};
    c.handle(device);
    VkSemaphore semaphore{};
    c.raw(semaphore);
    if (c.failed || !vk.DestroySemaphore) return false;
    vk.DestroySemaphore(device, semaphore, nullptr);
    break;
}
case Call::CreateEvent: {
    VkDevice device{};
    c.handle(device);
    const VkEventCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkEvent* pEvent = nullptr;
    c.room(pEvent, 1);
    if (c.failed || !vk.CreateEvent) return false;
    auto r = vk.CreateEvent(device, pCreateInfo, nullptr, pEvent);
    out.raw(said(r));
    out.list(pEvent, 1);
    break;
}
case Call::DestroyEvent: {
    VkDevice device{};
    c.handle(device);
    VkEvent event{};
    c.raw(event);
    if (c.failed || !vk.DestroyEvent) return false;
    vk.DestroyEvent(device, event, nullptr);
    break;
}
case Call::GetEventStatus: {
    VkDevice device{};
    c.handle(device);
    VkEvent event{};
    c.raw(event);
    if (c.failed || !vk.GetEventStatus) return false;
    auto r = vk.GetEventStatus(device, event);
    out.raw(said(r));
    break;
}
case Call::SetEvent: {
    VkDevice device{};
    c.handle(device);
    VkEvent event{};
    c.raw(event);
    if (c.failed || !vk.SetEvent) return false;
    auto r = vk.SetEvent(device, event);
    out.raw(said(r));
    break;
}
case Call::ResetEvent: {
    VkDevice device{};
    c.handle(device);
    VkEvent event{};
    c.raw(event);
    if (c.failed || !vk.ResetEvent) return false;
    auto r = vk.ResetEvent(device, event);
    out.raw(said(r));
    break;
}
case Call::CreateQueryPool: {
    VkDevice device{};
    c.handle(device);
    const VkQueryPoolCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkQueryPool* pQueryPool = nullptr;
    c.room(pQueryPool, 1);
    if (c.failed || !vk.CreateQueryPool) return false;
    auto r = vk.CreateQueryPool(device, pCreateInfo, nullptr, pQueryPool);
    out.raw(said(r));
    out.list(pQueryPool, 1);
    break;
}
case Call::DestroyQueryPool: {
    VkDevice device{};
    c.handle(device);
    VkQueryPool queryPool{};
    c.raw(queryPool);
    if (c.failed || !vk.DestroyQueryPool) return false;
    vk.DestroyQueryPool(device, queryPool, nullptr);
    break;
}
case Call::GetQueryPoolResults: {
    VkDevice device{};
    c.handle(device);
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t firstQuery{};
    c.raw(firstQuery);
    uint32_t queryCount{};
    c.raw(queryCount);
    size_t dataSize{};
    c.size(dataSize);
    void* pData = nullptr;
    c.room(pData, dataSize);
    VkDeviceSize stride{};
    c.raw(stride);
    VkQueryResultFlags flags{};
    c.raw(flags);
    if (c.failed || !vk.GetQueryPoolResults) return false;
    auto r = vk.GetQueryPoolResults(device, queryPool, firstQuery, queryCount, dataSize, pData, stride, flags);
    out.raw(said(r));
    out.bytes(pData, dataSize);
    break;
}
case Call::CreateBuffer: {
    VkDevice device{};
    c.handle(device);
    const VkBufferCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkBuffer* pBuffer = nullptr;
    c.room(pBuffer, 1);
    if (c.failed || !vk.CreateBuffer) return false;
    auto r = vk.CreateBuffer(device, pCreateInfo, nullptr, pBuffer);
    out.raw(said(r));
    out.list(pBuffer, 1);
    break;
}
case Call::DestroyBuffer: {
    VkDevice device{};
    c.handle(device);
    VkBuffer buffer{};
    c.raw(buffer);
    if (c.failed || !vk.DestroyBuffer) return false;
    vk.DestroyBuffer(device, buffer, nullptr);
    break;
}
case Call::CreateBufferView: {
    VkDevice device{};
    c.handle(device);
    const VkBufferViewCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkBufferView* pView = nullptr;
    c.room(pView, 1);
    if (c.failed || !vk.CreateBufferView) return false;
    auto r = vk.CreateBufferView(device, pCreateInfo, nullptr, pView);
    out.raw(said(r));
    out.list(pView, 1);
    break;
}
case Call::DestroyBufferView: {
    VkDevice device{};
    c.handle(device);
    VkBufferView bufferView{};
    c.raw(bufferView);
    if (c.failed || !vk.DestroyBufferView) return false;
    vk.DestroyBufferView(device, bufferView, nullptr);
    break;
}
case Call::CreateImage: {
    VkDevice device{};
    c.handle(device);
    const VkImageCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkImage* pImage = nullptr;
    c.room(pImage, 1);
    if (c.failed || !vk.CreateImage) return false;
    auto r = vk.CreateImage(device, pCreateInfo, nullptr, pImage);
    out.raw(said(r));
    out.list(pImage, 1);
    break;
}
case Call::DestroyImage: {
    VkDevice device{};
    c.handle(device);
    VkImage image{};
    c.raw(image);
    if (c.failed || !vk.DestroyImage) return false;
    vk.DestroyImage(device, image, nullptr);
    break;
}
case Call::GetImageSubresourceLayout: {
    VkDevice device{};
    c.handle(device);
    VkImage image{};
    c.raw(image);
    const VkImageSubresource* pSubresource = nullptr;
    c.list(pSubresource, 1);
    VkSubresourceLayout* pLayout = nullptr;
    c.room(pLayout, 1);
    if (c.failed || !vk.GetImageSubresourceLayout) return false;
    vk.GetImageSubresourceLayout(device, image, pSubresource, pLayout);
    out.list(pLayout, 1);
    break;
}
case Call::CreateImageView: {
    VkDevice device{};
    c.handle(device);
    const VkImageViewCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkImageView* pView = nullptr;
    c.room(pView, 1);
    if (c.failed || !vk.CreateImageView) return false;
    auto r = vk.CreateImageView(device, pCreateInfo, nullptr, pView);
    out.raw(said(r));
    out.list(pView, 1);
    break;
}
case Call::DestroyImageView: {
    VkDevice device{};
    c.handle(device);
    VkImageView imageView{};
    c.raw(imageView);
    if (c.failed || !vk.DestroyImageView) return false;
    vk.DestroyImageView(device, imageView, nullptr);
    break;
}
case Call::CreateShaderModule: {
    VkDevice device{};
    c.handle(device);
    const VkShaderModuleCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkShaderModule* pShaderModule = nullptr;
    c.room(pShaderModule, 1);
    if (c.failed || !vk.CreateShaderModule) return false;
    auto r = vk.CreateShaderModule(device, pCreateInfo, nullptr, pShaderModule);
    out.raw(said(r));
    out.list(pShaderModule, 1);
    break;
}
case Call::DestroyShaderModule: {
    VkDevice device{};
    c.handle(device);
    VkShaderModule shaderModule{};
    c.raw(shaderModule);
    if (c.failed || !vk.DestroyShaderModule) return false;
    vk.DestroyShaderModule(device, shaderModule, nullptr);
    break;
}
case Call::CreatePipelineCache: {
    VkDevice device{};
    c.handle(device);
    const VkPipelineCacheCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkPipelineCache* pPipelineCache = nullptr;
    c.room(pPipelineCache, 1);
    if (c.failed || !vk.CreatePipelineCache) return false;
    auto r = vk.CreatePipelineCache(device, pCreateInfo, nullptr, pPipelineCache);
    out.raw(said(r));
    out.list(pPipelineCache, 1);
    break;
}
case Call::DestroyPipelineCache: {
    VkDevice device{};
    c.handle(device);
    VkPipelineCache pipelineCache{};
    c.raw(pipelineCache);
    if (c.failed || !vk.DestroyPipelineCache) return false;
    vk.DestroyPipelineCache(device, pipelineCache, nullptr);
    break;
}
case Call::GetPipelineCacheData: {
    VkDevice device{};
    c.handle(device);
    VkPipelineCache pipelineCache{};
    c.raw(pipelineCache);
    size_t* pDataSize = nullptr;
    c.count(pDataSize);
    void* pData = nullptr;
    c.room(pData, (pDataSize ? *pDataSize : 0));
    if (c.failed || !vk.GetPipelineCacheData) return false;
    auto r = vk.GetPipelineCacheData(device, pipelineCache, pDataSize, pData);
    out.raw(said(r));
    out.count(pDataSize);
    out.bytes(pData, (pDataSize ? *pDataSize : 0));
    break;
}
case Call::MergePipelineCaches: {
    VkDevice device{};
    c.handle(device);
    VkPipelineCache dstCache{};
    c.raw(dstCache);
    uint32_t srcCacheCount{};
    c.raw(srcCacheCount);
    const VkPipelineCache* pSrcCaches = nullptr;
    c.list(pSrcCaches, srcCacheCount);
    if (c.failed || !vk.MergePipelineCaches) return false;
    auto r = vk.MergePipelineCaches(device, dstCache, srcCacheCount, pSrcCaches);
    out.raw(said(r));
    break;
}
case Call::CreateGraphicsPipelines: {
    VkDevice device{};
    c.handle(device);
    VkPipelineCache pipelineCache{};
    c.raw(pipelineCache);
    uint32_t createInfoCount{};
    c.raw(createInfoCount);
    const VkGraphicsPipelineCreateInfo* pCreateInfos = nullptr;
    c.list(pCreateInfos, createInfoCount);
    VkPipeline* pPipelines = nullptr;
    c.room(pPipelines, createInfoCount);
    if (c.failed || !vk.CreateGraphicsPipelines) return false;
    auto r = vk.CreateGraphicsPipelines(device, pipelineCache, createInfoCount, pCreateInfos, nullptr, pPipelines);
    out.raw(said(r));
    out.list(pPipelines, createInfoCount);
    break;
}
case Call::CreateComputePipelines: {
    VkDevice device{};
    c.handle(device);
    VkPipelineCache pipelineCache{};
    c.raw(pipelineCache);
    uint32_t createInfoCount{};
    c.raw(createInfoCount);
    const VkComputePipelineCreateInfo* pCreateInfos = nullptr;
    c.list(pCreateInfos, createInfoCount);
    VkPipeline* pPipelines = nullptr;
    c.room(pPipelines, createInfoCount);
    if (c.failed || !vk.CreateComputePipelines) return false;
    auto r = vk.CreateComputePipelines(device, pipelineCache, createInfoCount, pCreateInfos, nullptr, pPipelines);
    out.raw(said(r));
    out.list(pPipelines, createInfoCount);
    break;
}
case Call::DestroyPipeline: {
    VkDevice device{};
    c.handle(device);
    VkPipeline pipeline{};
    c.raw(pipeline);
    if (c.failed || !vk.DestroyPipeline) return false;
    vk.DestroyPipeline(device, pipeline, nullptr);
    break;
}
case Call::CreatePipelineLayout: {
    VkDevice device{};
    c.handle(device);
    const VkPipelineLayoutCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkPipelineLayout* pPipelineLayout = nullptr;
    c.room(pPipelineLayout, 1);
    if (c.failed || !vk.CreatePipelineLayout) return false;
    auto r = vk.CreatePipelineLayout(device, pCreateInfo, nullptr, pPipelineLayout);
    out.raw(said(r));
    out.list(pPipelineLayout, 1);
    break;
}
case Call::DestroyPipelineLayout: {
    VkDevice device{};
    c.handle(device);
    VkPipelineLayout pipelineLayout{};
    c.raw(pipelineLayout);
    if (c.failed || !vk.DestroyPipelineLayout) return false;
    vk.DestroyPipelineLayout(device, pipelineLayout, nullptr);
    break;
}
case Call::CreateSampler: {
    VkDevice device{};
    c.handle(device);
    const VkSamplerCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkSampler* pSampler = nullptr;
    c.room(pSampler, 1);
    if (c.failed || !vk.CreateSampler) return false;
    auto r = vk.CreateSampler(device, pCreateInfo, nullptr, pSampler);
    out.raw(said(r));
    out.list(pSampler, 1);
    break;
}
case Call::DestroySampler: {
    VkDevice device{};
    c.handle(device);
    VkSampler sampler{};
    c.raw(sampler);
    if (c.failed || !vk.DestroySampler) return false;
    vk.DestroySampler(device, sampler, nullptr);
    break;
}
case Call::CreateDescriptorSetLayout: {
    VkDevice device{};
    c.handle(device);
    const VkDescriptorSetLayoutCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkDescriptorSetLayout* pSetLayout = nullptr;
    c.room(pSetLayout, 1);
    if (c.failed || !vk.CreateDescriptorSetLayout) return false;
    auto r = vk.CreateDescriptorSetLayout(device, pCreateInfo, nullptr, pSetLayout);
    out.raw(said(r));
    out.list(pSetLayout, 1);
    break;
}
case Call::DestroyDescriptorSetLayout: {
    VkDevice device{};
    c.handle(device);
    VkDescriptorSetLayout descriptorSetLayout{};
    c.raw(descriptorSetLayout);
    if (c.failed || !vk.DestroyDescriptorSetLayout) return false;
    vk.DestroyDescriptorSetLayout(device, descriptorSetLayout, nullptr);
    break;
}
case Call::CreateDescriptorPool: {
    VkDevice device{};
    c.handle(device);
    const VkDescriptorPoolCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkDescriptorPool* pDescriptorPool = nullptr;
    c.room(pDescriptorPool, 1);
    if (c.failed || !vk.CreateDescriptorPool) return false;
    auto r = vk.CreateDescriptorPool(device, pCreateInfo, nullptr, pDescriptorPool);
    out.raw(said(r));
    out.list(pDescriptorPool, 1);
    break;
}
case Call::DestroyDescriptorPool: {
    VkDevice device{};
    c.handle(device);
    VkDescriptorPool descriptorPool{};
    c.raw(descriptorPool);
    if (c.failed || !vk.DestroyDescriptorPool) return false;
    vk.DestroyDescriptorPool(device, descriptorPool, nullptr);
    break;
}
case Call::ResetDescriptorPool: {
    VkDevice device{};
    c.handle(device);
    VkDescriptorPool descriptorPool{};
    c.raw(descriptorPool);
    VkDescriptorPoolResetFlags flags{};
    c.raw(flags);
    if (c.failed || !vk.ResetDescriptorPool) return false;
    auto r = vk.ResetDescriptorPool(device, descriptorPool, flags);
    out.raw(said(r));
    break;
}
case Call::AllocateDescriptorSets: {
    VkDevice device{};
    c.handle(device);
    const VkDescriptorSetAllocateInfo* pAllocateInfo = nullptr;
    c.list(pAllocateInfo, 1);
    VkDescriptorSet* pDescriptorSets = nullptr;
    c.room(pDescriptorSets, pAllocateInfo->descriptorSetCount);
    if (c.failed || !vk.AllocateDescriptorSets) return false;
    auto r = vk.AllocateDescriptorSets(device, pAllocateInfo, pDescriptorSets);
    out.raw(said(r));
    out.list(pDescriptorSets, pAllocateInfo->descriptorSetCount);
    break;
}
case Call::FreeDescriptorSets: {
    VkDevice device{};
    c.handle(device);
    VkDescriptorPool descriptorPool{};
    c.raw(descriptorPool);
    uint32_t descriptorSetCount{};
    c.raw(descriptorSetCount);
    const VkDescriptorSet* pDescriptorSets = nullptr;
    c.list(pDescriptorSets, descriptorSetCount);
    if (c.failed || !vk.FreeDescriptorSets) return false;
    auto r = vk.FreeDescriptorSets(device, descriptorPool, descriptorSetCount, pDescriptorSets);
    out.raw(said(r));
    break;
}
case Call::UpdateDescriptorSets: {
    VkDevice device{};
    c.handle(device);
    uint32_t descriptorWriteCount{};
    c.raw(descriptorWriteCount);
    const VkWriteDescriptorSet* pDescriptorWrites = nullptr;
    c.list(pDescriptorWrites, descriptorWriteCount);
    uint32_t descriptorCopyCount{};
    c.raw(descriptorCopyCount);
    const VkCopyDescriptorSet* pDescriptorCopies = nullptr;
    c.list(pDescriptorCopies, descriptorCopyCount);
    if (c.failed || !vk.UpdateDescriptorSets) return false;
    vk.UpdateDescriptorSets(device, descriptorWriteCount, pDescriptorWrites, descriptorCopyCount, pDescriptorCopies);
    break;
}
case Call::CreateFramebuffer: {
    VkDevice device{};
    c.handle(device);
    const VkFramebufferCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkFramebuffer* pFramebuffer = nullptr;
    c.room(pFramebuffer, 1);
    if (c.failed || !vk.CreateFramebuffer) return false;
    auto r = vk.CreateFramebuffer(device, pCreateInfo, nullptr, pFramebuffer);
    out.raw(said(r));
    out.list(pFramebuffer, 1);
    break;
}
case Call::DestroyFramebuffer: {
    VkDevice device{};
    c.handle(device);
    VkFramebuffer framebuffer{};
    c.raw(framebuffer);
    if (c.failed || !vk.DestroyFramebuffer) return false;
    vk.DestroyFramebuffer(device, framebuffer, nullptr);
    break;
}
case Call::CreateRenderPass: {
    VkDevice device{};
    c.handle(device);
    const VkRenderPassCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkRenderPass* pRenderPass = nullptr;
    c.room(pRenderPass, 1);
    if (c.failed || !vk.CreateRenderPass) return false;
    auto r = vk.CreateRenderPass(device, pCreateInfo, nullptr, pRenderPass);
    out.raw(said(r));
    out.list(pRenderPass, 1);
    break;
}
case Call::DestroyRenderPass: {
    VkDevice device{};
    c.handle(device);
    VkRenderPass renderPass{};
    c.raw(renderPass);
    if (c.failed || !vk.DestroyRenderPass) return false;
    vk.DestroyRenderPass(device, renderPass, nullptr);
    break;
}
case Call::GetRenderAreaGranularity: {
    VkDevice device{};
    c.handle(device);
    VkRenderPass renderPass{};
    c.raw(renderPass);
    VkExtent2D* pGranularity = nullptr;
    c.room(pGranularity, 1);
    if (c.failed || !vk.GetRenderAreaGranularity) return false;
    vk.GetRenderAreaGranularity(device, renderPass, pGranularity);
    out.list(pGranularity, 1);
    break;
}
case Call::CreateCommandPool: {
    VkDevice device{};
    c.handle(device);
    const VkCommandPoolCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkCommandPool* pCommandPool = nullptr;
    c.room(pCommandPool, 1);
    if (c.failed || !vk.CreateCommandPool) return false;
    auto r = vk.CreateCommandPool(device, pCreateInfo, nullptr, pCommandPool);
    out.raw(said(r));
    out.list(pCommandPool, 1);
    break;
}
case Call::ResetCommandPool: {
    VkDevice device{};
    c.handle(device);
    VkCommandPool commandPool{};
    c.raw(commandPool);
    VkCommandPoolResetFlags flags{};
    c.raw(flags);
    if (c.failed || !vk.ResetCommandPool) return false;
    auto r = vk.ResetCommandPool(device, commandPool, flags);
    out.raw(said(r));
    break;
}
case Call::ResetCommandBuffer: {
    VkCommandBuffer commandBuffer{};
    c.handle(commandBuffer);
    VkCommandBufferResetFlags flags{};
    c.raw(flags);
    if (c.failed || !vk.ResetCommandBuffer) return false;
    auto r = vk.ResetCommandBuffer(commandBuffer, flags);
    out.raw(said(r));
    break;
}
case Call::CmdBindPipeline: {
    VkPipelineBindPoint pipelineBindPoint{};
    c.raw(pipelineBindPoint);
    VkPipeline pipeline{};
    c.raw(pipeline);
    if (!c.failed && vk.CmdBindPipeline) vk.CmdBindPipeline(cmd, pipelineBindPoint, pipeline);
    break;
}
case Call::CmdSetViewport: {
    uint32_t firstViewport{};
    c.raw(firstViewport);
    uint32_t viewportCount{};
    c.raw(viewportCount);
    const VkViewport* pViewports = nullptr;
    c.list(pViewports, viewportCount);
    if (!c.failed && vk.CmdSetViewport) vk.CmdSetViewport(cmd, firstViewport, viewportCount, pViewports);
    break;
}
case Call::CmdSetScissor: {
    uint32_t firstScissor{};
    c.raw(firstScissor);
    uint32_t scissorCount{};
    c.raw(scissorCount);
    const VkRect2D* pScissors = nullptr;
    c.list(pScissors, scissorCount);
    if (!c.failed && vk.CmdSetScissor) vk.CmdSetScissor(cmd, firstScissor, scissorCount, pScissors);
    break;
}
case Call::CmdSetLineWidth: {
    float lineWidth{};
    c.raw(lineWidth);
    if (!c.failed && vk.CmdSetLineWidth) vk.CmdSetLineWidth(cmd, lineWidth);
    break;
}
case Call::CmdSetDepthBias: {
    float depthBiasConstantFactor{};
    c.raw(depthBiasConstantFactor);
    float depthBiasClamp{};
    c.raw(depthBiasClamp);
    float depthBiasSlopeFactor{};
    c.raw(depthBiasSlopeFactor);
    if (!c.failed && vk.CmdSetDepthBias) vk.CmdSetDepthBias(cmd, depthBiasConstantFactor, depthBiasClamp, depthBiasSlopeFactor);
    break;
}
case Call::CmdSetBlendConstants: {
    const float* blendConstants = nullptr;
    c.list(blendConstants, 4);
    if (!c.failed && vk.CmdSetBlendConstants) vk.CmdSetBlendConstants(cmd, blendConstants);
    break;
}
case Call::CmdSetDepthBounds: {
    float minDepthBounds{};
    c.raw(minDepthBounds);
    float maxDepthBounds{};
    c.raw(maxDepthBounds);
    if (!c.failed && vk.CmdSetDepthBounds) vk.CmdSetDepthBounds(cmd, minDepthBounds, maxDepthBounds);
    break;
}
case Call::CmdSetStencilCompareMask: {
    VkStencilFaceFlags faceMask{};
    c.raw(faceMask);
    uint32_t compareMask{};
    c.raw(compareMask);
    if (!c.failed && vk.CmdSetStencilCompareMask) vk.CmdSetStencilCompareMask(cmd, faceMask, compareMask);
    break;
}
case Call::CmdSetStencilWriteMask: {
    VkStencilFaceFlags faceMask{};
    c.raw(faceMask);
    uint32_t writeMask{};
    c.raw(writeMask);
    if (!c.failed && vk.CmdSetStencilWriteMask) vk.CmdSetStencilWriteMask(cmd, faceMask, writeMask);
    break;
}
case Call::CmdSetStencilReference: {
    VkStencilFaceFlags faceMask{};
    c.raw(faceMask);
    uint32_t reference{};
    c.raw(reference);
    if (!c.failed && vk.CmdSetStencilReference) vk.CmdSetStencilReference(cmd, faceMask, reference);
    break;
}
case Call::CmdBindDescriptorSets: {
    VkPipelineBindPoint pipelineBindPoint{};
    c.raw(pipelineBindPoint);
    VkPipelineLayout layout{};
    c.raw(layout);
    uint32_t firstSet{};
    c.raw(firstSet);
    uint32_t descriptorSetCount{};
    c.raw(descriptorSetCount);
    const VkDescriptorSet* pDescriptorSets = nullptr;
    c.list(pDescriptorSets, descriptorSetCount);
    uint32_t dynamicOffsetCount{};
    c.raw(dynamicOffsetCount);
    const uint32_t* pDynamicOffsets = nullptr;
    c.list(pDynamicOffsets, dynamicOffsetCount);
    if (!c.failed && vk.CmdBindDescriptorSets) vk.CmdBindDescriptorSets(cmd, pipelineBindPoint, layout, firstSet, descriptorSetCount, pDescriptorSets, dynamicOffsetCount, pDynamicOffsets);
    break;
}
case Call::CmdBindIndexBuffer: {
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceSize offset{};
    c.raw(offset);
    VkIndexType indexType{};
    c.raw(indexType);
    if (!c.failed && vk.CmdBindIndexBuffer) vk.CmdBindIndexBuffer(cmd, buffer, offset, indexType);
    break;
}
case Call::CmdBindVertexBuffers: {
    uint32_t firstBinding{};
    c.raw(firstBinding);
    uint32_t bindingCount{};
    c.raw(bindingCount);
    const VkBuffer* pBuffers = nullptr;
    c.list(pBuffers, bindingCount);
    const VkDeviceSize* pOffsets = nullptr;
    c.list(pOffsets, bindingCount);
    if (!c.failed && vk.CmdBindVertexBuffers) vk.CmdBindVertexBuffers(cmd, firstBinding, bindingCount, pBuffers, pOffsets);
    break;
}
case Call::CmdDraw: {
    uint32_t vertexCount{};
    c.raw(vertexCount);
    uint32_t instanceCount{};
    c.raw(instanceCount);
    uint32_t firstVertex{};
    c.raw(firstVertex);
    uint32_t firstInstance{};
    c.raw(firstInstance);
    if (!c.failed && vk.CmdDraw) vk.CmdDraw(cmd, vertexCount, instanceCount, firstVertex, firstInstance);
    break;
}
case Call::CmdDrawIndexed: {
    uint32_t indexCount{};
    c.raw(indexCount);
    uint32_t instanceCount{};
    c.raw(instanceCount);
    uint32_t firstIndex{};
    c.raw(firstIndex);
    int32_t vertexOffset{};
    c.raw(vertexOffset);
    uint32_t firstInstance{};
    c.raw(firstInstance);
    if (!c.failed && vk.CmdDrawIndexed) vk.CmdDrawIndexed(cmd, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
    break;
}
case Call::CmdDrawIndirect: {
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceSize offset{};
    c.raw(offset);
    uint32_t drawCount{};
    c.raw(drawCount);
    uint32_t stride{};
    c.raw(stride);
    if (!c.failed && vk.CmdDrawIndirect) vk.CmdDrawIndirect(cmd, buffer, offset, drawCount, stride);
    break;
}
case Call::CmdDrawIndexedIndirect: {
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceSize offset{};
    c.raw(offset);
    uint32_t drawCount{};
    c.raw(drawCount);
    uint32_t stride{};
    c.raw(stride);
    if (!c.failed && vk.CmdDrawIndexedIndirect) vk.CmdDrawIndexedIndirect(cmd, buffer, offset, drawCount, stride);
    break;
}
case Call::CmdDispatch: {
    uint32_t groupCountX{};
    c.raw(groupCountX);
    uint32_t groupCountY{};
    c.raw(groupCountY);
    uint32_t groupCountZ{};
    c.raw(groupCountZ);
    if (!c.failed && vk.CmdDispatch) vk.CmdDispatch(cmd, groupCountX, groupCountY, groupCountZ);
    break;
}
case Call::CmdDispatchIndirect: {
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceSize offset{};
    c.raw(offset);
    if (!c.failed && vk.CmdDispatchIndirect) vk.CmdDispatchIndirect(cmd, buffer, offset);
    break;
}
case Call::CmdCopyBuffer: {
    VkBuffer srcBuffer{};
    c.raw(srcBuffer);
    VkBuffer dstBuffer{};
    c.raw(dstBuffer);
    uint32_t regionCount{};
    c.raw(regionCount);
    const VkBufferCopy* pRegions = nullptr;
    c.list(pRegions, regionCount);
    if (!c.failed && vk.CmdCopyBuffer) vk.CmdCopyBuffer(cmd, srcBuffer, dstBuffer, regionCount, pRegions);
    break;
}
case Call::CmdCopyImage: {
    VkImage srcImage{};
    c.raw(srcImage);
    VkImageLayout srcImageLayout{};
    c.layout(srcImageLayout);
    VkImage dstImage{};
    c.raw(dstImage);
    VkImageLayout dstImageLayout{};
    c.layout(dstImageLayout);
    uint32_t regionCount{};
    c.raw(regionCount);
    const VkImageCopy* pRegions = nullptr;
    c.list(pRegions, regionCount);
    if (!c.failed && vk.CmdCopyImage) vk.CmdCopyImage(cmd, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions);
    break;
}
case Call::CmdBlitImage: {
    VkImage srcImage{};
    c.raw(srcImage);
    VkImageLayout srcImageLayout{};
    c.layout(srcImageLayout);
    VkImage dstImage{};
    c.raw(dstImage);
    VkImageLayout dstImageLayout{};
    c.layout(dstImageLayout);
    uint32_t regionCount{};
    c.raw(regionCount);
    const VkImageBlit* pRegions = nullptr;
    c.list(pRegions, regionCount);
    VkFilter filter{};
    c.raw(filter);
    if (!c.failed && vk.CmdBlitImage) vk.CmdBlitImage(cmd, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions, filter);
    break;
}
case Call::CmdCopyBufferToImage: {
    VkBuffer srcBuffer{};
    c.raw(srcBuffer);
    VkImage dstImage{};
    c.raw(dstImage);
    VkImageLayout dstImageLayout{};
    c.layout(dstImageLayout);
    uint32_t regionCount{};
    c.raw(regionCount);
    const VkBufferImageCopy* pRegions = nullptr;
    c.list(pRegions, regionCount);
    if (!c.failed && vk.CmdCopyBufferToImage) vk.CmdCopyBufferToImage(cmd, srcBuffer, dstImage, dstImageLayout, regionCount, pRegions);
    break;
}
case Call::CmdCopyImageToBuffer: {
    VkImage srcImage{};
    c.raw(srcImage);
    VkImageLayout srcImageLayout{};
    c.layout(srcImageLayout);
    VkBuffer dstBuffer{};
    c.raw(dstBuffer);
    uint32_t regionCount{};
    c.raw(regionCount);
    const VkBufferImageCopy* pRegions = nullptr;
    c.list(pRegions, regionCount);
    if (!c.failed && vk.CmdCopyImageToBuffer) vk.CmdCopyImageToBuffer(cmd, srcImage, srcImageLayout, dstBuffer, regionCount, pRegions);
    break;
}
case Call::CmdUpdateBuffer: {
    VkBuffer dstBuffer{};
    c.raw(dstBuffer);
    VkDeviceSize dstOffset{};
    c.raw(dstOffset);
    VkDeviceSize dataSize{};
    c.raw(dataSize);
    const void* pData = nullptr;
    c.bytes(pData, dataSize);
    if (!c.failed && vk.CmdUpdateBuffer) vk.CmdUpdateBuffer(cmd, dstBuffer, dstOffset, dataSize, pData);
    break;
}
case Call::CmdFillBuffer: {
    VkBuffer dstBuffer{};
    c.raw(dstBuffer);
    VkDeviceSize dstOffset{};
    c.raw(dstOffset);
    VkDeviceSize size{};
    c.raw(size);
    uint32_t data{};
    c.raw(data);
    if (!c.failed && vk.CmdFillBuffer) vk.CmdFillBuffer(cmd, dstBuffer, dstOffset, size, data);
    break;
}
case Call::CmdClearColorImage: {
    VkImage image{};
    c.raw(image);
    VkImageLayout imageLayout{};
    c.layout(imageLayout);
    const VkClearColorValue* pColor = nullptr;
    c.list(pColor, 1);
    uint32_t rangeCount{};
    c.raw(rangeCount);
    const VkImageSubresourceRange* pRanges = nullptr;
    c.list(pRanges, rangeCount);
    if (!c.failed && vk.CmdClearColorImage) vk.CmdClearColorImage(cmd, image, imageLayout, pColor, rangeCount, pRanges);
    break;
}
case Call::CmdClearDepthStencilImage: {
    VkImage image{};
    c.raw(image);
    VkImageLayout imageLayout{};
    c.layout(imageLayout);
    const VkClearDepthStencilValue* pDepthStencil = nullptr;
    c.list(pDepthStencil, 1);
    uint32_t rangeCount{};
    c.raw(rangeCount);
    const VkImageSubresourceRange* pRanges = nullptr;
    c.list(pRanges, rangeCount);
    if (!c.failed && vk.CmdClearDepthStencilImage) vk.CmdClearDepthStencilImage(cmd, image, imageLayout, pDepthStencil, rangeCount, pRanges);
    break;
}
case Call::CmdClearAttachments: {
    uint32_t attachmentCount{};
    c.raw(attachmentCount);
    const VkClearAttachment* pAttachments = nullptr;
    c.list(pAttachments, attachmentCount);
    uint32_t rectCount{};
    c.raw(rectCount);
    const VkClearRect* pRects = nullptr;
    c.list(pRects, rectCount);
    if (!c.failed && vk.CmdClearAttachments) vk.CmdClearAttachments(cmd, attachmentCount, pAttachments, rectCount, pRects);
    break;
}
case Call::CmdResolveImage: {
    VkImage srcImage{};
    c.raw(srcImage);
    VkImageLayout srcImageLayout{};
    c.layout(srcImageLayout);
    VkImage dstImage{};
    c.raw(dstImage);
    VkImageLayout dstImageLayout{};
    c.layout(dstImageLayout);
    uint32_t regionCount{};
    c.raw(regionCount);
    const VkImageResolve* pRegions = nullptr;
    c.list(pRegions, regionCount);
    if (!c.failed && vk.CmdResolveImage) vk.CmdResolveImage(cmd, srcImage, srcImageLayout, dstImage, dstImageLayout, regionCount, pRegions);
    break;
}
case Call::CmdSetEvent: {
    VkEvent event{};
    c.raw(event);
    VkPipelineStageFlags stageMask{};
    c.raw(stageMask);
    if (!c.failed && vk.CmdSetEvent) vk.CmdSetEvent(cmd, event, stageMask);
    break;
}
case Call::CmdResetEvent: {
    VkEvent event{};
    c.raw(event);
    VkPipelineStageFlags stageMask{};
    c.raw(stageMask);
    if (!c.failed && vk.CmdResetEvent) vk.CmdResetEvent(cmd, event, stageMask);
    break;
}
case Call::CmdWaitEvents: {
    uint32_t eventCount{};
    c.raw(eventCount);
    const VkEvent* pEvents = nullptr;
    c.list(pEvents, eventCount);
    VkPipelineStageFlags srcStageMask{};
    c.raw(srcStageMask);
    VkPipelineStageFlags dstStageMask{};
    c.raw(dstStageMask);
    uint32_t memoryBarrierCount{};
    c.raw(memoryBarrierCount);
    const VkMemoryBarrier* pMemoryBarriers = nullptr;
    c.list(pMemoryBarriers, memoryBarrierCount);
    uint32_t bufferMemoryBarrierCount{};
    c.raw(bufferMemoryBarrierCount);
    const VkBufferMemoryBarrier* pBufferMemoryBarriers = nullptr;
    c.list(pBufferMemoryBarriers, bufferMemoryBarrierCount);
    uint32_t imageMemoryBarrierCount{};
    c.raw(imageMemoryBarrierCount);
    const VkImageMemoryBarrier* pImageMemoryBarriers = nullptr;
    c.list(pImageMemoryBarriers, imageMemoryBarrierCount);
    if (!c.failed && vk.CmdWaitEvents) vk.CmdWaitEvents(cmd, eventCount, pEvents, srcStageMask, dstStageMask, memoryBarrierCount, pMemoryBarriers, bufferMemoryBarrierCount, pBufferMemoryBarriers, imageMemoryBarrierCount, pImageMemoryBarriers);
    break;
}
case Call::CmdPipelineBarrier: {
    VkPipelineStageFlags srcStageMask{};
    c.raw(srcStageMask);
    VkPipelineStageFlags dstStageMask{};
    c.raw(dstStageMask);
    VkDependencyFlags dependencyFlags{};
    c.raw(dependencyFlags);
    uint32_t memoryBarrierCount{};
    c.raw(memoryBarrierCount);
    const VkMemoryBarrier* pMemoryBarriers = nullptr;
    c.list(pMemoryBarriers, memoryBarrierCount);
    uint32_t bufferMemoryBarrierCount{};
    c.raw(bufferMemoryBarrierCount);
    const VkBufferMemoryBarrier* pBufferMemoryBarriers = nullptr;
    c.list(pBufferMemoryBarriers, bufferMemoryBarrierCount);
    uint32_t imageMemoryBarrierCount{};
    c.raw(imageMemoryBarrierCount);
    const VkImageMemoryBarrier* pImageMemoryBarriers = nullptr;
    c.list(pImageMemoryBarriers, imageMemoryBarrierCount);
    if (!c.failed && vk.CmdPipelineBarrier) vk.CmdPipelineBarrier(cmd, srcStageMask, dstStageMask, dependencyFlags, memoryBarrierCount, pMemoryBarriers, bufferMemoryBarrierCount, pBufferMemoryBarriers, imageMemoryBarrierCount, pImageMemoryBarriers);
    break;
}
case Call::CmdBeginQuery: {
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t query{};
    c.raw(query);
    VkQueryControlFlags flags{};
    c.raw(flags);
    if (!c.failed && vk.CmdBeginQuery) vk.CmdBeginQuery(cmd, queryPool, query, flags);
    break;
}
case Call::CmdEndQuery: {
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t query{};
    c.raw(query);
    if (!c.failed && vk.CmdEndQuery) vk.CmdEndQuery(cmd, queryPool, query);
    break;
}
case Call::CmdResetQueryPool: {
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t firstQuery{};
    c.raw(firstQuery);
    uint32_t queryCount{};
    c.raw(queryCount);
    if (!c.failed && vk.CmdResetQueryPool) vk.CmdResetQueryPool(cmd, queryPool, firstQuery, queryCount);
    break;
}
case Call::CmdWriteTimestamp: {
    VkPipelineStageFlagBits pipelineStage{};
    c.raw(pipelineStage);
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t query{};
    c.raw(query);
    if (!c.failed && vk.CmdWriteTimestamp) vk.CmdWriteTimestamp(cmd, pipelineStage, queryPool, query);
    break;
}
case Call::CmdCopyQueryPoolResults: {
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t firstQuery{};
    c.raw(firstQuery);
    uint32_t queryCount{};
    c.raw(queryCount);
    VkBuffer dstBuffer{};
    c.raw(dstBuffer);
    VkDeviceSize dstOffset{};
    c.raw(dstOffset);
    VkDeviceSize stride{};
    c.raw(stride);
    VkQueryResultFlags flags{};
    c.raw(flags);
    if (!c.failed && vk.CmdCopyQueryPoolResults) vk.CmdCopyQueryPoolResults(cmd, queryPool, firstQuery, queryCount, dstBuffer, dstOffset, stride, flags);
    break;
}
case Call::CmdPushConstants: {
    VkPipelineLayout layout{};
    c.raw(layout);
    VkShaderStageFlags stageFlags{};
    c.raw(stageFlags);
    uint32_t offset{};
    c.raw(offset);
    uint32_t size{};
    c.raw(size);
    const void* pValues = nullptr;
    c.bytes(pValues, size);
    if (!c.failed && vk.CmdPushConstants) vk.CmdPushConstants(cmd, layout, stageFlags, offset, size, pValues);
    break;
}
case Call::CmdBeginRenderPass: {
    const VkRenderPassBeginInfo* pRenderPassBegin = nullptr;
    c.list(pRenderPassBegin, 1);
    VkSubpassContents contents{};
    c.raw(contents);
    if (!c.failed && vk.CmdBeginRenderPass) vk.CmdBeginRenderPass(cmd, pRenderPassBegin, contents);
    break;
}
case Call::CmdNextSubpass: {
    VkSubpassContents contents{};
    c.raw(contents);
    if (!c.failed && vk.CmdNextSubpass) vk.CmdNextSubpass(cmd, contents);
    break;
}
case Call::CmdEndRenderPass: {
    if (!c.failed && vk.CmdEndRenderPass) vk.CmdEndRenderPass(cmd);
    break;
}
case Call::CmdExecuteCommands: {
    uint32_t commandBufferCount{};
    c.raw(commandBufferCount);
    const VkCommandBuffer* pCommandBuffers = nullptr;
    c.list(pCommandBuffers, commandBufferCount);
    if (!c.failed && vk.CmdExecuteCommands) vk.CmdExecuteCommands(cmd, commandBufferCount, pCommandBuffers);
    break;
}
case Call::BindBufferMemory2: {
    VkDevice device{};
    c.handle(device);
    uint32_t bindInfoCount{};
    c.raw(bindInfoCount);
    const VkBindBufferMemoryInfo* pBindInfos = nullptr;
    c.list(pBindInfos, bindInfoCount);
    if (c.failed || !vk.BindBufferMemory2) return false;
    auto r = vk.BindBufferMemory2(device, bindInfoCount, pBindInfos);
    out.raw(said(r));
    break;
}
case Call::BindImageMemory2: {
    VkDevice device{};
    c.handle(device);
    uint32_t bindInfoCount{};
    c.raw(bindInfoCount);
    const VkBindImageMemoryInfo* pBindInfos = nullptr;
    c.list(pBindInfos, bindInfoCount);
    if (c.failed || !vk.BindImageMemory2) return false;
    auto r = vk.BindImageMemory2(device, bindInfoCount, pBindInfos);
    out.raw(said(r));
    break;
}
case Call::GetDeviceGroupPeerMemoryFeatures: {
    VkDevice device{};
    c.handle(device);
    uint32_t heapIndex{};
    c.raw(heapIndex);
    uint32_t localDeviceIndex{};
    c.raw(localDeviceIndex);
    uint32_t remoteDeviceIndex{};
    c.raw(remoteDeviceIndex);
    VkPeerMemoryFeatureFlags* pPeerMemoryFeatures = nullptr;
    c.room(pPeerMemoryFeatures, 1);
    if (c.failed || !vk.GetDeviceGroupPeerMemoryFeatures) return false;
    vk.GetDeviceGroupPeerMemoryFeatures(device, heapIndex, localDeviceIndex, remoteDeviceIndex, pPeerMemoryFeatures);
    out.list(pPeerMemoryFeatures, 1);
    break;
}
case Call::CmdSetDeviceMask: {
    uint32_t deviceMask{};
    c.raw(deviceMask);
    if (!c.failed && vk.CmdSetDeviceMask) vk.CmdSetDeviceMask(cmd, deviceMask);
    break;
}
case Call::CmdDispatchBase: {
    uint32_t baseGroupX{};
    c.raw(baseGroupX);
    uint32_t baseGroupY{};
    c.raw(baseGroupY);
    uint32_t baseGroupZ{};
    c.raw(baseGroupZ);
    uint32_t groupCountX{};
    c.raw(groupCountX);
    uint32_t groupCountY{};
    c.raw(groupCountY);
    uint32_t groupCountZ{};
    c.raw(groupCountZ);
    if (!c.failed && vk.CmdDispatchBase) vk.CmdDispatchBase(cmd, baseGroupX, baseGroupY, baseGroupZ, groupCountX, groupCountY, groupCountZ);
    break;
}
case Call::GetImageMemoryRequirements2: {
    VkDevice device{};
    c.handle(device);
    const VkImageMemoryRequirementsInfo2* pInfo = nullptr;
    c.list(pInfo, 1);
    VkMemoryRequirements2* pMemoryRequirements = nullptr;
    c.room(pMemoryRequirements, 1);
    if (c.failed || !vk.GetImageMemoryRequirements2) return false;
    vk.GetImageMemoryRequirements2(device, pInfo, pMemoryRequirements);
    out.list(pMemoryRequirements, 1);
    break;
}
case Call::GetBufferMemoryRequirements2: {
    VkDevice device{};
    c.handle(device);
    const VkBufferMemoryRequirementsInfo2* pInfo = nullptr;
    c.list(pInfo, 1);
    VkMemoryRequirements2* pMemoryRequirements = nullptr;
    c.room(pMemoryRequirements, 1);
    if (c.failed || !vk.GetBufferMemoryRequirements2) return false;
    vk.GetBufferMemoryRequirements2(device, pInfo, pMemoryRequirements);
    out.list(pMemoryRequirements, 1);
    break;
}
case Call::GetImageSparseMemoryRequirements2: {
    VkDevice device{};
    c.handle(device);
    const VkImageSparseMemoryRequirementsInfo2* pInfo = nullptr;
    c.list(pInfo, 1);
    uint32_t* pSparseMemoryRequirementCount = nullptr;
    c.count(pSparseMemoryRequirementCount);
    VkSparseImageMemoryRequirements2* pSparseMemoryRequirements = nullptr;
    c.room(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    if (c.failed || !vk.GetImageSparseMemoryRequirements2) return false;
    vk.GetImageSparseMemoryRequirements2(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
    out.count(pSparseMemoryRequirementCount);
    out.list(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    break;
}
case Call::GetPhysicalDeviceFeatures2: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkPhysicalDeviceFeatures2* pFeatures = nullptr;
    c.room(pFeatures, 1);
    if (c.failed || !vk.GetPhysicalDeviceFeatures2) return false;
    vk.GetPhysicalDeviceFeatures2(physicalDevice, pFeatures);
    out.list(pFeatures, 1);
    break;
}
case Call::GetPhysicalDeviceFormatProperties2: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkFormat format{};
    c.raw(format);
    VkFormatProperties2* pFormatProperties = nullptr;
    c.room(pFormatProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceFormatProperties2) return false;
    vk.GetPhysicalDeviceFormatProperties2(physicalDevice, format, pFormatProperties);
    out.list(pFormatProperties, 1);
    break;
}
case Call::GetPhysicalDeviceImageFormatProperties2: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    const VkPhysicalDeviceImageFormatInfo2* pImageFormatInfo = nullptr;
    c.list(pImageFormatInfo, 1);
    VkImageFormatProperties2* pImageFormatProperties = nullptr;
    c.room(pImageFormatProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceImageFormatProperties2) return false;
    auto r = vk.GetPhysicalDeviceImageFormatProperties2(physicalDevice, pImageFormatInfo, pImageFormatProperties);
    out.raw(said(r));
    out.list(pImageFormatProperties, 1);
    break;
}
case Call::GetPhysicalDeviceQueueFamilyProperties2: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    uint32_t* pQueueFamilyPropertyCount = nullptr;
    c.count(pQueueFamilyPropertyCount);
    VkQueueFamilyProperties2* pQueueFamilyProperties = nullptr;
    c.room(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
    if (c.failed || !vk.GetPhysicalDeviceQueueFamilyProperties2) return false;
    vk.GetPhysicalDeviceQueueFamilyProperties2(physicalDevice, pQueueFamilyPropertyCount, pQueueFamilyProperties);
    out.count(pQueueFamilyPropertyCount);
    out.list(pQueueFamilyProperties, (pQueueFamilyPropertyCount ? *pQueueFamilyPropertyCount : 0));
    break;
}
case Call::GetPhysicalDeviceMemoryProperties2: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkPhysicalDeviceMemoryProperties2* pMemoryProperties = nullptr;
    c.room(pMemoryProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceMemoryProperties2) return false;
    vk.GetPhysicalDeviceMemoryProperties2(physicalDevice, pMemoryProperties);
    out.list(pMemoryProperties, 1);
    break;
}
case Call::GetPhysicalDeviceSparseImageFormatProperties2: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    const VkPhysicalDeviceSparseImageFormatInfo2* pFormatInfo = nullptr;
    c.list(pFormatInfo, 1);
    uint32_t* pPropertyCount = nullptr;
    c.count(pPropertyCount);
    VkSparseImageFormatProperties2* pProperties = nullptr;
    c.room(pProperties, (pPropertyCount ? *pPropertyCount : 0));
    if (c.failed || !vk.GetPhysicalDeviceSparseImageFormatProperties2) return false;
    vk.GetPhysicalDeviceSparseImageFormatProperties2(physicalDevice, pFormatInfo, pPropertyCount, pProperties);
    out.count(pPropertyCount);
    out.list(pProperties, (pPropertyCount ? *pPropertyCount : 0));
    break;
}
case Call::TrimCommandPool: {
    VkDevice device{};
    c.handle(device);
    VkCommandPool commandPool{};
    c.raw(commandPool);
    VkCommandPoolTrimFlags flags{};
    c.raw(flags);
    if (c.failed || !vk.TrimCommandPool) return false;
    vk.TrimCommandPool(device, commandPool, flags);
    break;
}
case Call::CreateSamplerYcbcrConversion: {
    VkDevice device{};
    c.handle(device);
    const VkSamplerYcbcrConversionCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkSamplerYcbcrConversion* pYcbcrConversion = nullptr;
    c.room(pYcbcrConversion, 1);
    if (c.failed || !vk.CreateSamplerYcbcrConversion) return false;
    auto r = vk.CreateSamplerYcbcrConversion(device, pCreateInfo, nullptr, pYcbcrConversion);
    out.raw(said(r));
    out.list(pYcbcrConversion, 1);
    break;
}
case Call::DestroySamplerYcbcrConversion: {
    VkDevice device{};
    c.handle(device);
    VkSamplerYcbcrConversion ycbcrConversion{};
    c.raw(ycbcrConversion);
    if (c.failed || !vk.DestroySamplerYcbcrConversion) return false;
    vk.DestroySamplerYcbcrConversion(device, ycbcrConversion, nullptr);
    break;
}
case Call::GetPhysicalDeviceExternalBufferProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    const VkPhysicalDeviceExternalBufferInfo* pExternalBufferInfo = nullptr;
    c.list(pExternalBufferInfo, 1);
    VkExternalBufferProperties* pExternalBufferProperties = nullptr;
    c.room(pExternalBufferProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceExternalBufferProperties) return false;
    vk.GetPhysicalDeviceExternalBufferProperties(physicalDevice, pExternalBufferInfo, pExternalBufferProperties);
    out.list(pExternalBufferProperties, 1);
    break;
}
case Call::GetPhysicalDeviceExternalFenceProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    const VkPhysicalDeviceExternalFenceInfo* pExternalFenceInfo = nullptr;
    c.list(pExternalFenceInfo, 1);
    VkExternalFenceProperties* pExternalFenceProperties = nullptr;
    c.room(pExternalFenceProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceExternalFenceProperties) return false;
    vk.GetPhysicalDeviceExternalFenceProperties(physicalDevice, pExternalFenceInfo, pExternalFenceProperties);
    out.list(pExternalFenceProperties, 1);
    break;
}
case Call::GetPhysicalDeviceExternalSemaphoreProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    const VkPhysicalDeviceExternalSemaphoreInfo* pExternalSemaphoreInfo = nullptr;
    c.list(pExternalSemaphoreInfo, 1);
    VkExternalSemaphoreProperties* pExternalSemaphoreProperties = nullptr;
    c.room(pExternalSemaphoreProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceExternalSemaphoreProperties) return false;
    vk.GetPhysicalDeviceExternalSemaphoreProperties(physicalDevice, pExternalSemaphoreInfo, pExternalSemaphoreProperties);
    out.list(pExternalSemaphoreProperties, 1);
    break;
}
case Call::GetDescriptorSetLayoutSupport: {
    VkDevice device{};
    c.handle(device);
    const VkDescriptorSetLayoutCreateInfo* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkDescriptorSetLayoutSupport* pSupport = nullptr;
    c.room(pSupport, 1);
    if (c.failed || !vk.GetDescriptorSetLayoutSupport) return false;
    vk.GetDescriptorSetLayoutSupport(device, pCreateInfo, pSupport);
    out.list(pSupport, 1);
    break;
}
case Call::CmdDrawIndirectCount: {
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceSize offset{};
    c.raw(offset);
    VkBuffer countBuffer{};
    c.raw(countBuffer);
    VkDeviceSize countBufferOffset{};
    c.raw(countBufferOffset);
    uint32_t maxDrawCount{};
    c.raw(maxDrawCount);
    uint32_t stride{};
    c.raw(stride);
    if (!c.failed && vk.CmdDrawIndirectCount) vk.CmdDrawIndirectCount(cmd, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
    break;
}
case Call::CmdDrawIndexedIndirectCount: {
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceSize offset{};
    c.raw(offset);
    VkBuffer countBuffer{};
    c.raw(countBuffer);
    VkDeviceSize countBufferOffset{};
    c.raw(countBufferOffset);
    uint32_t maxDrawCount{};
    c.raw(maxDrawCount);
    uint32_t stride{};
    c.raw(stride);
    if (!c.failed && vk.CmdDrawIndexedIndirectCount) vk.CmdDrawIndexedIndirectCount(cmd, buffer, offset, countBuffer, countBufferOffset, maxDrawCount, stride);
    break;
}
case Call::CreateRenderPass2: {
    VkDevice device{};
    c.handle(device);
    const VkRenderPassCreateInfo2* pCreateInfo = nullptr;
    c.list(pCreateInfo, 1);
    VkRenderPass* pRenderPass = nullptr;
    c.room(pRenderPass, 1);
    if (c.failed || !vk.CreateRenderPass2) return false;
    auto r = vk.CreateRenderPass2(device, pCreateInfo, nullptr, pRenderPass);
    out.raw(said(r));
    out.list(pRenderPass, 1);
    break;
}
case Call::CmdBeginRenderPass2: {
    const VkRenderPassBeginInfo* pRenderPassBegin = nullptr;
    c.list(pRenderPassBegin, 1);
    const VkSubpassBeginInfo* pSubpassBeginInfo = nullptr;
    c.list(pSubpassBeginInfo, 1);
    if (!c.failed && vk.CmdBeginRenderPass2) vk.CmdBeginRenderPass2(cmd, pRenderPassBegin, pSubpassBeginInfo);
    break;
}
case Call::CmdNextSubpass2: {
    const VkSubpassBeginInfo* pSubpassBeginInfo = nullptr;
    c.list(pSubpassBeginInfo, 1);
    const VkSubpassEndInfo* pSubpassEndInfo = nullptr;
    c.list(pSubpassEndInfo, 1);
    if (!c.failed && vk.CmdNextSubpass2) vk.CmdNextSubpass2(cmd, pSubpassBeginInfo, pSubpassEndInfo);
    break;
}
case Call::CmdEndRenderPass2: {
    const VkSubpassEndInfo* pSubpassEndInfo = nullptr;
    c.list(pSubpassEndInfo, 1);
    if (!c.failed && vk.CmdEndRenderPass2) vk.CmdEndRenderPass2(cmd, pSubpassEndInfo);
    break;
}
case Call::ResetQueryPool: {
    VkDevice device{};
    c.handle(device);
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t firstQuery{};
    c.raw(firstQuery);
    uint32_t queryCount{};
    c.raw(queryCount);
    if (c.failed || !vk.ResetQueryPool) return false;
    vk.ResetQueryPool(device, queryPool, firstQuery, queryCount);
    break;
}
case Call::GetSemaphoreCounterValue: {
    VkDevice device{};
    c.handle(device);
    VkSemaphore semaphore{};
    c.raw(semaphore);
    uint64_t* pValue = nullptr;
    c.room(pValue, 1);
    if (c.failed || !vk.GetSemaphoreCounterValue) return false;
    auto r = vk.GetSemaphoreCounterValue(device, semaphore, pValue);
    out.raw(said(r));
    out.list(pValue, 1);
    break;
}
case Call::SignalSemaphore: {
    VkDevice device{};
    c.handle(device);
    const VkSemaphoreSignalInfo* pSignalInfo = nullptr;
    c.list(pSignalInfo, 1);
    if (c.failed || !vk.SignalSemaphore) return false;
    auto r = vk.SignalSemaphore(device, pSignalInfo);
    out.raw(said(r));
    break;
}
case Call::GetBufferDeviceAddress: {
    VkDevice device{};
    c.handle(device);
    const VkBufferDeviceAddressInfo* pInfo = nullptr;
    c.list(pInfo, 1);
    if (c.failed || !vk.GetBufferDeviceAddress) return false;
    auto r = vk.GetBufferDeviceAddress(device, pInfo);
    out.raw(said(r));
    break;
}
case Call::GetBufferOpaqueCaptureAddress: {
    VkDevice device{};
    c.handle(device);
    const VkBufferDeviceAddressInfo* pInfo = nullptr;
    c.list(pInfo, 1);
    if (c.failed || !vk.GetBufferOpaqueCaptureAddress) return false;
    auto r = vk.GetBufferOpaqueCaptureAddress(device, pInfo);
    out.raw(said(r));
    break;
}
case Call::GetDeviceMemoryOpaqueCaptureAddress: {
    VkDevice device{};
    c.handle(device);
    const VkDeviceMemoryOpaqueCaptureAddressInfo* pInfo = nullptr;
    c.list(pInfo, 1);
    if (c.failed || !vk.GetDeviceMemoryOpaqueCaptureAddress) return false;
    auto r = vk.GetDeviceMemoryOpaqueCaptureAddress(device, pInfo);
    out.raw(said(r));
    break;
}
case Call::GetPhysicalDeviceToolProperties: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    uint32_t* pToolCount = nullptr;
    c.count(pToolCount);
    VkPhysicalDeviceToolProperties* pToolProperties = nullptr;
    c.room(pToolProperties, (pToolCount ? *pToolCount : 0));
    if (c.failed || !vk.GetPhysicalDeviceToolProperties) return false;
    auto r = vk.GetPhysicalDeviceToolProperties(physicalDevice, pToolCount, pToolProperties);
    out.raw(said(r));
    out.count(pToolCount);
    out.list(pToolProperties, (pToolCount ? *pToolCount : 0));
    break;
}
case Call::CmdSetEvent2: {
    VkEvent event{};
    c.raw(event);
    const VkDependencyInfo* pDependencyInfo = nullptr;
    c.list(pDependencyInfo, 1);
    if (!c.failed && vk.CmdSetEvent2) vk.CmdSetEvent2(cmd, event, pDependencyInfo);
    break;
}
case Call::CmdResetEvent2: {
    VkEvent event{};
    c.raw(event);
    VkPipelineStageFlags2 stageMask{};
    c.raw(stageMask);
    if (!c.failed && vk.CmdResetEvent2) vk.CmdResetEvent2(cmd, event, stageMask);
    break;
}
case Call::CmdWaitEvents2: {
    uint32_t eventCount{};
    c.raw(eventCount);
    const VkEvent* pEvents = nullptr;
    c.list(pEvents, eventCount);
    const VkDependencyInfo* pDependencyInfos = nullptr;
    c.list(pDependencyInfos, eventCount);
    if (!c.failed && vk.CmdWaitEvents2) vk.CmdWaitEvents2(cmd, eventCount, pEvents, pDependencyInfos);
    break;
}
case Call::CmdPipelineBarrier2: {
    const VkDependencyInfo* pDependencyInfo = nullptr;
    c.list(pDependencyInfo, 1);
    if (!c.failed && vk.CmdPipelineBarrier2) vk.CmdPipelineBarrier2(cmd, pDependencyInfo);
    break;
}
case Call::CmdWriteTimestamp2: {
    VkPipelineStageFlags2 stage{};
    c.raw(stage);
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t query{};
    c.raw(query);
    if (!c.failed && vk.CmdWriteTimestamp2) vk.CmdWriteTimestamp2(cmd, stage, queryPool, query);
    break;
}
case Call::QueueSubmit2: {
    VkQueue queue{};
    c.handle(queue);
    uint32_t submitCount{};
    c.raw(submitCount);
    const VkSubmitInfo2* pSubmits = nullptr;
    c.list(pSubmits, submitCount);
    VkFence fence{};
    c.raw(fence);
    if (c.failed || !vk.QueueSubmit2) return false;
    std::lock_guard turn(g_queue);
    auto r = vk.QueueSubmit2(queue, submitCount, pSubmits, fence);
    out.raw(said(r));
    break;
}
case Call::CmdCopyBuffer2: {
    const VkCopyBufferInfo2* pCopyBufferInfo = nullptr;
    c.list(pCopyBufferInfo, 1);
    if (!c.failed && vk.CmdCopyBuffer2) vk.CmdCopyBuffer2(cmd, pCopyBufferInfo);
    break;
}
case Call::CmdCopyImage2: {
    const VkCopyImageInfo2* pCopyImageInfo = nullptr;
    c.list(pCopyImageInfo, 1);
    if (!c.failed && vk.CmdCopyImage2) vk.CmdCopyImage2(cmd, pCopyImageInfo);
    break;
}
case Call::CmdCopyBufferToImage2: {
    const VkCopyBufferToImageInfo2* pCopyBufferToImageInfo = nullptr;
    c.list(pCopyBufferToImageInfo, 1);
    if (!c.failed && vk.CmdCopyBufferToImage2) vk.CmdCopyBufferToImage2(cmd, pCopyBufferToImageInfo);
    break;
}
case Call::CmdCopyImageToBuffer2: {
    const VkCopyImageToBufferInfo2* pCopyImageToBufferInfo = nullptr;
    c.list(pCopyImageToBufferInfo, 1);
    if (!c.failed && vk.CmdCopyImageToBuffer2) vk.CmdCopyImageToBuffer2(cmd, pCopyImageToBufferInfo);
    break;
}
case Call::CmdBlitImage2: {
    const VkBlitImageInfo2* pBlitImageInfo = nullptr;
    c.list(pBlitImageInfo, 1);
    if (!c.failed && vk.CmdBlitImage2) vk.CmdBlitImage2(cmd, pBlitImageInfo);
    break;
}
case Call::CmdResolveImage2: {
    const VkResolveImageInfo2* pResolveImageInfo = nullptr;
    c.list(pResolveImageInfo, 1);
    if (!c.failed && vk.CmdResolveImage2) vk.CmdResolveImage2(cmd, pResolveImageInfo);
    break;
}
case Call::CmdBeginRendering: {
    const VkRenderingInfo* pRenderingInfo = nullptr;
    c.list(pRenderingInfo, 1);
    if (!c.failed && vk.CmdBeginRendering) vk.CmdBeginRendering(cmd, pRenderingInfo);
    break;
}
case Call::CmdEndRendering: {
    if (!c.failed && vk.CmdEndRendering) vk.CmdEndRendering(cmd);
    break;
}
case Call::CmdSetCullMode: {
    VkCullModeFlags cullMode{};
    c.raw(cullMode);
    if (!c.failed && vk.CmdSetCullMode) vk.CmdSetCullMode(cmd, cullMode);
    break;
}
case Call::CmdSetFrontFace: {
    VkFrontFace frontFace{};
    c.raw(frontFace);
    if (!c.failed && vk.CmdSetFrontFace) vk.CmdSetFrontFace(cmd, frontFace);
    break;
}
case Call::CmdSetPrimitiveTopology: {
    VkPrimitiveTopology primitiveTopology{};
    c.raw(primitiveTopology);
    if (!c.failed && vk.CmdSetPrimitiveTopology) vk.CmdSetPrimitiveTopology(cmd, primitiveTopology);
    break;
}
case Call::CmdSetViewportWithCount: {
    uint32_t viewportCount{};
    c.raw(viewportCount);
    const VkViewport* pViewports = nullptr;
    c.list(pViewports, viewportCount);
    if (!c.failed && vk.CmdSetViewportWithCount) vk.CmdSetViewportWithCount(cmd, viewportCount, pViewports);
    break;
}
case Call::CmdSetScissorWithCount: {
    uint32_t scissorCount{};
    c.raw(scissorCount);
    const VkRect2D* pScissors = nullptr;
    c.list(pScissors, scissorCount);
    if (!c.failed && vk.CmdSetScissorWithCount) vk.CmdSetScissorWithCount(cmd, scissorCount, pScissors);
    break;
}
case Call::CmdBindVertexBuffers2: {
    uint32_t firstBinding{};
    c.raw(firstBinding);
    uint32_t bindingCount{};
    c.raw(bindingCount);
    const VkBuffer* pBuffers = nullptr;
    c.list(pBuffers, bindingCount);
    const VkDeviceSize* pOffsets = nullptr;
    c.list(pOffsets, bindingCount);
    const VkDeviceSize* pSizes = nullptr;
    c.list(pSizes, bindingCount);
    const VkDeviceSize* pStrides = nullptr;
    c.list(pStrides, bindingCount);
    if (!c.failed && vk.CmdBindVertexBuffers2) vk.CmdBindVertexBuffers2(cmd, firstBinding, bindingCount, pBuffers, pOffsets, pSizes, pStrides);
    break;
}
case Call::CmdSetDepthTestEnable: {
    VkBool32 depthTestEnable{};
    c.raw(depthTestEnable);
    if (!c.failed && vk.CmdSetDepthTestEnable) vk.CmdSetDepthTestEnable(cmd, depthTestEnable);
    break;
}
case Call::CmdSetDepthWriteEnable: {
    VkBool32 depthWriteEnable{};
    c.raw(depthWriteEnable);
    if (!c.failed && vk.CmdSetDepthWriteEnable) vk.CmdSetDepthWriteEnable(cmd, depthWriteEnable);
    break;
}
case Call::CmdSetDepthCompareOp: {
    VkCompareOp depthCompareOp{};
    c.raw(depthCompareOp);
    if (!c.failed && vk.CmdSetDepthCompareOp) vk.CmdSetDepthCompareOp(cmd, depthCompareOp);
    break;
}
case Call::CmdSetDepthBoundsTestEnable: {
    VkBool32 depthBoundsTestEnable{};
    c.raw(depthBoundsTestEnable);
    if (!c.failed && vk.CmdSetDepthBoundsTestEnable) vk.CmdSetDepthBoundsTestEnable(cmd, depthBoundsTestEnable);
    break;
}
case Call::CmdSetStencilTestEnable: {
    VkBool32 stencilTestEnable{};
    c.raw(stencilTestEnable);
    if (!c.failed && vk.CmdSetStencilTestEnable) vk.CmdSetStencilTestEnable(cmd, stencilTestEnable);
    break;
}
case Call::CmdSetStencilOp: {
    VkStencilFaceFlags faceMask{};
    c.raw(faceMask);
    VkStencilOp failOp{};
    c.raw(failOp);
    VkStencilOp passOp{};
    c.raw(passOp);
    VkStencilOp depthFailOp{};
    c.raw(depthFailOp);
    VkCompareOp compareOp{};
    c.raw(compareOp);
    if (!c.failed && vk.CmdSetStencilOp) vk.CmdSetStencilOp(cmd, faceMask, failOp, passOp, depthFailOp, compareOp);
    break;
}
case Call::CmdSetRasterizerDiscardEnable: {
    VkBool32 rasterizerDiscardEnable{};
    c.raw(rasterizerDiscardEnable);
    if (!c.failed && vk.CmdSetRasterizerDiscardEnable) vk.CmdSetRasterizerDiscardEnable(cmd, rasterizerDiscardEnable);
    break;
}
case Call::CmdSetDepthBiasEnable: {
    VkBool32 depthBiasEnable{};
    c.raw(depthBiasEnable);
    if (!c.failed && vk.CmdSetDepthBiasEnable) vk.CmdSetDepthBiasEnable(cmd, depthBiasEnable);
    break;
}
case Call::CmdSetPrimitiveRestartEnable: {
    VkBool32 primitiveRestartEnable{};
    c.raw(primitiveRestartEnable);
    if (!c.failed && vk.CmdSetPrimitiveRestartEnable) vk.CmdSetPrimitiveRestartEnable(cmd, primitiveRestartEnable);
    break;
}
case Call::GetDeviceBufferMemoryRequirements: {
    VkDevice device{};
    c.handle(device);
    const VkDeviceBufferMemoryRequirements* pInfo = nullptr;
    c.list(pInfo, 1);
    VkMemoryRequirements2* pMemoryRequirements = nullptr;
    c.room(pMemoryRequirements, 1);
    if (c.failed || !vk.GetDeviceBufferMemoryRequirements) return false;
    vk.GetDeviceBufferMemoryRequirements(device, pInfo, pMemoryRequirements);
    out.list(pMemoryRequirements, 1);
    break;
}
case Call::GetDeviceImageMemoryRequirements: {
    VkDevice device{};
    c.handle(device);
    const VkDeviceImageMemoryRequirements* pInfo = nullptr;
    c.list(pInfo, 1);
    VkMemoryRequirements2* pMemoryRequirements = nullptr;
    c.room(pMemoryRequirements, 1);
    if (c.failed || !vk.GetDeviceImageMemoryRequirements) return false;
    vk.GetDeviceImageMemoryRequirements(device, pInfo, pMemoryRequirements);
    out.list(pMemoryRequirements, 1);
    break;
}
case Call::GetDeviceImageSparseMemoryRequirements: {
    VkDevice device{};
    c.handle(device);
    const VkDeviceImageMemoryRequirements* pInfo = nullptr;
    c.list(pInfo, 1);
    uint32_t* pSparseMemoryRequirementCount = nullptr;
    c.count(pSparseMemoryRequirementCount);
    VkSparseImageMemoryRequirements2* pSparseMemoryRequirements = nullptr;
    c.room(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    if (c.failed || !vk.GetDeviceImageSparseMemoryRequirements) return false;
    vk.GetDeviceImageSparseMemoryRequirements(device, pInfo, pSparseMemoryRequirementCount, pSparseMemoryRequirements);
    out.count(pSparseMemoryRequirementCount);
    out.list(pSparseMemoryRequirements, (pSparseMemoryRequirementCount ? *pSparseMemoryRequirementCount : 0));
    break;
}
case Call::CmdSetRenderingAttachmentLocations: {
    const VkRenderingAttachmentLocationInfo* pLocationInfo = nullptr;
    c.list(pLocationInfo, 1);
    if (!c.failed && vk.CmdSetRenderingAttachmentLocations) vk.CmdSetRenderingAttachmentLocations(cmd, pLocationInfo);
    break;
}
case Call::CmdSetRenderingInputAttachmentIndices: {
    const VkRenderingInputAttachmentIndexInfo* pInputAttachmentIndexInfo = nullptr;
    c.list(pInputAttachmentIndexInfo, 1);
    if (!c.failed && vk.CmdSetRenderingInputAttachmentIndices) vk.CmdSetRenderingInputAttachmentIndices(cmd, pInputAttachmentIndexInfo);
    break;
}
case Call::GetPhysicalDeviceFragmentShadingRatesKHR: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    uint32_t* pFragmentShadingRateCount = nullptr;
    c.count(pFragmentShadingRateCount);
    VkPhysicalDeviceFragmentShadingRateKHR* pFragmentShadingRates = nullptr;
    c.room(pFragmentShadingRates, (pFragmentShadingRateCount ? *pFragmentShadingRateCount : 0));
    if (c.failed || !vk.GetPhysicalDeviceFragmentShadingRatesKHR) return false;
    auto r = vk.GetPhysicalDeviceFragmentShadingRatesKHR(physicalDevice, pFragmentShadingRateCount, pFragmentShadingRates);
    out.raw(said(r));
    out.count(pFragmentShadingRateCount);
    out.list(pFragmentShadingRates, (pFragmentShadingRateCount ? *pFragmentShadingRateCount : 0));
    break;
}
case Call::CmdSetFragmentShadingRateKHR: {
    const VkExtent2D* pFragmentSize = nullptr;
    c.list(pFragmentSize, 1);
    const VkFragmentShadingRateCombinerOpKHR* combinerOps = nullptr;
    c.list(combinerOps, 2);
    if (!c.failed && vk.CmdSetFragmentShadingRateKHR) vk.CmdSetFragmentShadingRateKHR(cmd, pFragmentSize, combinerOps);
    break;
}
case Call::CmdSetLineStipple: {
    uint32_t lineStippleFactor{};
    c.raw(lineStippleFactor);
    uint16_t lineStipplePattern{};
    c.raw(lineStipplePattern);
    if (!c.failed && vk.CmdSetLineStipple) vk.CmdSetLineStipple(cmd, lineStippleFactor, lineStipplePattern);
    break;
}
case Call::CmdBindIndexBuffer2: {
    VkBuffer buffer{};
    c.raw(buffer);
    VkDeviceSize offset{};
    c.raw(offset);
    VkDeviceSize size{};
    c.raw(size);
    VkIndexType indexType{};
    c.raw(indexType);
    if (!c.failed && vk.CmdBindIndexBuffer2) vk.CmdBindIndexBuffer2(cmd, buffer, offset, size, indexType);
    break;
}
case Call::GetRenderingAreaGranularity: {
    VkDevice device{};
    c.handle(device);
    const VkRenderingAreaInfo* pRenderingAreaInfo = nullptr;
    c.list(pRenderingAreaInfo, 1);
    VkExtent2D* pGranularity = nullptr;
    c.room(pGranularity, 1);
    if (c.failed || !vk.GetRenderingAreaGranularity) return false;
    vk.GetRenderingAreaGranularity(device, pRenderingAreaInfo, pGranularity);
    out.list(pGranularity, 1);
    break;
}
case Call::GetDeviceImageSubresourceLayout: {
    VkDevice device{};
    c.handle(device);
    const VkDeviceImageSubresourceInfo* pInfo = nullptr;
    c.list(pInfo, 1);
    VkSubresourceLayout2* pLayout = nullptr;
    c.room(pLayout, 1);
    if (c.failed || !vk.GetDeviceImageSubresourceLayout) return false;
    vk.GetDeviceImageSubresourceLayout(device, pInfo, pLayout);
    out.list(pLayout, 1);
    break;
}
case Call::GetImageSubresourceLayout2: {
    VkDevice device{};
    c.handle(device);
    VkImage image{};
    c.raw(image);
    const VkImageSubresource2* pSubresource = nullptr;
    c.list(pSubresource, 1);
    VkSubresourceLayout2* pLayout = nullptr;
    c.room(pLayout, 1);
    if (c.failed || !vk.GetImageSubresourceLayout2) return false;
    vk.GetImageSubresourceLayout2(device, image, pSubresource, pLayout);
    out.list(pLayout, 1);
    break;
}
case Call::CmdBindDescriptorSets2: {
    const VkBindDescriptorSetsInfo* pBindDescriptorSetsInfo = nullptr;
    c.list(pBindDescriptorSetsInfo, 1);
    if (!c.failed && vk.CmdBindDescriptorSets2) vk.CmdBindDescriptorSets2(cmd, pBindDescriptorSetsInfo);
    break;
}
case Call::CmdPushConstants2: {
    const VkPushConstantsInfo* pPushConstantsInfo = nullptr;
    c.list(pPushConstantsInfo, 1);
    if (!c.failed && vk.CmdPushConstants2) vk.CmdPushConstants2(cmd, pPushConstantsInfo);
    break;
}
case Call::CmdPushDescriptorSet2: {
    const VkPushDescriptorSetInfo* pPushDescriptorSetInfo = nullptr;
    c.list(pPushDescriptorSetInfo, 1);
    if (!c.failed && vk.CmdPushDescriptorSet2) vk.CmdPushDescriptorSet2(cmd, pPushDescriptorSetInfo);
    break;
}
case Call::CmdPushDescriptorSet: {
    VkPipelineBindPoint pipelineBindPoint{};
    c.raw(pipelineBindPoint);
    VkPipelineLayout layout{};
    c.raw(layout);
    uint32_t set{};
    c.raw(set);
    uint32_t descriptorWriteCount{};
    c.raw(descriptorWriteCount);
    const VkWriteDescriptorSet* pDescriptorWrites = nullptr;
    c.list(pDescriptorWrites, descriptorWriteCount);
    if (!c.failed && vk.CmdPushDescriptorSet) vk.CmdPushDescriptorSet(cmd, pipelineBindPoint, layout, set, descriptorWriteCount, pDescriptorWrites);
    break;
}
case Call::CmdSetAttachmentFeedbackLoopEnableEXT: {
    VkImageAspectFlags aspectMask{};
    c.raw(aspectMask);
    if (!c.failed && vk.CmdSetAttachmentFeedbackLoopEnableEXT) vk.CmdSetAttachmentFeedbackLoopEnableEXT(cmd, aspectMask);
    break;
}
case Call::CmdSetColorWriteEnableEXT: {
    uint32_t attachmentCount{};
    c.raw(attachmentCount);
    const VkBool32* pColorWriteEnables = nullptr;
    c.list(pColorWriteEnables, attachmentCount);
    if (!c.failed && vk.CmdSetColorWriteEnableEXT) vk.CmdSetColorWriteEnableEXT(cmd, attachmentCount, pColorWriteEnables);
    break;
}
case Call::CmdBeginConditionalRenderingEXT: {
    const VkConditionalRenderingBeginInfoEXT* pConditionalRenderingBegin = nullptr;
    c.list(pConditionalRenderingBegin, 1);
    if (!c.failed && vk.CmdBeginConditionalRenderingEXT) vk.CmdBeginConditionalRenderingEXT(cmd, pConditionalRenderingBegin);
    break;
}
case Call::CmdEndConditionalRenderingEXT: {
    if (!c.failed && vk.CmdEndConditionalRenderingEXT) vk.CmdEndConditionalRenderingEXT(cmd);
    break;
}
case Call::CmdSetDepthBias2EXT: {
    const VkDepthBiasInfoEXT* pDepthBiasInfo = nullptr;
    c.list(pDepthBiasInfo, 1);
    if (!c.failed && vk.CmdSetDepthBias2EXT) vk.CmdSetDepthBias2EXT(cmd, pDepthBiasInfo);
    break;
}
case Call::CmdSetPatchControlPointsEXT: {
    uint32_t patchControlPoints{};
    c.raw(patchControlPoints);
    if (!c.failed && vk.CmdSetPatchControlPointsEXT) vk.CmdSetPatchControlPointsEXT(cmd, patchControlPoints);
    break;
}
case Call::CmdSetLogicOpEXT: {
    VkLogicOp logicOp{};
    c.raw(logicOp);
    if (!c.failed && vk.CmdSetLogicOpEXT) vk.CmdSetLogicOpEXT(cmd, logicOp);
    break;
}
case Call::CmdSetDepthClampEnableEXT: {
    VkBool32 depthClampEnable{};
    c.raw(depthClampEnable);
    if (!c.failed && vk.CmdSetDepthClampEnableEXT) vk.CmdSetDepthClampEnableEXT(cmd, depthClampEnable);
    break;
}
case Call::CmdSetPolygonModeEXT: {
    VkPolygonMode polygonMode{};
    c.raw(polygonMode);
    if (!c.failed && vk.CmdSetPolygonModeEXT) vk.CmdSetPolygonModeEXT(cmd, polygonMode);
    break;
}
case Call::CmdSetRasterizationSamplesEXT: {
    VkSampleCountFlagBits rasterizationSamples{};
    c.raw(rasterizationSamples);
    if (!c.failed && vk.CmdSetRasterizationSamplesEXT) vk.CmdSetRasterizationSamplesEXT(cmd, rasterizationSamples);
    break;
}
case Call::CmdSetSampleMaskEXT: {
    VkSampleCountFlagBits samples{};
    c.raw(samples);
    const VkSampleMask* pSampleMask = nullptr;
    c.list(pSampleMask, (samples + 31) / 32);
    if (!c.failed && vk.CmdSetSampleMaskEXT) vk.CmdSetSampleMaskEXT(cmd, samples, pSampleMask);
    break;
}
case Call::CmdSetAlphaToCoverageEnableEXT: {
    VkBool32 alphaToCoverageEnable{};
    c.raw(alphaToCoverageEnable);
    if (!c.failed && vk.CmdSetAlphaToCoverageEnableEXT) vk.CmdSetAlphaToCoverageEnableEXT(cmd, alphaToCoverageEnable);
    break;
}
case Call::CmdSetAlphaToOneEnableEXT: {
    VkBool32 alphaToOneEnable{};
    c.raw(alphaToOneEnable);
    if (!c.failed && vk.CmdSetAlphaToOneEnableEXT) vk.CmdSetAlphaToOneEnableEXT(cmd, alphaToOneEnable);
    break;
}
case Call::CmdSetLogicOpEnableEXT: {
    VkBool32 logicOpEnable{};
    c.raw(logicOpEnable);
    if (!c.failed && vk.CmdSetLogicOpEnableEXT) vk.CmdSetLogicOpEnableEXT(cmd, logicOpEnable);
    break;
}
case Call::CmdSetColorBlendEnableEXT: {
    uint32_t firstAttachment{};
    c.raw(firstAttachment);
    uint32_t attachmentCount{};
    c.raw(attachmentCount);
    const VkBool32* pColorBlendEnables = nullptr;
    c.list(pColorBlendEnables, attachmentCount);
    if (!c.failed && vk.CmdSetColorBlendEnableEXT) vk.CmdSetColorBlendEnableEXT(cmd, firstAttachment, attachmentCount, pColorBlendEnables);
    break;
}
case Call::CmdSetColorBlendEquationEXT: {
    uint32_t firstAttachment{};
    c.raw(firstAttachment);
    uint32_t attachmentCount{};
    c.raw(attachmentCount);
    const VkColorBlendEquationEXT* pColorBlendEquations = nullptr;
    c.list(pColorBlendEquations, attachmentCount);
    if (!c.failed && vk.CmdSetColorBlendEquationEXT) vk.CmdSetColorBlendEquationEXT(cmd, firstAttachment, attachmentCount, pColorBlendEquations);
    break;
}
case Call::CmdSetColorWriteMaskEXT: {
    uint32_t firstAttachment{};
    c.raw(firstAttachment);
    uint32_t attachmentCount{};
    c.raw(attachmentCount);
    const VkColorComponentFlags* pColorWriteMasks = nullptr;
    c.list(pColorWriteMasks, attachmentCount);
    if (!c.failed && vk.CmdSetColorWriteMaskEXT) vk.CmdSetColorWriteMaskEXT(cmd, firstAttachment, attachmentCount, pColorWriteMasks);
    break;
}
case Call::CmdSetTessellationDomainOriginEXT: {
    VkTessellationDomainOrigin domainOrigin{};
    c.raw(domainOrigin);
    if (!c.failed && vk.CmdSetTessellationDomainOriginEXT) vk.CmdSetTessellationDomainOriginEXT(cmd, domainOrigin);
    break;
}
case Call::CmdSetRasterizationStreamEXT: {
    uint32_t rasterizationStream{};
    c.raw(rasterizationStream);
    if (!c.failed && vk.CmdSetRasterizationStreamEXT) vk.CmdSetRasterizationStreamEXT(cmd, rasterizationStream);
    break;
}
case Call::CmdSetConservativeRasterizationModeEXT: {
    VkConservativeRasterizationModeEXT conservativeRasterizationMode{};
    c.raw(conservativeRasterizationMode);
    if (!c.failed && vk.CmdSetConservativeRasterizationModeEXT) vk.CmdSetConservativeRasterizationModeEXT(cmd, conservativeRasterizationMode);
    break;
}
case Call::CmdSetExtraPrimitiveOverestimationSizeEXT: {
    float extraPrimitiveOverestimationSize{};
    c.raw(extraPrimitiveOverestimationSize);
    if (!c.failed && vk.CmdSetExtraPrimitiveOverestimationSizeEXT) vk.CmdSetExtraPrimitiveOverestimationSizeEXT(cmd, extraPrimitiveOverestimationSize);
    break;
}
case Call::CmdSetDepthClipEnableEXT: {
    VkBool32 depthClipEnable{};
    c.raw(depthClipEnable);
    if (!c.failed && vk.CmdSetDepthClipEnableEXT) vk.CmdSetDepthClipEnableEXT(cmd, depthClipEnable);
    break;
}
case Call::CmdSetSampleLocationsEnableEXT: {
    VkBool32 sampleLocationsEnable{};
    c.raw(sampleLocationsEnable);
    if (!c.failed && vk.CmdSetSampleLocationsEnableEXT) vk.CmdSetSampleLocationsEnableEXT(cmd, sampleLocationsEnable);
    break;
}
case Call::CmdSetProvokingVertexModeEXT: {
    VkProvokingVertexModeEXT provokingVertexMode{};
    c.raw(provokingVertexMode);
    if (!c.failed && vk.CmdSetProvokingVertexModeEXT) vk.CmdSetProvokingVertexModeEXT(cmd, provokingVertexMode);
    break;
}
case Call::CmdSetLineRasterizationModeEXT: {
    VkLineRasterizationModeEXT lineRasterizationMode{};
    c.raw(lineRasterizationMode);
    if (!c.failed && vk.CmdSetLineRasterizationModeEXT) vk.CmdSetLineRasterizationModeEXT(cmd, lineRasterizationMode);
    break;
}
case Call::CmdSetLineStippleEnableEXT: {
    VkBool32 stippledLineEnable{};
    c.raw(stippledLineEnable);
    if (!c.failed && vk.CmdSetLineStippleEnableEXT) vk.CmdSetLineStippleEnableEXT(cmd, stippledLineEnable);
    break;
}
case Call::CmdSetDepthClipNegativeOneToOneEXT: {
    VkBool32 negativeOneToOne{};
    c.raw(negativeOneToOne);
    if (!c.failed && vk.CmdSetDepthClipNegativeOneToOneEXT) vk.CmdSetDepthClipNegativeOneToOneEXT(cmd, negativeOneToOne);
    break;
}
case Call::CmdDrawMultiEXT: {
    uint32_t drawCount{};
    c.raw(drawCount);
    const VkMultiDrawInfoEXT* pVertexInfo = nullptr;
    c.list(pVertexInfo, drawCount);
    uint32_t instanceCount{};
    c.raw(instanceCount);
    uint32_t firstInstance{};
    c.raw(firstInstance);
    uint32_t stride{};
    c.raw(stride);
    if (!c.failed && vk.CmdDrawMultiEXT) vk.CmdDrawMultiEXT(cmd, drawCount, pVertexInfo, instanceCount, firstInstance, stride);
    break;
}
case Call::CmdDrawMultiIndexedEXT: {
    uint32_t drawCount{};
    c.raw(drawCount);
    const VkMultiDrawIndexedInfoEXT* pIndexInfo = nullptr;
    c.list(pIndexInfo, drawCount);
    uint32_t instanceCount{};
    c.raw(instanceCount);
    uint32_t firstInstance{};
    c.raw(firstInstance);
    uint32_t stride{};
    c.raw(stride);
    const int32_t* pVertexOffset = nullptr;
    c.list(pVertexOffset, 1);
    if (!c.failed && vk.CmdDrawMultiIndexedEXT) vk.CmdDrawMultiIndexedEXT(cmd, drawCount, pIndexInfo, instanceCount, firstInstance, stride, pVertexOffset);
    break;
}
case Call::SetDeviceMemoryPriorityEXT: {
    VkDevice device{};
    c.handle(device);
    VkDeviceMemory memory{};
    c.raw(memory);
    float priority{};
    c.raw(priority);
    if (c.failed || !vk.SetDeviceMemoryPriorityEXT) return false;
    vk.SetDeviceMemoryPriorityEXT(device, memory, priority);
    break;
}
case Call::CmdSetSampleLocationsEXT: {
    const VkSampleLocationsInfoEXT* pSampleLocationsInfo = nullptr;
    c.list(pSampleLocationsInfo, 1);
    if (!c.failed && vk.CmdSetSampleLocationsEXT) vk.CmdSetSampleLocationsEXT(cmd, pSampleLocationsInfo);
    break;
}
case Call::GetPhysicalDeviceMultisamplePropertiesEXT: {
    VkPhysicalDevice physicalDevice{};
    c.handle(physicalDevice);
    VkSampleCountFlagBits samples{};
    c.raw(samples);
    VkMultisamplePropertiesEXT* pMultisampleProperties = nullptr;
    c.room(pMultisampleProperties, 1);
    if (c.failed || !vk.GetPhysicalDeviceMultisamplePropertiesEXT) return false;
    vk.GetPhysicalDeviceMultisamplePropertiesEXT(physicalDevice, samples, pMultisampleProperties);
    out.list(pMultisampleProperties, 1);
    break;
}
case Call::CmdBindTransformFeedbackBuffersEXT: {
    uint32_t firstBinding{};
    c.raw(firstBinding);
    uint32_t bindingCount{};
    c.raw(bindingCount);
    const VkBuffer* pBuffers = nullptr;
    c.list(pBuffers, bindingCount);
    const VkDeviceSize* pOffsets = nullptr;
    c.list(pOffsets, bindingCount);
    const VkDeviceSize* pSizes = nullptr;
    c.list(pSizes, bindingCount);
    if (!c.failed && vk.CmdBindTransformFeedbackBuffersEXT) vk.CmdBindTransformFeedbackBuffersEXT(cmd, firstBinding, bindingCount, pBuffers, pOffsets, pSizes);
    break;
}
case Call::CmdBeginTransformFeedbackEXT: {
    uint32_t firstCounterBuffer{};
    c.raw(firstCounterBuffer);
    uint32_t counterBufferCount{};
    c.raw(counterBufferCount);
    const VkBuffer* pCounterBuffers = nullptr;
    c.list(pCounterBuffers, counterBufferCount);
    const VkDeviceSize* pCounterBufferOffsets = nullptr;
    c.list(pCounterBufferOffsets, counterBufferCount);
    if (!c.failed && vk.CmdBeginTransformFeedbackEXT) vk.CmdBeginTransformFeedbackEXT(cmd, firstCounterBuffer, counterBufferCount, pCounterBuffers, pCounterBufferOffsets);
    break;
}
case Call::CmdEndTransformFeedbackEXT: {
    uint32_t firstCounterBuffer{};
    c.raw(firstCounterBuffer);
    uint32_t counterBufferCount{};
    c.raw(counterBufferCount);
    const VkBuffer* pCounterBuffers = nullptr;
    c.list(pCounterBuffers, counterBufferCount);
    const VkDeviceSize* pCounterBufferOffsets = nullptr;
    c.list(pCounterBufferOffsets, counterBufferCount);
    if (!c.failed && vk.CmdEndTransformFeedbackEXT) vk.CmdEndTransformFeedbackEXT(cmd, firstCounterBuffer, counterBufferCount, pCounterBuffers, pCounterBufferOffsets);
    break;
}
case Call::CmdBeginQueryIndexedEXT: {
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t query{};
    c.raw(query);
    VkQueryControlFlags flags{};
    c.raw(flags);
    uint32_t index{};
    c.raw(index);
    if (!c.failed && vk.CmdBeginQueryIndexedEXT) vk.CmdBeginQueryIndexedEXT(cmd, queryPool, query, flags, index);
    break;
}
case Call::CmdEndQueryIndexedEXT: {
    VkQueryPool queryPool{};
    c.raw(queryPool);
    uint32_t query{};
    c.raw(query);
    uint32_t index{};
    c.raw(index);
    if (!c.failed && vk.CmdEndQueryIndexedEXT) vk.CmdEndQueryIndexedEXT(cmd, queryPool, query, index);
    break;
}
case Call::CmdDrawIndirectByteCountEXT: {
    uint32_t instanceCount{};
    c.raw(instanceCount);
    uint32_t firstInstance{};
    c.raw(firstInstance);
    VkBuffer counterBuffer{};
    c.raw(counterBuffer);
    VkDeviceSize counterBufferOffset{};
    c.raw(counterBufferOffset);
    uint32_t counterOffset{};
    c.raw(counterOffset);
    uint32_t vertexStride{};
    c.raw(vertexStride);
    if (!c.failed && vk.CmdDrawIndirectByteCountEXT) vk.CmdDrawIndirectByteCountEXT(cmd, instanceCount, firstInstance, counterBuffer, counterBufferOffset, counterOffset, vertexStride);
    break;
}
case Call::CmdSetVertexInputEXT: {
    uint32_t vertexBindingDescriptionCount{};
    c.raw(vertexBindingDescriptionCount);
    const VkVertexInputBindingDescription2EXT* pVertexBindingDescriptions = nullptr;
    c.list(pVertexBindingDescriptions, vertexBindingDescriptionCount);
    uint32_t vertexAttributeDescriptionCount{};
    c.raw(vertexAttributeDescriptionCount);
    const VkVertexInputAttributeDescription2EXT* pVertexAttributeDescriptions = nullptr;
    c.list(pVertexAttributeDescriptions, vertexAttributeDescriptionCount);
    if (!c.failed && vk.CmdSetVertexInputEXT) vk.CmdSetVertexInputEXT(cmd, vertexBindingDescriptionCount, pVertexBindingDescriptions, vertexAttributeDescriptionCount, pVertexAttributeDescriptions);
    break;
}
