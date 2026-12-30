// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: VulkanLightingPassStateTest.cpp
Tests src/renderer/VulkanLightingPassState.h (#475): redundant Vulkan bind
suppression and spec-required invalidation across shadow, ambient, dynamic
interaction, static-cull fallback, skinned, and fog passes.
===========================================================================
*/

#include "VulkanLightingPassState.h"

#include <cstdio>

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

int main() {
	sdVulkanLightingPassState s;
	const sdVulkanLightingViewport vpWorld = { 0.0f, 1080.0f, 1920.0f, -1080.0f, 0.0f, 1.0f };
	const sdVulkanLightingViewport vpWeapon = { 0.0f, 1080.0f, 1920.0f, -1080.0f, 0.0f, 0.3f };
	const sdVulkanLightingScissor scFull = { 0, 0, 1920, 1080 };
	const sdVulkanLightingScissor scLight = { 100, 100, 400, 300 };

	const std::uint64_t pipeShadowFail = 10;
	const std::uint64_t pipeShadowPass = 11;
	const std::uint64_t pipeInteract = 20;
	const std::uint64_t pipeInteractSkinned = 21;
	const std::uint64_t pipeAmbientCube = 30;
	const std::uint64_t pipeStaticFallback = 40;
	const std::uint64_t layoutGui = 100;
	const std::uint64_t layoutFrontEnd = 200;
	const std::uint64_t setA = 1001, setB = 1002, setJoints = 2001;
	const std::uint64_t vbA = 3001, vbB = 3002, wbA = 4001;
	const std::uint64_t ibA = 5001, ibB = 5002;
	const std::uint32_t cullBack = 2, cullFront = 1;

	// 1. First shadow draw emits everything relevant to shadows
	sdVulkanLightingDrawDelta d = s.PrepareShadowDraw(
		vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbA, 0, ibA, 0 );
	Expect( d.bindViewport && d.bindScissor && d.bindDepthBias && d.bindPipeline &&
		!d.bindCullMode && !d.bindDescriptorSet0 && !d.bindDescriptorSet1 &&
		d.bindVertexBuffer0 && !d.bindVertexBuffer1 && d.bindIndexBuffer,
		"first shadow draw emits full shadow state" );

	// 2. Second shadow draw with same pipeline/vp/sc/bias, new mesh -> only VB0 + IB
	d = s.PrepareShadowDraw(
		vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbB, 64, ibB, 32 );
	Expect( !d.bindViewport && !d.bindScissor && !d.bindDepthBias && !d.bindPipeline &&
		d.bindVertexBuffer0 && d.bindIndexBuffer,
		"second shadow draw skips vp/sc/bias/pipeline" );

	// 3. Switching shadow pass/fail pipeline rebinds pipeline only
	d = s.PrepareShadowDraw(
		vpWorld, scLight, -2.0f, 1.5f, pipeShadowPass, layoutGui, vbB, 64, ibB, 32 );
	Expect( !d.bindViewport && !d.bindScissor && !d.bindDepthBias && d.bindPipeline &&
		!d.bindVertexBuffer0 && !d.bindIndexBuffer,
		"shadow pass->fail only rebinds pipeline" );

	// 4. Interaction after shadow: bias changes to 0, pipeline changes, dynamic cull MUST emit!
	d = s.PrepareInteractionDraw(
		vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( !d.bindViewport && !d.bindScissor && d.bindDepthBias && d.bindPipeline &&
		d.bindCullMode && d.bindDescriptorSet0 && !d.bindDescriptorSet1 &&
		d.bindVertexBuffer0 && !d.bindVertexBuffer1 && d.bindIndexBuffer,
		"interaction after shadow rebinds bias, pipeline, cullMode, set0, buffers" );

	// 5. Identical interaction draw emits zero binds
	d = s.PrepareInteractionDraw(
		vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( !d.bindViewport && !d.bindScissor && !d.bindDepthBias && !d.bindPipeline &&
		!d.bindCullMode && !d.bindDescriptorSet0 && !d.bindDescriptorSet1 &&
		!d.bindVertexBuffer0 && !d.bindVertexBuffer1 && !d.bindIndexBuffer,
		"identical interaction draw emits zero state binds" );

	// 6. Same pipeline/vp/sc/bias/cull, different material set0 & mesh -> only set0 + VB0 + IB
	d = s.PrepareInteractionDraw(
		vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
		setB, false, 0, 0, vbB, 128, false, 0, 0, ibB, 64 );
	Expect( !d.bindViewport && !d.bindScissor && !d.bindDepthBias && !d.bindPipeline &&
		!d.bindCullMode && d.bindDescriptorSet0 && !d.bindDescriptorSet1 &&
		d.bindVertexBuffer0 && !d.bindVertexBuffer1 && d.bindIndexBuffer,
		"material+mesh change skips vp/sc/bias/pipeline/cull" );

	// 7. Skinned interaction on same layout: binds pipeline, set1 (joints), VB1 (weights)
	d = s.PrepareInteractionDraw(
		vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
		setB, true, setJoints, 256, vbB, 128, true, wbA, 0, ibB, 64 );
	Expect( !d.bindViewport && !d.bindScissor && !d.bindDepthBias && d.bindPipeline &&
		!d.bindCullMode && !d.bindDescriptorSet0 && d.bindDescriptorSet1 &&
		!d.bindVertexBuffer0 && d.bindVertexBuffer1 && !d.bindIndexBuffer,
		"skinned interaction on same layout preserves set0/cull/vb0/ib" );

	// 8. Second skinned draw with new joint dynamic offset -> only set1 rebinds
	d = s.PrepareInteractionDraw(
		vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
		setB, true, setJoints, 512, vbB, 128, true, wbA, 0, ibB, 64 );
	Expect( !d.bindPipeline && !d.bindDescriptorSet0 && d.bindDescriptorSet1 &&
		!d.bindVertexBuffer0 && !d.bindVertexBuffer1 && !d.bindIndexBuffer,
		"new joint dynamic offset only rebinds set1" );

	// 9. Switching pipeline layout (guiPipelineLayout -> frontEndPipelineLayout) MUST invalidate set0 & set1
	d = s.PrepareInteractionDraw(
		vpWorld, scFull, 0.0f, 0.0f, pipeAmbientCube, layoutFrontEnd, true, cullBack,
		setB, true, setJoints, 512, vbB, 128, true, wbA, 0, ibB, 64 );
	Expect( d.bindScissor && d.bindPipeline && !d.bindCullMode &&
		d.bindDescriptorSet0 && d.bindDescriptorSet1,
		"layout switch invalidates both set0 and set1" );

	// 10. Static-cull fallback pipeline clears cullModeValid so next dynamic-cull draw MUST re-emit cullMode
	d = s.PrepareInteractionDraw(
		vpWorld, scFull, 0.0f, 0.0f, pipeStaticFallback, layoutGui, false, cullBack,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( d.bindPipeline && !d.bindCullMode && d.bindDescriptorSet0,
		"static-cull fallback skips CmdSetCullMode" );
	d = s.PrepareInteractionDraw(
		vpWorld, scFull, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( d.bindPipeline && d.bindCullMode && !d.bindDescriptorSet0,
		"dynamic-cull pipeline after static-cull fallback MUST re-emit CmdSetCullMode" );

	// 11. Weapon viewport + front cull change
	d = s.PrepareInteractionDraw(
		vpWeapon, scFull, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullFront,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( d.bindViewport && !d.bindScissor && !d.bindPipeline && d.bindCullMode,
		"weapon viewport + cull change only rebinds viewport and cull" );

	// 12. InvalidateViewport forces only viewport rebind
	s.InvalidateViewport();
	d = s.PrepareInteractionDraw(
		vpWeapon, scFull, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullFront,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( d.bindViewport && !d.bindScissor && !d.bindPipeline && !d.bindCullMode &&
		!d.bindDescriptorSet0 && !d.bindVertexBuffer0 && !d.bindIndexBuffer,
		"InvalidateViewport forces only viewport rebind" );

	// 13. Shadow draw after dynamic-cull interaction invalidates cullMode for the next interaction
	d = s.PrepareShadowDraw(
		vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbA, 0, ibA, 0 );
	Expect( d.bindViewport && d.bindScissor && d.bindDepthBias && d.bindPipeline,
		"shadow draw after interaction updates vp/sc/bias/pipeline" );
	d = s.PrepareInteractionDraw(
		vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullFront,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( d.bindDepthBias && d.bindPipeline && d.bindCullMode,
		"interaction after shadow re-emits CmdSetCullMode even when cull mode value matches prior interaction" );

	// 14. Reset forces full rebind
	s.Reset();
	d = s.PrepareInteractionDraw(
		vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullFront,
		setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 );
	Expect( d.bindViewport && d.bindScissor && d.bindDepthBias && d.bindPipeline &&
		d.bindCullMode && d.bindDescriptorSet0 && d.bindVertexBuffer0 && d.bindIndexBuffer,
		"Reset forces full rebind" );

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: Vulkan raster lighting pass state tracking verified\n" );
	return 0;
}
