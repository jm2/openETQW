// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: VulkanPortabilitySubsetTest.cpp
Verifies that src/renderer/VulkanPortabilitySubset.h compiles cleanly without
VK_ENABLE_BETA_EXTENSIONS (matching Vulkan-Headers >= 1.4.370 where
VK_KHR_portability_subset was removed from vulkan_beta.h) and preserves the
exact Vulkan ABI layout and sType for runtime portability-subset drivers (#553).
===========================================================================
*/

#undef VK_ENABLE_BETA_EXTENSIONS
#define VK_NO_PROTOTYPES
#include "VulkanPortabilitySubset.h"

#if defined( VK_KHR_portability_subset )
#error "VulkanPortabilitySubsetTest must exercise compilation without VK_KHR_portability_subset"
#endif

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

bool VerifyVulkanPortabilitySubsetBetaParity();

namespace {

int g_failures = 0;

void Expect( bool condition, const char* description ) {
	if ( !condition ) {
		std::fprintf( stderr, "FAIL: %s\n", description );
		++g_failures;
	}
}

} // namespace

int main() {
	Expect( VerifyVulkanPortabilitySubsetBetaParity(),
		"beta-header parity translation unit verified" );
	Expect( std::strcmp( kVulkanPortabilitySubsetExtensionName, "VK_KHR_portability_subset" ) == 0,
		"extension name matches VK_KHR_portability_subset" );
	Expect( static_cast< unsigned int >( kVulkanStructureTypePhysicalDevicePortabilitySubsetFeaturesKHR ) == 1000163000U,
		"sType matches Khronos VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PORTABILITY_SUBSET_FEATURES_KHR (1000163000)" );

	sdVulkanPortabilitySubsetFeaturesKHR features;
	std::memset( &features, 0xA5, sizeof( features ) );
	R_InitVulkanPortabilitySubsetFeatures( features );

	Expect( features.sType == kVulkanStructureTypePhysicalDevicePortabilitySubsetFeaturesKHR,
		"init sets sType" );
	Expect( features.pNext == nullptr, "init zeroes pNext" );

	// Verify all 15 VkBool32 feature flags start at VK_FALSE and occupy the exact
	// contiguous ABI region immediately after VkBaseOutStructure.
	const std::size_t flagsOffset = sizeof( VkBaseOutStructure );
	const std::size_t flagsBytes = 15 * sizeof( VkBool32 );
	unsigned char raw[ sizeof( features ) ];
	std::memcpy( raw, &features, sizeof( features ) );
	bool allFlagsZero = true;
	for ( std::size_t i = 0; i < flagsBytes; ++i ) {
		if ( raw[ flagsOffset + i ] != 0 ) {
			allFlagsZero = false;
			break;
		}
	}
	Expect( allFlagsZero, "init zeroes all 15 VkBool32 feature flags" );

	// Simulate a driver writing VK_TRUE into imageViewFormatSwizzle (slot 3)
	// through the raw Vulkan pNext ABI offset as vkGetPhysicalDeviceFeatures2 does.
	const VkBool32 driverSwizzle = VK_TRUE;
	std::memcpy(
		reinterpret_cast< unsigned char* >( &features ) + flagsOffset + 3 * sizeof( VkBool32 ),
		&driverSwizzle,
		sizeof( driverSwizzle ) );
	Expect( features.imageViewFormatSwizzle == VK_TRUE,
		"driver write to ABI slot 3 populates imageViewFormatSwizzle" );

	// Expected struct size: VkBaseOutStructure + 15 uint32s, rounded up to pointer alignment.
	const std::size_t unpaddedSize = flagsOffset + flagsBytes;
	const std::size_t align = alignof( VkBaseOutStructure );
	const std::size_t expectedSize = ( unpaddedSize + align - 1 ) & ~( align - 1 );
	Expect( sizeof( sdVulkanPortabilitySubsetFeaturesKHR ) == expectedSize,
		"struct size matches Khronos ABI with pointer alignment" );

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "vulkan-portability-subset: %d failure(s)\n", g_failures );
		return EXIT_FAILURE;
	}
	std::printf( "vulkan-portability-subset: OK\n" );
	return EXIT_SUCCESS;
}
