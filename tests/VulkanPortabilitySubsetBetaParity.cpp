// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: VulkanPortabilitySubsetBetaParity.cpp
Compiled with -DVK_ENABLE_BETA_EXTENSIONS so that on pre-1.4.370 Vulkan
headers the compile-time static_asserts in VulkanPortabilitySubset.h verify
exact ABI parity with Khronos's VkPhysicalDevicePortabilitySubsetFeaturesKHR,
even though VulkanBackend.cpp no longer defines VK_ENABLE_BETA_EXTENSIONS (#553).
===========================================================================
*/

#define VK_NO_PROTOTYPES
#include "VulkanPortabilitySubset.h"

#include <cstring>

bool VerifyVulkanPortabilitySubsetBetaParity() {
#if defined( VK_KHR_portability_subset )
	return std::strcmp( kVulkanPortabilitySubsetExtensionName, VK_KHR_PORTABILITY_SUBSET_EXTENSION_NAME ) == 0;
#else
	return true;
#endif
}
