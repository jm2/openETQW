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

#include <cstdint>
#include <cstdio>

static int failures = 0;

static void ExpectDelta( const sdVulkanLightingDrawDelta& got,
	bool vp, bool sc, bool bias, bool pipe, bool cull,
	bool set0, bool set1, bool vb0, bool vb1, bool ib,
	const char* what ) {
	if ( got.bindViewport != vp || got.bindScissor != sc ||
		got.bindDepthBias != bias || got.bindPipeline != pipe ||
		got.bindCullMode != cull || got.bindDescriptorSet0 != set0 ||
		got.bindDescriptorSet1 != set1 || got.bindVertexBuffer0 != vb0 ||
		got.bindVertexBuffer1 != vb1 || got.bindIndexBuffer != ib ) {
		std::printf(
			"FAIL: %s (got vp=%d sc=%d bias=%d pipe=%d cull=%d set0=%d set1=%d vb0=%d vb1=%d ib=%d; "
			"want vp=%d sc=%d bias=%d pipe=%d cull=%d set0=%d set1=%d vb0=%d vb1=%d ib=%d)\n",
			what,
			got.bindViewport, got.bindScissor, got.bindDepthBias, got.bindPipeline, got.bindCullMode,
			got.bindDescriptorSet0, got.bindDescriptorSet1, got.bindVertexBuffer0, got.bindVertexBuffer1,
			got.bindIndexBuffer,
			vp, sc, bias, pipe, cull, set0, set1, vb0, vb1, ib );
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
	const std::uint64_t pipeInteractUnshadowed = 22;
	const std::uint64_t pipeInteractSkinned = 21;
	const std::uint64_t pipeAmbientCube = 30;
	const std::uint64_t pipeStaticFallback = 40;
	const std::uint64_t layoutGui = 100;
	const std::uint64_t layoutFrontEnd = 200;
	const std::uint64_t setA = 1001, setB = 1002, setJoints = 2001;
	const std::uint64_t vbA = 3001, vbB = 3002, wbA = 4001;
	const std::uint64_t ibA = 5001, ibB = 5002;
	const std::uint32_t cullBack = 2, cullFront = 1;

	// 1. First shadow draw emits full shadow state
	ExpectDelta(
		s.PrepareShadowDraw( vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbA, 0, ibA, 0 ),
		true, true, true, true, false, false, false, true, false, true,
		"first shadow draw emits full shadow state" );

	// 2. Second shadow draw with same pipeline/vp/sc/bias, new mesh -> only VB0 + IB
	ExpectDelta(
		s.PrepareShadowDraw( vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbB, 64, ibB, 32 ),
		false, false, false, false, false, false, false, true, false, true,
		"second shadow draw skips vp/sc/bias/pipeline" );

	// 3. Offset-only VB0 and IB changes (same shared mega-buffer handles, new offsets)
	ExpectDelta(
		s.PrepareShadowDraw( vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbB, 128, ibB, 32 ),
		false, false, false, false, false, false, false, true, false, false,
		"offset-only VB0 change rebinds VB0 only" );
	ExpectDelta(
		s.PrepareShadowDraw( vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbB, 128, ibB, 96 ),
		false, false, false, false, false, false, false, false, false, true,
		"offset-only IB change rebinds IB only" );

	// 4. Switching shadow pass/fail pipeline rebinds pipeline only
	ExpectDelta(
		s.PrepareShadowDraw( vpWorld, scLight, -2.0f, 1.5f, pipeShadowPass, layoutGui, vbB, 128, ibB, 96 ),
		false, false, false, true, false, false, false, false, false, false,
		"shadow pass->fail only rebinds pipeline" );

	// 5. Interaction after shadow: bias changes to 0, pipeline changes, dynamic cull MUST emit
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, false, true, true, true, true, false, true, false, true,
		"interaction after shadow rebinds bias, pipeline, cullMode, set0, buffers" );

	// 6. Identical interaction draw emits zero binds
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, false, false, false, false, false, false, false, false, false,
		"identical interaction draw emits zero state binds" );

	// 7. Same pipeline/vp/sc/bias/cull, different material set0 & mesh -> only set0 + VB0 + IB
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
			setB, false, 0, 0, vbB, 128, false, 0, 0, ibB, 64 ),
		false, false, false, false, false, true, false, true, false, true,
		"material+mesh change skips vp/sc/bias/pipeline/cull" );

	// 8. Skinned interaction on same layout: binds pipeline, set1 (joints), VB1 (weights)
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
			setB, true, setJoints, 256, vbB, 128, true, wbA, 0, ibB, 64 ),
		false, false, false, true, false, false, true, false, true, false,
		"skinned interaction on same layout preserves set0/cull/vb0/ib" );

	// 9. Offset-only VB1 change (same weight buffer handle, new offset)
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
			setB, true, setJoints, 256, vbB, 128, true, wbA, 4096, ibB, 64 ),
		false, false, false, false, false, false, false, false, true, false,
		"offset-only VB1 change rebinds VB1 only" );

	// 10. New joint dynamic offset -> only set1 rebinds
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
			setB, true, setJoints, 512, vbB, 128, true, wbA, 4096, ibB, 64 ),
		false, false, false, false, false, false, true, false, false, false,
		"new joint dynamic offset only rebinds set1" );

	// 11. Interleaved non-skinned draw on same layout preserves set1 and vb1 for next skinned draw
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
			setB, false, 0, 0, vbB, 128, false, 0, 0, ibB, 64 ),
		false, false, false, true, false, false, false, false, false, false,
		"non-skinned draw on same layout only switches pipeline" );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
			setB, true, setJoints, 512, vbB, 128, true, wbA, 4096, ibB, 64 ),
		false, false, false, true, false, false, false, false, false, false,
		"returning to skinned draw on same layout preserves set1 and vb1" );

	// 12. Interleaved non-skinned draw across layout switch invalidates set1 while preserving vb1
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scFull, 0.0f, 0.0f, pipeAmbientCube, layoutFrontEnd, true, cullBack,
			setB, false, 0, 0, vbB, 128, false, 0, 0, ibB, 64 ),
		false, true, false, true, false, true, false, false, false, false,
		"layout switch to frontEnd invalidates set0" );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scFull, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
			setB, true, setJoints, 512, vbB, 128, true, wbA, 4096, ibB, 64 ),
		false, false, false, true, false, true, true, false, false, false,
		"returning from frontEnd to skinned gui layout rebinds set0 and set1 while preserving vb1" );

	// 13. Shadow draw transitioning from frontEnd layout to gui layout invalidates sets 0 and 1
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scFull, 0.0f, 0.0f, pipeAmbientCube, layoutFrontEnd, true, cullBack,
			setA, true, setJoints, 512, vbB, 128, true, wbA, 4096, ibB, 64 ),
		false, false, false, true, false, true, true, false, false, false,
		"bind frontEnd layout with set0 and set1" );
	ExpectDelta(
		s.PrepareShadowDraw( vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbB, 128, ibB, 64 ),
		false, true, true, true, false, false, false, false, false, false,
		"shadow draw after frontEnd switches layout to gui and clears cull/sets" );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
			setA, true, setJoints, 512, vbB, 128, true, wbA, 4096, ibB, 64 ),
		false, false, true, true, true, true, true, false, false, false,
		"gui interaction after frontEnd->shadow rebinds bias, pipe, cull, set0 and set1" );

	// 14. Shadow draw on same gui layout preserves set0/set1 while forcing cullMode re-emit
	ExpectDelta(
		s.PrepareShadowDraw( vpWorld, scLight, -2.0f, 1.5f, pipeShadowFail, layoutGui, vbB, 128, ibB, 64 ),
		false, false, true, true, false, false, false, false, false, false,
		"shadow draw on same gui layout updates bias and pipeline only" );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractSkinned, layoutGui, true, cullBack,
			setA, true, setJoints, 512, vbB, 128, true, wbA, 4096, ibB, 64 ),
		false, false, true, true, true, false, false, false, false, false,
		"same-layout interaction after shadow preserves set0/set1 and re-emits cullMode" );

	// 15. notLitShadowSplit dual-draw path via NotifyDynamicCullPipeline
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractUnshadowed, layoutGui, true, cullBack,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, false, false, true, false, false, false, true, false, true,
		"notLitShadowSplit first draw binds unshadowed pipeline" );
	s.NotifyDynamicCullPipeline( pipeInteract );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteractUnshadowed, layoutGui, true, cullBack,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, false, false, true, false, false, false, false, false, false,
		"after NotifyDynamicCullPipeline(pipeInteract), next unshadowed draw MUST rebind pipeline" );
	s.NotifyDynamicCullPipeline( pipeInteract );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, false, false, false, false, false, false, false, false, false,
		"after NotifyDynamicCullPipeline(pipeInteract), draw with pipeInteract skips pipeline bind" );

	// 16. Consecutive static-cull fallback draws skip CmdSetCullMode and force cull re-emit after
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scFull, 0.0f, 0.0f, pipeStaticFallback, layoutGui, false, cullBack,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, true, false, true, false, false, false, false, false, false,
		"first static-cull fallback skips CmdSetCullMode" );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scFull, 0.0f, 0.0f, pipeStaticFallback, layoutGui, false, cullFront,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, false, false, false, false, false, false, false, false, false,
		"second consecutive static-cull fallback skips both pipeline and CmdSetCullMode" );
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scFull, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullBack,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		false, false, false, true, true, false, false, false, false, false,
		"dynamic-cull pipeline after consecutive static-cull fallbacks MUST re-emit CmdSetCullMode" );

	// 17. Weapon viewport + front cull change + InvalidateViewport
	ExpectDelta(
		s.PrepareInteractionDraw( vpWeapon, scFull, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullFront,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		true, false, false, false, true, false, false, false, false, false,
		"weapon viewport + cull change only rebinds viewport and cull" );
	s.InvalidateViewport();
	ExpectDelta(
		s.PrepareInteractionDraw( vpWeapon, scFull, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullFront,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		true, false, false, false, false, false, false, false, false, false,
		"InvalidateViewport forces only viewport rebind" );

	// 18. Reset forces full rebind
	s.Reset();
	ExpectDelta(
		s.PrepareInteractionDraw( vpWorld, scLight, 0.0f, 0.0f, pipeInteract, layoutGui, true, cullFront,
			setA, false, 0, 0, vbA, 0, false, 0, 0, ibA, 0 ),
		true, true, true, true, true, true, false, true, false, true,
		"Reset forces full rebind" );

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: Vulkan raster lighting pass state tracking verified\n" );
	return 0;
}
