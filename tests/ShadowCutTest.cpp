// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: ShadowCutTest.cpp
ShadowCutMap (src/renderer/ShadowCut.h, #475): no lit point in a caster's
shadow may be below the z it gives the caster, whatever the boxes and the
light; and it must not simply give the lowest of everything.
===========================================================================
*/

#include "ShadowCut.h"

#include <cstdio>
#include <limits>
#include <random>

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

struct box_t { float mins[ 3 ], maxs[ 3 ]; };

int main() {
	// a caster over high ground, with low ground far away
	{
		const float sun[ 3 ] = { 41825.0f, -34868.0f, 95029.0f };
		const box_t near = { { -2000, -2000, 900 }, { 2000, 2000, 1000 } };
		const box_t far = { { 15000, 15000, -2500 }, { 19000, 19000, -2000 } };
		const box_t caster = { { 0, 0, 1000 }, { 300, 300, 1400 } };
		const box_t farCaster = { { 17000, 17000, -2000 }, { 17300, 17300, -1500 } };
		const box_t aside = { { -30000, 0, 1000 }, { -29700, 300, 1400 } };
		ShadowCutMap map;
		map.Begin( sun );
		Expect( map.AddReceiver( near.mins, near.maxs ) && map.AddReceiver( far.mins, far.maxs ), "the sun is above the ground" );
		map.Finish();
		float lowest;
		Expect( map.LowestInShadow( caster.mins, caster.maxs, lowest ) && lowest == 900.0f, "the caster's own ground" );
		Expect( map.LowestInShadow( farCaster.mins, farCaster.maxs, lowest ) && lowest == -2500.0f, "the low ground's caster" );
		Expect( map.LowestInShadow( aside.mins, aside.maxs, lowest ) && lowest == ShadowCutMap::Nothing(), "nothing lit in the shadow" );
	}
	// a light beside or below the box
	{
		const float lamp[ 3 ] = { 0, 0, 500 };
		const box_t ground = { { -100, -100, 0 }, { 100, 100, 10 } };
		ShadowCutMap map;
		map.Begin( lamp );
		Expect( !map.AddReceiver( ground.mins, ground.maxs ), "a low light has no map" );
		map.Finish();
		float lowest;
		Expect( !map.LowestInShadow( ground.mins, ground.maxs, lowest ), "a low light's caster is refused" );
		const float level[ 3 ] = { 1, 0, 0 };
		map.BeginParallel( level );
		Expect( !map.AddReceiver( ground.mins, ground.maxs ), "level rays have no map" );
	}
	// a box with no end
	{
		const float sun[ 3 ] = { 0.3f, 0.2f, 1.0f };
		const box_t endless = { { -100, -100, -100 }, { std::numeric_limits< float >::infinity(), 100, 100 } };
		ShadowCutMap map;
		map.BeginParallel( sun );
		Expect( !map.AddReceiver( endless.mins, endless.maxs ), "an infinite box is refused" );
	}
	// random worlds: follow rays from the light through a caster, past it into a receiver
	std::mt19937 random( 475 );
	auto pick = [&]( float low, float high ) { return std::uniform_real_distribution< float >( low, high )( random ); };
	int inShadow = 0;
	for ( int world = 0; world < 200; ++world ) {
		// a light at a point, then parallel rays from that way
		const float sun[ 3 ] = { pick( -90000, 90000 ), pick( -90000, 90000 ), pick( 30000, 120000 ) };
		const bool parallel = ( world & 1 ) != 0;
		ShadowCutMap map;
		if ( parallel ) {
			map.BeginParallel( sun );
		} else {
			map.Begin( sun );
		}
		box_t receivers[ 60 ], casters[ 20 ];
		auto fill = [&]( box_t& box, float size, float height ) {
			for ( int i = 0; i < 3; ++i ) {
				box.mins[ i ] = i < 2 ? pick( -16000, 16000 ) : pick( -3000, 6000 );
				box.maxs[ i ] = box.mins[ i ] + ( i < 2 ? pick( 1, size ) : pick( 0, height ) );
			}
		};
		for ( box_t& box : receivers ) {
			fill( box, 4000, 1500 );
			Expect( map.AddReceiver( box.mins, box.maxs ), "the sun is above every box" );
		}
		map.Finish();
		for ( box_t& caster : casters ) {
			fill( caster, 2500, 2000 );
			float lowest;
			Expect( map.LowestInShadow( caster.mins, caster.maxs, lowest ), "the sun is above every caster" );
			for ( int ray = 0; ray < 400; ++ray ) {
				// a lit point, and whether the caster's box is on its way to the light
				const box_t& box = receivers[ random() % 60 ];
				float point[ 3 ];
				for ( int i = 0; i < 3; ++i ) {
					point[ i ] = pick( box.mins[ i ], box.maxs[ i ] );
				}
				float enter = 0.0f, leave = 1.0f;
				for ( int i = 0; i < 3; ++i ) {
					const float step = parallel ? sun[ i ] : sun[ i ] - point[ i ];
					float a = ( caster.mins[ i ] - point[ i ] ) / step, b = ( caster.maxs[ i ] - point[ i ] ) / step;
					enter = std::max( enter, std::min( a, b ) );
					leave = std::min( leave, std::max( a, b ) );
				}
				if ( enter <= leave ) {
					inShadow++;
					if ( point[ 2 ] < lowest ) {
						std::printf( "FAIL: a shadowed point at z %f, below %f\n", point[ 2 ], lowest );
						failures++;
					}
				}
			}
		}
	}
	Expect( inShadow > 1000, "the random worlds have shadowed points" );

	if ( failures == 0 ) {
		std::printf( "shadow-cut: all checks passed (%d shadowed points)\n", inShadow );
		return 0;
	}
	return 1;
}
