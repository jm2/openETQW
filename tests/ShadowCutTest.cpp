// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: ShadowCutTest.cpp
ShadowCut_HeightRange (src/renderer/ShadowCut.h, #475): the lowest and highest
world z of a model-space box, against its eight transformed corners'.
===========================================================================
*/

#include "ShadowCut.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

static void Check( const char* what, const float mins[ 3 ], const float maxs[ 3 ], const float m[ 16 ] ) {
	float lowest = 1e30f;
	float highest = -1e30f;
	for ( int corner = 0; corner < 8; ++corner ) {
		const float x = ( corner & 1 ) ? maxs[ 0 ] : mins[ 0 ];
		const float y = ( corner & 2 ) ? maxs[ 1 ] : mins[ 1 ];
		const float z = ( corner & 4 ) ? maxs[ 2 ] : mins[ 2 ];
		const float worldZ = m[ 2 ] * x + m[ 6 ] * y + m[ 10 ] * z + m[ 14 ];
		lowest = std::fmin( lowest, worldZ );
		highest = std::fmax( highest, worldZ );
	}
	float gotLowest, gotHighest;
	ShadowCut_HeightRange( mins, maxs, m, gotLowest, gotHighest );
	if ( std::fabs( gotLowest - lowest ) > 0.001f || std::fabs( gotHighest - highest ) > 0.001f ) {
		std::printf( "FAIL: %s: %f to %f, expected %f to %f\n", what, gotLowest, gotHighest, lowest, highest );
		failures++;
	}
}

int main() {
	const float mins[ 3 ] = { -10.0f, -20.0f, -5.0f };
	const float maxs[ 3 ] = { 30.0f, 8.0f, 60.0f };

	const float identity[ 16 ] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	Check( "identity", mins, maxs, identity );

	const float moved[ 16 ] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 500, -300, 1480, 1 };
	Check( "moved", mins, maxs, moved );

	// upside down: the box's top is its lowest point
	const float flipped[ 16 ] = { 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0, 0, 0, 100, 1 };
	Check( "upside down", mins, maxs, flipped );

	// on its side: model x points down
	const float side[ 16 ] = { 0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 7, 8, 9, 1 };
	Check( "on its side", mins, maxs, side );

	// pitched and rolled
	const float c = std::cos( 0.7f ), s = std::sin( 0.7f );
	const float tilted[ 16 ] = { c, s * s, -s * c, 0, 0, c, s, 0, s, -s * c, c * c, 0, -40, 12, 900, 1 };
	Check( "tilted", mins, maxs, tilted );

	if ( failures == 0 ) {
		std::printf( "shadow-cut: all checks passed\n" );
		return 0;
	}
	return 1;
}
