// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
Per-pass Vulkan graphics state deduplication for the raster lighting block
(shadow volumes, ambient cube passes, dynamic light interactions, and fog;
#475). Kept header-only so unit tests verify every Vulkan state-invalidation
rule without a GPU.
===========================================================================
*/

#ifndef __RENDERER_VULKANLIGHTINGPASSSTATE_H__
#define __RENDERER_VULKANLIGHTINGPASSSTATE_H__

#include <cstdint>

struct sdVulkanLightingViewport {
	float	x;
	float	y;
	float	width;
	float	height;
	float	minDepth;
	float	maxDepth;

	bool operator==( const sdVulkanLightingViewport& o ) const {
		return x == o.x && y == o.y && width == o.width && height == o.height &&
			minDepth == o.minDepth && maxDepth == o.maxDepth;
	}
	bool operator!=( const sdVulkanLightingViewport& o ) const {
		return !( *this == o );
	}
};

struct sdVulkanLightingScissor {
	std::int32_t	x;
	std::int32_t	y;
	std::uint32_t	width;
	std::uint32_t	height;

	bool operator==( const sdVulkanLightingScissor& o ) const {
		return x == o.x && y == o.y && width == o.width && height == o.height;
	}
	bool operator!=( const sdVulkanLightingScissor& o ) const {
		return !( *this == o );
	}
};

struct sdVulkanLightingDrawDelta {
	bool	bindViewport;
	bool	bindScissor;
	bool	bindDepthBias;
	bool	bindPipeline;
	bool	bindCullMode;
	bool	bindDescriptorSet0;
	bool	bindDescriptorSet1;
	bool	bindVertexBuffer0;
	bool	bindVertexBuffer1;
	bool	bindIndexBuffer;
};

struct sdVulkanLightingPassState {
	bool						viewportValid;
	sdVulkanLightingViewport	viewport;
	bool						scissorValid;
	sdVulkanLightingScissor		scissor;
	bool						depthBiasValid;
	float						depthBiasConstant;
	float						depthBiasSlope;
	std::uint64_t				boundPipeline;
	std::uint64_t				boundLayout;
	bool						cullModeValid;
	std::uint32_t				boundCullMode;
	std::uint64_t				boundSet0;
	std::uint64_t				boundSet1;
	std::uint32_t				boundSet1DynamicOffset;
	bool						vb0Valid;
	std::uint64_t				boundVb0;
	std::uint64_t				boundVb0Offset;
	bool						vb1Valid;
	std::uint64_t				boundVb1;
	std::uint64_t				boundVb1Offset;
	bool						ibValid;
	std::uint64_t				boundIb;
	std::uint64_t				boundIbOffset;

	sdVulkanLightingPassState() {
		Reset();
	}

	void Reset() {
		viewportValid = false;
		viewport = {};
		scissorValid = false;
		scissor = {};
		depthBiasValid = false;
		depthBiasConstant = 0.0f;
		depthBiasSlope = 0.0f;
		boundPipeline = 0;
		boundLayout = 0;
		cullModeValid = false;
		boundCullMode = 0;
		boundSet0 = 0;
		boundSet1 = 0;
		boundSet1DynamicOffset = 0xFFFFFFFFu;
		vb0Valid = false;
		boundVb0 = 0;
		boundVb0Offset = 0;
		vb1Valid = false;
		boundVb1 = 0;
		boundVb1Offset = 0;
		ibValid = false;
		boundIb = 0;
		boundIbOffset = 0;
	}

	void InvalidateViewport() {
		viewportValid = false;
	}

	// Updates pipeline tracking when an inline pass switches between two
	// dynamic-cull pipelines on the same layout (e.g. notLitShadowSplit).
	void NotifyDynamicCullPipeline( std::uint64_t pipeline ) {
		boundPipeline = pipeline;
	}

	sdVulkanLightingDrawDelta PrepareShadowDraw(
		const sdVulkanLightingViewport& vp,
		const sdVulkanLightingScissor& sc,
		float biasConstant,
		float biasSlope,
		std::uint64_t pipeline,
		std::uint64_t layout,
		std::uint64_t vb0,
		std::uint64_t vb0Offset,
		std::uint64_t ib,
		std::uint64_t ibOffset ) {
		sdVulkanLightingDrawDelta d = {};
		d.bindViewport = !viewportValid || viewport != vp;
		if ( d.bindViewport ) {
			viewportValid = true;
			viewport = vp;
		}
		d.bindScissor = !scissorValid || scissor != sc;
		if ( d.bindScissor ) {
			scissorValid = true;
			scissor = sc;
		}
		d.bindDepthBias = !depthBiasValid ||
			depthBiasConstant != biasConstant || depthBiasSlope != biasSlope;
		if ( d.bindDepthBias ) {
			depthBiasValid = true;
			depthBiasConstant = biasConstant;
			depthBiasSlope = biasSlope;
		}
		d.bindPipeline = ( boundPipeline != pipeline );
		if ( d.bindPipeline ) {
			boundPipeline = pipeline;
			// Shadow pipelines have static cull mode (no VK_DYNAMIC_STATE_CULL_MODE),
			// which leaves dynamic cull mode undefined for subsequent dynamic-cull draws.
			cullModeValid = false;
		}
		if ( boundLayout != layout ) {
			boundLayout = layout;
			boundSet0 = 0;
			boundSet1 = 0;
			boundSet1DynamicOffset = 0xFFFFFFFFu;
		}
		d.bindVertexBuffer0 = !vb0Valid || boundVb0 != vb0 || boundVb0Offset != vb0Offset;
		if ( d.bindVertexBuffer0 ) {
			vb0Valid = true;
			boundVb0 = vb0;
			boundVb0Offset = vb0Offset;
		}
		d.bindIndexBuffer = !ibValid || boundIb != ib || boundIbOffset != ibOffset;
		if ( d.bindIndexBuffer ) {
			ibValid = true;
			boundIb = ib;
			boundIbOffset = ibOffset;
		}
		return d;
	}

	sdVulkanLightingDrawDelta PrepareInteractionDraw(
		const sdVulkanLightingViewport& vp,
		const sdVulkanLightingScissor& sc,
		float biasConstant,
		float biasSlope,
		std::uint64_t pipeline,
		std::uint64_t layout,
		bool hasDynamicCull,
		std::uint32_t cullMode,
		std::uint64_t set0,
		bool hasSet1,
		std::uint64_t set1,
		std::uint32_t set1DynamicOffset,
		std::uint64_t vb0,
		std::uint64_t vb0Offset,
		bool hasVb1,
		std::uint64_t vb1,
		std::uint64_t vb1Offset,
		std::uint64_t ib,
		std::uint64_t ibOffset ) {
		sdVulkanLightingDrawDelta d = {};
		d.bindViewport = !viewportValid || viewport != vp;
		if ( d.bindViewport ) {
			viewportValid = true;
			viewport = vp;
		}
		d.bindScissor = !scissorValid || scissor != sc;
		if ( d.bindScissor ) {
			scissorValid = true;
			scissor = sc;
		}
		d.bindDepthBias = !depthBiasValid ||
			depthBiasConstant != biasConstant || depthBiasSlope != biasSlope;
		if ( d.bindDepthBias ) {
			depthBiasValid = true;
			depthBiasConstant = biasConstant;
			depthBiasSlope = biasSlope;
		}
		d.bindPipeline = ( boundPipeline != pipeline );
		if ( d.bindPipeline ) {
			boundPipeline = pipeline;
			if ( !hasDynamicCull ) {
				cullModeValid = false;
			}
		}
		if ( hasDynamicCull ) {
			d.bindCullMode = !cullModeValid || boundCullMode != cullMode;
			if ( d.bindCullMode ) {
				cullModeValid = true;
				boundCullMode = cullMode;
			}
		} else {
			d.bindCullMode = false;
			cullModeValid = false;
		}
		if ( boundLayout != layout ) {
			boundLayout = layout;
			boundSet0 = 0;
			boundSet1 = 0;
			boundSet1DynamicOffset = 0xFFFFFFFFu;
		}
		d.bindDescriptorSet0 = ( boundSet0 != set0 );
		if ( d.bindDescriptorSet0 ) {
			boundSet0 = set0;
		}
		if ( hasSet1 ) {
			d.bindDescriptorSet1 = ( boundSet1 != set1 ||
				boundSet1DynamicOffset != set1DynamicOffset );
			if ( d.bindDescriptorSet1 ) {
				boundSet1 = set1;
				boundSet1DynamicOffset = set1DynamicOffset;
			}
		}
		d.bindVertexBuffer0 = !vb0Valid || boundVb0 != vb0 || boundVb0Offset != vb0Offset;
		if ( d.bindVertexBuffer0 ) {
			vb0Valid = true;
			boundVb0 = vb0;
			boundVb0Offset = vb0Offset;
		}
		if ( hasVb1 ) {
			d.bindVertexBuffer1 = !vb1Valid || boundVb1 != vb1 || boundVb1Offset != vb1Offset;
			if ( d.bindVertexBuffer1 ) {
				vb1Valid = true;
				boundVb1 = vb1;
				boundVb1Offset = vb1Offset;
			}
		}
		d.bindIndexBuffer = !ibValid || boundIb != ib || boundIbOffset != ibOffset;
		if ( d.bindIndexBuffer ) {
			ibValid = true;
			boundIb = ib;
			boundIbOffset = ibOffset;
		}
		return d;
	}
};

#endif /* !__RENDERER_VULKANLIGHTINGPASSSTATE_H__ */
