// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: SurfaceBoundsTest.cpp
src/renderer/SurfaceBounds.h (#478), which src/renderer/Model.cpp takes for the MD5
surfaces' bounds (surface-bounds-sites checks that it does):
- R_DrawVertBounds, the bounds of a surface's vertices: the binary and deferred MD5
  meshes' at load, the CPU-skinned surfaces' each frame. They grew their bounds with
  idBounds += idVec3, which moves the bounds instead of adding the point, so a surface
  built from any vertices was left with cleared bounds.
- R_DynamicSurfaceBounds, which bounds an animated model's snapshot takes for each
  surface: CPU-skinned, its posed vertices'; GPU-skinned, the entity's, or cleared (never
  culled) when there are none, as its bind-pose vertices need not hold the posed mesh;
  unposed, the entity's, or its load bounds.
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "SurfaceBounds.h"

#include <cstdio>

// Globals idLib refers to; nothing here calls through them
idCommon * common = NULL;
idSys * sys = NULL;
idDeclManager * declManager = NULL;
idCVar * idCVar::staticVars = NULL;
idCVarSystem * cvarSystem = NULL;
idFileSystem * fileSystem = NULL;

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

static bool Same( const idVec3& a, const idVec3& b ) {
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

static void Report( const char* what, const idBounds& bounds ) {
	std::printf( "  %s: (%g %g %g) to (%g %g %g)%s\n", what,
		bounds[ 0 ].x, bounds[ 0 ].y, bounds[ 0 ].z, bounds[ 1 ].x, bounds[ 1 ].y, bounds[ 1 ].z,
		bounds.IsCleared() ? ", cleared" : "" );
}

static bool SameBounds( const idBounds& a, const idBounds& b ) {
	return Same( a[ 0 ], b[ 0 ] ) && Same( a[ 1 ], b[ 1 ] );
}

static void SetVerts( idDrawVert* verts, const idVec3* points, int count ) {
	for ( int i = 0; i < count; i++ ) {
		verts[ i ].Clear();
		verts[ i ].xyz = points[ i ];
	}
}

int main() {
	idDrawVert verts[ 4 ];

	{
		// a surface built from three points has their bounds
		const idVec3 points[ 3 ] = { idVec3( 1.0f, 2.0f, 3.0f ), idVec3( -4.0f, 5.0f, 0.5f ), idVec3( 2.0f, -6.0f, 7.0f ) };
		SetVerts( verts, points, 3 );
		const idBounds bounds = R_DrawVertBounds( verts, 3 );
		Report( "three points", bounds );
		Expect( !bounds.IsCleared(), "three points: the bounds are not cleared" );
		Expect( Same( bounds[ 0 ], idVec3( -4.0f, -6.0f, 0.5f ) ), "three points: the smallest x, y and z" );
		Expect( Same( bounds[ 1 ], idVec3( 2.0f, 5.0f, 7.0f ) ), "three points: the largest x, y and z" );
		for ( int i = 0; i < 3; i++ ) {
			Expect( bounds.ContainsPoint( points[ i ] ), "three points: each point is inside" );
		}
	}
	{
		// a mesh thousands of units from the origin (where += left a cleared box cleared)
		const idVec3 points[ 4 ] = { idVec3( 10600.0f, -10824.0f, 1480.5f ), idVec3( 10664.0f, -10800.0f, 1544.0f ),
			idVec3( 10610.0f, -10900.0f, 1400.0f ), idVec3( 10632.0f, -10850.0f, 1490.0f ) };
		SetVerts( verts, points, 4 );
		const idBounds bounds = R_DrawVertBounds( verts, 4 );
		Report( "far from the origin", bounds );
		Expect( Same( bounds[ 0 ], idVec3( 10600.0f, -10900.0f, 1400.0f ) ) &&
			Same( bounds[ 1 ], idVec3( 10664.0f, -10800.0f, 1544.0f ) ), "far from the origin: the points' bounds" );
	}
	{
		// one vertex: a box of no size at the point, which is still a box
		const idVec3 point( -3.0f, 0.0f, 9.0f );
		SetVerts( verts, &point, 1 );
		const idBounds bounds = R_DrawVertBounds( verts, 1 );
		Report( "one point", bounds );
		Expect( !bounds.IsCleared() && Same( bounds[ 0 ], point ) && Same( bounds[ 1 ], point ),
			"one point: the box is the point" );
	}
	{
		// only the vertices counted are bounded
		const idVec3 points[ 3 ] = { idVec3( 0.0f, 0.0f, 0.0f ), idVec3( 1.0f, 1.0f, 1.0f ), idVec3( 100.0f, 100.0f, 100.0f ) };
		SetVerts( verts, points, 3 );
		const idBounds bounds = R_DrawVertBounds( verts, 2 );
		Expect( Same( bounds[ 1 ], idVec3( 1.0f, 1.0f, 1.0f ) ), "a vertex past the count is left out" );
	}
	{
		// no vertices, no extent
		Expect( R_DrawVertBounds( NULL, 0 ).IsCleared(), "no vertices: cleared bounds" );
		Expect( R_DrawVertBounds( verts, -1 ).IsCleared(), "a negative count: cleared bounds" );
	}

	{
		// R_DynamicSurfaceBounds, each pose with and without the entity's bounds. The
		// snapshot's vertices, the load bounds and the entity's bounds all differ, so each
		// answer says which one was taken.
		const idVec3 posed[ 3 ] = { idVec3( 30.0f, 0.0f, 0.0f ), idVec3( 40.0f, 10.0f, 5.0f ), idVec3( 35.0f, -5.0f, 60.0f ) };
		SetVerts( verts, posed, 3 );
		const idBounds posedBounds( idVec3( 30.0f, -5.0f, 0.0f ), idVec3( 40.0f, 10.0f, 60.0f ) );
		const idBounds loadBounds( idVec3( -8.0f, -8.0f, 0.0f ), idVec3( 8.0f, 8.0f, 72.0f ) );
		const idBounds entityBounds( idVec3( -64.0f, -64.0f, -16.0f ), idVec3( 64.0f, 64.0f, 96.0f ) );
		idBounds noEntityBounds;
		noEntityBounds.Clear();

		idBounds bounds = R_DynamicSurfaceBounds( DSP_CPU_SKINNED, entityBounds, verts, 3, loadBounds );
		Report( "CPU-skinned, entity bounds", bounds );
		Expect( SameBounds( bounds, posedBounds ), "CPU-skinned with the entity's bounds: its posed vertices' bounds" );
		bounds = R_DynamicSurfaceBounds( DSP_CPU_SKINNED, noEntityBounds, verts, 3, loadBounds );
		Report( "CPU-skinned, no entity bounds", bounds );
		Expect( SameBounds( bounds, posedBounds ), "CPU-skinned without the entity's bounds: its posed vertices' bounds" );

		bounds = R_DynamicSurfaceBounds( DSP_GPU_SKINNED, entityBounds, verts, 3, loadBounds );
		Report( "GPU-skinned, entity bounds", bounds );
		Expect( SameBounds( bounds, entityBounds ), "GPU-skinned with the entity's bounds: the entity's bounds" );
		bounds = R_DynamicSurfaceBounds( DSP_GPU_SKINNED, noEntityBounds, verts, 3, loadBounds );
		Report( "GPU-skinned, no entity bounds", bounds );
		Expect( bounds.IsCleared(),
			"GPU-skinned without the entity's bounds: cleared, not the bind pose's load bounds or vertices" );

		bounds = R_DynamicSurfaceBounds( DSP_UNPOSED, entityBounds, verts, 3, loadBounds );
		Report( "unposed, entity bounds", bounds );
		Expect( SameBounds( bounds, entityBounds ), "unposed with the entity's bounds: the entity's bounds" );
		bounds = R_DynamicSurfaceBounds( DSP_UNPOSED, noEntityBounds, verts, 3, loadBounds );
		Report( "unposed, no entity bounds", bounds );
		Expect( SameBounds( bounds, loadBounds ), "unposed without the entity's bounds: its load bounds" );
	}

	if ( failures == 0 ) {
		std::printf( "surface-bounds: all checks passed\n" );
		return 0;
	}
	return 1;
}
