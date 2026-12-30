// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: GuiBatchTest.cpp
Tests src/renderer/GuiBatch.h (#475): GUI blend-mode indexing, shared vertex
buffer stride alignment, batch-key equality across blend/makeAlpha/mask modes,
and per-pass Vulkan state deduplication + layout/pass reset invalidation.
===========================================================================
*/

#include "GuiBatch.h"

#include <cstdio>

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

int main() {
	// Blend index mapping and high-bit masking
	Expect( GuiBlendIndex( 0x65 ) == 0, "0x65 maps to source-alpha-over (0)" );
	Expect( GuiBlendIndex( 0x00 ) == 1, "0x00 maps to opaque (1)" );
	Expect( GuiBlendIndex( 0x20 ) == 2, "0x20 maps to additive (2)" );
	Expect( GuiBlendIndex( 0x25 ) == 3, "0x25 maps to alpha-add (3)" );
	Expect( GuiBlendIndex( 0x03 ) == 4, "0x03 maps to multiply (4)" );
	Expect( GuiBlendIndex( 0x10100 | 0x20 ) == 2, "high drawStateBits are masked out" );
	Expect( GuiBlendIndex( 0x77 ) == 0, "unlisted blend falls back to 0x65 (0)" );

	// Shared vertex buffer alignment for unmasked (32B) and masked (40B) strides
	Expect( GuiAlignVertexOffset( 0, 32 ) == 0, "offset 0 stays 0 for stride 32" );
	Expect( GuiAlignVertexOffset( 96, 32 ) == 96, "aligned offset 96 stays 96 for stride 32" );
	Expect( GuiAlignVertexOffset( 96, 40 ) == 120, "96 aligns up to 120 (3 * 40) for stride 40" );
	Expect( GuiAlignVertexOffset( 120 + 6 * 40, 32 ) == 384, "360 aligns up to 384 (12 * 32) for stride 32" );
	Expect( GuiAlignVertexOffset( 1, 32 ) == 32, "1 aligns up to 32" );
	Expect( GuiAlignVertexOffset( 160, 32 ) == 160 && GuiAlignVertexOffset( 160, 40 ) == 160,
		"LCM 160 stays unchanged for both 32B and 40B strides" );
	Expect( GuiAlignVertexOffset( 123, 0 ) == 123, "stride 0 guard returns offset unchanged" );

	// Partial-batch overflow prefix (whole triangles that fit before stream cap)
	Expect( GuiFittingTriangleVertices( 0, 1024, 32, 12 ) == 12,
		"batch fitting entirely returns full vertex count" );
	Expect( GuiFittingTriangleVertices( 800, 1024, 32, 12 ) == 6,
		"224 bytes left at 32B stride fits 7 verts -> clamps to 6 (2 whole triangles)" );
	Expect( GuiFittingTriangleVertices( 800, 1024, 40, 12 ) == 3,
		"224 bytes left at 40B stride fits 5 verts -> clamps to 3 (1 whole triangle)" );
	Expect( GuiFittingTriangleVertices( 960, 1024, 32, 12 ) == 0,
		"64 bytes left at 32B stride fits only 2 verts -> returns 0" );
	Expect( GuiFittingTriangleVertices( 1024, 1024, 32, 12 ) == 0,
		"offset at cap returns 0" );
	Expect( GuiFittingTriangleVertices( 0, 1024, 0, 12 ) == 0,
		"stride 0 returns 0" );

	// Batch keys: same (image, mask, blendIndex, makeAlpha) batch together; any difference splits
	int imgA = 0, imgB = 0, maskA = 0, maskB = 0;
	const sdVulkanGuiBatchKey kAlpha( &imgA, NULL, GuiBlendIndex( 0x65 ), false );
	const sdVulkanGuiBatchKey kOpaque( &imgA, NULL, GuiBlendIndex( 0x00 ), false );
	const sdVulkanGuiBatchKey kOpaqueSame( &imgA, NULL, GuiBlendIndex( 0x00 ), false );
	const sdVulkanGuiBatchKey kOpaqueMakeAlpha( &imgA, NULL, GuiBlendIndex( 0x00 ), true );
	const sdVulkanGuiBatchKey kAdd( &imgA, NULL, GuiBlendIndex( 0x20 ), false );
	const sdVulkanGuiBatchKey kOtherImg( &imgB, NULL, GuiBlendIndex( 0x00 ), false );
	const sdVulkanGuiBatchKey kMaskedA( &imgA, &maskA, GuiBlendIndex( 0x65 ), false );
	const sdVulkanGuiBatchKey kMaskedB( &imgA, &maskB, GuiBlendIndex( 0x65 ), false );
	const sdVulkanGuiBatchKey kNoImgWithMask( NULL, &maskA, GuiBlendIndex( 0x65 ), false );

	Expect( kOpaque.IsValid() && !kOpaque.IsMasked(), "unmasked key flags" );
	Expect( kMaskedA.IsValid() && kMaskedA.IsMasked(), "masked key flags" );
	Expect( !sdVulkanGuiBatchKey().IsValid(), "default key is invalid" );
	Expect( !kNoImgWithMask.IsValid(), "null image with non-null mask is invalid" );
	Expect( kOpaque == kOpaqueSame, "matching unmasked keys batch together" );
	Expect( kOpaque != kOpaqueMakeAlpha, "makeAlpha change splits batch" );
	Expect( kOpaque != kAdd, "blend change splits batch" );
	Expect( kOpaque != kOtherImg, "image change splits batch" );
	Expect( kAlpha != kMaskedA, "unmasked vs masked with same image and blend splits batch" );
	Expect( kMaskedA != kMaskedB, "mask change splits batch" );

	// Pass state tracker: first draw binds everything
	sdVulkanGuiPassState pass;
	const std::uint64_t pipeAlpha = 101;
	const std::uint64_t pipeAdd = 102;
	const std::uint64_t pipeMask = 201;
	const std::uint64_t pipeMaskAdd = 202;
	const std::uint64_t layoutGui = 10;
	const std::uint64_t layoutMask = 20;
	const std::uint64_t setImgA = 1001;
	const std::uint64_t setImgB = 1002;
	const std::uint64_t setMaskA = 2001;
	const std::uint64_t setMaskB = 2002;
	const float tx169 = 2.0f / 853.3333f;
	const float tx43 = 2.0f / 640.0f;

	sdVulkanGuiDrawDelta d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgA, 0, false, tx169, false, true );
	Expect( d.bindViewportScissor && d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && d.bindVertexBuffer,
		"first draw emits full state" );

	// Identical consecutive draw emits no state binds at all
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgA, 0, false, tx169, false, true );
	Expect( !d.bindViewportScissor && !d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"identical consecutive draw skips all state binds" );

	// Different image, same pipeline & makeAlpha -> ONLY descriptor set 0
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx169, false, true );
	Expect( !d.bindViewportScissor && !d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"image-only change skips viewport/scissor/pipeline/push/vb" );

	// makeAlpha flips on same pipeline & image -> ONLY push constants
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx169, true, true );
	Expect( !d.bindViewportScissor && !d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"makeAlpha flip only re-pushes constants" );

	// transformX changes (aspect ratio) -> ONLY push constants
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx43, true, true );
	Expect( !d.bindViewportScissor && !d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"transformX change only re-pushes constants" );

	// Blend mode changes within guiPipelineLayout -> pipeline only
	d = pass.PrepareDraw( pipeAdd, layoutGui, setImgB, 0, false, tx43, true, true );
	Expect( !d.bindViewportScissor && d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"blend change within guiPipelineLayout only rebinds pipeline" );

	// Switch to masked layout -> invalidates sets and push constants, keeps viewport/vb
	d = pass.PrepareDraw( pipeMask, layoutMask, setImgB, setMaskA, true, tx43, false, false );
	Expect( !d.bindViewportScissor && d.bindPipeline && d.bindDescriptorSet0 &&
		d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"switching to mask layout rebinds pipeline, both descriptor sets, and push constants" );

	// Masked draw with different mask, same image -> only set 1
	d = pass.PrepareDraw( pipeMask, layoutMask, setImgB, setMaskB, true, tx43, false, false );
	Expect( !d.bindViewportScissor && !d.bindPipeline && !d.bindDescriptorSet0 &&
		d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"mask-only change only rebinds descriptor set 1" );

	// Masked draw with different image, same mask -> only set 0
	d = pass.PrepareDraw( pipeMask, layoutMask, setImgA, setMaskB, true, tx43, false, false );
	Expect( !d.bindViewportScissor && !d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"masked image-only change only rebinds descriptor set 0" );

	// Masked draw changing both image and mask on same pipeline -> both sets
	d = pass.PrepareDraw( pipeMask, layoutMask, setImgB, setMaskA, true, tx43, false, false );
	Expect( !d.bindViewportScissor && !d.bindPipeline && d.bindDescriptorSet0 &&
		d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"masked image+mask change rebinds both descriptor sets" );

	// Masked blend-only change within layoutMask -> pipeline only
	d = pass.PrepareDraw( pipeMaskAdd, layoutMask, setImgB, setMaskA, true, tx43, false, false );
	Expect( !d.bindViewportScissor && d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"masked blend change within layoutMask only rebinds pipeline" );

	// Switch back to unmasked layout with the SAME makeAlpha (true) as before masking ->
	// isolates layout-switch push-constant invalidation (must still re-push)
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx43, true, true );
	Expect( !d.bindViewportScissor && d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"returning from mask layout with same makeAlpha still re-pushes constants and set 0" );

	// Same-layout transition from hasMakeAlpha=false to hasMakeAlpha=true with same
	// transformX and makeAlpha=false must re-push the mode vec4
	pass.Reset();
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgA, 0, false, tx169, false, false );
	Expect( d.pushConstants, "initial push without makeAlpha" );
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgA, 0, false, tx169, false, true );
	Expect( !d.bindViewportScissor && !d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"same-layout hasMakeAlpha false->true re-pushes mode constants" );

	// Reset (e.g. after DrawPostProcessGlow or DrawView) forces full rebind
	pass.Reset();
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx169, false, true );
	Expect( d.bindViewportScissor && d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && d.bindVertexBuffer,
		"Reset forces full rebind on next draw" );

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: Vulkan GUI batch keys, alignment, and pass state tracking verified\n" );
	return 0;
}
