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

	// Batch keys: same (image, mask, blendIndex, makeAlpha) batch together; any difference splits
	int imgA = 0, imgB = 0, maskA = 0, maskB = 0;
	const sdVulkanGuiBatchKey kOpaque( &imgA, NULL, GuiBlendIndex( 0x00 ), false );
	const sdVulkanGuiBatchKey kOpaqueSame( &imgA, NULL, GuiBlendIndex( 0x00 ), false );
	const sdVulkanGuiBatchKey kOpaqueMakeAlpha( &imgA, NULL, GuiBlendIndex( 0x00 ), true );
	const sdVulkanGuiBatchKey kAdd( &imgA, NULL, GuiBlendIndex( 0x20 ), false );
	const sdVulkanGuiBatchKey kOtherImg( &imgB, NULL, GuiBlendIndex( 0x00 ), false );
	const sdVulkanGuiBatchKey kMaskedA( &imgA, &maskA, GuiBlendIndex( 0x65 ), false );
	const sdVulkanGuiBatchKey kMaskedB( &imgA, &maskB, GuiBlendIndex( 0x65 ), false );

	Expect( kOpaque.IsValid() && !kOpaque.IsMasked(), "unmasked key flags" );
	Expect( kMaskedA.IsValid() && kMaskedA.IsMasked(), "masked key flags" );
	Expect( !sdVulkanGuiBatchKey().IsValid(), "default key is invalid" );
	Expect( kOpaque == kOpaqueSame, "matching unmasked keys batch together" );
	Expect( kOpaque != kOpaqueMakeAlpha, "makeAlpha change splits batch" );
	Expect( kOpaque != kAdd, "blend change splits batch" );
	Expect( kOpaque != kOtherImg, "image change splits batch" );
	Expect( kMaskedA != kMaskedB, "mask change splits batch" );

	// Pass state tracker: first draw binds everything
	sdVulkanGuiPassState pass;
	const uint64_t pipeAlpha = 101;
	const uint64_t pipeAdd = 102;
	const uint64_t pipeMask = 201;
	const uint64_t layoutGui = 10;
	const uint64_t layoutMask = 20;
	const uint64_t setImgA = 1001;
	const uint64_t setImgB = 1002;
	const uint64_t setMaskA = 2001;
	const uint64_t setMaskB = 2002;
	const float tx169 = 2.0f / 853.3333f;

	sdVulkanGuiDrawDelta d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgA, 0, false, tx169, false, true );
	Expect( d.bindViewportScissor && d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && d.bindVertexBuffer,
		"first draw emits full state" );

	// Second draw: different image, same pipeline & makeAlpha -> ONLY descriptor set 0
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx169, false, true );
	Expect( !d.bindViewportScissor && !d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"image-only change skips viewport/scissor/pipeline/push/vb" );

	// Third draw: makeAlpha flips on same pipeline & image -> ONLY push constants
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx169, true, true );
	Expect( !d.bindViewportScissor && !d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"makeAlpha flip only re-pushes constants" );

	// Fourth draw: blend mode changes (same guiPipelineLayout) -> pipeline only
	d = pass.PrepareDraw( pipeAdd, layoutGui, setImgB, 0, false, tx169, true, true );
	Expect( !d.bindViewportScissor && d.bindPipeline && !d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"blend change within guiPipelineLayout only rebinds pipeline" );

	// Fifth draw: switch to masked layout -> invalidates sets and push constants, keeps viewport/vb
	d = pass.PrepareDraw( pipeMask, layoutMask, setImgB, setMaskA, true, tx169, false, false );
	Expect( !d.bindViewportScissor && d.bindPipeline && d.bindDescriptorSet0 &&
		d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"switching to mask layout rebinds pipeline, both descriptor sets, and push constants" );

	// Sixth draw: masked draw with different mask, same image -> only set 1
	d = pass.PrepareDraw( pipeMask, layoutMask, setImgB, setMaskB, true, tx169, false, false );
	Expect( !d.bindViewportScissor && !d.bindPipeline && !d.bindDescriptorSet0 &&
		d.bindDescriptorSet1 && !d.pushConstants && !d.bindVertexBuffer,
		"mask-only change only rebinds descriptor set 1" );

	// Seventh draw: switch back to unmasked layout -> invalidates set 0 and push constants
	d = pass.PrepareDraw( pipeAlpha, layoutGui, setImgB, 0, false, tx169, false, true );
	Expect( !d.bindViewportScissor && d.bindPipeline && d.bindDescriptorSet0 &&
		!d.bindDescriptorSet1 && d.pushConstants && !d.bindVertexBuffer,
		"returning from mask layout rebinds pipeline, set 0, and push constants" );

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
