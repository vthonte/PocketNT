// Written by driver/vulkan/generate.py from Khronos' vk.xml: do not change it by hand.
// Copyright 2015-2025 The Khronos Group Inc.
// SPDX-License-Identifier: Apache-2.0 OR MIT

// How each structure is carried: every coder in ../coder.hpp goes through its members in the same order.
#pragma once

#include "types.hpp"

template <class C> void walk(C& c, VkPhysicalDeviceProperties& v);
template <class C> void walk(C& c, VkApplicationInfo& v);
template <class C> void walk(C& c, VkDeviceQueueCreateInfo& v);
template <class C> void walk(C& c, VkDeviceCreateInfo& v);
template <class C> void walk(C& c, VkInstanceCreateInfo& v);
template <class C> void walk(C& c, VkMemoryAllocateInfo& v);
template <class C> void walk(C& c, VkMappedMemoryRange& v);
template <class C> void walk(C& c, VkWriteDescriptorSet& v);
template <class C> void walk(C& c, VkCopyDescriptorSet& v);
template <class C> void walk(C& c, VkBufferUsageFlags2CreateInfo& v);
template <class C> void walk(C& c, VkBufferCreateInfo& v);
template <class C> void walk(C& c, VkBufferViewCreateInfo& v);
template <class C> void walk(C& c, VkMemoryBarrier& v);
template <class C> void walk(C& c, VkBufferMemoryBarrier& v);
template <class C> void walk(C& c, VkImageMemoryBarrier& v);
template <class C> void walk(C& c, VkImageCreateInfo& v);
template <class C> void walk(C& c, VkImageViewCreateInfo& v);
template <class C> void walk(C& c, VkSparseBufferMemoryBindInfo& v);
template <class C> void walk(C& c, VkSparseImageOpaqueMemoryBindInfo& v);
template <class C> void walk(C& c, VkSparseImageMemoryBindInfo& v);
template <class C> void walk(C& c, VkBindSparseInfo& v);
template <class C> void walk(C& c, VkShaderModuleCreateInfo& v);
template <class C> void walk(C& c, VkDescriptorSetLayoutBinding& v);
template <class C> void walk(C& c, VkDescriptorSetLayoutCreateInfo& v);
template <class C> void walk(C& c, VkDescriptorPoolCreateInfo& v);
template <class C> void walk(C& c, VkDescriptorSetAllocateInfo& v);
template <class C> void walk(C& c, VkSpecializationMapEntry& v);
template <class C> void walk(C& c, VkSpecializationInfo& v);
template <class C> void walk(C& c, VkPipelineShaderStageCreateInfo& v);
template <class C> void walk(C& c, VkComputePipelineCreateInfo& v);
template <class C> void walk(C& c, VkPipelineCreateFlags2CreateInfo& v);
template <class C> void walk(C& c, VkPipelineVertexInputStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineInputAssemblyStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineTessellationStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineViewportStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineRasterizationStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineMultisampleStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineColorBlendStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineDynamicStateCreateInfo& v);
template <class C> void walk(C& c, VkPipelineDepthStencilStateCreateInfo& v);
template <class C> void walk(C& c, VkGraphicsPipelineCreateInfo& v);
template <class C> void walk(C& c, VkPipelineCacheCreateInfo& v);
template <class C> void walk(C& c, VkPipelineLayoutCreateInfo& v);
template <class C> void walk(C& c, VkSamplerCreateInfo& v);
template <class C> void walk(C& c, VkCommandPoolCreateInfo& v);
template <class C> void walk(C& c, VkCommandBufferAllocateInfo& v);
template <class C> void walk(C& c, VkCommandBufferInheritanceInfo& v);
template <class C> void walk(C& c, VkCommandBufferBeginInfo& v);
template <class C> void walk(C& c, VkRenderPassBeginInfo& v);
template <class C> void walk(C& c, VkAttachmentDescription& v);
template <class C> void walk(C& c, VkSubpassDescription& v);
template <class C> void walk(C& c, VkRenderPassCreateInfo& v);
template <class C> void walk(C& c, VkEventCreateInfo& v);
template <class C> void walk(C& c, VkFenceCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceLimits& v);
template <class C> void walk(C& c, VkSemaphoreCreateInfo& v);
template <class C> void walk(C& c, VkQueryPoolCreateInfo& v);
template <class C> void walk(C& c, VkFramebufferCreateInfo& v);
template <class C> void walk(C& c, VkSubmitInfo& v);
template <class C> void walk(C& c, VkDevicePrivateDataCreateInfo& v);
template <class C> void walk(C& c, VkPrivateDataSlotCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDevicePrivateDataFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceMultiDrawPropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceFeatures2& v);
template <class C> void walk(C& c, VkPhysicalDeviceProperties2& v);
template <class C> void walk(C& c, VkFormatProperties2& v);
template <class C> void walk(C& c, VkImageFormatProperties2& v);
template <class C> void walk(C& c, VkPhysicalDeviceImageFormatInfo2& v);
template <class C> void walk(C& c, VkQueueFamilyProperties2& v);
template <class C> void walk(C& c, VkPhysicalDeviceMemoryProperties2& v);
template <class C> void walk(C& c, VkSparseImageFormatProperties2& v);
template <class C> void walk(C& c, VkPhysicalDeviceSparseImageFormatInfo2& v);
template <class C> void walk(C& c, VkPhysicalDevicePushDescriptorProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceDriverProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceVariablePointersFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceExternalImageFormatInfo& v);
template <class C> void walk(C& c, VkExternalImageFormatProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceExternalBufferInfo& v);
template <class C> void walk(C& c, VkExternalBufferProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceIDProperties& v);
template <class C> void walk(C& c, VkExternalMemoryImageCreateInfo& v);
template <class C> void walk(C& c, VkExternalMemoryBufferCreateInfo& v);
template <class C> void walk(C& c, VkExportMemoryAllocateInfo& v);
template <class C> void walk(C& c, VkImportMemoryFdInfoKHR& v);
template <class C> void walk(C& c, VkMemoryFdPropertiesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceExternalSemaphoreInfo& v);
template <class C> void walk(C& c, VkExternalSemaphoreProperties& v);
template <class C> void walk(C& c, VkExportSemaphoreCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceExternalFenceInfo& v);
template <class C> void walk(C& c, VkExternalFenceProperties& v);
template <class C> void walk(C& c, VkExportFenceCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceMultiviewFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceMultiviewProperties& v);
template <class C> void walk(C& c, VkRenderPassMultiviewCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceGroupProperties& v);
template <class C> void walk(C& c, VkMemoryAllocateFlagsInfo& v);
template <class C> void walk(C& c, VkBindBufferMemoryInfo& v);
template <class C> void walk(C& c, VkBindBufferMemoryDeviceGroupInfo& v);
template <class C> void walk(C& c, VkBindImageMemoryInfo& v);
template <class C> void walk(C& c, VkBindImageMemoryDeviceGroupInfo& v);
template <class C> void walk(C& c, VkDeviceGroupRenderPassBeginInfo& v);
template <class C> void walk(C& c, VkDeviceGroupCommandBufferBeginInfo& v);
template <class C> void walk(C& c, VkDeviceGroupSubmitInfo& v);
template <class C> void walk(C& c, VkDeviceGroupBindSparseInfo& v);
template <class C> void walk(C& c, VkDeviceGroupPresentCapabilitiesKHR& v);
template <class C> void walk(C& c, VkDeviceGroupPresentInfoKHR& v);
template <class C> void walk(C& c, VkDeviceGroupDeviceCreateInfo& v);
template <class C> void walk(C& c, VkDeviceGroupSwapchainCreateInfoKHR& v);
template <class C> void walk(C& c, VkDescriptorUpdateTemplateEntry& v);
template <class C> void walk(C& c, VkDescriptorUpdateTemplateCreateInfo& v);
template <class C> void walk(C& c, VkRenderPassInputAttachmentAspectCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceSurfaceInfo2KHR& v);
template <class C> void walk(C& c, VkSurfaceCapabilities2KHR& v);
template <class C> void walk(C& c, VkSurfaceFormat2KHR& v);
template <class C> void walk(C& c, VkPhysicalDevice16BitStorageFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceSubgroupProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures& v);
template <class C> void walk(C& c, VkBufferMemoryRequirementsInfo2& v);
template <class C> void walk(C& c, VkDeviceBufferMemoryRequirements& v);
template <class C> void walk(C& c, VkImageMemoryRequirementsInfo2& v);
template <class C> void walk(C& c, VkImageSparseMemoryRequirementsInfo2& v);
template <class C> void walk(C& c, VkDeviceImageMemoryRequirements& v);
template <class C> void walk(C& c, VkMemoryRequirements2& v);
template <class C> void walk(C& c, VkSparseImageMemoryRequirements2& v);
template <class C> void walk(C& c, VkPhysicalDevicePointClippingProperties& v);
template <class C> void walk(C& c, VkMemoryDedicatedRequirements& v);
template <class C> void walk(C& c, VkMemoryDedicatedAllocateInfo& v);
template <class C> void walk(C& c, VkImageViewUsageCreateInfo& v);
template <class C> void walk(C& c, VkImageViewSlicedCreateInfoEXT& v);
template <class C> void walk(C& c, VkPipelineTessellationDomainOriginStateCreateInfo& v);
template <class C> void walk(C& c, VkSamplerYcbcrConversionInfo& v);
template <class C> void walk(C& c, VkSamplerYcbcrConversionCreateInfo& v);
template <class C> void walk(C& c, VkBindImagePlaneMemoryInfo& v);
template <class C> void walk(C& c, VkImagePlaneMemoryRequirementsInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceSamplerYcbcrConversionFeatures& v);
template <class C> void walk(C& c, VkSamplerYcbcrConversionImageFormatProperties& v);
template <class C> void walk(C& c, VkConditionalRenderingBeginInfoEXT& v);
template <class C> void walk(C& c, VkProtectedSubmitInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceProtectedMemoryFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceProtectedMemoryProperties& v);
template <class C> void walk(C& c, VkDeviceQueueInfo2& v);
template <class C> void walk(C& c, VkPhysicalDeviceSamplerFilterMinmaxProperties& v);
template <class C> void walk(C& c, VkSampleLocationsInfoEXT& v);
template <class C> void walk(C& c, VkAttachmentSampleLocationsEXT& v);
template <class C> void walk(C& c, VkSubpassSampleLocationsEXT& v);
template <class C> void walk(C& c, VkRenderPassSampleLocationsBeginInfoEXT& v);
template <class C> void walk(C& c, VkPipelineSampleLocationsStateCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceSampleLocationsPropertiesEXT& v);
template <class C> void walk(C& c, VkMultisamplePropertiesEXT& v);
template <class C> void walk(C& c, VkSamplerReductionModeCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceMultiDrawFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceInlineUniformBlockFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceInlineUniformBlockProperties& v);
template <class C> void walk(C& c, VkWriteDescriptorSetInlineUniformBlock& v);
template <class C> void walk(C& c, VkDescriptorPoolInlineUniformBlockCreateInfo& v);
template <class C> void walk(C& c, VkImageFormatListCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceMaintenance3Properties& v);
template <class C> void walk(C& c, VkPhysicalDeviceMaintenance4Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceMaintenance4Properties& v);
template <class C> void walk(C& c, VkPhysicalDeviceMaintenance5Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceMaintenance5Properties& v);
template <class C> void walk(C& c, VkPhysicalDeviceMaintenance6Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceMaintenance6Properties& v);
template <class C> void walk(C& c, VkRenderingAreaInfo& v);
template <class C> void walk(C& c, VkDescriptorSetLayoutSupport& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderDrawParametersFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderFloat16Int8Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceFloatControlsProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceHostQueryResetFeatures& v);
template <class C> void walk(C& c, VkDeviceQueueGlobalPriorityCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceGlobalPriorityQueryFeatures& v);
template <class C> void walk(C& c, VkQueueFamilyGlobalPriorityProperties& v);
template <class C> void walk(C& c, VkDebugUtilsObjectNameInfoEXT& v);
template <class C> void walk(C& c, VkDebugUtilsObjectTagInfoEXT& v);
template <class C> void walk(C& c, VkDebugUtilsLabelEXT& v);
template <class C> void walk(C& c, VkMemoryHostPointerPropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceExternalMemoryHostPropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceConservativeRasterizationPropertiesEXT& v);
template <class C> void walk(C& c, VkPipelineRasterizationConservativeStateCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceDescriptorIndexingFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceDescriptorIndexingProperties& v);
template <class C> void walk(C& c, VkDescriptorSetLayoutBindingFlagsCreateInfo& v);
template <class C> void walk(C& c, VkDescriptorSetVariableDescriptorCountAllocateInfo& v);
template <class C> void walk(C& c, VkDescriptorSetVariableDescriptorCountLayoutSupport& v);
template <class C> void walk(C& c, VkAttachmentDescription2& v);
template <class C> void walk(C& c, VkAttachmentReference2& v);
template <class C> void walk(C& c, VkSubpassDescription2& v);
template <class C> void walk(C& c, VkSubpassDependency2& v);
template <class C> void walk(C& c, VkRenderPassCreateInfo2& v);
template <class C> void walk(C& c, VkSubpassBeginInfo& v);
template <class C> void walk(C& c, VkSubpassEndInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceTimelineSemaphoreFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceTimelineSemaphoreProperties& v);
template <class C> void walk(C& c, VkSemaphoreTypeCreateInfo& v);
template <class C> void walk(C& c, VkTimelineSemaphoreSubmitInfo& v);
template <class C> void walk(C& c, VkSemaphoreWaitInfo& v);
template <class C> void walk(C& c, VkSemaphoreSignalInfo& v);
template <class C> void walk(C& c, VkPipelineVertexInputDivisorStateCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceVertexAttributeDivisorProperties& v);
template <class C> void walk(C& c, VkCommandBufferInheritanceConditionalRenderingInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDevice8BitStorageFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceConditionalRenderingFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceVulkanMemoryModelFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderAtomicInt64Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderAtomicFloatFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceVertexAttributeDivisorFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceDepthStencilResolveProperties& v);
template <class C> void walk(C& c, VkSubpassDescriptionDepthStencilResolve& v);
template <class C> void walk(C& c, VkPhysicalDeviceTransformFeedbackFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceTransformFeedbackPropertiesEXT& v);
template <class C> void walk(C& c, VkPipelineRasterizationStateStreamCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceComputeShaderDerivativesPropertiesKHR& v);
template <class C> void walk(C& c, VkImageStencilUsageCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceScalarBlockLayoutFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceUniformBufferStandardLayoutFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceDepthClipEnableFeaturesEXT& v);
template <class C> void walk(C& c, VkPipelineRasterizationDepthClipStateCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceMemoryBudgetPropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceMemoryPriorityFeaturesEXT& v);
template <class C> void walk(C& c, VkMemoryPriorityAllocateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceBufferDeviceAddressFeatures& v);
template <class C> void walk(C& c, VkBufferDeviceAddressInfo& v);
template <class C> void walk(C& c, VkBufferOpaqueCaptureAddressCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceImagelessFramebufferFeatures& v);
template <class C> void walk(C& c, VkFramebufferAttachmentsCreateInfo& v);
template <class C> void walk(C& c, VkFramebufferAttachmentImageInfo& v);
template <class C> void walk(C& c, VkRenderPassAttachmentBeginInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceTextureCompressionASTCHDRFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceYcbcrImageArraysFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderClockFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceIndexTypeUint8Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceSeparateDepthStencilLayoutsFeatures& v);
template <class C> void walk(C& c, VkAttachmentReferenceStencilLayout& v);
template <class C> void walk(C& c, VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT& v);
template <class C> void walk(C& c, VkAttachmentDescriptionStencilLayout& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceTexelBufferAlignmentFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceTexelBufferAlignmentProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceSubgroupSizeControlFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceSubgroupSizeControlProperties& v);
template <class C> void walk(C& c, VkPipelineShaderStageRequiredSubgroupSizeCreateInfo& v);
template <class C> void walk(C& c, VkMemoryOpaqueCaptureAddressAllocateInfo& v);
template <class C> void walk(C& c, VkDeviceMemoryOpaqueCaptureAddressInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceLineRasterizationFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceLineRasterizationProperties& v);
template <class C> void walk(C& c, VkPipelineRasterizationLineStateCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDevicePipelineCreationCacheControlFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceVulkan11Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceVulkan11Properties& v);
template <class C> void walk(C& c, VkPhysicalDeviceVulkan12Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceVulkan12Properties& v);
template <class C> void walk(C& c, VkPhysicalDeviceVulkan13Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceVulkan13Properties& v);
template <class C> void walk(C& c, VkPhysicalDeviceToolProperties& v);
template <class C> void walk(C& c, VkSamplerCustomBorderColorCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceCustomBorderColorPropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceCustomBorderColorFeaturesEXT& v);
template <class C> void walk(C& c, VkSamplerBorderColorComponentMappingCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceBorderColorSwizzleFeaturesEXT& v);
template <class C> void walk(C& c, VkPipelineLibraryCreateInfoKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceExtendedDynamicStateFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceExtendedDynamicState2FeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceExtendedDynamicState3FeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceExtendedDynamicState3PropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceZeroInitializeWorkgroupMemoryFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderSubgroupUniformControlFlowFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceRobustness2FeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceRobustness2PropertiesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceImageRobustnessFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDevice4444FormatsFeaturesEXT& v);
template <class C> void walk(C& c, VkBufferCopy2& v);
template <class C> void walk(C& c, VkImageCopy2& v);
template <class C> void walk(C& c, VkImageBlit2& v);
template <class C> void walk(C& c, VkBufferImageCopy2& v);
template <class C> void walk(C& c, VkImageResolve2& v);
template <class C> void walk(C& c, VkCopyBufferInfo2& v);
template <class C> void walk(C& c, VkCopyImageInfo2& v);
template <class C> void walk(C& c, VkBlitImageInfo2& v);
template <class C> void walk(C& c, VkCopyBufferToImageInfo2& v);
template <class C> void walk(C& c, VkCopyImageToBufferInfo2& v);
template <class C> void walk(C& c, VkResolveImageInfo2& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderImageAtomicInt64FeaturesEXT& v);
template <class C> void walk(C& c, VkFragmentShadingRateAttachmentInfoKHR& v);
template <class C> void walk(C& c, VkPipelineFragmentShadingRateStateCreateInfoKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceFragmentShadingRateFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceFragmentShadingRatePropertiesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceFragmentShadingRateKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderTerminateInvocationFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceImage2DViewOf3DFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceImageSlicedViewOf3DFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceAttachmentFeedbackLoopDynamicStateFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceLegacyVertexAttributesFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceLegacyVertexAttributesPropertiesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT& v);
template <class C> void walk(C& c, VkMutableDescriptorTypeListEXT& v);
template <class C> void walk(C& c, VkMutableDescriptorTypeCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceDepthClipControlFeaturesEXT& v);
template <class C> void walk(C& c, VkPipelineViewportDepthClipControlCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceVertexInputDynamicStateFeaturesEXT& v);
template <class C> void walk(C& c, VkVertexInputBindingDescription2EXT& v);
template <class C> void walk(C& c, VkVertexInputAttributeDescription2EXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceColorWriteEnableFeaturesEXT& v);
template <class C> void walk(C& c, VkPipelineColorWriteCreateInfoEXT& v);
template <class C> void walk(C& c, VkMemoryBarrier2& v);
template <class C> void walk(C& c, VkImageMemoryBarrier2& v);
template <class C> void walk(C& c, VkBufferMemoryBarrier2& v);
template <class C> void walk(C& c, VkDependencyInfo& v);
template <class C> void walk(C& c, VkSemaphoreSubmitInfo& v);
template <class C> void walk(C& c, VkCommandBufferSubmitInfo& v);
template <class C> void walk(C& c, VkSubmitInfo2& v);
template <class C> void walk(C& c, VkPhysicalDeviceSynchronization2Features& v);
template <class C> void walk(C& c, VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceMultisampledRenderToSingleSampledFeaturesEXT& v);
template <class C> void walk(C& c, VkSubpassResolvePerformanceQueryEXT& v);
template <class C> void walk(C& c, VkMultisampledRenderToSingleSampledInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDevicePipelineProtectedAccessFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceYcbcr2Plane444FormatsFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceProvokingVertexFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceProvokingVertexPropertiesEXT& v);
template <class C> void walk(C& c, VkPipelineRasterizationProvokingVertexStateCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderIntegerDotProductFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderIntegerDotProductProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceFragmentShaderBarycentricPropertiesKHR& v);
template <class C> void walk(C& c, VkFormatProperties3& v);
template <class C> void walk(C& c, VkPipelineRenderingCreateInfo& v);
template <class C> void walk(C& c, VkRenderingInfo& v);
template <class C> void walk(C& c, VkRenderingAttachmentInfo& v);
template <class C> void walk(C& c, VkRenderingFragmentShadingRateAttachmentInfoKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceDynamicRenderingFeatures& v);
template <class C> void walk(C& c, VkCommandBufferInheritanceRenderingInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceImageViewMinLodFeaturesEXT& v);
template <class C> void walk(C& c, VkImageViewMinLodCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceGraphicsPipelineLibraryPropertiesEXT& v);
template <class C> void walk(C& c, VkGraphicsPipelineLibraryCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceNestedCommandBufferFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceNestedCommandBufferPropertiesEXT& v);
template <class C> void walk(C& c, VkImageSubresource2& v);
template <class C> void walk(C& c, VkSubresourceLayout2& v);
template <class C> void walk(C& c, VkRenderPassCreationControlEXT& v);
template <class C> void walk(C& c, VkRenderPassCreationFeedbackCreateInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceSubpassMergeFeedbackFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceNonSeamlessCubeMapFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDevicePipelineRobustnessFeatures& v);
template <class C> void walk(C& c, VkPipelineRobustnessCreateInfo& v);
template <class C> void walk(C& c, VkPhysicalDevicePipelineRobustnessProperties& v);
template <class C> void walk(C& c, VkPhysicalDeviceAttachmentFeedbackLoopLayoutFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDevicePipelineLibraryGroupHandlesFeaturesEXT& v);
template <class C> void walk(C& c, VkDepthBiasInfoEXT& v);
template <class C> void walk(C& c, VkDepthBiasRepresentationInfoEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceDepthBiasControlFeaturesEXT& v);
template <class C> void walk(C& c, VkDeviceImageSubresourceInfo& v);
template <class C> void walk(C& c, VkBindMemoryStatus& v);
template <class C> void walk(C& c, VkBindDescriptorSetsInfo& v);
template <class C> void walk(C& c, VkPushConstantsInfo& v);
template <class C> void walk(C& c, VkPushDescriptorSetInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderMaximalReconvergenceFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderSubgroupRotateFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderExpectAssumeFeatures& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderFloatControls2Features& v);
template <class C> void walk(C& c, VkPhysicalDeviceDynamicRenderingLocalReadFeatures& v);
template <class C> void walk(C& c, VkRenderingAttachmentLocationInfo& v);
template <class C> void walk(C& c, VkRenderingInputAttachmentIndexInfo& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderQuadControlFeaturesKHR& v);
template <class C> void walk(C& c, VkPhysicalDeviceShaderReplicatedCompositesFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceVertexAttributeRobustnessFeaturesEXT& v);
template <class C> void walk(C& c, VkPhysicalDeviceDepthClampZeroOneFeaturesKHR& v);

