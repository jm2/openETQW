// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Vulkan Portability Subset ABI Definitions

Khronos deprecated and removed the provisional VK_KHR_portability_subset
extension (VkPhysicalDevicePortabilitySubsetFeaturesKHR and
VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR) from
Vulkan-Headers starting in v1.4.370.

Runtime portability-subset drivers (such as older MoltenVK builds) still
advertise "VK_KHR_portability_subset" and require its feature struct to be
queried and chained into VkDeviceCreateInfo::pNext when enabling the
extension, and we read imageViewFormatSwizzle from it to decide whether
block-compressed formats requiring a non-identity swizzle must decode.

This header defines the exact Khronos Vulkan ABI layout locally so the
engine compiles cleanly against both pre-1.4.370 and >=1.4.370 Vulkan
headers without VK_ENABLE_BETA_EXTENSIONS while preserving identical
runtime behaviour on portability-subset drivers (#553).
===========================================================================
*/

#ifndef OPENETQW_VULKAN_PORTABILITY_SUBSET_H
#define OPENETQW_VULKAN_PORTABILITY_SUBSET_H

#include <vulkan/vulkan.h>

#include <cstddef>
#include <cstring>
#include <type_traits>

inline constexpr const char* kVulkanPortabilitySubsetExtensionName = "VK_KHR_portability_subset";
inline constexpr VkStructureType kVulkanStructureTypePhysicalDevicePortabilitySubsetFeaturesKHR =
	static_cast< VkStructureType >( 1000163000 );

struct sdVulkanPortabilitySubsetFeaturesKHR {
	VkStructureType	sType;
	void*			pNext;
	VkBool32		constantAlphaColorBlendFactors;
	VkBool32		events;
	VkBool32		imageViewFormatReinterpretation;
	VkBool32		imageViewFormatSwizzle;
	VkBool32		imageView2DOn3DImage;
	VkBool32		multisampleArrayImage;
	VkBool32		mutableComparisonSamplers;
	VkBool32		pointPolygons;
	VkBool32		samplerMipLodBias;
	VkBool32		separateStencilMaskRef;
	VkBool32		shaderSampleRateInterpolationFunctions;
	VkBool32		tessellationIsolines;
	VkBool32		tessellationPointMode;
	VkBool32		triangleFans;
	VkBool32		vertexAttributeAccessBeyondStride;
};

static_assert( std::is_standard_layout_v< sdVulkanPortabilitySubsetFeaturesKHR >,
	"sdVulkanPortabilitySubsetFeaturesKHR must have standard layout for Vulkan pNext ABI" );
static_assert( std::is_trivially_copyable_v< sdVulkanPortabilitySubsetFeaturesKHR >,
	"sdVulkanPortabilitySubsetFeaturesKHR must be trivially copyable" );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, sType ) == offsetof( VkBaseOutStructure, sType ),
	"sType offset must match VkBaseOutStructure" );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, pNext ) == offsetof( VkBaseOutStructure, pNext ),
	"pNext offset must match VkBaseOutStructure" );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, constantAlphaColorBlendFactors ) ==
	sizeof( VkBaseOutStructure ) + 0 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, events ) ==
	sizeof( VkBaseOutStructure ) + 1 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, imageViewFormatReinterpretation ) ==
	sizeof( VkBaseOutStructure ) + 2 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, imageViewFormatSwizzle ) ==
	sizeof( VkBaseOutStructure ) + 3 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, imageView2DOn3DImage ) ==
	sizeof( VkBaseOutStructure ) + 4 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, multisampleArrayImage ) ==
	sizeof( VkBaseOutStructure ) + 5 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, mutableComparisonSamplers ) ==
	sizeof( VkBaseOutStructure ) + 6 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, pointPolygons ) ==
	sizeof( VkBaseOutStructure ) + 7 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, samplerMipLodBias ) ==
	sizeof( VkBaseOutStructure ) + 8 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, separateStencilMaskRef ) ==
	sizeof( VkBaseOutStructure ) + 9 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, shaderSampleRateInterpolationFunctions ) ==
	sizeof( VkBaseOutStructure ) + 10 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, tessellationIsolines ) ==
	sizeof( VkBaseOutStructure ) + 11 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, tessellationPointMode ) ==
	sizeof( VkBaseOutStructure ) + 12 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, triangleFans ) ==
	sizeof( VkBaseOutStructure ) + 13 * sizeof( VkBool32 ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, vertexAttributeAccessBeyondStride ) ==
	sizeof( VkBaseOutStructure ) + 14 * sizeof( VkBool32 ) );

#if defined( VK_KHR_portability_subset )
static_assert( sizeof( sdVulkanPortabilitySubsetFeaturesKHR ) ==
	sizeof( VkPhysicalDevicePortabilitySubsetFeaturesKHR ),
	"sdVulkanPortabilitySubsetFeaturesKHR size must match Khronos definition" );
static_assert( alignof( sdVulkanPortabilitySubsetFeaturesKHR ) ==
	alignof( VkPhysicalDevicePortabilitySubsetFeaturesKHR ),
	"sdVulkanPortabilitySubsetFeaturesKHR alignment must match Khronos definition" );
static_assert( kVulkanStructureTypePhysicalDevicePortabilitySubsetFeaturesKHR ==
	VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR,
	"sType must match VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR" );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, sType ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, sType ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, pNext ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, pNext ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, constantAlphaColorBlendFactors ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, constantAlphaColorBlendFactors ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, events ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, events ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, imageViewFormatReinterpretation ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, imageViewFormatReinterpretation ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, imageViewFormatSwizzle ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, imageViewFormatSwizzle ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, imageView2DOn3DImage ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, imageView2DOn3DImage ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, multisampleArrayImage ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, multisampleArrayImage ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, mutableComparisonSamplers ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, mutableComparisonSamplers ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, pointPolygons ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, pointPolygons ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, samplerMipLodBias ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, samplerMipLodBias ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, separateStencilMaskRef ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, separateStencilMaskRef ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, shaderSampleRateInterpolationFunctions ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, shaderSampleRateInterpolationFunctions ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, tessellationIsolines ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, tessellationIsolines ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, tessellationPointMode ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, tessellationPointMode ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, triangleFans ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, triangleFans ) );
static_assert( offsetof( sdVulkanPortabilitySubsetFeaturesKHR, vertexAttributeAccessBeyondStride ) ==
	offsetof( VkPhysicalDevicePortabilitySubsetFeaturesKHR, vertexAttributeAccessBeyondStride ) );
#endif

inline void R_InitVulkanPortabilitySubsetFeatures( sdVulkanPortabilitySubsetFeaturesKHR& features ) {
	std::memset( &features, 0, sizeof( features ) );
	features.sType = kVulkanStructureTypePhysicalDevicePortabilitySubsetFeaturesKHR;
}

#endif // OPENETQW_VULKAN_PORTABILITY_SUBSET_H
