// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
Vulkan GUI batching keys, vertex offset alignment, and per-pass state tracking
(#475). Pure helpers kept header-only so unit tests exercise them without a GPU.
===========================================================================
*/

#ifndef __RENDERER_GUIBATCH_H__
#define __RENDERER_GUIBATCH_H__

#include <cstddef>
#include <cstdint>

// The five GUI blend modes supported by the Vulkan GUI pipelines (GuiBlendIndex).
const int VULKAN_GUI_BLENDS = 5;

// Maps a material stage's drawStateBits (& 0xFF) to its GUI pipeline index;
// anything else falls back to 0x65 (source alpha over).
inline int GuiBlendIndex( int drawStateBits ) {
	switch ( drawStateBits & 0xFF ) {
		case 0x00: return 1;	// opaque
		case 0x20: return 2;	// add
		case 0x25: return 3;	// alpha add
		case 0x03: return 4;	// multiply
		default: return 0;		// 0x65, source alpha over
	}
}

// Rounds a byte offset into the shared GUI vertex buffer up to a multiple of
// vertexStride so vkCmdDraw can address vertices via firstVertex = offset / stride
// with the vertex buffer bound once at offset 0.
inline std::uint64_t GuiAlignVertexOffset( std::uint64_t offset, std::uint64_t vertexStride ) {
	if ( vertexStride == 0 ) {
		return offset;
	}
	const std::uint64_t rem = offset % vertexStride;
	return rem != 0 ? offset + ( vertexStride - rem ) : offset;
}

// Returns the largest whole-triangle prefix (a multiple of 3 vertices) that fits
// in [vertexOffset, maxBytes] at vertexStride. Used when a batched GUI draw
// hits the per-frame vertex stream cap so earlier primitives still draw.
inline int GuiFittingTriangleVertices( std::uint64_t vertexOffset,
	std::uint64_t maxBytes, std::uint64_t vertexStride, int requestedVertices ) {
	if ( requestedVertices < 3 || vertexStride == 0 || vertexOffset >= maxBytes ) {
		return 0;
	}
	const std::uint64_t availableVerts = ( maxBytes - vertexOffset ) / vertexStride;
	const int clamped = availableVerts < static_cast< std::uint64_t >( requestedVertices ) ?
		static_cast< int >( availableVerts ) : requestedVertices;
	return ( clamped / 3 ) * 3;
}

// Consecutive GUI primitives and text quads with the same key batch into one
// triangle-list draw call (per-vertex colour lives in the vertex struct).
struct sdVulkanGuiBatchKey {
	const void*	image;
	const void*	mask;
	int			blendIndex;
	bool		makeAlpha;

	sdVulkanGuiBatchKey() :
		image( NULL ),
		mask( NULL ),
		blendIndex( 0 ),
		makeAlpha( false ) {}

	sdVulkanGuiBatchKey( const void* inImage, const void* inMask, int inBlendIndex, bool inMakeAlpha ) :
		image( inImage ),
		mask( inMask ),
		blendIndex( inBlendIndex ),
		makeAlpha( inMakeAlpha ) {}

	bool IsValid() const {
		return image != NULL;
	}

	bool IsMasked() const {
		return mask != NULL;
	}

	bool operator==( const sdVulkanGuiBatchKey& other ) const {
		return image == other.image &&
			mask == other.mask &&
			blendIndex == other.blendIndex &&
			makeAlpha == other.makeAlpha;
	}

	bool operator!=( const sdVulkanGuiBatchKey& other ) const {
		return !( *this == other );
	}
};

struct sdVulkanGuiDrawDelta {
	bool	bindViewportScissor;
	bool	bindPipeline;
	bool	bindDescriptorSet0;
	bool	bindDescriptorSet1;
	bool	pushConstants;
	bool	bindVertexBuffer;
};

// Tracks graphics state already bound in the active Vulkan GUI pass so
// consecutive batched draws omit redundant viewport, scissor, pipeline,
// descriptor, push-constant and vertex-buffer commands. Must be Reset()
// whenever another pass or render-pass boundary touches the command buffer.
struct sdVulkanGuiPassState {
	bool			viewportScissorSet;
	std::uint64_t	boundPipeline;
	std::uint64_t	boundLayout;
	std::uint64_t	boundSet0;
	std::uint64_t	boundSet1;
	bool			pushConstantsSet;
	bool			pushHasMakeAlpha;
	float			pushTransformX;
	bool			pushMakeAlpha;
	bool			vertexBufferBound;

	sdVulkanGuiPassState() {
		Reset();
	}

	void Reset() {
		viewportScissorSet = false;
		boundPipeline = 0;
		boundLayout = 0;
		boundSet0 = 0;
		boundSet1 = 0;
		pushConstantsSet = false;
		pushHasMakeAlpha = false;
		pushTransformX = 0.0f;
		pushMakeAlpha = false;
		vertexBufferBound = false;
	}

	sdVulkanGuiDrawDelta PrepareDraw( std::uint64_t pipeline, std::uint64_t layout,
		std::uint64_t set0, std::uint64_t set1, bool hasSet1, float transformX,
		bool makeAlpha, bool hasMakeAlpha ) {
		sdVulkanGuiDrawDelta delta;
		delta.bindViewportScissor = !viewportScissorSet;
		viewportScissorSet = true;

		delta.bindPipeline = ( boundPipeline != pipeline );
		boundPipeline = pipeline;

		// Switching between unmasked (1 descriptor set) and masked (2 descriptor
		// sets) layouts disturbs bound sets and push constants; invalidate both
		// conservatively so every driver and validation layer stays in sync.
		if ( boundLayout != layout ) {
			boundLayout = layout;
			boundSet0 = 0;
			boundSet1 = 0;
			pushConstantsSet = false;
			pushHasMakeAlpha = false;
		}

		delta.bindDescriptorSet0 = ( boundSet0 != set0 );
		boundSet0 = set0;
		if ( hasSet1 ) {
			delta.bindDescriptorSet1 = ( boundSet1 != set1 );
			boundSet1 = set1;
		} else {
			delta.bindDescriptorSet1 = false;
			boundSet1 = 0;
		}

		delta.pushConstants = !pushConstantsSet ||
			pushTransformX != transformX ||
			( hasMakeAlpha && ( !pushHasMakeAlpha || pushMakeAlpha != makeAlpha ) );
		if ( delta.pushConstants ) {
			pushConstantsSet = true;
			pushTransformX = transformX;
			if ( hasMakeAlpha ) {
				pushHasMakeAlpha = true;
				pushMakeAlpha = makeAlpha;
			} else {
				pushHasMakeAlpha = false;
			}
		}

		delta.bindVertexBuffer = !vertexBufferBound;
		vertexBufferBound = true;
		return delta;
	}
};

#endif /* !__RENDERER_GUIBATCH_H__ */