template <class C>
void walk(C& c, VkPhysicalDeviceProperties& v) {
    c.raw(v.apiVersion);
    c.raw(v.driverVersion);
    c.raw(v.vendorID);
    c.raw(v.deviceID);
    c.raw(v.deviceType);
    c.raw(v.deviceName);
    c.raw(v.pipelineCacheUUID);
    walk(c, v.limits);
    c.raw(v.sparseProperties);
}
template <class C>
void walk(C& c, VkApplicationInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.text(v.pApplicationName);
    c.raw(v.applicationVersion);
    c.text(v.pEngineName);
    c.raw(v.engineVersion);
    c.raw(v.apiVersion);
}
template <class C>
void walk(C& c, VkDeviceQueueCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.queueFamilyIndex);
    c.raw(v.queueCount);
    c.list(v.pQueuePriorities, v.queueCount);
}
template <class C>
void walk(C& c, VkDeviceCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.queueCreateInfoCount);
    c.list(v.pQueueCreateInfos, v.queueCreateInfoCount);
    c.raw(v.enabledLayerCount);
    c.texts(v.ppEnabledLayerNames, v.enabledLayerCount);
    c.raw(v.enabledExtensionCount);
    c.texts(v.ppEnabledExtensionNames, v.enabledExtensionCount);
    c.list(v.pEnabledFeatures, 1);
}
template <class C>
void walk(C& c, VkInstanceCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.list(v.pApplicationInfo, 1);
    c.raw(v.enabledLayerCount);
    c.texts(v.ppEnabledLayerNames, v.enabledLayerCount);
    c.raw(v.enabledExtensionCount);
    c.texts(v.ppEnabledExtensionNames, v.enabledExtensionCount);
}
template <class C>
void walk(C& c, VkMemoryAllocateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.allocationSize);
    c.raw(v.memoryTypeIndex);
}
template <class C>
void walk(C& c, VkMappedMemoryRange& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memory);
    c.raw(v.offset);
    c.raw(v.size);
}
template <class C>
void walk(C& c, VkCopyDescriptorSet& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcSet);
    c.raw(v.srcBinding);
    c.raw(v.srcArrayElement);
    c.raw(v.dstSet);
    c.raw(v.dstBinding);
    c.raw(v.dstArrayElement);
    c.raw(v.descriptorCount);
}
template <class C>
void walk(C& c, VkBufferUsageFlags2CreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.usage);
}
template <class C>
void walk(C& c, VkBufferViewCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.buffer);
    c.raw(v.format);
    c.raw(v.offset);
    c.raw(v.range);
}
template <class C>
void walk(C& c, VkMemoryBarrier& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcAccessMask);
    c.raw(v.dstAccessMask);
}
template <class C>
void walk(C& c, VkBufferMemoryBarrier& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcAccessMask);
    c.raw(v.dstAccessMask);
    c.raw(v.srcQueueFamilyIndex);
    c.raw(v.dstQueueFamilyIndex);
    c.raw(v.buffer);
    c.raw(v.offset);
    c.raw(v.size);
}
template <class C>
void walk(C& c, VkImageMemoryBarrier& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcAccessMask);
    c.raw(v.dstAccessMask);
    c.layout(v.oldLayout);
    c.layout(v.newLayout);
    c.raw(v.srcQueueFamilyIndex);
    c.raw(v.dstQueueFamilyIndex);
    c.raw(v.image);
    c.raw(v.subresourceRange);
}
template <class C>
void walk(C& c, VkImageViewCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.image);
    c.raw(v.viewType);
    c.raw(v.format);
    c.raw(v.components);
    c.raw(v.subresourceRange);
}
template <class C>
void walk(C& c, VkSparseBufferMemoryBindInfo& v) {
    c.raw(v.buffer);
    c.raw(v.bindCount);
    c.list(v.pBinds, v.bindCount);
}
template <class C>
void walk(C& c, VkSparseImageOpaqueMemoryBindInfo& v) {
    c.raw(v.image);
    c.raw(v.bindCount);
    c.list(v.pBinds, v.bindCount);
}
template <class C>
void walk(C& c, VkSparseImageMemoryBindInfo& v) {
    c.raw(v.image);
    c.raw(v.bindCount);
    c.list(v.pBinds, v.bindCount);
}
template <class C>
void walk(C& c, VkBindSparseInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.waitSemaphoreCount);
    c.list(v.pWaitSemaphores, v.waitSemaphoreCount);
    c.raw(v.bufferBindCount);
    c.list(v.pBufferBinds, v.bufferBindCount);
    c.raw(v.imageOpaqueBindCount);
    c.list(v.pImageOpaqueBinds, v.imageOpaqueBindCount);
    c.raw(v.imageBindCount);
    c.list(v.pImageBinds, v.imageBindCount);
    c.raw(v.signalSemaphoreCount);
    c.list(v.pSignalSemaphores, v.signalSemaphoreCount);
}
template <class C>
void walk(C& c, VkShaderModuleCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.size(v.codeSize);
    c.list(v.pCode, v.codeSize / 4);
}
template <class C>
void walk(C& c, VkDescriptorSetLayoutCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.bindingCount);
    c.list(v.pBindings, v.bindingCount);
}
template <class C>
void walk(C& c, VkDescriptorPoolCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.maxSets);
    c.raw(v.poolSizeCount);
    c.list(v.pPoolSizes, v.poolSizeCount);
}
template <class C>
void walk(C& c, VkDescriptorSetAllocateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.descriptorPool);
    c.raw(v.descriptorSetCount);
    c.list(v.pSetLayouts, v.descriptorSetCount);
}
template <class C>
void walk(C& c, VkSpecializationMapEntry& v) {
    c.raw(v.constantID);
    c.raw(v.offset);
    c.size(v.size);
}
template <class C>
void walk(C& c, VkSpecializationInfo& v) {
    c.raw(v.mapEntryCount);
    c.list(v.pMapEntries, v.mapEntryCount);
    c.size(v.dataSize);
    c.bytes(v.pData, v.dataSize);
}
template <class C>
void walk(C& c, VkPipelineShaderStageCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.stage);
    c.raw(v.module);
    c.text(v.pName);
    c.list(v.pSpecializationInfo, 1);
}
template <class C>
void walk(C& c, VkComputePipelineCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    walk(c, v.stage);
    c.raw(v.layout);
    c.raw(v.basePipelineHandle);
    c.raw(v.basePipelineIndex);
}
template <class C>
void walk(C& c, VkPipelineCreateFlags2CreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkPipelineVertexInputStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.vertexBindingDescriptionCount);
    c.list(v.pVertexBindingDescriptions, v.vertexBindingDescriptionCount);
    c.raw(v.vertexAttributeDescriptionCount);
    c.list(v.pVertexAttributeDescriptions, v.vertexAttributeDescriptionCount);
}
template <class C>
void walk(C& c, VkPipelineInputAssemblyStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.topology);
    c.raw(v.primitiveRestartEnable);
}
template <class C>
void walk(C& c, VkPipelineTessellationStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.patchControlPoints);
}
template <class C>
void walk(C& c, VkPipelineRasterizationStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.depthClampEnable);
    c.raw(v.rasterizerDiscardEnable);
    c.raw(v.polygonMode);
    c.raw(v.cullMode);
    c.raw(v.frontFace);
    c.raw(v.depthBiasEnable);
    c.raw(v.depthBiasConstantFactor);
    c.raw(v.depthBiasClamp);
    c.raw(v.depthBiasSlopeFactor);
    c.raw(v.lineWidth);
}
template <class C>
void walk(C& c, VkPipelineMultisampleStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.rasterizationSamples);
    c.raw(v.sampleShadingEnable);
    c.raw(v.minSampleShading);
    c.list(v.pSampleMask, (v.rasterizationSamples + 31) / 32);
    c.raw(v.alphaToCoverageEnable);
    c.raw(v.alphaToOneEnable);
}
template <class C>
void walk(C& c, VkPipelineColorBlendStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.logicOpEnable);
    c.raw(v.logicOp);
    c.raw(v.attachmentCount);
    c.list(v.pAttachments, v.attachmentCount);
    c.raw(v.blendConstants);
}
template <class C>
void walk(C& c, VkPipelineDynamicStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.dynamicStateCount);
    c.list(v.pDynamicStates, v.dynamicStateCount);
}
template <class C>
void walk(C& c, VkPipelineDepthStencilStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.depthTestEnable);
    c.raw(v.depthWriteEnable);
    c.raw(v.depthCompareOp);
    c.raw(v.depthBoundsTestEnable);
    c.raw(v.stencilTestEnable);
    c.raw(v.front);
    c.raw(v.back);
    c.raw(v.minDepthBounds);
    c.raw(v.maxDepthBounds);
}
template <class C>
void walk(C& c, VkPipelineCacheCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.size(v.initialDataSize);
    c.bytes(v.pInitialData, v.initialDataSize);
}
template <class C>
void walk(C& c, VkPipelineLayoutCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.setLayoutCount);
    c.list(v.pSetLayouts, v.setLayoutCount);
    c.raw(v.pushConstantRangeCount);
    c.list(v.pPushConstantRanges, v.pushConstantRangeCount);
}
template <class C>
void walk(C& c, VkSamplerCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.magFilter);
    c.raw(v.minFilter);
    c.raw(v.mipmapMode);
    c.raw(v.addressModeU);
    c.raw(v.addressModeV);
    c.raw(v.addressModeW);
    c.raw(v.mipLodBias);
    c.raw(v.anisotropyEnable);
    c.raw(v.maxAnisotropy);
    c.raw(v.compareEnable);
    c.raw(v.compareOp);
    c.raw(v.minLod);
    c.raw(v.maxLod);
    c.raw(v.borderColor);
    c.raw(v.unnormalizedCoordinates);
}
template <class C>
void walk(C& c, VkCommandPoolCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.queueFamilyIndex);
}
template <class C>
void walk(C& c, VkCommandBufferAllocateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.commandPool);
    c.raw(v.level);
    c.raw(v.commandBufferCount);
}
template <class C>
void walk(C& c, VkCommandBufferInheritanceInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.renderPass);
    c.raw(v.subpass);
    c.raw(v.framebuffer);
    c.raw(v.occlusionQueryEnable);
    c.raw(v.queryFlags);
    c.raw(v.pipelineStatistics);
}
template <class C>
void walk(C& c, VkRenderPassBeginInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.renderPass);
    c.raw(v.framebuffer);
    c.raw(v.renderArea);
    c.raw(v.clearValueCount);
    c.list(v.pClearValues, v.clearValueCount);
}
template <class C>
void walk(C& c, VkAttachmentDescription& v) {
    c.raw(v.flags);
    c.raw(v.format);
    c.raw(v.samples);
    c.raw(v.loadOp);
    c.raw(v.storeOp);
    c.raw(v.stencilLoadOp);
    c.raw(v.stencilStoreOp);
    c.layout(v.initialLayout);
    c.layout(v.finalLayout);
}
template <class C>
void walk(C& c, VkSubpassDescription& v) {
    c.raw(v.flags);
    c.raw(v.pipelineBindPoint);
    c.raw(v.inputAttachmentCount);
    c.list(v.pInputAttachments, v.inputAttachmentCount);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachments, v.colorAttachmentCount);
    c.list(v.pResolveAttachments, v.colorAttachmentCount);
    c.list(v.pDepthStencilAttachment, 1);
    c.raw(v.preserveAttachmentCount);
    c.list(v.pPreserveAttachments, v.preserveAttachmentCount);
}
template <class C>
void walk(C& c, VkRenderPassCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.attachmentCount);
    c.list(v.pAttachments, v.attachmentCount);
    c.raw(v.subpassCount);
    c.list(v.pSubpasses, v.subpassCount);
    c.raw(v.dependencyCount);
    c.list(v.pDependencies, v.dependencyCount);
}
template <class C>
void walk(C& c, VkEventCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkFenceCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkPhysicalDeviceLimits& v) {
    c.raw(v.maxImageDimension1D);
    c.raw(v.maxImageDimension2D);
    c.raw(v.maxImageDimension3D);
    c.raw(v.maxImageDimensionCube);
    c.raw(v.maxImageArrayLayers);
    c.raw(v.maxTexelBufferElements);
    c.raw(v.maxUniformBufferRange);
    c.raw(v.maxStorageBufferRange);
    c.raw(v.maxPushConstantsSize);
    c.raw(v.maxMemoryAllocationCount);
    c.raw(v.maxSamplerAllocationCount);
    c.raw(v.bufferImageGranularity);
    c.raw(v.sparseAddressSpaceSize);
    c.raw(v.maxBoundDescriptorSets);
    c.raw(v.maxPerStageDescriptorSamplers);
    c.raw(v.maxPerStageDescriptorUniformBuffers);
    c.raw(v.maxPerStageDescriptorStorageBuffers);
    c.raw(v.maxPerStageDescriptorSampledImages);
    c.raw(v.maxPerStageDescriptorStorageImages);
    c.raw(v.maxPerStageDescriptorInputAttachments);
    c.raw(v.maxPerStageResources);
    c.raw(v.maxDescriptorSetSamplers);
    c.raw(v.maxDescriptorSetUniformBuffers);
    c.raw(v.maxDescriptorSetUniformBuffersDynamic);
    c.raw(v.maxDescriptorSetStorageBuffers);
    c.raw(v.maxDescriptorSetStorageBuffersDynamic);
    c.raw(v.maxDescriptorSetSampledImages);
    c.raw(v.maxDescriptorSetStorageImages);
    c.raw(v.maxDescriptorSetInputAttachments);
    c.raw(v.maxVertexInputAttributes);
    c.raw(v.maxVertexInputBindings);
    c.raw(v.maxVertexInputAttributeOffset);
    c.raw(v.maxVertexInputBindingStride);
    c.raw(v.maxVertexOutputComponents);
    c.raw(v.maxTessellationGenerationLevel);
    c.raw(v.maxTessellationPatchSize);
    c.raw(v.maxTessellationControlPerVertexInputComponents);
    c.raw(v.maxTessellationControlPerVertexOutputComponents);
    c.raw(v.maxTessellationControlPerPatchOutputComponents);
    c.raw(v.maxTessellationControlTotalOutputComponents);
    c.raw(v.maxTessellationEvaluationInputComponents);
    c.raw(v.maxTessellationEvaluationOutputComponents);
    c.raw(v.maxGeometryShaderInvocations);
    c.raw(v.maxGeometryInputComponents);
    c.raw(v.maxGeometryOutputComponents);
    c.raw(v.maxGeometryOutputVertices);
    c.raw(v.maxGeometryTotalOutputComponents);
    c.raw(v.maxFragmentInputComponents);
    c.raw(v.maxFragmentOutputAttachments);
    c.raw(v.maxFragmentDualSrcAttachments);
    c.raw(v.maxFragmentCombinedOutputResources);
    c.raw(v.maxComputeSharedMemorySize);
    c.raw(v.maxComputeWorkGroupCount);
    c.raw(v.maxComputeWorkGroupInvocations);
    c.raw(v.maxComputeWorkGroupSize);
    c.raw(v.subPixelPrecisionBits);
    c.raw(v.subTexelPrecisionBits);
    c.raw(v.mipmapPrecisionBits);
    c.raw(v.maxDrawIndexedIndexValue);
    c.raw(v.maxDrawIndirectCount);
    c.raw(v.maxSamplerLodBias);
    c.raw(v.maxSamplerAnisotropy);
    c.raw(v.maxViewports);
    c.raw(v.maxViewportDimensions);
    c.raw(v.viewportBoundsRange);
    c.raw(v.viewportSubPixelBits);
    c.size(v.minMemoryMapAlignment);
    c.raw(v.minTexelBufferOffsetAlignment);
    c.raw(v.minUniformBufferOffsetAlignment);
    c.raw(v.minStorageBufferOffsetAlignment);
    c.raw(v.minTexelOffset);
    c.raw(v.maxTexelOffset);
    c.raw(v.minTexelGatherOffset);
    c.raw(v.maxTexelGatherOffset);
    c.raw(v.minInterpolationOffset);
    c.raw(v.maxInterpolationOffset);
    c.raw(v.subPixelInterpolationOffsetBits);
    c.raw(v.maxFramebufferWidth);
    c.raw(v.maxFramebufferHeight);
    c.raw(v.maxFramebufferLayers);
    c.raw(v.framebufferColorSampleCounts);
    c.raw(v.framebufferDepthSampleCounts);
    c.raw(v.framebufferStencilSampleCounts);
    c.raw(v.framebufferNoAttachmentsSampleCounts);
    c.raw(v.maxColorAttachments);
    c.raw(v.sampledImageColorSampleCounts);
    c.raw(v.sampledImageIntegerSampleCounts);
    c.raw(v.sampledImageDepthSampleCounts);
    c.raw(v.sampledImageStencilSampleCounts);
    c.raw(v.storageImageSampleCounts);
    c.raw(v.maxSampleMaskWords);
    c.raw(v.timestampComputeAndGraphics);
    c.raw(v.timestampPeriod);
    c.raw(v.maxClipDistances);
    c.raw(v.maxCullDistances);
    c.raw(v.maxCombinedClipAndCullDistances);
    c.raw(v.discreteQueuePriorities);
    c.raw(v.pointSizeRange);
    c.raw(v.lineWidthRange);
    c.raw(v.pointSizeGranularity);
    c.raw(v.lineWidthGranularity);
    c.raw(v.strictLines);
    c.raw(v.standardSampleLocations);
    c.raw(v.optimalBufferCopyOffsetAlignment);
    c.raw(v.optimalBufferCopyRowPitchAlignment);
    c.raw(v.nonCoherentAtomSize);
}
template <class C>
void walk(C& c, VkSemaphoreCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkQueryPoolCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.queryType);
    c.raw(v.queryCount);
    c.raw(v.pipelineStatistics);
}
template <class C>
void walk(C& c, VkSubmitInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.waitSemaphoreCount);
    c.list(v.pWaitSemaphores, v.waitSemaphoreCount);
    c.list(v.pWaitDstStageMask, v.waitSemaphoreCount);
    c.raw(v.commandBufferCount);
    c.list(v.pCommandBuffers, v.commandBufferCount);
    c.raw(v.signalSemaphoreCount);
    c.list(v.pSignalSemaphores, v.signalSemaphoreCount);
}
template <class C>
void walk(C& c, VkDevicePrivateDataCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.privateDataSlotRequestCount);
}
template <class C>
void walk(C& c, VkPrivateDataSlotCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkPhysicalDevicePrivateDataFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.privateData);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMultiDrawPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxMultiDrawCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFeatures2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.features);
}
template <class C>
void walk(C& c, VkPhysicalDeviceProperties2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    walk(c, v.properties);
}
template <class C>
void walk(C& c, VkFormatProperties2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.formatProperties);
}
template <class C>
void walk(C& c, VkImageFormatProperties2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.imageFormatProperties);
}
template <class C>
void walk(C& c, VkPhysicalDeviceImageFormatInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.format);
    c.raw(v.type);
    c.raw(v.tiling);
    c.raw(v.usage);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkQueueFamilyProperties2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.queueFamilyProperties);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMemoryProperties2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memoryProperties);
}
template <class C>
void walk(C& c, VkSparseImageFormatProperties2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.properties);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSparseImageFormatInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.format);
    c.raw(v.type);
    c.raw(v.samples);
    c.raw(v.usage);
    c.raw(v.tiling);
}
template <class C>
void walk(C& c, VkPhysicalDevicePushDescriptorProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxPushDescriptors);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDriverProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.driverID);
    c.raw(v.driverName);
    c.raw(v.driverInfo);
    c.raw(v.conformanceVersion);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVariablePointersFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.variablePointersStorageBuffer);
    c.raw(v.variablePointers);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExternalImageFormatInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleType);
}
template <class C>
void walk(C& c, VkExternalImageFormatProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.externalMemoryProperties);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExternalBufferInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.usage);
    c.raw(v.handleType);
}
template <class C>
void walk(C& c, VkExternalBufferProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.externalMemoryProperties);
}
template <class C>
void walk(C& c, VkPhysicalDeviceIDProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.deviceUUID);
    c.raw(v.driverUUID);
    c.raw(v.deviceLUID);
    c.raw(v.deviceNodeMask);
    c.raw(v.deviceLUIDValid);
}
template <class C>
void walk(C& c, VkExternalMemoryImageCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleTypes);
}
template <class C>
void walk(C& c, VkExternalMemoryBufferCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleTypes);
}
template <class C>
void walk(C& c, VkExportMemoryAllocateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleTypes);
}
template <class C>
void walk(C& c, VkImportMemoryFdInfoKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleType);
    c.raw(v.fd);
}
template <class C>
void walk(C& c, VkMemoryFdPropertiesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memoryTypeBits);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExternalSemaphoreInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleType);
}
template <class C>
void walk(C& c, VkExternalSemaphoreProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.exportFromImportedHandleTypes);
    c.raw(v.compatibleHandleTypes);
    c.raw(v.externalSemaphoreFeatures);
}
template <class C>
void walk(C& c, VkExportSemaphoreCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleTypes);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExternalFenceInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleType);
}
template <class C>
void walk(C& c, VkExternalFenceProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.exportFromImportedHandleTypes);
    c.raw(v.compatibleHandleTypes);
    c.raw(v.externalFenceFeatures);
}
template <class C>
void walk(C& c, VkExportFenceCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.handleTypes);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMultiviewFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.multiview);
    c.raw(v.multiviewGeometryShader);
    c.raw(v.multiviewTessellationShader);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMultiviewProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxMultiviewViewCount);
    c.raw(v.maxMultiviewInstanceIndex);
}
template <class C>
void walk(C& c, VkRenderPassMultiviewCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.subpassCount);
    c.list(v.pViewMasks, v.subpassCount);
    c.raw(v.dependencyCount);
    c.list(v.pViewOffsets, v.dependencyCount);
    c.raw(v.correlationMaskCount);
    c.list(v.pCorrelationMasks, v.correlationMaskCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceGroupProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.physicalDeviceCount);
    for (auto& x : v.physicalDevices) walk(c, x);
    c.raw(v.subsetAllocation);
}
template <class C>
void walk(C& c, VkMemoryAllocateFlagsInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.deviceMask);
}
template <class C>
void walk(C& c, VkBindBufferMemoryInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.buffer);
    c.raw(v.memory);
    c.raw(v.memoryOffset);
}
template <class C>
void walk(C& c, VkBindBufferMemoryDeviceGroupInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.deviceIndexCount);
    c.list(v.pDeviceIndices, v.deviceIndexCount);
}
template <class C>
void walk(C& c, VkBindImageMemoryInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.image);
    c.raw(v.memory);
    c.raw(v.memoryOffset);
}
template <class C>
void walk(C& c, VkBindImageMemoryDeviceGroupInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.deviceIndexCount);
    c.list(v.pDeviceIndices, v.deviceIndexCount);
    c.raw(v.splitInstanceBindRegionCount);
    c.list(v.pSplitInstanceBindRegions, v.splitInstanceBindRegionCount);
}
template <class C>
void walk(C& c, VkDeviceGroupRenderPassBeginInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.deviceMask);
    c.raw(v.deviceRenderAreaCount);
    c.list(v.pDeviceRenderAreas, v.deviceRenderAreaCount);
}
template <class C>
void walk(C& c, VkDeviceGroupCommandBufferBeginInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.deviceMask);
}
template <class C>
void walk(C& c, VkDeviceGroupSubmitInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.waitSemaphoreCount);
    c.list(v.pWaitSemaphoreDeviceIndices, v.waitSemaphoreCount);
    c.raw(v.commandBufferCount);
    c.list(v.pCommandBufferDeviceMasks, v.commandBufferCount);
    c.raw(v.signalSemaphoreCount);
    c.list(v.pSignalSemaphoreDeviceIndices, v.signalSemaphoreCount);
}
template <class C>
void walk(C& c, VkDeviceGroupBindSparseInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.resourceDeviceIndex);
    c.raw(v.memoryDeviceIndex);
}
template <class C>
void walk(C& c, VkDeviceGroupPresentCapabilitiesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.presentMask);
    c.raw(v.modes);
}
template <class C>
void walk(C& c, VkDeviceGroupPresentInfoKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.swapchainCount);
    c.list(v.pDeviceMasks, v.swapchainCount);
    c.raw(v.mode);
}
template <class C>
void walk(C& c, VkDeviceGroupDeviceCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.physicalDeviceCount);
    c.list(v.pPhysicalDevices, v.physicalDeviceCount);
}
template <class C>
void walk(C& c, VkDeviceGroupSwapchainCreateInfoKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.modes);
}
template <class C>
void walk(C& c, VkDescriptorUpdateTemplateEntry& v) {
    c.raw(v.dstBinding);
    c.raw(v.dstArrayElement);
    c.raw(v.descriptorCount);
    c.raw(v.descriptorType);
    c.size(v.offset);
    c.size(v.stride);
}
template <class C>
void walk(C& c, VkDescriptorUpdateTemplateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.descriptorUpdateEntryCount);
    c.list(v.pDescriptorUpdateEntries, v.descriptorUpdateEntryCount);
    c.raw(v.templateType);
    c.raw(v.descriptorSetLayout);
    c.raw(v.pipelineBindPoint);
    c.raw(v.pipelineLayout);
    c.raw(v.set);
}
template <class C>
void walk(C& c, VkRenderPassInputAttachmentAspectCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.aspectReferenceCount);
    c.list(v.pAspectReferences, v.aspectReferenceCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSurfaceInfo2KHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.surface);
}
template <class C>
void walk(C& c, VkSurfaceCapabilities2KHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.surfaceCapabilities);
}
template <class C>
void walk(C& c, VkSurfaceFormat2KHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.surfaceFormat);
}
template <class C>
void walk(C& c, VkPhysicalDevice16BitStorageFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.storageBuffer16BitAccess);
    c.raw(v.uniformAndStorageBuffer16BitAccess);
    c.raw(v.storagePushConstant16);
    c.raw(v.storageInputOutput16);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSubgroupProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.subgroupSize);
    c.raw(v.supportedStages);
    c.raw(v.supportedOperations);
    c.raw(v.quadOperationsInAllStages);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderSubgroupExtendedTypes);
}
template <class C>
void walk(C& c, VkBufferMemoryRequirementsInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.buffer);
}
template <class C>
void walk(C& c, VkDeviceBufferMemoryRequirements& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.list(v.pCreateInfo, 1);
}
template <class C>
void walk(C& c, VkImageMemoryRequirementsInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.image);
}
template <class C>
void walk(C& c, VkImageSparseMemoryRequirementsInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.image);
}
template <class C>
void walk(C& c, VkDeviceImageMemoryRequirements& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.list(v.pCreateInfo, 1);
    c.raw(v.planeAspect);
}
template <class C>
void walk(C& c, VkMemoryRequirements2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memoryRequirements);
}
template <class C>
void walk(C& c, VkSparseImageMemoryRequirements2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memoryRequirements);
}
template <class C>
void walk(C& c, VkPhysicalDevicePointClippingProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.pointClippingBehavior);
}
template <class C>
void walk(C& c, VkMemoryDedicatedRequirements& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.prefersDedicatedAllocation);
    c.raw(v.requiresDedicatedAllocation);
}
template <class C>
void walk(C& c, VkMemoryDedicatedAllocateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.image);
    c.raw(v.buffer);
}
template <class C>
void walk(C& c, VkImageViewUsageCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.usage);
}
template <class C>
void walk(C& c, VkImageViewSlicedCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.sliceOffset);
    c.raw(v.sliceCount);
}
template <class C>
void walk(C& c, VkPipelineTessellationDomainOriginStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.domainOrigin);
}
template <class C>
void walk(C& c, VkSamplerYcbcrConversionInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.conversion);
}
template <class C>
void walk(C& c, VkSamplerYcbcrConversionCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.format);
    c.raw(v.ycbcrModel);
    c.raw(v.ycbcrRange);
    c.raw(v.components);
    c.raw(v.xChromaOffset);
    c.raw(v.yChromaOffset);
    c.raw(v.chromaFilter);
    c.raw(v.forceExplicitReconstruction);
}
template <class C>
void walk(C& c, VkBindImagePlaneMemoryInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.planeAspect);
}
template <class C>
void walk(C& c, VkImagePlaneMemoryRequirementsInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.planeAspect);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSamplerYcbcrConversionFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.samplerYcbcrConversion);
}
template <class C>
void walk(C& c, VkSamplerYcbcrConversionImageFormatProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.combinedImageSamplerDescriptorCount);
}
template <class C>
void walk(C& c, VkConditionalRenderingBeginInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.buffer);
    c.raw(v.offset);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkProtectedSubmitInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.protectedSubmit);
}
template <class C>
void walk(C& c, VkPhysicalDeviceProtectedMemoryFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.protectedMemory);
}
template <class C>
void walk(C& c, VkPhysicalDeviceProtectedMemoryProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.protectedNoFault);
}
template <class C>
void walk(C& c, VkDeviceQueueInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.queueFamilyIndex);
    c.raw(v.queueIndex);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSamplerFilterMinmaxProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.filterMinmaxSingleComponentFormats);
    c.raw(v.filterMinmaxImageComponentMapping);
}
template <class C>
void walk(C& c, VkSampleLocationsInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.sampleLocationsPerPixel);
    c.raw(v.sampleLocationGridSize);
    c.raw(v.sampleLocationsCount);
    c.list(v.pSampleLocations, v.sampleLocationsCount);
}
template <class C>
void walk(C& c, VkAttachmentSampleLocationsEXT& v) {
    c.raw(v.attachmentIndex);
    walk(c, v.sampleLocationsInfo);
}
template <class C>
void walk(C& c, VkSubpassSampleLocationsEXT& v) {
    c.raw(v.subpassIndex);
    walk(c, v.sampleLocationsInfo);
}
template <class C>
void walk(C& c, VkRenderPassSampleLocationsBeginInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.attachmentInitialSampleLocationsCount);
    c.list(v.pAttachmentInitialSampleLocations, v.attachmentInitialSampleLocationsCount);
    c.raw(v.postSubpassSampleLocationsCount);
    c.list(v.pPostSubpassSampleLocations, v.postSubpassSampleLocationsCount);
}
template <class C>
void walk(C& c, VkPipelineSampleLocationsStateCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.sampleLocationsEnable);
    walk(c, v.sampleLocationsInfo);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSampleLocationsPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.sampleLocationSampleCounts);
    c.raw(v.maxSampleLocationGridSize);
    c.raw(v.sampleLocationCoordinateRange);
    c.raw(v.sampleLocationSubPixelBits);
    c.raw(v.variableSampleLocations);
}
template <class C>
void walk(C& c, VkMultisamplePropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxSampleLocationGridSize);
}
template <class C>
void walk(C& c, VkSamplerReductionModeCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.reductionMode);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMultiDrawFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.multiDraw);
}
template <class C>
void walk(C& c, VkPhysicalDeviceInlineUniformBlockFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.inlineUniformBlock);
    c.raw(v.descriptorBindingInlineUniformBlockUpdateAfterBind);
}
template <class C>
void walk(C& c, VkPhysicalDeviceInlineUniformBlockProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxInlineUniformBlockSize);
    c.raw(v.maxPerStageDescriptorInlineUniformBlocks);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindInlineUniformBlocks);
    c.raw(v.maxDescriptorSetInlineUniformBlocks);
    c.raw(v.maxDescriptorSetUpdateAfterBindInlineUniformBlocks);
}
template <class C>
void walk(C& c, VkWriteDescriptorSetInlineUniformBlock& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.dataSize);
    c.bytes(v.pData, v.dataSize);
}
template <class C>
void walk(C& c, VkDescriptorPoolInlineUniformBlockCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxInlineUniformBlockBindings);
}
template <class C>
void walk(C& c, VkImageFormatListCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.viewFormatCount);
    c.list(v.pViewFormats, v.viewFormatCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMaintenance3Properties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxPerSetDescriptors);
    c.raw(v.maxMemoryAllocationSize);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMaintenance4Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maintenance4);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMaintenance4Properties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxBufferSize);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMaintenance5Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maintenance5);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMaintenance5Properties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.earlyFragmentMultisampleCoverageAfterSampleCounting);
    c.raw(v.earlyFragmentSampleMaskTestBeforeSampleCounting);
    c.raw(v.depthStencilSwizzleOneSupport);
    c.raw(v.polygonModePointSize);
    c.raw(v.nonStrictSinglePixelWideLinesUseParallelogram);
    c.raw(v.nonStrictWideLinesUseParallelogram);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMaintenance6Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maintenance6);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMaintenance6Properties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.blockTexelViewCompatibleMultipleLayers);
    c.raw(v.maxCombinedImageSamplerDescriptorCount);
    c.raw(v.fragmentShadingRateClampCombinerInputs);
}
template <class C>
void walk(C& c, VkRenderingAreaInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.viewMask);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachmentFormats, v.colorAttachmentCount);
    c.raw(v.depthAttachmentFormat);
    c.raw(v.stencilAttachmentFormat);
}
template <class C>
void walk(C& c, VkDescriptorSetLayoutSupport& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.supported);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderDrawParametersFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderDrawParameters);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderFloat16Int8Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderFloat16);
    c.raw(v.shaderInt8);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFloatControlsProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.denormBehaviorIndependence);
    c.raw(v.roundingModeIndependence);
    c.raw(v.shaderSignedZeroInfNanPreserveFloat16);
    c.raw(v.shaderSignedZeroInfNanPreserveFloat32);
    c.raw(v.shaderSignedZeroInfNanPreserveFloat64);
    c.raw(v.shaderDenormPreserveFloat16);
    c.raw(v.shaderDenormPreserveFloat32);
    c.raw(v.shaderDenormPreserveFloat64);
    c.raw(v.shaderDenormFlushToZeroFloat16);
    c.raw(v.shaderDenormFlushToZeroFloat32);
    c.raw(v.shaderDenormFlushToZeroFloat64);
    c.raw(v.shaderRoundingModeRTEFloat16);
    c.raw(v.shaderRoundingModeRTEFloat32);
    c.raw(v.shaderRoundingModeRTEFloat64);
    c.raw(v.shaderRoundingModeRTZFloat16);
    c.raw(v.shaderRoundingModeRTZFloat32);
    c.raw(v.shaderRoundingModeRTZFloat64);
}
template <class C>
void walk(C& c, VkPhysicalDeviceHostQueryResetFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.hostQueryReset);
}
template <class C>
void walk(C& c, VkDeviceQueueGlobalPriorityCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.globalPriority);
}
template <class C>
void walk(C& c, VkPhysicalDeviceGlobalPriorityQueryFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.globalPriorityQuery);
}
template <class C>
void walk(C& c, VkQueueFamilyGlobalPriorityProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.priorityCount);
    c.raw(v.priorities);
}
template <class C>
void walk(C& c, VkDebugUtilsObjectNameInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.objectType);
    c.raw(v.objectHandle);
    c.text(v.pObjectName);
}
template <class C>
void walk(C& c, VkDebugUtilsObjectTagInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.objectType);
    c.raw(v.objectHandle);
    c.raw(v.tagName);
    c.size(v.tagSize);
    c.bytes(v.pTag, v.tagSize);
}
template <class C>
void walk(C& c, VkDebugUtilsLabelEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.text(v.pLabelName);
    c.raw(v.color);
}
template <class C>
void walk(C& c, VkMemoryHostPointerPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memoryTypeBits);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExternalMemoryHostPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.minImportedHostPointerAlignment);
}
template <class C>
void walk(C& c, VkPhysicalDeviceConservativeRasterizationPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.primitiveOverestimationSize);
    c.raw(v.maxExtraPrimitiveOverestimationSize);
    c.raw(v.extraPrimitiveOverestimationSizeGranularity);
    c.raw(v.primitiveUnderestimation);
    c.raw(v.conservativePointAndLineRasterization);
    c.raw(v.degenerateTrianglesRasterized);
    c.raw(v.degenerateLinesRasterized);
    c.raw(v.fullyCoveredFragmentShaderInputVariable);
    c.raw(v.conservativeRasterizationPostDepthCoverage);
}
template <class C>
void walk(C& c, VkPipelineRasterizationConservativeStateCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.conservativeRasterizationMode);
    c.raw(v.extraPrimitiveOverestimationSize);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDescriptorIndexingFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderInputAttachmentArrayDynamicIndexing);
    c.raw(v.shaderUniformTexelBufferArrayDynamicIndexing);
    c.raw(v.shaderStorageTexelBufferArrayDynamicIndexing);
    c.raw(v.shaderUniformBufferArrayNonUniformIndexing);
    c.raw(v.shaderSampledImageArrayNonUniformIndexing);
    c.raw(v.shaderStorageBufferArrayNonUniformIndexing);
    c.raw(v.shaderStorageImageArrayNonUniformIndexing);
    c.raw(v.shaderInputAttachmentArrayNonUniformIndexing);
    c.raw(v.shaderUniformTexelBufferArrayNonUniformIndexing);
    c.raw(v.shaderStorageTexelBufferArrayNonUniformIndexing);
    c.raw(v.descriptorBindingUniformBufferUpdateAfterBind);
    c.raw(v.descriptorBindingSampledImageUpdateAfterBind);
    c.raw(v.descriptorBindingStorageImageUpdateAfterBind);
    c.raw(v.descriptorBindingStorageBufferUpdateAfterBind);
    c.raw(v.descriptorBindingUniformTexelBufferUpdateAfterBind);
    c.raw(v.descriptorBindingStorageTexelBufferUpdateAfterBind);
    c.raw(v.descriptorBindingUpdateUnusedWhilePending);
    c.raw(v.descriptorBindingPartiallyBound);
    c.raw(v.descriptorBindingVariableDescriptorCount);
    c.raw(v.runtimeDescriptorArray);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDescriptorIndexingProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxUpdateAfterBindDescriptorsInAllPools);
    c.raw(v.shaderUniformBufferArrayNonUniformIndexingNative);
    c.raw(v.shaderSampledImageArrayNonUniformIndexingNative);
    c.raw(v.shaderStorageBufferArrayNonUniformIndexingNative);
    c.raw(v.shaderStorageImageArrayNonUniformIndexingNative);
    c.raw(v.shaderInputAttachmentArrayNonUniformIndexingNative);
    c.raw(v.robustBufferAccessUpdateAfterBind);
    c.raw(v.quadDivergentImplicitLod);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindSamplers);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindUniformBuffers);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindStorageBuffers);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindSampledImages);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindStorageImages);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindInputAttachments);
    c.raw(v.maxPerStageUpdateAfterBindResources);
    c.raw(v.maxDescriptorSetUpdateAfterBindSamplers);
    c.raw(v.maxDescriptorSetUpdateAfterBindUniformBuffers);
    c.raw(v.maxDescriptorSetUpdateAfterBindUniformBuffersDynamic);
    c.raw(v.maxDescriptorSetUpdateAfterBindStorageBuffers);
    c.raw(v.maxDescriptorSetUpdateAfterBindStorageBuffersDynamic);
    c.raw(v.maxDescriptorSetUpdateAfterBindSampledImages);
    c.raw(v.maxDescriptorSetUpdateAfterBindStorageImages);
    c.raw(v.maxDescriptorSetUpdateAfterBindInputAttachments);
}
template <class C>
void walk(C& c, VkDescriptorSetLayoutBindingFlagsCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.bindingCount);
    c.list(v.pBindingFlags, v.bindingCount);
}
template <class C>
void walk(C& c, VkDescriptorSetVariableDescriptorCountAllocateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.descriptorSetCount);
    c.list(v.pDescriptorCounts, v.descriptorSetCount);
}
template <class C>
void walk(C& c, VkDescriptorSetVariableDescriptorCountLayoutSupport& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxVariableDescriptorCount);
}
template <class C>
void walk(C& c, VkAttachmentDescription2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.format);
    c.raw(v.samples);
    c.raw(v.loadOp);
    c.raw(v.storeOp);
    c.raw(v.stencilLoadOp);
    c.raw(v.stencilStoreOp);
    c.layout(v.initialLayout);
    c.layout(v.finalLayout);
}
template <class C>
void walk(C& c, VkAttachmentReference2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.attachment);
    c.layout(v.layout);
    c.raw(v.aspectMask);
}
template <class C>
void walk(C& c, VkSubpassDescription2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.pipelineBindPoint);
    c.raw(v.viewMask);
    c.raw(v.inputAttachmentCount);
    c.list(v.pInputAttachments, v.inputAttachmentCount);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachments, v.colorAttachmentCount);
    c.list(v.pResolveAttachments, v.colorAttachmentCount);
    c.list(v.pDepthStencilAttachment, 1);
    c.raw(v.preserveAttachmentCount);
    c.list(v.pPreserveAttachments, v.preserveAttachmentCount);
}
template <class C>
void walk(C& c, VkSubpassDependency2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcSubpass);
    c.raw(v.dstSubpass);
    c.raw(v.srcStageMask);
    c.raw(v.dstStageMask);
    c.raw(v.srcAccessMask);
    c.raw(v.dstAccessMask);
    c.raw(v.dependencyFlags);
    c.raw(v.viewOffset);
}
template <class C>
void walk(C& c, VkRenderPassCreateInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.attachmentCount);
    c.list(v.pAttachments, v.attachmentCount);
    c.raw(v.subpassCount);
    c.list(v.pSubpasses, v.subpassCount);
    c.raw(v.dependencyCount);
    c.list(v.pDependencies, v.dependencyCount);
    c.raw(v.correlatedViewMaskCount);
    c.list(v.pCorrelatedViewMasks, v.correlatedViewMaskCount);
}
template <class C>
void walk(C& c, VkSubpassBeginInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.contents);
}
template <class C>
void walk(C& c, VkSubpassEndInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
}
template <class C>
void walk(C& c, VkPhysicalDeviceTimelineSemaphoreFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.timelineSemaphore);
}
template <class C>
void walk(C& c, VkPhysicalDeviceTimelineSemaphoreProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxTimelineSemaphoreValueDifference);
}
template <class C>
void walk(C& c, VkSemaphoreTypeCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.semaphoreType);
    c.raw(v.initialValue);
}
template <class C>
void walk(C& c, VkTimelineSemaphoreSubmitInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.waitSemaphoreValueCount);
    c.list(v.pWaitSemaphoreValues, v.waitSemaphoreValueCount);
    c.raw(v.signalSemaphoreValueCount);
    c.list(v.pSignalSemaphoreValues, v.signalSemaphoreValueCount);
}
template <class C>
void walk(C& c, VkSemaphoreWaitInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.semaphoreCount);
    c.list(v.pSemaphores, v.semaphoreCount);
    c.list(v.pValues, v.semaphoreCount);
}
template <class C>
void walk(C& c, VkSemaphoreSignalInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.semaphore);
    c.raw(v.value);
}
template <class C>
void walk(C& c, VkPipelineVertexInputDivisorStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.vertexBindingDivisorCount);
    c.list(v.pVertexBindingDivisors, v.vertexBindingDivisorCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxVertexAttribDivisor);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVertexAttributeDivisorProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxVertexAttribDivisor);
    c.raw(v.supportsNonZeroFirstInstance);
}
template <class C>
void walk(C& c, VkCommandBufferInheritanceConditionalRenderingInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.conditionalRenderingEnable);
}
template <class C>
void walk(C& c, VkPhysicalDevice8BitStorageFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.storageBuffer8BitAccess);
    c.raw(v.uniformAndStorageBuffer8BitAccess);
    c.raw(v.storagePushConstant8);
}
template <class C>
void walk(C& c, VkPhysicalDeviceConditionalRenderingFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.conditionalRendering);
    c.raw(v.inheritedConditionalRendering);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVulkanMemoryModelFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.vulkanMemoryModel);
    c.raw(v.vulkanMemoryModelDeviceScope);
    c.raw(v.vulkanMemoryModelAvailabilityVisibilityChains);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderAtomicInt64Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderBufferInt64Atomics);
    c.raw(v.shaderSharedInt64Atomics);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderAtomicFloatFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderBufferFloat32Atomics);
    c.raw(v.shaderBufferFloat32AtomicAdd);
    c.raw(v.shaderBufferFloat64Atomics);
    c.raw(v.shaderBufferFloat64AtomicAdd);
    c.raw(v.shaderSharedFloat32Atomics);
    c.raw(v.shaderSharedFloat32AtomicAdd);
    c.raw(v.shaderSharedFloat64Atomics);
    c.raw(v.shaderSharedFloat64AtomicAdd);
    c.raw(v.shaderImageFloat32Atomics);
    c.raw(v.shaderImageFloat32AtomicAdd);
    c.raw(v.sparseImageFloat32Atomics);
    c.raw(v.sparseImageFloat32AtomicAdd);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderBufferFloat16Atomics);
    c.raw(v.shaderBufferFloat16AtomicAdd);
    c.raw(v.shaderBufferFloat16AtomicMinMax);
    c.raw(v.shaderBufferFloat32AtomicMinMax);
    c.raw(v.shaderBufferFloat64AtomicMinMax);
    c.raw(v.shaderSharedFloat16Atomics);
    c.raw(v.shaderSharedFloat16AtomicAdd);
    c.raw(v.shaderSharedFloat16AtomicMinMax);
    c.raw(v.shaderSharedFloat32AtomicMinMax);
    c.raw(v.shaderSharedFloat64AtomicMinMax);
    c.raw(v.shaderImageFloat32AtomicMinMax);
    c.raw(v.sparseImageFloat32AtomicMinMax);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVertexAttributeDivisorFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.vertexAttributeInstanceRateDivisor);
    c.raw(v.vertexAttributeInstanceRateZeroDivisor);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDepthStencilResolveProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.supportedDepthResolveModes);
    c.raw(v.supportedStencilResolveModes);
    c.raw(v.independentResolveNone);
    c.raw(v.independentResolve);
}
template <class C>
void walk(C& c, VkSubpassDescriptionDepthStencilResolve& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.depthResolveMode);
    c.raw(v.stencilResolveMode);
    c.list(v.pDepthStencilResolveAttachment, 1);
}
template <class C>
void walk(C& c, VkPhysicalDeviceTransformFeedbackFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.transformFeedback);
    c.raw(v.geometryStreams);
}
template <class C>
void walk(C& c, VkPhysicalDeviceTransformFeedbackPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxTransformFeedbackStreams);
    c.raw(v.maxTransformFeedbackBuffers);
    c.raw(v.maxTransformFeedbackBufferSize);
    c.raw(v.maxTransformFeedbackStreamDataSize);
    c.raw(v.maxTransformFeedbackBufferDataSize);
    c.raw(v.maxTransformFeedbackBufferDataStride);
    c.raw(v.transformFeedbackQueries);
    c.raw(v.transformFeedbackStreamsLinesTriangles);
    c.raw(v.transformFeedbackRasterizationStreamSelect);
    c.raw(v.transformFeedbackDraw);
}
template <class C>
void walk(C& c, VkPipelineRasterizationStateStreamCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.rasterizationStream);
}
template <class C>
void walk(C& c, VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.computeDerivativeGroupQuads);
    c.raw(v.computeDerivativeGroupLinear);
}
template <class C>
void walk(C& c, VkPhysicalDeviceComputeShaderDerivativesPropertiesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.meshAndTaskShaderDerivatives);
}
template <class C>
void walk(C& c, VkImageStencilUsageCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.stencilUsage);
}
template <class C>
void walk(C& c, VkPhysicalDeviceScalarBlockLayoutFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.scalarBlockLayout);
}
template <class C>
void walk(C& c, VkPhysicalDeviceUniformBufferStandardLayoutFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.uniformBufferStandardLayout);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDepthClipEnableFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.depthClipEnable);
}
template <class C>
void walk(C& c, VkPipelineRasterizationDepthClipStateCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.depthClipEnable);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMemoryBudgetPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.heapBudget);
    c.raw(v.heapUsage);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMemoryPriorityFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memoryPriority);
}
template <class C>
void walk(C& c, VkMemoryPriorityAllocateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.priority);
}
template <class C>
void walk(C& c, VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.pageableDeviceLocalMemory);
}
template <class C>
void walk(C& c, VkPhysicalDeviceBufferDeviceAddressFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.bufferDeviceAddress);
    c.raw(v.bufferDeviceAddressCaptureReplay);
    c.raw(v.bufferDeviceAddressMultiDevice);
}
template <class C>
void walk(C& c, VkBufferDeviceAddressInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.buffer);
}
template <class C>
void walk(C& c, VkBufferOpaqueCaptureAddressCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.opaqueCaptureAddress);
}
template <class C>
void walk(C& c, VkPhysicalDeviceImagelessFramebufferFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.imagelessFramebuffer);
}
template <class C>
void walk(C& c, VkFramebufferAttachmentsCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.attachmentImageInfoCount);
    c.list(v.pAttachmentImageInfos, v.attachmentImageInfoCount);
}
template <class C>
void walk(C& c, VkFramebufferAttachmentImageInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.usage);
    c.raw(v.width);
    c.raw(v.height);
    c.raw(v.layerCount);
    c.raw(v.viewFormatCount);
    c.list(v.pViewFormats, v.viewFormatCount);
}
template <class C>
void walk(C& c, VkRenderPassAttachmentBeginInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.attachmentCount);
    c.list(v.pAttachments, v.attachmentCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceTextureCompressionASTCHDRFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.textureCompressionASTC_HDR);
}
template <class C>
void walk(C& c, VkPhysicalDeviceYcbcrImageArraysFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.ycbcrImageArrays);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderClockFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderSubgroupClock);
    c.raw(v.shaderDeviceClock);
}
template <class C>
void walk(C& c, VkPhysicalDeviceIndexTypeUint8Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.indexTypeUint8);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.fragmentShaderSampleInterlock);
    c.raw(v.fragmentShaderPixelInterlock);
    c.raw(v.fragmentShaderShadingRateInterlock);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSeparateDepthStencilLayoutsFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.separateDepthStencilLayouts);
}
template <class C>
void walk(C& c, VkAttachmentReferenceStencilLayout& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.layout(v.stencilLayout);
}
template <class C>
void walk(C& c, VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.primitiveTopologyListRestart);
    c.raw(v.primitiveTopologyPatchListRestart);
}
template <class C>
void walk(C& c, VkAttachmentDescriptionStencilLayout& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.layout(v.stencilInitialLayout);
    c.layout(v.stencilFinalLayout);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderDemoteToHelperInvocation);
}
template <class C>
void walk(C& c, VkPhysicalDeviceTexelBufferAlignmentFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.texelBufferAlignment);
}
template <class C>
void walk(C& c, VkPhysicalDeviceTexelBufferAlignmentProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.storageTexelBufferOffsetAlignmentBytes);
    c.raw(v.storageTexelBufferOffsetSingleTexelAlignment);
    c.raw(v.uniformTexelBufferOffsetAlignmentBytes);
    c.raw(v.uniformTexelBufferOffsetSingleTexelAlignment);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSubgroupSizeControlFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.subgroupSizeControl);
    c.raw(v.computeFullSubgroups);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSubgroupSizeControlProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.minSubgroupSize);
    c.raw(v.maxSubgroupSize);
    c.raw(v.maxComputeWorkgroupSubgroups);
    c.raw(v.requiredSubgroupSizeStages);
}
template <class C>
void walk(C& c, VkPipelineShaderStageRequiredSubgroupSizeCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.requiredSubgroupSize);
}
template <class C>
void walk(C& c, VkMemoryOpaqueCaptureAddressAllocateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.opaqueCaptureAddress);
}
template <class C>
void walk(C& c, VkDeviceMemoryOpaqueCaptureAddressInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.memory);
}
template <class C>
void walk(C& c, VkPhysicalDeviceLineRasterizationFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.rectangularLines);
    c.raw(v.bresenhamLines);
    c.raw(v.smoothLines);
    c.raw(v.stippledRectangularLines);
    c.raw(v.stippledBresenhamLines);
    c.raw(v.stippledSmoothLines);
}
template <class C>
void walk(C& c, VkPhysicalDeviceLineRasterizationProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.lineSubPixelPrecisionBits);
}
template <class C>
void walk(C& c, VkPipelineRasterizationLineStateCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.lineRasterizationMode);
    c.raw(v.stippledLineEnable);
    c.raw(v.lineStippleFactor);
    c.raw(v.lineStipplePattern);
}
template <class C>
void walk(C& c, VkPhysicalDevicePipelineCreationCacheControlFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.pipelineCreationCacheControl);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVulkan11Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.storageBuffer16BitAccess);
    c.raw(v.uniformAndStorageBuffer16BitAccess);
    c.raw(v.storagePushConstant16);
    c.raw(v.storageInputOutput16);
    c.raw(v.multiview);
    c.raw(v.multiviewGeometryShader);
    c.raw(v.multiviewTessellationShader);
    c.raw(v.variablePointersStorageBuffer);
    c.raw(v.variablePointers);
    c.raw(v.protectedMemory);
    c.raw(v.samplerYcbcrConversion);
    c.raw(v.shaderDrawParameters);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVulkan11Properties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.deviceUUID);
    c.raw(v.driverUUID);
    c.raw(v.deviceLUID);
    c.raw(v.deviceNodeMask);
    c.raw(v.deviceLUIDValid);
    c.raw(v.subgroupSize);
    c.raw(v.subgroupSupportedStages);
    c.raw(v.subgroupSupportedOperations);
    c.raw(v.subgroupQuadOperationsInAllStages);
    c.raw(v.pointClippingBehavior);
    c.raw(v.maxMultiviewViewCount);
    c.raw(v.maxMultiviewInstanceIndex);
    c.raw(v.protectedNoFault);
    c.raw(v.maxPerSetDescriptors);
    c.raw(v.maxMemoryAllocationSize);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVulkan12Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.samplerMirrorClampToEdge);
    c.raw(v.drawIndirectCount);
    c.raw(v.storageBuffer8BitAccess);
    c.raw(v.uniformAndStorageBuffer8BitAccess);
    c.raw(v.storagePushConstant8);
    c.raw(v.shaderBufferInt64Atomics);
    c.raw(v.shaderSharedInt64Atomics);
    c.raw(v.shaderFloat16);
    c.raw(v.shaderInt8);
    c.raw(v.descriptorIndexing);
    c.raw(v.shaderInputAttachmentArrayDynamicIndexing);
    c.raw(v.shaderUniformTexelBufferArrayDynamicIndexing);
    c.raw(v.shaderStorageTexelBufferArrayDynamicIndexing);
    c.raw(v.shaderUniformBufferArrayNonUniformIndexing);
    c.raw(v.shaderSampledImageArrayNonUniformIndexing);
    c.raw(v.shaderStorageBufferArrayNonUniformIndexing);
    c.raw(v.shaderStorageImageArrayNonUniformIndexing);
    c.raw(v.shaderInputAttachmentArrayNonUniformIndexing);
    c.raw(v.shaderUniformTexelBufferArrayNonUniformIndexing);
    c.raw(v.shaderStorageTexelBufferArrayNonUniformIndexing);
    c.raw(v.descriptorBindingUniformBufferUpdateAfterBind);
    c.raw(v.descriptorBindingSampledImageUpdateAfterBind);
    c.raw(v.descriptorBindingStorageImageUpdateAfterBind);
    c.raw(v.descriptorBindingStorageBufferUpdateAfterBind);
    c.raw(v.descriptorBindingUniformTexelBufferUpdateAfterBind);
    c.raw(v.descriptorBindingStorageTexelBufferUpdateAfterBind);
    c.raw(v.descriptorBindingUpdateUnusedWhilePending);
    c.raw(v.descriptorBindingPartiallyBound);
    c.raw(v.descriptorBindingVariableDescriptorCount);
    c.raw(v.runtimeDescriptorArray);
    c.raw(v.samplerFilterMinmax);
    c.raw(v.scalarBlockLayout);
    c.raw(v.imagelessFramebuffer);
    c.raw(v.uniformBufferStandardLayout);
    c.raw(v.shaderSubgroupExtendedTypes);
    c.raw(v.separateDepthStencilLayouts);
    c.raw(v.hostQueryReset);
    c.raw(v.timelineSemaphore);
    c.raw(v.bufferDeviceAddress);
    c.raw(v.bufferDeviceAddressCaptureReplay);
    c.raw(v.bufferDeviceAddressMultiDevice);
    c.raw(v.vulkanMemoryModel);
    c.raw(v.vulkanMemoryModelDeviceScope);
    c.raw(v.vulkanMemoryModelAvailabilityVisibilityChains);
    c.raw(v.shaderOutputViewportIndex);
    c.raw(v.shaderOutputLayer);
    c.raw(v.subgroupBroadcastDynamicId);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVulkan12Properties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.driverID);
    c.raw(v.driverName);
    c.raw(v.driverInfo);
    c.raw(v.conformanceVersion);
    c.raw(v.denormBehaviorIndependence);
    c.raw(v.roundingModeIndependence);
    c.raw(v.shaderSignedZeroInfNanPreserveFloat16);
    c.raw(v.shaderSignedZeroInfNanPreserveFloat32);
    c.raw(v.shaderSignedZeroInfNanPreserveFloat64);
    c.raw(v.shaderDenormPreserveFloat16);
    c.raw(v.shaderDenormPreserveFloat32);
    c.raw(v.shaderDenormPreserveFloat64);
    c.raw(v.shaderDenormFlushToZeroFloat16);
    c.raw(v.shaderDenormFlushToZeroFloat32);
    c.raw(v.shaderDenormFlushToZeroFloat64);
    c.raw(v.shaderRoundingModeRTEFloat16);
    c.raw(v.shaderRoundingModeRTEFloat32);
    c.raw(v.shaderRoundingModeRTEFloat64);
    c.raw(v.shaderRoundingModeRTZFloat16);
    c.raw(v.shaderRoundingModeRTZFloat32);
    c.raw(v.shaderRoundingModeRTZFloat64);
    c.raw(v.maxUpdateAfterBindDescriptorsInAllPools);
    c.raw(v.shaderUniformBufferArrayNonUniformIndexingNative);
    c.raw(v.shaderSampledImageArrayNonUniformIndexingNative);
    c.raw(v.shaderStorageBufferArrayNonUniformIndexingNative);
    c.raw(v.shaderStorageImageArrayNonUniformIndexingNative);
    c.raw(v.shaderInputAttachmentArrayNonUniformIndexingNative);
    c.raw(v.robustBufferAccessUpdateAfterBind);
    c.raw(v.quadDivergentImplicitLod);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindSamplers);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindUniformBuffers);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindStorageBuffers);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindSampledImages);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindStorageImages);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindInputAttachments);
    c.raw(v.maxPerStageUpdateAfterBindResources);
    c.raw(v.maxDescriptorSetUpdateAfterBindSamplers);
    c.raw(v.maxDescriptorSetUpdateAfterBindUniformBuffers);
    c.raw(v.maxDescriptorSetUpdateAfterBindUniformBuffersDynamic);
    c.raw(v.maxDescriptorSetUpdateAfterBindStorageBuffers);
    c.raw(v.maxDescriptorSetUpdateAfterBindStorageBuffersDynamic);
    c.raw(v.maxDescriptorSetUpdateAfterBindSampledImages);
    c.raw(v.maxDescriptorSetUpdateAfterBindStorageImages);
    c.raw(v.maxDescriptorSetUpdateAfterBindInputAttachments);
    c.raw(v.supportedDepthResolveModes);
    c.raw(v.supportedStencilResolveModes);
    c.raw(v.independentResolveNone);
    c.raw(v.independentResolve);
    c.raw(v.filterMinmaxSingleComponentFormats);
    c.raw(v.filterMinmaxImageComponentMapping);
    c.raw(v.maxTimelineSemaphoreValueDifference);
    c.raw(v.framebufferIntegerColorSampleCounts);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVulkan13Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.robustImageAccess);
    c.raw(v.inlineUniformBlock);
    c.raw(v.descriptorBindingInlineUniformBlockUpdateAfterBind);
    c.raw(v.pipelineCreationCacheControl);
    c.raw(v.privateData);
    c.raw(v.shaderDemoteToHelperInvocation);
    c.raw(v.shaderTerminateInvocation);
    c.raw(v.subgroupSizeControl);
    c.raw(v.computeFullSubgroups);
    c.raw(v.synchronization2);
    c.raw(v.textureCompressionASTC_HDR);
    c.raw(v.shaderZeroInitializeWorkgroupMemory);
    c.raw(v.dynamicRendering);
    c.raw(v.shaderIntegerDotProduct);
    c.raw(v.maintenance4);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVulkan13Properties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.minSubgroupSize);
    c.raw(v.maxSubgroupSize);
    c.raw(v.maxComputeWorkgroupSubgroups);
    c.raw(v.requiredSubgroupSizeStages);
    c.raw(v.maxInlineUniformBlockSize);
    c.raw(v.maxPerStageDescriptorInlineUniformBlocks);
    c.raw(v.maxPerStageDescriptorUpdateAfterBindInlineUniformBlocks);
    c.raw(v.maxDescriptorSetInlineUniformBlocks);
    c.raw(v.maxDescriptorSetUpdateAfterBindInlineUniformBlocks);
    c.raw(v.maxInlineUniformTotalSize);
    c.raw(v.integerDotProduct8BitUnsignedAccelerated);
    c.raw(v.integerDotProduct8BitSignedAccelerated);
    c.raw(v.integerDotProduct8BitMixedSignednessAccelerated);
    c.raw(v.integerDotProduct4x8BitPackedUnsignedAccelerated);
    c.raw(v.integerDotProduct4x8BitPackedSignedAccelerated);
    c.raw(v.integerDotProduct4x8BitPackedMixedSignednessAccelerated);
    c.raw(v.integerDotProduct16BitUnsignedAccelerated);
    c.raw(v.integerDotProduct16BitSignedAccelerated);
    c.raw(v.integerDotProduct16BitMixedSignednessAccelerated);
    c.raw(v.integerDotProduct32BitUnsignedAccelerated);
    c.raw(v.integerDotProduct32BitSignedAccelerated);
    c.raw(v.integerDotProduct32BitMixedSignednessAccelerated);
    c.raw(v.integerDotProduct64BitUnsignedAccelerated);
    c.raw(v.integerDotProduct64BitSignedAccelerated);
    c.raw(v.integerDotProduct64BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating8BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating8BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating8BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating4x8BitPackedUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating4x8BitPackedSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating4x8BitPackedMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating16BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating16BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating16BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating32BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating32BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating32BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating64BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating64BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating64BitMixedSignednessAccelerated);
    c.raw(v.storageTexelBufferOffsetAlignmentBytes);
    c.raw(v.storageTexelBufferOffsetSingleTexelAlignment);
    c.raw(v.uniformTexelBufferOffsetAlignmentBytes);
    c.raw(v.uniformTexelBufferOffsetSingleTexelAlignment);
    c.raw(v.maxBufferSize);
}
template <class C>
void walk(C& c, VkPhysicalDeviceToolProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.name);
    c.raw(v.version);
    c.raw(v.purposes);
    c.raw(v.description);
    c.raw(v.layer);
}
template <class C>
void walk(C& c, VkSamplerCustomBorderColorCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.customBorderColor);
    c.raw(v.format);
}
template <class C>
void walk(C& c, VkPhysicalDeviceCustomBorderColorPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxCustomBorderColorSamplers);
}
template <class C>
void walk(C& c, VkPhysicalDeviceCustomBorderColorFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.customBorderColors);
    c.raw(v.customBorderColorWithoutFormat);
}
template <class C>
void walk(C& c, VkSamplerBorderColorComponentMappingCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.components);
    c.raw(v.srgb);
}
template <class C>
void walk(C& c, VkPhysicalDeviceBorderColorSwizzleFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.borderColorSwizzle);
    c.raw(v.borderColorSwizzleFromImage);
}
template <class C>
void walk(C& c, VkPipelineLibraryCreateInfoKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.libraryCount);
    c.list(v.pLibraries, v.libraryCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExtendedDynamicStateFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.extendedDynamicState);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExtendedDynamicState2FeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.extendedDynamicState2);
    c.raw(v.extendedDynamicState2LogicOp);
    c.raw(v.extendedDynamicState2PatchControlPoints);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExtendedDynamicState3FeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.extendedDynamicState3TessellationDomainOrigin);
    c.raw(v.extendedDynamicState3DepthClampEnable);
    c.raw(v.extendedDynamicState3PolygonMode);
    c.raw(v.extendedDynamicState3RasterizationSamples);
    c.raw(v.extendedDynamicState3SampleMask);
    c.raw(v.extendedDynamicState3AlphaToCoverageEnable);
    c.raw(v.extendedDynamicState3AlphaToOneEnable);
    c.raw(v.extendedDynamicState3LogicOpEnable);
    c.raw(v.extendedDynamicState3ColorBlendEnable);
    c.raw(v.extendedDynamicState3ColorBlendEquation);
    c.raw(v.extendedDynamicState3ColorWriteMask);
    c.raw(v.extendedDynamicState3RasterizationStream);
    c.raw(v.extendedDynamicState3ConservativeRasterizationMode);
    c.raw(v.extendedDynamicState3ExtraPrimitiveOverestimationSize);
    c.raw(v.extendedDynamicState3DepthClipEnable);
    c.raw(v.extendedDynamicState3SampleLocationsEnable);
    c.raw(v.extendedDynamicState3ColorBlendAdvanced);
    c.raw(v.extendedDynamicState3ProvokingVertexMode);
    c.raw(v.extendedDynamicState3LineRasterizationMode);
    c.raw(v.extendedDynamicState3LineStippleEnable);
    c.raw(v.extendedDynamicState3DepthClipNegativeOneToOne);
    c.raw(v.extendedDynamicState3ViewportWScalingEnable);
    c.raw(v.extendedDynamicState3ViewportSwizzle);
    c.raw(v.extendedDynamicState3CoverageToColorEnable);
    c.raw(v.extendedDynamicState3CoverageToColorLocation);
    c.raw(v.extendedDynamicState3CoverageModulationMode);
    c.raw(v.extendedDynamicState3CoverageModulationTableEnable);
    c.raw(v.extendedDynamicState3CoverageModulationTable);
    c.raw(v.extendedDynamicState3CoverageReductionMode);
    c.raw(v.extendedDynamicState3RepresentativeFragmentTestEnable);
    c.raw(v.extendedDynamicState3ShadingRateImageEnable);
}
template <class C>
void walk(C& c, VkPhysicalDeviceExtendedDynamicState3PropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.dynamicPrimitiveTopologyUnrestricted);
}
template <class C>
void walk(C& c, VkPhysicalDeviceZeroInitializeWorkgroupMemoryFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderZeroInitializeWorkgroupMemory);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderSubgroupUniformControlFlowFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderSubgroupUniformControlFlow);
}
template <class C>
void walk(C& c, VkPhysicalDeviceRobustness2FeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.robustBufferAccess2);
    c.raw(v.robustImageAccess2);
    c.raw(v.nullDescriptor);
}
template <class C>
void walk(C& c, VkPhysicalDeviceRobustness2PropertiesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.robustStorageBufferAccessSizeAlignment);
    c.raw(v.robustUniformBufferAccessSizeAlignment);
}
template <class C>
void walk(C& c, VkPhysicalDeviceImageRobustnessFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.robustImageAccess);
}
template <class C>
void walk(C& c, VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.workgroupMemoryExplicitLayout);
    c.raw(v.workgroupMemoryExplicitLayoutScalarBlockLayout);
    c.raw(v.workgroupMemoryExplicitLayout8BitAccess);
    c.raw(v.workgroupMemoryExplicitLayout16BitAccess);
}
template <class C>
void walk(C& c, VkPhysicalDevice4444FormatsFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.formatA4R4G4B4);
    c.raw(v.formatA4B4G4R4);
}
template <class C>
void walk(C& c, VkBufferCopy2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcOffset);
    c.raw(v.dstOffset);
    c.raw(v.size);
}
template <class C>
void walk(C& c, VkImageCopy2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcSubresource);
    c.raw(v.srcOffset);
    c.raw(v.dstSubresource);
    c.raw(v.dstOffset);
    c.raw(v.extent);
}
template <class C>
void walk(C& c, VkImageBlit2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcSubresource);
    c.raw(v.srcOffsets);
    c.raw(v.dstSubresource);
    c.raw(v.dstOffsets);
}
template <class C>
void walk(C& c, VkBufferImageCopy2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.bufferOffset);
    c.raw(v.bufferRowLength);
    c.raw(v.bufferImageHeight);
    c.raw(v.imageSubresource);
    c.raw(v.imageOffset);
    c.raw(v.imageExtent);
}
template <class C>
void walk(C& c, VkImageResolve2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcSubresource);
    c.raw(v.srcOffset);
    c.raw(v.dstSubresource);
    c.raw(v.dstOffset);
    c.raw(v.extent);
}
template <class C>
void walk(C& c, VkCopyBufferInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcBuffer);
    c.raw(v.dstBuffer);
    c.raw(v.regionCount);
    c.list(v.pRegions, v.regionCount);
}
template <class C>
void walk(C& c, VkCopyImageInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcImage);
    c.layout(v.srcImageLayout);
    c.raw(v.dstImage);
    c.layout(v.dstImageLayout);
    c.raw(v.regionCount);
    c.list(v.pRegions, v.regionCount);
}
template <class C>
void walk(C& c, VkBlitImageInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcImage);
    c.layout(v.srcImageLayout);
    c.raw(v.dstImage);
    c.layout(v.dstImageLayout);
    c.raw(v.regionCount);
    c.list(v.pRegions, v.regionCount);
    c.raw(v.filter);
}
template <class C>
void walk(C& c, VkCopyBufferToImageInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcBuffer);
    c.raw(v.dstImage);
    c.layout(v.dstImageLayout);
    c.raw(v.regionCount);
    c.list(v.pRegions, v.regionCount);
}
template <class C>
void walk(C& c, VkCopyImageToBufferInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcImage);
    c.layout(v.srcImageLayout);
    c.raw(v.dstBuffer);
    c.raw(v.regionCount);
    c.list(v.pRegions, v.regionCount);
}
template <class C>
void walk(C& c, VkResolveImageInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcImage);
    c.layout(v.srcImageLayout);
    c.raw(v.dstImage);
    c.layout(v.dstImageLayout);
    c.raw(v.regionCount);
    c.list(v.pRegions, v.regionCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderImageAtomicInt64FeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderImageInt64Atomics);
    c.raw(v.sparseImageInt64Atomics);
}
template <class C>
void walk(C& c, VkFragmentShadingRateAttachmentInfoKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.list(v.pFragmentShadingRateAttachment, 1);
    c.raw(v.shadingRateAttachmentTexelSize);
}
template <class C>
void walk(C& c, VkPipelineFragmentShadingRateStateCreateInfoKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.fragmentSize);
    c.raw(v.combinerOps);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFragmentShadingRateFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.pipelineFragmentShadingRate);
    c.raw(v.primitiveFragmentShadingRate);
    c.raw(v.attachmentFragmentShadingRate);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFragmentShadingRatePropertiesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.minFragmentShadingRateAttachmentTexelSize);
    c.raw(v.maxFragmentShadingRateAttachmentTexelSize);
    c.raw(v.maxFragmentShadingRateAttachmentTexelSizeAspectRatio);
    c.raw(v.primitiveFragmentShadingRateWithMultipleViewports);
    c.raw(v.layeredShadingRateAttachments);
    c.raw(v.fragmentShadingRateNonTrivialCombinerOps);
    c.raw(v.maxFragmentSize);
    c.raw(v.maxFragmentSizeAspectRatio);
    c.raw(v.maxFragmentShadingRateCoverageSamples);
    c.raw(v.maxFragmentShadingRateRasterizationSamples);
    c.raw(v.fragmentShadingRateWithShaderDepthStencilWrites);
    c.raw(v.fragmentShadingRateWithSampleMask);
    c.raw(v.fragmentShadingRateWithShaderSampleMask);
    c.raw(v.fragmentShadingRateWithConservativeRasterization);
    c.raw(v.fragmentShadingRateWithFragmentShaderInterlock);
    c.raw(v.fragmentShadingRateWithCustomSampleLocations);
    c.raw(v.fragmentShadingRateStrictMultiplyCombiner);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFragmentShadingRateKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.sampleCounts);
    c.raw(v.fragmentSize);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderTerminateInvocationFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderTerminateInvocation);
}
template <class C>
void walk(C& c, VkPhysicalDeviceImage2DViewOf3DFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.image2DViewOf3D);
    c.raw(v.sampler2DViewOf3D);
}
template <class C>
void walk(C& c, VkPhysicalDeviceImageSlicedViewOf3DFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.imageSlicedViewOf3D);
}
template <class C>
void walk(C& c, VkPhysicalDeviceAttachmentFeedbackLoopDynamicStateFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.attachmentFeedbackLoopDynamicState);
}
template <class C>
void walk(C& c, VkPhysicalDeviceLegacyVertexAttributesFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.legacyVertexAttributes);
}
template <class C>
void walk(C& c, VkPhysicalDeviceLegacyVertexAttributesPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.nativeUnalignedPerformance);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.mutableDescriptorType);
}
template <class C>
void walk(C& c, VkMutableDescriptorTypeListEXT& v) {
    c.raw(v.descriptorTypeCount);
    c.list(v.pDescriptorTypes, v.descriptorTypeCount);
}
template <class C>
void walk(C& c, VkMutableDescriptorTypeCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.mutableDescriptorTypeListCount);
    c.list(v.pMutableDescriptorTypeLists, v.mutableDescriptorTypeListCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDepthClipControlFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.depthClipControl);
}
template <class C>
void walk(C& c, VkPipelineViewportDepthClipControlCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.negativeOneToOne);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVertexInputDynamicStateFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.vertexInputDynamicState);
}
template <class C>
void walk(C& c, VkVertexInputBindingDescription2EXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.binding);
    c.raw(v.stride);
    c.raw(v.inputRate);
    c.raw(v.divisor);
}
template <class C>
void walk(C& c, VkVertexInputAttributeDescription2EXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.location);
    c.raw(v.binding);
    c.raw(v.format);
    c.raw(v.offset);
}
template <class C>
void walk(C& c, VkPhysicalDeviceColorWriteEnableFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.colorWriteEnable);
}
template <class C>
void walk(C& c, VkPipelineColorWriteCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.attachmentCount);
    c.list(v.pColorWriteEnables, v.attachmentCount);
}
template <class C>
void walk(C& c, VkMemoryBarrier2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcStageMask);
    c.raw(v.srcAccessMask);
    c.raw(v.dstStageMask);
    c.raw(v.dstAccessMask);
}
template <class C>
void walk(C& c, VkImageMemoryBarrier2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcStageMask);
    c.raw(v.srcAccessMask);
    c.raw(v.dstStageMask);
    c.raw(v.dstAccessMask);
    c.layout(v.oldLayout);
    c.layout(v.newLayout);
    c.raw(v.srcQueueFamilyIndex);
    c.raw(v.dstQueueFamilyIndex);
    c.raw(v.image);
    c.raw(v.subresourceRange);
}
template <class C>
void walk(C& c, VkBufferMemoryBarrier2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.srcStageMask);
    c.raw(v.srcAccessMask);
    c.raw(v.dstStageMask);
    c.raw(v.dstAccessMask);
    c.raw(v.srcQueueFamilyIndex);
    c.raw(v.dstQueueFamilyIndex);
    c.raw(v.buffer);
    c.raw(v.offset);
    c.raw(v.size);
}
template <class C>
void walk(C& c, VkDependencyInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.dependencyFlags);
    c.raw(v.memoryBarrierCount);
    c.list(v.pMemoryBarriers, v.memoryBarrierCount);
    c.raw(v.bufferMemoryBarrierCount);
    c.list(v.pBufferMemoryBarriers, v.bufferMemoryBarrierCount);
    c.raw(v.imageMemoryBarrierCount);
    c.list(v.pImageMemoryBarriers, v.imageMemoryBarrierCount);
}
template <class C>
void walk(C& c, VkSemaphoreSubmitInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.semaphore);
    c.raw(v.value);
    c.raw(v.stageMask);
    c.raw(v.deviceIndex);
}
template <class C>
void walk(C& c, VkCommandBufferSubmitInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.handle(v.commandBuffer);
    c.raw(v.deviceMask);
}
template <class C>
void walk(C& c, VkSubmitInfo2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.waitSemaphoreInfoCount);
    c.list(v.pWaitSemaphoreInfos, v.waitSemaphoreInfoCount);
    c.raw(v.commandBufferInfoCount);
    c.list(v.pCommandBufferInfos, v.commandBufferInfoCount);
    c.raw(v.signalSemaphoreInfoCount);
    c.list(v.pSignalSemaphoreInfos, v.signalSemaphoreInfoCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSynchronization2Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.synchronization2);
}
template <class C>
void walk(C& c, VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.primitivesGeneratedQuery);
    c.raw(v.primitivesGeneratedQueryWithRasterizerDiscard);
    c.raw(v.primitivesGeneratedQueryWithNonZeroStreams);
}
template <class C>
void walk(C& c, VkPhysicalDeviceMultisampledRenderToSingleSampledFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.multisampledRenderToSingleSampled);
}
template <class C>
void walk(C& c, VkSubpassResolvePerformanceQueryEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.optimal);
}
template <class C>
void walk(C& c, VkMultisampledRenderToSingleSampledInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.multisampledRenderToSingleSampledEnable);
    c.raw(v.rasterizationSamples);
}
template <class C>
void walk(C& c, VkPhysicalDevicePipelineProtectedAccessFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.pipelineProtectedAccess);
}
template <class C>
void walk(C& c, VkPhysicalDeviceYcbcr2Plane444FormatsFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.ycbcr2plane444Formats);
}
template <class C>
void walk(C& c, VkPhysicalDeviceProvokingVertexFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.provokingVertexLast);
    c.raw(v.transformFeedbackPreservesProvokingVertex);
}
template <class C>
void walk(C& c, VkPhysicalDeviceProvokingVertexPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.provokingVertexModePerPipeline);
    c.raw(v.transformFeedbackPreservesTriangleFanProvokingVertex);
}
template <class C>
void walk(C& c, VkPipelineRasterizationProvokingVertexStateCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.provokingVertexMode);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderIntegerDotProductFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderIntegerDotProduct);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderIntegerDotProductProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.integerDotProduct8BitUnsignedAccelerated);
    c.raw(v.integerDotProduct8BitSignedAccelerated);
    c.raw(v.integerDotProduct8BitMixedSignednessAccelerated);
    c.raw(v.integerDotProduct4x8BitPackedUnsignedAccelerated);
    c.raw(v.integerDotProduct4x8BitPackedSignedAccelerated);
    c.raw(v.integerDotProduct4x8BitPackedMixedSignednessAccelerated);
    c.raw(v.integerDotProduct16BitUnsignedAccelerated);
    c.raw(v.integerDotProduct16BitSignedAccelerated);
    c.raw(v.integerDotProduct16BitMixedSignednessAccelerated);
    c.raw(v.integerDotProduct32BitUnsignedAccelerated);
    c.raw(v.integerDotProduct32BitSignedAccelerated);
    c.raw(v.integerDotProduct32BitMixedSignednessAccelerated);
    c.raw(v.integerDotProduct64BitUnsignedAccelerated);
    c.raw(v.integerDotProduct64BitSignedAccelerated);
    c.raw(v.integerDotProduct64BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating8BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating8BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating8BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating4x8BitPackedUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating4x8BitPackedSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating4x8BitPackedMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating16BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating16BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating16BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating32BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating32BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating32BitMixedSignednessAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating64BitUnsignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating64BitSignedAccelerated);
    c.raw(v.integerDotProductAccumulatingSaturating64BitMixedSignednessAccelerated);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.fragmentShaderBarycentric);
}
template <class C>
void walk(C& c, VkPhysicalDeviceFragmentShaderBarycentricPropertiesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.triStripVertexOrderIndependentOfProvokingVertex);
}
template <class C>
void walk(C& c, VkFormatProperties3& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.linearTilingFeatures);
    c.raw(v.optimalTilingFeatures);
    c.raw(v.bufferFeatures);
}
template <class C>
void walk(C& c, VkPipelineRenderingCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.viewMask);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachmentFormats, v.colorAttachmentCount);
    c.raw(v.depthAttachmentFormat);
    c.raw(v.stencilAttachmentFormat);
}
template <class C>
void walk(C& c, VkRenderingInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.renderArea);
    c.raw(v.layerCount);
    c.raw(v.viewMask);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachments, v.colorAttachmentCount);
    c.list(v.pDepthAttachment, 1);
    c.list(v.pStencilAttachment, 1);
}
template <class C>
void walk(C& c, VkRenderingAttachmentInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.imageView);
    c.layout(v.imageLayout);
    c.raw(v.resolveMode);
    c.raw(v.resolveImageView);
    c.layout(v.resolveImageLayout);
    c.raw(v.loadOp);
    c.raw(v.storeOp);
    c.raw(v.clearValue);
}
template <class C>
void walk(C& c, VkRenderingFragmentShadingRateAttachmentInfoKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.imageView);
    c.layout(v.imageLayout);
    c.raw(v.shadingRateAttachmentTexelSize);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDynamicRenderingFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.dynamicRendering);
}
template <class C>
void walk(C& c, VkCommandBufferInheritanceRenderingInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
    c.raw(v.viewMask);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachmentFormats, v.colorAttachmentCount);
    c.raw(v.depthAttachmentFormat);
    c.raw(v.stencilAttachmentFormat);
    c.raw(v.rasterizationSamples);
}
template <class C>
void walk(C& c, VkPhysicalDeviceImageViewMinLodFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.minLod);
}
template <class C>
void walk(C& c, VkImageViewMinLodCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.minLod);
}
template <class C>
void walk(C& c, VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.graphicsPipelineLibrary);
}
template <class C>
void walk(C& c, VkPhysicalDeviceGraphicsPipelineLibraryPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.graphicsPipelineLibraryFastLinking);
    c.raw(v.graphicsPipelineLibraryIndependentInterpolationDecoration);
}
template <class C>
void walk(C& c, VkGraphicsPipelineLibraryCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.flags);
}
template <class C>
void walk(C& c, VkPhysicalDeviceNestedCommandBufferFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.nestedCommandBuffer);
    c.raw(v.nestedCommandBufferRendering);
    c.raw(v.nestedCommandBufferSimultaneousUse);
}
template <class C>
void walk(C& c, VkPhysicalDeviceNestedCommandBufferPropertiesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.maxCommandBufferNestingLevel);
}
template <class C>
void walk(C& c, VkImageSubresource2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.imageSubresource);
}
template <class C>
void walk(C& c, VkSubresourceLayout2& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.subresourceLayout);
}
template <class C>
void walk(C& c, VkRenderPassCreationControlEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.disallowMerging);
}
template <class C>
void walk(C& c, VkRenderPassCreationFeedbackCreateInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.list(v.pRenderPassFeedback, 1);
}
template <class C>
void walk(C& c, VkPhysicalDeviceSubpassMergeFeedbackFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.subpassMergeFeedback);
}
template <class C>
void walk(C& c, VkPhysicalDeviceNonSeamlessCubeMapFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.nonSeamlessCubeMap);
}
template <class C>
void walk(C& c, VkPhysicalDevicePipelineRobustnessFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.pipelineRobustness);
}
template <class C>
void walk(C& c, VkPipelineRobustnessCreateInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.storageBuffers);
    c.raw(v.uniformBuffers);
    c.raw(v.vertexInputs);
    c.raw(v.images);
}
template <class C>
void walk(C& c, VkPhysicalDevicePipelineRobustnessProperties& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.defaultRobustnessStorageBuffers);
    c.raw(v.defaultRobustnessUniformBuffers);
    c.raw(v.defaultRobustnessVertexInputs);
    c.raw(v.defaultRobustnessImages);
}
template <class C>
void walk(C& c, VkPhysicalDeviceAttachmentFeedbackLoopLayoutFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.attachmentFeedbackLoopLayout);
}
template <class C>
void walk(C& c, VkPhysicalDevicePipelineLibraryGroupHandlesFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.pipelineLibraryGroupHandles);
}
template <class C>
void walk(C& c, VkDepthBiasInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.depthBiasConstantFactor);
    c.raw(v.depthBiasClamp);
    c.raw(v.depthBiasSlopeFactor);
}
template <class C>
void walk(C& c, VkDepthBiasRepresentationInfoEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.depthBiasRepresentation);
    c.raw(v.depthBiasExact);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.dynamicRenderingUnusedAttachments);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDepthBiasControlFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.depthBiasControl);
    c.raw(v.leastRepresentableValueForceUnormRepresentation);
    c.raw(v.floatRepresentation);
    c.raw(v.depthBiasExact);
}
template <class C>
void walk(C& c, VkDeviceImageSubresourceInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.list(v.pCreateInfo, 1);
    c.list(v.pSubresource, 1);
}
template <class C>
void walk(C& c, VkBindMemoryStatus& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.list(v.pResult, 1);
}
template <class C>
void walk(C& c, VkBindDescriptorSetsInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.stageFlags);
    c.raw(v.layout);
    c.raw(v.firstSet);
    c.raw(v.descriptorSetCount);
    c.list(v.pDescriptorSets, v.descriptorSetCount);
    c.raw(v.dynamicOffsetCount);
    c.list(v.pDynamicOffsets, v.dynamicOffsetCount);
}
template <class C>
void walk(C& c, VkPushConstantsInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.layout);
    c.raw(v.stageFlags);
    c.raw(v.offset);
    c.raw(v.size);
    c.bytes(v.pValues, v.size);
}
template <class C>
void walk(C& c, VkPushDescriptorSetInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.stageFlags);
    c.raw(v.layout);
    c.raw(v.set);
    c.raw(v.descriptorWriteCount);
    c.list(v.pDescriptorWrites, v.descriptorWriteCount);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderMaximalReconvergenceFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderMaximalReconvergence);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderSubgroupRotateFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderSubgroupRotate);
    c.raw(v.shaderSubgroupRotateClustered);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderExpectAssumeFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderExpectAssume);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderFloatControls2Features& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderFloatControls2);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDynamicRenderingLocalReadFeatures& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.dynamicRenderingLocalRead);
}
template <class C>
void walk(C& c, VkRenderingAttachmentLocationInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachmentLocations, v.colorAttachmentCount);
}
template <class C>
void walk(C& c, VkRenderingInputAttachmentIndexInfo& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.colorAttachmentCount);
    c.list(v.pColorAttachmentInputIndices, v.colorAttachmentCount);
    c.list(v.pDepthInputAttachmentIndex, 1);
    c.list(v.pStencilInputAttachmentIndex, 1);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderQuadControlFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderQuadControl);
}
template <class C>
void walk(C& c, VkPhysicalDeviceShaderReplicatedCompositesFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.shaderReplicatedComposites);
}
template <class C>
void walk(C& c, VkPhysicalDeviceVertexAttributeRobustnessFeaturesEXT& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.vertexAttributeRobustness);
}
template <class C>
void walk(C& c, VkPhysicalDeviceDepthClampZeroOneFeaturesKHR& v) {
    c.raw(v.sType);
    c.chain(v.pNext);
    c.raw(v.depthClampZeroOne);
}

