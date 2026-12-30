// Copyright (C) 2007 Id Software, Inc.
//
// x64 Vulkan ray-query lighting integration.

#ifndef __ETQW_DRAW_RAYTRACING_H__
#define __ETQW_DRAW_RAYTRACING_H__

#if defined( _WIN32 )
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

struct viewDef_s;
struct viewLight_s;
class idStr;
class idVec3;

// Filled before vkCreateDevice.  Keeping the feature chain here lets the
// ray-tracing implementation own all optional Vulkan feature policy.
struct sdRayTracingDeviceConfiguration {
	VkPhysicalDeviceFeatures						coreFeatures;
	VkPhysicalDeviceBufferDeviceAddressFeatures	bufferDeviceAddress;
	VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerationStructure;
	VkPhysicalDeviceRayQueryFeaturesKHR			rayQuery;
	const char*								deviceExtensions[ 3 ];
	unsigned int							deviceExtensionCount;

	sdRayTracingDeviceConfiguration();
};

struct sdRayTracingVulkanContext {
	VkPhysicalDevice			physicalDevice;
	VkDevice				device;
	VkPhysicalDeviceMemoryProperties memoryProperties;
	VkFormat				colorFormat;
	VkFormat				depthFormat;
	unsigned int			frameCount;
	PFN_vkGetDeviceProcAddr	GetDeviceProcAddr;
	VkQueue					queue;				// idle at init: the build prewarm submits once and waits (#338)
	unsigned int			queueFamilyIndex;
};

struct sdRayTracingGeometry {
	// Static surfaces use the persistent triangle object as their owner.  A
	// deforming surface uses its render entity instead, so every deforming
	// entity/surface pair receives its own frame-safe BLAS cache entry.
	const void*		geometryOwner;
	int				surfaceId;
	bool			deforming;
	VkBuffer		vertexBuffer;
	VkDeviceSize	vertexOffset;
	unsigned int	vertexCount;
	VkBuffer		indexBuffer;
	VkDeviceSize	indexOffset;
	unsigned int	indexCount;
	float			transform[ 12 ];
	float			normal[ 4 ];
	// a caster the view does not draw (#536): only the shadow rays see it
	bool			shadowOnly;
	// whether point-light shadow rays and sun shadow rays test this instance (#536)
	bool			castsShadow;
	bool			castsSunShadow;
};

struct sdRayTracingViewContext {
	VkCommandBuffer	commandBuffer;
	unsigned int	frameIndex;
	VkImage			colorImage;
	VkImageView	colorImageView;
	VkImage			depthImage;
	VkImageView	depthImageView;
	VkImageView	depthSampleView;
	VkImage			reflectionImage;
	VkImageView	reflectionImageView;
	VkSampler		reflectionSampler;
	VkExtent2D		framebufferExtent;
	VkRect2D		viewport;
};

// Routes a module's vkAllocateMemory/vkFreeMemory through the backend's counting
// thunks (VulkanBackend.cpp), so the shutdown metrics count every live
// VkDeviceMemory on the device, not only the backend's own.
void R_VkTrackMemoryFunctions( PFN_vkAllocateMemory& allocateMemory,
	PFN_vkFreeMemory& freeMemory );

bool R_RayTracingRequested();
void R_RayTracingResetBackendSelection();
void R_RayTracingSelectStencilFallback( const char* reason );
bool R_RayTracingUsingStencilFallback();

bool R_RayTracingConfigureDevice(
	PFN_vkGetPhysicalDeviceFeatures2 getFeatures,
	PFN_vkEnumerateDeviceExtensionProperties enumerateExtensions,
	VkPhysicalDevice physicalDevice,
	sdRayTracingDeviceConfiguration& configuration,
	idStr& reason );

bool R_RayTracingInit( const sdRayTracingVulkanContext& context );
void R_RayTracingShutdown();
void R_RayTracingPurgeGeometryCache();
bool R_RayTracingIsInitialized();
void R_RayTracingBeginFrame( unsigned int frameIndex );
// #343: the frame recorded since R_RayTracingBeginFrame was never submitted; returns how many
// BLAS builds it recorded, which are marked not built so the next frame records them again
int R_RayTracingAbandonFrame();

// What lighting.comp traces shadow rays to, for the front end's casters outside the view
// (#536): the sun's direction (towards it, unit length) and how far its rays go (0 when
// r_rayTracingShadowStrength leaves the sun no shadow), and a point light's sphere (0 when
// the light is not ray traced; the rays of a noShadows light are not traced either).
idVec3 R_RayTracingSunDirection( const viewDef_s& view );
float R_RayTracingSunShadowDistance();
float R_RayTracingShadowLightRadius( const viewLight_s& light, const viewDef_s& view );

bool R_RayTracingDrawView( const viewDef_s* view,
	const sdRayTracingGeometry* geometries, int geometryCount,
	const sdRayTracingGeometry* waterGeometries, int waterGeometryCount,
	const sdRayTracingViewContext& context );

#endif /* !__ETQW_DRAW_RAYTRACING_H__ */
