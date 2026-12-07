// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: ShadowCutTest.cpp
ShadowCutMap (src/renderer/ShadowCut.h, #475): no lit point in a caster's
shadow may be below the z it gives the caster, whatever the boxes and the
light; and it must not simply give the lowest of everything.  ShadowScreen:
how much of the screen a shadow covers.
===========================================================================
*/

#include "ShadowCut.h"

#include <cmath>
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

	// ShadowScreen: an eye at 0, 0, 0 looking along +x, z up, 90 degrees across and down
	{
		const float view[ 16 ] = { 0, 0, 1, 1,  -1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 0, 0 };
		const float above[ 3 ] = { 0, 0, 1 };
		const float none = -std::numeric_limits< float >::infinity();
		auto share = [&]( const box_t& box, const float* light, bool parallel, float endZ ) {
			return ShadowScreen::Share( box.mins, box.maxs, light, parallel, endZ, view ); };
		auto near = []( float a, float b ) { return std::fabs( a - b ) < 1e-4f; };
		// 20 by 20 at 100 units away: a tenth of the screen across, and down
		const box_t flat = { { 100, -10, -10 }, { 100, 10, 10 } };
		ShadowScreen::share_t s = share( flat, above, true, 20.0f );
		Expect( near( s.volume, 0.01f ) && near( s.end, 0.01f ), "a box whose shadow has no length" );
		s = share( flat, above, true, -50.0f );
		Expect( near( s.volume, 0.1f * 0.3f ) && near( s.end, 0.0f ), "a shadow straight down, its end edge-on" );
		s = share( flat, above, true, none );
		Expect( near( s.volume, 0.1f * 0.55f ) && near( s.end, 0.0f ), "an endless shadow goes off the screen" );
		// as far below a line as its lamp is above, the shadow is twice as wide
		const box_t line = { { 100, -10, 0 }, { 100, 10, 0 } };
		const float lamp[ 3 ] = { 100, 0, 50 };
		s = share( line, lamp, false, -50.0f );
		Expect( near( s.volume, ( 0.2f + 0.4f ) / 2 * 0.5f / 4 ), "a lamp's shadow widens" );
		const box_t behind = { { -300, -10, -10 }, { -100, 10, 10 } };
		s = share( behind, above, true, none );
		Expect( s.volume == 0.0f && s.end == 0.0f, "behind the eye" );
		const box_t aside = { { 100, 500, -10 }, { 120, 600, 10 } };
		s = share( aside, above, true, none );
		Expect( near( s.volume, 0.0f ) && near( s.end, 0.0f ), "beside the screen" );
		const box_t round = { { -50, -50, -50 }, { 50, 50, 50 } };
		s = share( round, above, true, none );
		Expect( near( s.volume, 1.0f ), "round the eye" );
		// a longer shadow covers no less
		for ( int i = 0; i < 2000; ++i ) {
			box_t box;
			for ( int axis = 0; axis < 3; ++axis ) {
				box.mins[ axis ] = pick( -3000, 3000 );
				box.maxs[ axis ] = box.mins[ axis ] + pick( 0, 600 );
			}
			const bool parallel = ( i & 1 ) != 0;
			const float sun[ 3 ] = { pick( -1, 1 ), pick( -1, 1 ), pick( 0.1f, 1 ) };
			const float high[ 3 ] = { sun[ 0 ] * 9000, sun[ 1 ] * 9000, sun[ 2 ] * 9000 + 6000 };
			float last = 0.0f;
			for ( const float depth : { 0.0f, 100.0f, 1000.0f, 10000.0f, std::numeric_limits< float >::infinity() } ) {
				s = share( box, parallel ? sun : high, parallel, box.mins[ 2 ] - depth );
				Expect( s.volume >= last - 1e-3f && s.volume <= 1.0001f && s.end <= s.volume + 1e-3f, "a longer shadow covers no less" );
				last = s.volume;
			}
		}
	}

	if ( failures == 0 ) {
		std::printf( "shadow-cut: all checks passed (%d shadowed points)\n", inShadow );
		return 0;
	}
	return 1;
}