// A structure in a chain of others, by its type. False: it is one that is not carried.
template <class C>
bool walk_any(C& c, VkStructureType type, void* p) {
    switch (static_cast<int64_t>(type)) {
    case VK_STRUCTURE_TYPE_BUFFER_USAGE_FLAGS_2_CREATE_INFO: walk(c, *static_cast<VkBufferUsageFlags2CreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO: walk(c, *static_cast<VkShaderModuleCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO: walk(c, *static_cast<VkPipelineCreateFlags2CreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO: walk(c, *static_cast<VkPipelineLayoutCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_PRIVATE_DATA_CREATE_INFO: walk(c, *static_cast<VkDevicePrivateDataCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIVATE_DATA_FEATURES: walk(c, *static_cast<VkPhysicalDevicePrivateDataFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceMultiDrawPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2: walk(c, *static_cast<VkPhysicalDeviceFeatures2*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES: walk(c, *static_cast<VkPhysicalDevicePushDescriptorProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceDriverProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VARIABLE_POINTERS_FEATURES: walk(c, *static_cast<VkPhysicalDeviceVariablePointersFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO: walk(c, *static_cast<VkPhysicalDeviceExternalImageFormatInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES: walk(c, *static_cast<VkExternalImageFormatProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceIDProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO: walk(c, *static_cast<VkExternalMemoryImageCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO: walk(c, *static_cast<VkExternalMemoryBufferCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO: walk(c, *static_cast<VkExportMemoryAllocateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR: walk(c, *static_cast<VkImportMemoryFdInfoKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO: walk(c, *static_cast<VkExportSemaphoreCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_EXPORT_FENCE_CREATE_INFO: walk(c, *static_cast<VkExportFenceCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES: walk(c, *static_cast<VkPhysicalDeviceMultiviewFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceMultiviewProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO: walk(c, *static_cast<VkRenderPassMultiviewCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO: walk(c, *static_cast<VkMemoryAllocateFlagsInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_DEVICE_GROUP_INFO: walk(c, *static_cast<VkBindBufferMemoryDeviceGroupInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_DEVICE_GROUP_INFO: walk(c, *static_cast<VkBindImageMemoryDeviceGroupInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_RENDER_PASS_BEGIN_INFO: walk(c, *static_cast<VkDeviceGroupRenderPassBeginInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_COMMAND_BUFFER_BEGIN_INFO: walk(c, *static_cast<VkDeviceGroupCommandBufferBeginInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_SUBMIT_INFO: walk(c, *static_cast<VkDeviceGroupSubmitInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_BIND_SPARSE_INFO: walk(c, *static_cast<VkDeviceGroupBindSparseInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_PRESENT_INFO_KHR: walk(c, *static_cast<VkDeviceGroupPresentInfoKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_DEVICE_CREATE_INFO: walk(c, *static_cast<VkDeviceGroupDeviceCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_SWAPCHAIN_CREATE_INFO_KHR: walk(c, *static_cast<VkDeviceGroupSwapchainCreateInfoKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDER_PASS_INPUT_ATTACHMENT_ASPECT_CREATE_INFO: walk(c, *static_cast<VkRenderPassInputAttachmentAspectCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES: walk(c, *static_cast<VkPhysicalDevice16BitStorageFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceSubgroupProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_POINT_CLIPPING_PROPERTIES: walk(c, *static_cast<VkPhysicalDevicePointClippingProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS: walk(c, *static_cast<VkMemoryDedicatedRequirements*>(p)); return true;
    case VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO: walk(c, *static_cast<VkMemoryDedicatedAllocateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO: walk(c, *static_cast<VkImageViewUsageCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_IMAGE_VIEW_SLICED_CREATE_INFO_EXT: walk(c, *static_cast<VkImageViewSlicedCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_DOMAIN_ORIGIN_STATE_CREATE_INFO: walk(c, *static_cast<VkPipelineTessellationDomainOriginStateCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO: walk(c, *static_cast<VkSamplerYcbcrConversionInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_BIND_IMAGE_PLANE_MEMORY_INFO: walk(c, *static_cast<VkBindImagePlaneMemoryInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_IMAGE_PLANE_MEMORY_REQUIREMENTS_INFO: walk(c, *static_cast<VkImagePlaneMemoryRequirementsInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES: walk(c, *static_cast<VkPhysicalDeviceSamplerYcbcrConversionFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_IMAGE_FORMAT_PROPERTIES: walk(c, *static_cast<VkSamplerYcbcrConversionImageFormatProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PROTECTED_SUBMIT_INFO: walk(c, *static_cast<VkProtectedSubmitInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_FEATURES: walk(c, *static_cast<VkPhysicalDeviceProtectedMemoryFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceProtectedMemoryProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_FILTER_MINMAX_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceSamplerFilterMinmaxProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_SAMPLE_LOCATIONS_INFO_EXT: walk(c, *static_cast<VkSampleLocationsInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDER_PASS_SAMPLE_LOCATIONS_BEGIN_INFO_EXT: walk(c, *static_cast<VkRenderPassSampleLocationsBeginInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_SAMPLE_LOCATIONS_STATE_CREATE_INFO_EXT: walk(c, *static_cast<VkPipelineSampleLocationsStateCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLE_LOCATIONS_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceSampleLocationsPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO: walk(c, *static_cast<VkSamplerReductionModeCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceMultiDrawFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INLINE_UNIFORM_BLOCK_FEATURES: walk(c, *static_cast<VkPhysicalDeviceInlineUniformBlockFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INLINE_UNIFORM_BLOCK_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceInlineUniformBlockProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_INLINE_UNIFORM_BLOCK: walk(c, *static_cast<VkWriteDescriptorSetInlineUniformBlock*>(p)); return true;
    case VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_INLINE_UNIFORM_BLOCK_CREATE_INFO: walk(c, *static_cast<VkDescriptorPoolInlineUniformBlockCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO: walk(c, *static_cast<VkImageFormatListCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceMaintenance3Properties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_FEATURES: walk(c, *static_cast<VkPhysicalDeviceMaintenance4Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceMaintenance4Properties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES: walk(c, *static_cast<VkPhysicalDeviceMaintenance5Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceMaintenance5Properties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_6_FEATURES: walk(c, *static_cast<VkPhysicalDeviceMaintenance6Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_6_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceMaintenance6Properties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderDrawParametersFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderFloat16Int8Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceFloatControlsProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES: walk(c, *static_cast<VkPhysicalDeviceHostQueryResetFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO: walk(c, *static_cast<VkDeviceQueueGlobalPriorityCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GLOBAL_PRIORITY_QUERY_FEATURES: walk(c, *static_cast<VkPhysicalDeviceGlobalPriorityQueryFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_QUEUE_FAMILY_GLOBAL_PRIORITY_PROPERTIES: walk(c, *static_cast<VkQueueFamilyGlobalPriorityProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT: walk(c, *static_cast<VkDebugUtilsObjectNameInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceExternalMemoryHostPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONSERVATIVE_RASTERIZATION_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceConservativeRasterizationPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_CONSERVATIVE_STATE_CREATE_INFO_EXT: walk(c, *static_cast<VkPipelineRasterizationConservativeStateCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES: walk(c, *static_cast<VkPhysicalDeviceDescriptorIndexingFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceDescriptorIndexingProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO: walk(c, *static_cast<VkDescriptorSetLayoutBindingFlagsCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO: walk(c, *static_cast<VkDescriptorSetVariableDescriptorCountAllocateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_LAYOUT_SUPPORT: walk(c, *static_cast<VkDescriptorSetVariableDescriptorCountLayoutSupport*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES: walk(c, *static_cast<VkPhysicalDeviceTimelineSemaphoreFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceTimelineSemaphoreProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO: walk(c, *static_cast<VkSemaphoreTypeCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO: walk(c, *static_cast<VkTimelineSemaphoreSubmitInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO: walk(c, *static_cast<VkPipelineVertexInputDivisorStateCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceVertexAttributeDivisorProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_CONDITIONAL_RENDERING_INFO_EXT: walk(c, *static_cast<VkCommandBufferInheritanceConditionalRenderingInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES: walk(c, *static_cast<VkPhysicalDevice8BitStorageFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONDITIONAL_RENDERING_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceConditionalRenderingFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES: walk(c, *static_cast<VkPhysicalDeviceVulkanMemoryModelFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderAtomicInt64Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceShaderAtomicFloatFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_2_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES: walk(c, *static_cast<VkPhysicalDeviceVertexAttributeDivisorFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceDepthStencilResolveProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE: walk(c, *static_cast<VkSubpassDescriptionDepthStencilResolve*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceTransformFeedbackFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceTransformFeedbackPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_STREAM_CREATE_INFO_EXT: walk(c, *static_cast<VkPipelineRasterizationStateStreamCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_PROPERTIES_KHR: walk(c, *static_cast<VkPhysicalDeviceComputeShaderDerivativesPropertiesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_IMAGE_STENCIL_USAGE_CREATE_INFO: walk(c, *static_cast<VkImageStencilUsageCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES: walk(c, *static_cast<VkPhysicalDeviceScalarBlockLayoutFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFORM_BUFFER_STANDARD_LAYOUT_FEATURES: walk(c, *static_cast<VkPhysicalDeviceUniformBufferStandardLayoutFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceDepthClipEnableFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT: walk(c, *static_cast<VkPipelineRasterizationDepthClipStateCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceMemoryBudgetPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceMemoryPriorityFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT: walk(c, *static_cast<VkMemoryPriorityAllocateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES: walk(c, *static_cast<VkPhysicalDeviceBufferDeviceAddressFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO: walk(c, *static_cast<VkBufferOpaqueCaptureAddressCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGELESS_FRAMEBUFFER_FEATURES: walk(c, *static_cast<VkPhysicalDeviceImagelessFramebufferFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_FRAMEBUFFER_ATTACHMENTS_CREATE_INFO: walk(c, *static_cast<VkFramebufferAttachmentsCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDER_PASS_ATTACHMENT_BEGIN_INFO: walk(c, *static_cast<VkRenderPassAttachmentBeginInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXTURE_COMPRESSION_ASTC_HDR_FEATURES: walk(c, *static_cast<VkPhysicalDeviceTextureCompressionASTCHDRFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_YCBCR_IMAGE_ARRAYS_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceYcbcrImageArraysFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CLOCK_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceShaderClockFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INDEX_TYPE_UINT8_FEATURES: walk(c, *static_cast<VkPhysicalDeviceIndexTypeUint8Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SEPARATE_DEPTH_STENCIL_LAYOUTS_FEATURES: walk(c, *static_cast<VkPhysicalDeviceSeparateDepthStencilLayoutsFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_STENCIL_LAYOUT: walk(c, *static_cast<VkAttachmentReferenceStencilLayout*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_STENCIL_LAYOUT: walk(c, *static_cast<VkAttachmentDescriptionStencilLayout*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DEMOTE_TO_HELPER_INVOCATION_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXEL_BUFFER_ALIGNMENT_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceTexelBufferAlignmentFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXEL_BUFFER_ALIGNMENT_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceTexelBufferAlignmentProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES: walk(c, *static_cast<VkPhysicalDeviceSubgroupSizeControlFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceSubgroupSizeControlProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO: walk(c, *static_cast<VkPipelineShaderStageRequiredSubgroupSizeCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO: walk(c, *static_cast<VkMemoryOpaqueCaptureAddressAllocateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES: walk(c, *static_cast<VkPhysicalDeviceLineRasterizationFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceLineRasterizationProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO: walk(c, *static_cast<VkPipelineRasterizationLineStateCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_CREATION_CACHE_CONTROL_FEATURES: walk(c, *static_cast<VkPhysicalDevicePipelineCreationCacheControlFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES: walk(c, *static_cast<VkPhysicalDeviceVulkan11Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceVulkan11Properties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES: walk(c, *static_cast<VkPhysicalDeviceVulkan12Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceVulkan12Properties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES: walk(c, *static_cast<VkPhysicalDeviceVulkan13Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceVulkan13Properties*>(p)); return true;
    case VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT: walk(c, *static_cast<VkSamplerCustomBorderColorCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceCustomBorderColorPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceCustomBorderColorFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_SAMPLER_BORDER_COLOR_COMPONENT_MAPPING_CREATE_INFO_EXT: walk(c, *static_cast<VkSamplerBorderColorComponentMappingCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BORDER_COLOR_SWIZZLE_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceBorderColorSwizzleFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR: walk(c, *static_cast<VkPipelineLibraryCreateInfoKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceExtendedDynamicStateFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceExtendedDynamicState2FeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceExtendedDynamicState3FeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceExtendedDynamicState3PropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ZERO_INITIALIZE_WORKGROUP_MEMORY_FEATURES: walk(c, *static_cast<VkPhysicalDeviceZeroInitializeWorkgroupMemoryFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_UNIFORM_CONTROL_FLOW_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceShaderSubgroupUniformControlFlowFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceRobustness2FeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_PROPERTIES_KHR: walk(c, *static_cast<VkPhysicalDeviceRobustness2PropertiesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_ROBUSTNESS_FEATURES: walk(c, *static_cast<VkPhysicalDeviceImageRobustnessFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_WORKGROUP_MEMORY_EXPLICIT_LAYOUT_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_4444_FORMATS_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDevice4444FormatsFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_IMAGE_ATOMIC_INT64_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceShaderImageAtomicInt64FeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR: walk(c, *static_cast<VkFragmentShadingRateAttachmentInfoKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_FRAGMENT_SHADING_RATE_STATE_CREATE_INFO_KHR: walk(c, *static_cast<VkPipelineFragmentShadingRateStateCreateInfoKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceFragmentShadingRateFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR: walk(c, *static_cast<VkPhysicalDeviceFragmentShadingRatePropertiesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_TERMINATE_INVOCATION_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderTerminateInvocationFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_2D_VIEW_OF_3D_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceImage2DViewOf3DFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_SLICED_VIEW_OF_3D_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceImageSlicedViewOf3DFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceAttachmentFeedbackLoopDynamicStateFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LEGACY_VERTEX_ATTRIBUTES_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceLegacyVertexAttributesFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LEGACY_VERTEX_ATTRIBUTES_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceLegacyVertexAttributesPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT: walk(c, *static_cast<VkMutableDescriptorTypeCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_CONTROL_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceDepthClipControlFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT: walk(c, *static_cast<VkPipelineViewportDepthClipControlCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_INPUT_DYNAMIC_STATE_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceVertexInputDynamicStateFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COLOR_WRITE_ENABLE_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceColorWriteEnableFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_COLOR_WRITE_CREATE_INFO_EXT: walk(c, *static_cast<VkPipelineColorWriteCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_MEMORY_BARRIER_2: walk(c, *static_cast<VkMemoryBarrier2*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES: walk(c, *static_cast<VkPhysicalDeviceSynchronization2Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTISAMPLED_RENDER_TO_SINGLE_SAMPLED_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceMultisampledRenderToSingleSampledFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_SUBPASS_RESOLVE_PERFORMANCE_QUERY_EXT: walk(c, *static_cast<VkSubpassResolvePerformanceQueryEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_MULTISAMPLED_RENDER_TO_SINGLE_SAMPLED_INFO_EXT: walk(c, *static_cast<VkMultisampledRenderToSingleSampledInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_PROTECTED_ACCESS_FEATURES: walk(c, *static_cast<VkPhysicalDevicePipelineProtectedAccessFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_YCBCR_2_PLANE_444_FORMATS_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceYcbcr2Plane444FormatsFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceProvokingVertexFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceProvokingVertexPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_PROVOKING_VERTEX_STATE_CREATE_INFO_EXT: walk(c, *static_cast<VkPipelineRasterizationProvokingVertexStateCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderIntegerDotProductFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_PROPERTIES: walk(c, *static_cast<VkPhysicalDeviceShaderIntegerDotProductProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_BARYCENTRIC_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_BARYCENTRIC_PROPERTIES_KHR: walk(c, *static_cast<VkPhysicalDeviceFragmentShaderBarycentricPropertiesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3: walk(c, *static_cast<VkFormatProperties3*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO: walk(c, *static_cast<VkPipelineRenderingCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR: walk(c, *static_cast<VkRenderingFragmentShadingRateAttachmentInfoKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES: walk(c, *static_cast<VkPhysicalDeviceDynamicRenderingFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO: walk(c, *static_cast<VkCommandBufferInheritanceRenderingInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_VIEW_MIN_LOD_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceImageViewMinLodFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_IMAGE_VIEW_MIN_LOD_CREATE_INFO_EXT: walk(c, *static_cast<VkImageViewMinLodCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceGraphicsPipelineLibraryPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT: walk(c, *static_cast<VkGraphicsPipelineLibraryCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NESTED_COMMAND_BUFFER_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceNestedCommandBufferFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NESTED_COMMAND_BUFFER_PROPERTIES_EXT: walk(c, *static_cast<VkPhysicalDeviceNestedCommandBufferPropertiesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDER_PASS_CREATION_CONTROL_EXT: walk(c, *static_cast<VkRenderPassCreationControlEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDER_PASS_CREATION_FEEDBACK_CREATE_INFO_EXT: walk(c, *static_cast<VkRenderPassCreationFeedbackCreateInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBPASS_MERGE_FEEDBACK_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceSubpassMergeFeedbackFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NON_SEAMLESS_CUBE_MAP_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceNonSeamlessCubeMapFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_ROBUSTNESS_FEATURES: walk(c, *static_cast<VkPhysicalDevicePipelineRobustnessFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PIPELINE_ROBUSTNESS_CREATE_INFO: walk(c, *static_cast<VkPipelineRobustnessCreateInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_ROBUSTNESS_PROPERTIES: walk(c, *static_cast<VkPhysicalDevicePipelineRobustnessProperties*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceAttachmentFeedbackLoopLayoutFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_LIBRARY_GROUP_HANDLES_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDevicePipelineLibraryGroupHandlesFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_DEPTH_BIAS_REPRESENTATION_INFO_EXT: walk(c, *static_cast<VkDepthBiasRepresentationInfoEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_BIAS_CONTROL_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceDepthBiasControlFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_BIND_MEMORY_STATUS: walk(c, *static_cast<VkBindMemoryStatus*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_MAXIMAL_RECONVERGENCE_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceShaderMaximalReconvergenceFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_ROTATE_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderSubgroupRotateFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_EXPECT_ASSUME_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderExpectAssumeFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT_CONTROLS_2_FEATURES: walk(c, *static_cast<VkPhysicalDeviceShaderFloatControls2Features*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES: walk(c, *static_cast<VkPhysicalDeviceDynamicRenderingLocalReadFeatures*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_LOCATION_INFO: walk(c, *static_cast<VkRenderingAttachmentLocationInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_RENDERING_INPUT_ATTACHMENT_INDEX_INFO: walk(c, *static_cast<VkRenderingInputAttachmentIndexInfo*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_QUAD_CONTROL_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceShaderQuadControlFeaturesKHR*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_REPLICATED_COMPOSITES_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceShaderReplicatedCompositesFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_ROBUSTNESS_FEATURES_EXT: walk(c, *static_cast<VkPhysicalDeviceVertexAttributeRobustnessFeaturesEXT*>(p)); return true;
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLAMP_ZERO_ONE_FEATURES_KHR: walk(c, *static_cast<VkPhysicalDeviceDepthClampZeroOneFeaturesKHR*>(p)); return true;
    default: return false;
    }
}

inline size_t size_of(VkStructureType type) {
    switch (static_cast<int64_t>(type)) {
    case VK_STRUCTURE_TYPE_BUFFER_USAGE_FLAGS_2_CREATE_INFO: return sizeof(VkBufferUsageFlags2CreateInfo);
    case VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO: return sizeof(VkShaderModuleCreateInfo);
    case VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO: return sizeof(VkPipelineCreateFlags2CreateInfo);
    case VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO: return sizeof(VkPipelineLayoutCreateInfo);
    case VK_STRUCTURE_TYPE_DEVICE_PRIVATE_DATA_CREATE_INFO: return sizeof(VkDevicePrivateDataCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIVATE_DATA_FEATURES: return sizeof(VkPhysicalDevicePrivateDataFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceMultiDrawPropertiesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2: return sizeof(VkPhysicalDeviceFeatures2);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PUSH_DESCRIPTOR_PROPERTIES: return sizeof(VkPhysicalDevicePushDescriptorProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES: return sizeof(VkPhysicalDeviceDriverProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VARIABLE_POINTERS_FEATURES: return sizeof(VkPhysicalDeviceVariablePointersFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO: return sizeof(VkPhysicalDeviceExternalImageFormatInfo);
    case VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES: return sizeof(VkExternalImageFormatProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES: return sizeof(VkPhysicalDeviceIDProperties);
    case VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO: return sizeof(VkExternalMemoryImageCreateInfo);
    case VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO: return sizeof(VkExternalMemoryBufferCreateInfo);
    case VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO: return sizeof(VkExportMemoryAllocateInfo);
    case VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR: return sizeof(VkImportMemoryFdInfoKHR);
    case VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO: return sizeof(VkExportSemaphoreCreateInfo);
    case VK_STRUCTURE_TYPE_EXPORT_FENCE_CREATE_INFO: return sizeof(VkExportFenceCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES: return sizeof(VkPhysicalDeviceMultiviewFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_PROPERTIES: return sizeof(VkPhysicalDeviceMultiviewProperties);
    case VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO: return sizeof(VkRenderPassMultiviewCreateInfo);
    case VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO: return sizeof(VkMemoryAllocateFlagsInfo);
    case VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_DEVICE_GROUP_INFO: return sizeof(VkBindBufferMemoryDeviceGroupInfo);
    case VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_DEVICE_GROUP_INFO: return sizeof(VkBindImageMemoryDeviceGroupInfo);
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_RENDER_PASS_BEGIN_INFO: return sizeof(VkDeviceGroupRenderPassBeginInfo);
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_COMMAND_BUFFER_BEGIN_INFO: return sizeof(VkDeviceGroupCommandBufferBeginInfo);
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_SUBMIT_INFO: return sizeof(VkDeviceGroupSubmitInfo);
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_BIND_SPARSE_INFO: return sizeof(VkDeviceGroupBindSparseInfo);
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_PRESENT_INFO_KHR: return sizeof(VkDeviceGroupPresentInfoKHR);
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_DEVICE_CREATE_INFO: return sizeof(VkDeviceGroupDeviceCreateInfo);
    case VK_STRUCTURE_TYPE_DEVICE_GROUP_SWAPCHAIN_CREATE_INFO_KHR: return sizeof(VkDeviceGroupSwapchainCreateInfoKHR);
    case VK_STRUCTURE_TYPE_RENDER_PASS_INPUT_ATTACHMENT_ASPECT_CREATE_INFO: return sizeof(VkRenderPassInputAttachmentAspectCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES: return sizeof(VkPhysicalDevice16BitStorageFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_PROPERTIES: return sizeof(VkPhysicalDeviceSubgroupProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_EXTENDED_TYPES_FEATURES: return sizeof(VkPhysicalDeviceShaderSubgroupExtendedTypesFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_POINT_CLIPPING_PROPERTIES: return sizeof(VkPhysicalDevicePointClippingProperties);
    case VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS: return sizeof(VkMemoryDedicatedRequirements);
    case VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO: return sizeof(VkMemoryDedicatedAllocateInfo);
    case VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO: return sizeof(VkImageViewUsageCreateInfo);
    case VK_STRUCTURE_TYPE_IMAGE_VIEW_SLICED_CREATE_INFO_EXT: return sizeof(VkImageViewSlicedCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_DOMAIN_ORIGIN_STATE_CREATE_INFO: return sizeof(VkPipelineTessellationDomainOriginStateCreateInfo);
    case VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO: return sizeof(VkSamplerYcbcrConversionInfo);
    case VK_STRUCTURE_TYPE_BIND_IMAGE_PLANE_MEMORY_INFO: return sizeof(VkBindImagePlaneMemoryInfo);
    case VK_STRUCTURE_TYPE_IMAGE_PLANE_MEMORY_REQUIREMENTS_INFO: return sizeof(VkImagePlaneMemoryRequirementsInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES: return sizeof(VkPhysicalDeviceSamplerYcbcrConversionFeatures);
    case VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_IMAGE_FORMAT_PROPERTIES: return sizeof(VkSamplerYcbcrConversionImageFormatProperties);
    case VK_STRUCTURE_TYPE_PROTECTED_SUBMIT_INFO: return sizeof(VkProtectedSubmitInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_FEATURES: return sizeof(VkPhysicalDeviceProtectedMemoryFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_PROPERTIES: return sizeof(VkPhysicalDeviceProtectedMemoryProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_FILTER_MINMAX_PROPERTIES: return sizeof(VkPhysicalDeviceSamplerFilterMinmaxProperties);
    case VK_STRUCTURE_TYPE_SAMPLE_LOCATIONS_INFO_EXT: return sizeof(VkSampleLocationsInfoEXT);
    case VK_STRUCTURE_TYPE_RENDER_PASS_SAMPLE_LOCATIONS_BEGIN_INFO_EXT: return sizeof(VkRenderPassSampleLocationsBeginInfoEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_SAMPLE_LOCATIONS_STATE_CREATE_INFO_EXT: return sizeof(VkPipelineSampleLocationsStateCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLE_LOCATIONS_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceSampleLocationsPropertiesEXT);
    case VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO: return sizeof(VkSamplerReductionModeCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTI_DRAW_FEATURES_EXT: return sizeof(VkPhysicalDeviceMultiDrawFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INLINE_UNIFORM_BLOCK_FEATURES: return sizeof(VkPhysicalDeviceInlineUniformBlockFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INLINE_UNIFORM_BLOCK_PROPERTIES: return sizeof(VkPhysicalDeviceInlineUniformBlockProperties);
    case VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_INLINE_UNIFORM_BLOCK: return sizeof(VkWriteDescriptorSetInlineUniformBlock);
    case VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_INLINE_UNIFORM_BLOCK_CREATE_INFO: return sizeof(VkDescriptorPoolInlineUniformBlockCreateInfo);
    case VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO: return sizeof(VkImageFormatListCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES: return sizeof(VkPhysicalDeviceMaintenance3Properties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_FEATURES: return sizeof(VkPhysicalDeviceMaintenance4Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_PROPERTIES: return sizeof(VkPhysicalDeviceMaintenance4Properties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_FEATURES: return sizeof(VkPhysicalDeviceMaintenance5Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_5_PROPERTIES: return sizeof(VkPhysicalDeviceMaintenance5Properties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_6_FEATURES: return sizeof(VkPhysicalDeviceMaintenance6Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_6_PROPERTIES: return sizeof(VkPhysicalDeviceMaintenance6Properties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DRAW_PARAMETERS_FEATURES: return sizeof(VkPhysicalDeviceShaderDrawParametersFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES: return sizeof(VkPhysicalDeviceShaderFloat16Int8Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FLOAT_CONTROLS_PROPERTIES: return sizeof(VkPhysicalDeviceFloatControlsProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_HOST_QUERY_RESET_FEATURES: return sizeof(VkPhysicalDeviceHostQueryResetFeatures);
    case VK_STRUCTURE_TYPE_DEVICE_QUEUE_GLOBAL_PRIORITY_CREATE_INFO: return sizeof(VkDeviceQueueGlobalPriorityCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GLOBAL_PRIORITY_QUERY_FEATURES: return sizeof(VkPhysicalDeviceGlobalPriorityQueryFeatures);
    case VK_STRUCTURE_TYPE_QUEUE_FAMILY_GLOBAL_PRIORITY_PROPERTIES: return sizeof(VkQueueFamilyGlobalPriorityProperties);
    case VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT: return sizeof(VkDebugUtilsObjectNameInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_MEMORY_HOST_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceExternalMemoryHostPropertiesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONSERVATIVE_RASTERIZATION_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceConservativeRasterizationPropertiesEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_CONSERVATIVE_STATE_CREATE_INFO_EXT: return sizeof(VkPipelineRasterizationConservativeStateCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES: return sizeof(VkPhysicalDeviceDescriptorIndexingFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES: return sizeof(VkPhysicalDeviceDescriptorIndexingProperties);
    case VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO: return sizeof(VkDescriptorSetLayoutBindingFlagsCreateInfo);
    case VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO: return sizeof(VkDescriptorSetVariableDescriptorCountAllocateInfo);
    case VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_LAYOUT_SUPPORT: return sizeof(VkDescriptorSetVariableDescriptorCountLayoutSupport);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES: return sizeof(VkPhysicalDeviceTimelineSemaphoreFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_PROPERTIES: return sizeof(VkPhysicalDeviceTimelineSemaphoreProperties);
    case VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO: return sizeof(VkSemaphoreTypeCreateInfo);
    case VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO: return sizeof(VkTimelineSemaphoreSubmitInfo);
    case VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO: return sizeof(VkPipelineVertexInputDivisorStateCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceVertexAttributeDivisorPropertiesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_PROPERTIES: return sizeof(VkPhysicalDeviceVertexAttributeDivisorProperties);
    case VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_CONDITIONAL_RENDERING_INFO_EXT: return sizeof(VkCommandBufferInheritanceConditionalRenderingInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES: return sizeof(VkPhysicalDevice8BitStorageFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CONDITIONAL_RENDERING_FEATURES_EXT: return sizeof(VkPhysicalDeviceConditionalRenderingFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_MEMORY_MODEL_FEATURES: return sizeof(VkPhysicalDeviceVulkanMemoryModelFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_INT64_FEATURES: return sizeof(VkPhysicalDeviceShaderAtomicInt64Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_FEATURES_EXT: return sizeof(VkPhysicalDeviceShaderAtomicFloatFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_ATOMIC_FLOAT_2_FEATURES_EXT: return sizeof(VkPhysicalDeviceShaderAtomicFloat2FeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_DIVISOR_FEATURES: return sizeof(VkPhysicalDeviceVertexAttributeDivisorFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES: return sizeof(VkPhysicalDeviceDepthStencilResolveProperties);
    case VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_DEPTH_STENCIL_RESOLVE: return sizeof(VkSubpassDescriptionDepthStencilResolve);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT: return sizeof(VkPhysicalDeviceTransformFeedbackFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceTransformFeedbackPropertiesEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_STREAM_CREATE_INFO_EXT: return sizeof(VkPipelineRasterizationStateStreamCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR: return sizeof(VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_PROPERTIES_KHR: return sizeof(VkPhysicalDeviceComputeShaderDerivativesPropertiesKHR);
    case VK_STRUCTURE_TYPE_IMAGE_STENCIL_USAGE_CREATE_INFO: return sizeof(VkImageStencilUsageCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SCALAR_BLOCK_LAYOUT_FEATURES: return sizeof(VkPhysicalDeviceScalarBlockLayoutFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_UNIFORM_BUFFER_STANDARD_LAYOUT_FEATURES: return sizeof(VkPhysicalDeviceUniformBufferStandardLayoutFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_ENABLE_FEATURES_EXT: return sizeof(VkPhysicalDeviceDepthClipEnableFeaturesEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT: return sizeof(VkPipelineRasterizationDepthClipStateCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceMemoryBudgetPropertiesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PRIORITY_FEATURES_EXT: return sizeof(VkPhysicalDeviceMemoryPriorityFeaturesEXT);
    case VK_STRUCTURE_TYPE_MEMORY_PRIORITY_ALLOCATE_INFO_EXT: return sizeof(VkMemoryPriorityAllocateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PAGEABLE_DEVICE_LOCAL_MEMORY_FEATURES_EXT: return sizeof(VkPhysicalDevicePageableDeviceLocalMemoryFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BUFFER_DEVICE_ADDRESS_FEATURES: return sizeof(VkPhysicalDeviceBufferDeviceAddressFeatures);
    case VK_STRUCTURE_TYPE_BUFFER_OPAQUE_CAPTURE_ADDRESS_CREATE_INFO: return sizeof(VkBufferOpaqueCaptureAddressCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGELESS_FRAMEBUFFER_FEATURES: return sizeof(VkPhysicalDeviceImagelessFramebufferFeatures);
    case VK_STRUCTURE_TYPE_FRAMEBUFFER_ATTACHMENTS_CREATE_INFO: return sizeof(VkFramebufferAttachmentsCreateInfo);
    case VK_STRUCTURE_TYPE_RENDER_PASS_ATTACHMENT_BEGIN_INFO: return sizeof(VkRenderPassAttachmentBeginInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXTURE_COMPRESSION_ASTC_HDR_FEATURES: return sizeof(VkPhysicalDeviceTextureCompressionASTCHDRFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_YCBCR_IMAGE_ARRAYS_FEATURES_EXT: return sizeof(VkPhysicalDeviceYcbcrImageArraysFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_CLOCK_FEATURES_KHR: return sizeof(VkPhysicalDeviceShaderClockFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_INDEX_TYPE_UINT8_FEATURES: return sizeof(VkPhysicalDeviceIndexTypeUint8Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_INTERLOCK_FEATURES_EXT: return sizeof(VkPhysicalDeviceFragmentShaderInterlockFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SEPARATE_DEPTH_STENCIL_LAYOUTS_FEATURES: return sizeof(VkPhysicalDeviceSeparateDepthStencilLayoutsFeatures);
    case VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_STENCIL_LAYOUT: return sizeof(VkAttachmentReferenceStencilLayout);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVE_TOPOLOGY_LIST_RESTART_FEATURES_EXT: return sizeof(VkPhysicalDevicePrimitiveTopologyListRestartFeaturesEXT);
    case VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_STENCIL_LAYOUT: return sizeof(VkAttachmentDescriptionStencilLayout);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_DEMOTE_TO_HELPER_INVOCATION_FEATURES: return sizeof(VkPhysicalDeviceShaderDemoteToHelperInvocationFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXEL_BUFFER_ALIGNMENT_FEATURES_EXT: return sizeof(VkPhysicalDeviceTexelBufferAlignmentFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXEL_BUFFER_ALIGNMENT_PROPERTIES: return sizeof(VkPhysicalDeviceTexelBufferAlignmentProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES: return sizeof(VkPhysicalDeviceSubgroupSizeControlFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES: return sizeof(VkPhysicalDeviceSubgroupSizeControlProperties);
    case VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO: return sizeof(VkPipelineShaderStageRequiredSubgroupSizeCreateInfo);
    case VK_STRUCTURE_TYPE_MEMORY_OPAQUE_CAPTURE_ADDRESS_ALLOCATE_INFO: return sizeof(VkMemoryOpaqueCaptureAddressAllocateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_FEATURES: return sizeof(VkPhysicalDeviceLineRasterizationFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LINE_RASTERIZATION_PROPERTIES: return sizeof(VkPhysicalDeviceLineRasterizationProperties);
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_LINE_STATE_CREATE_INFO: return sizeof(VkPipelineRasterizationLineStateCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_CREATION_CACHE_CONTROL_FEATURES: return sizeof(VkPhysicalDevicePipelineCreationCacheControlFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES: return sizeof(VkPhysicalDeviceVulkan11Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_PROPERTIES: return sizeof(VkPhysicalDeviceVulkan11Properties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES: return sizeof(VkPhysicalDeviceVulkan12Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES: return sizeof(VkPhysicalDeviceVulkan12Properties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES: return sizeof(VkPhysicalDeviceVulkan13Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_PROPERTIES: return sizeof(VkPhysicalDeviceVulkan13Properties);
    case VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT: return sizeof(VkSamplerCustomBorderColorCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceCustomBorderColorPropertiesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CUSTOM_BORDER_COLOR_FEATURES_EXT: return sizeof(VkPhysicalDeviceCustomBorderColorFeaturesEXT);
    case VK_STRUCTURE_TYPE_SAMPLER_BORDER_COLOR_COMPONENT_MAPPING_CREATE_INFO_EXT: return sizeof(VkSamplerBorderColorComponentMappingCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_BORDER_COLOR_SWIZZLE_FEATURES_EXT: return sizeof(VkPhysicalDeviceBorderColorSwizzleFeaturesEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR: return sizeof(VkPipelineLibraryCreateInfoKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_FEATURES_EXT: return sizeof(VkPhysicalDeviceExtendedDynamicStateFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_2_FEATURES_EXT: return sizeof(VkPhysicalDeviceExtendedDynamicState2FeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_FEATURES_EXT: return sizeof(VkPhysicalDeviceExtendedDynamicState3FeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTENDED_DYNAMIC_STATE_3_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceExtendedDynamicState3PropertiesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ZERO_INITIALIZE_WORKGROUP_MEMORY_FEATURES: return sizeof(VkPhysicalDeviceZeroInitializeWorkgroupMemoryFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_UNIFORM_CONTROL_FLOW_FEATURES_KHR: return sizeof(VkPhysicalDeviceShaderSubgroupUniformControlFlowFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR: return sizeof(VkPhysicalDeviceRobustness2FeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_PROPERTIES_KHR: return sizeof(VkPhysicalDeviceRobustness2PropertiesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_ROBUSTNESS_FEATURES: return sizeof(VkPhysicalDeviceImageRobustnessFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_WORKGROUP_MEMORY_EXPLICIT_LAYOUT_FEATURES_KHR: return sizeof(VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_4444_FORMATS_FEATURES_EXT: return sizeof(VkPhysicalDevice4444FormatsFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_IMAGE_ATOMIC_INT64_FEATURES_EXT: return sizeof(VkPhysicalDeviceShaderImageAtomicInt64FeaturesEXT);
    case VK_STRUCTURE_TYPE_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR: return sizeof(VkFragmentShadingRateAttachmentInfoKHR);
    case VK_STRUCTURE_TYPE_PIPELINE_FRAGMENT_SHADING_RATE_STATE_CREATE_INFO_KHR: return sizeof(VkPipelineFragmentShadingRateStateCreateInfoKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR: return sizeof(VkPhysicalDeviceFragmentShadingRateFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR: return sizeof(VkPhysicalDeviceFragmentShadingRatePropertiesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_TERMINATE_INVOCATION_FEATURES: return sizeof(VkPhysicalDeviceShaderTerminateInvocationFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_2D_VIEW_OF_3D_FEATURES_EXT: return sizeof(VkPhysicalDeviceImage2DViewOf3DFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_SLICED_VIEW_OF_3D_FEATURES_EXT: return sizeof(VkPhysicalDeviceImageSlicedViewOf3DFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_DYNAMIC_STATE_FEATURES_EXT: return sizeof(VkPhysicalDeviceAttachmentFeedbackLoopDynamicStateFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LEGACY_VERTEX_ATTRIBUTES_FEATURES_EXT: return sizeof(VkPhysicalDeviceLegacyVertexAttributesFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_LEGACY_VERTEX_ATTRIBUTES_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceLegacyVertexAttributesPropertiesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MUTABLE_DESCRIPTOR_TYPE_FEATURES_EXT: return sizeof(VkPhysicalDeviceMutableDescriptorTypeFeaturesEXT);
    case VK_STRUCTURE_TYPE_MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT: return sizeof(VkMutableDescriptorTypeCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLIP_CONTROL_FEATURES_EXT: return sizeof(VkPhysicalDeviceDepthClipControlFeaturesEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_DEPTH_CLIP_CONTROL_CREATE_INFO_EXT: return sizeof(VkPipelineViewportDepthClipControlCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_INPUT_DYNAMIC_STATE_FEATURES_EXT: return sizeof(VkPhysicalDeviceVertexInputDynamicStateFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COLOR_WRITE_ENABLE_FEATURES_EXT: return sizeof(VkPhysicalDeviceColorWriteEnableFeaturesEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_COLOR_WRITE_CREATE_INFO_EXT: return sizeof(VkPipelineColorWriteCreateInfoEXT);
    case VK_STRUCTURE_TYPE_MEMORY_BARRIER_2: return sizeof(VkMemoryBarrier2);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES: return sizeof(VkPhysicalDeviceSynchronization2Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRIMITIVES_GENERATED_QUERY_FEATURES_EXT: return sizeof(VkPhysicalDevicePrimitivesGeneratedQueryFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTISAMPLED_RENDER_TO_SINGLE_SAMPLED_FEATURES_EXT: return sizeof(VkPhysicalDeviceMultisampledRenderToSingleSampledFeaturesEXT);
    case VK_STRUCTURE_TYPE_SUBPASS_RESOLVE_PERFORMANCE_QUERY_EXT: return sizeof(VkSubpassResolvePerformanceQueryEXT);
    case VK_STRUCTURE_TYPE_MULTISAMPLED_RENDER_TO_SINGLE_SAMPLED_INFO_EXT: return sizeof(VkMultisampledRenderToSingleSampledInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_PROTECTED_ACCESS_FEATURES: return sizeof(VkPhysicalDevicePipelineProtectedAccessFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_YCBCR_2_PLANE_444_FORMATS_FEATURES_EXT: return sizeof(VkPhysicalDeviceYcbcr2Plane444FormatsFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_FEATURES_EXT: return sizeof(VkPhysicalDeviceProvokingVertexFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROVOKING_VERTEX_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceProvokingVertexPropertiesEXT);
    case VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_PROVOKING_VERTEX_STATE_CREATE_INFO_EXT: return sizeof(VkPipelineRasterizationProvokingVertexStateCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES: return sizeof(VkPhysicalDeviceShaderIntegerDotProductFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_PROPERTIES: return sizeof(VkPhysicalDeviceShaderIntegerDotProductProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_BARYCENTRIC_FEATURES_KHR: return sizeof(VkPhysicalDeviceFragmentShaderBarycentricFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADER_BARYCENTRIC_PROPERTIES_KHR: return sizeof(VkPhysicalDeviceFragmentShaderBarycentricPropertiesKHR);
    case VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3: return sizeof(VkFormatProperties3);
    case VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO: return sizeof(VkPipelineRenderingCreateInfo);
    case VK_STRUCTURE_TYPE_RENDERING_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR: return sizeof(VkRenderingFragmentShadingRateAttachmentInfoKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES: return sizeof(VkPhysicalDeviceDynamicRenderingFeatures);
    case VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_RENDERING_INFO: return sizeof(VkCommandBufferInheritanceRenderingInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_VIEW_MIN_LOD_FEATURES_EXT: return sizeof(VkPhysicalDeviceImageViewMinLodFeaturesEXT);
    case VK_STRUCTURE_TYPE_IMAGE_VIEW_MIN_LOD_CREATE_INFO_EXT: return sizeof(VkImageViewMinLodCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_FEATURES_EXT: return sizeof(VkPhysicalDeviceGraphicsPipelineLibraryFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_GRAPHICS_PIPELINE_LIBRARY_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceGraphicsPipelineLibraryPropertiesEXT);
    case VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT: return sizeof(VkGraphicsPipelineLibraryCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NESTED_COMMAND_BUFFER_FEATURES_EXT: return sizeof(VkPhysicalDeviceNestedCommandBufferFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NESTED_COMMAND_BUFFER_PROPERTIES_EXT: return sizeof(VkPhysicalDeviceNestedCommandBufferPropertiesEXT);
    case VK_STRUCTURE_TYPE_RENDER_PASS_CREATION_CONTROL_EXT: return sizeof(VkRenderPassCreationControlEXT);
    case VK_STRUCTURE_TYPE_RENDER_PASS_CREATION_FEEDBACK_CREATE_INFO_EXT: return sizeof(VkRenderPassCreationFeedbackCreateInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBPASS_MERGE_FEEDBACK_FEATURES_EXT: return sizeof(VkPhysicalDeviceSubpassMergeFeedbackFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NON_SEAMLESS_CUBE_MAP_FEATURES_EXT: return sizeof(VkPhysicalDeviceNonSeamlessCubeMapFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_ROBUSTNESS_FEATURES: return sizeof(VkPhysicalDevicePipelineRobustnessFeatures);
    case VK_STRUCTURE_TYPE_PIPELINE_ROBUSTNESS_CREATE_INFO: return sizeof(VkPipelineRobustnessCreateInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_ROBUSTNESS_PROPERTIES: return sizeof(VkPhysicalDevicePipelineRobustnessProperties);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ATTACHMENT_FEEDBACK_LOOP_LAYOUT_FEATURES_EXT: return sizeof(VkPhysicalDeviceAttachmentFeedbackLoopLayoutFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PIPELINE_LIBRARY_GROUP_HANDLES_FEATURES_EXT: return sizeof(VkPhysicalDevicePipelineLibraryGroupHandlesFeaturesEXT);
    case VK_STRUCTURE_TYPE_DEPTH_BIAS_REPRESENTATION_INFO_EXT: return sizeof(VkDepthBiasRepresentationInfoEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_UNUSED_ATTACHMENTS_FEATURES_EXT: return sizeof(VkPhysicalDeviceDynamicRenderingUnusedAttachmentsFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_BIAS_CONTROL_FEATURES_EXT: return sizeof(VkPhysicalDeviceDepthBiasControlFeaturesEXT);
    case VK_STRUCTURE_TYPE_BIND_MEMORY_STATUS: return sizeof(VkBindMemoryStatus);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_MAXIMAL_RECONVERGENCE_FEATURES_KHR: return sizeof(VkPhysicalDeviceShaderMaximalReconvergenceFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_SUBGROUP_ROTATE_FEATURES: return sizeof(VkPhysicalDeviceShaderSubgroupRotateFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_EXPECT_ASSUME_FEATURES: return sizeof(VkPhysicalDeviceShaderExpectAssumeFeatures);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT_CONTROLS_2_FEATURES: return sizeof(VkPhysicalDeviceShaderFloatControls2Features);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_LOCAL_READ_FEATURES: return sizeof(VkPhysicalDeviceDynamicRenderingLocalReadFeatures);
    case VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_LOCATION_INFO: return sizeof(VkRenderingAttachmentLocationInfo);
    case VK_STRUCTURE_TYPE_RENDERING_INPUT_ATTACHMENT_INDEX_INFO: return sizeof(VkRenderingInputAttachmentIndexInfo);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_QUAD_CONTROL_FEATURES_KHR: return sizeof(VkPhysicalDeviceShaderQuadControlFeaturesKHR);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_REPLICATED_COMPOSITES_FEATURES_EXT: return sizeof(VkPhysicalDeviceShaderReplicatedCompositesFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VERTEX_ATTRIBUTE_ROBUSTNESS_FEATURES_EXT: return sizeof(VkPhysicalDeviceVertexAttributeRobustnessFeaturesEXT);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_CLAMP_ZERO_ONE_FEATURES_KHR: return sizeof(VkPhysicalDeviceDepthClampZeroOneFeaturesKHR);
    default: return 0;
    }
}

