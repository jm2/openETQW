// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: SurfaceBoundsTest.cpp
R_DrawVertBounds (src/renderer/SurfaceBounds.h, #478): the bounds of a surface's
vertices, which the CPU-skinned MD5 surfaces, the deferred MD5 meshes and the binary
MD5 meshes take (src/renderer/Model.cpp; surface-bounds-sites checks that they do).
They grew their bounds with idBounds += idVec3, which moves the bounds instead of
adding the point, so a surface built from any vertices was left with cleared bounds.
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

	if ( failures == 0 ) {
		std::printf( "surface-bounds: all checks passed\n" );
		return 0;
	}
	return 1;
}
