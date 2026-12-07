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

	// the same with the ground as a ShadowReceiverGrid: hills, cliffs and a floor
	int onGround = 0, tight = 0;
	for ( int world = 0; world < 60; ++world ) {
		const float sun[ 3 ] = { pick( -90000, 90000 ), pick( -90000, 90000 ), pick( 60000, 120000 ) };
		const bool parallel = ( world & 1 ) != 0;
		const float step = world % 5 == 0 ? pick( 800, 1200 ) : pick( 40, 400 ), wave = pick( 400, 3000 ), size = pick( 0, 1500 );
		const float startX = pick( -30000, 30000 ), startY = pick( -30000, 30000 );
		auto ground = [&]( float x, float y ) { return size * ( std::sin( x / wave ) + std::cos( y / wave * 0.7f ) ) + ( x > 1000 ? 600.0f : 0.0f ); };
		std::vector< float > points;	// nine a triangle
		const int cells = 24;
		for ( int y = 0; y < cells; ++y ) {
			for ( int x = 0; x < cells; ++x ) {
				const float left = startX + x * step, right = startX + ( x + 1 ) * step;
				const float bottom = startY + y * step, top = startY + ( y + 1 ) * step;
				const float px[ 4 ] = { left, right, left, right };
				const float py[ 4 ] = { bottom, bottom, top, top };
				for ( const int corner : { 0, 1, 2, 2, 1, 3 } ) {
					points.insert( points.end(), { px[ corner ], py[ corner ], ground( px[ corner ], py[ corner ] ) } );
				}
			}
		}
		for ( int i = 0; i < 40; ++i ) {
			// a wall, then a sliver
			const float x = startX + pick( 0, cells * step ), y = startY + pick( 0, cells * step ), z = ground( x, y );
			const float alongX = pick( -1000, 1000 ), alongY = pick( -1000, 1000 ), up = pick( -400, 400 ), thin = pick( 0, 0.02f );
			points.insert( points.end(), { x, y, z, x + alongX, y + alongY, z + up, x + alongX * 0.5f, y + alongY * 0.5f, z + 300.0f } );
			points.insert( points.end(), { x, y, z, x + alongX, y + alongY, z + up, x + alongX * 0.5f + thin, y + alongY * 0.5f - thin, z + up * 0.5f + thin } );
		}
		float mins[ 3 ] = { 1e30f, 1e30f, 1e30f }, maxs[ 3 ] = { -1e30f, -1e30f, -1e30f };
		for ( size_t i = 0; i < points.size(); ++i ) {
			mins[ i % 3 ] = std::min( mins[ i % 3 ], points[ i ] );
			maxs[ i % 3 ] = std::max( maxs[ i % 3 ], points[ i ] );
		}
		ShadowReceiverGrid grid;
		grid.Begin( mins, maxs );
		for ( size_t i = 0; i < points.size(); i += 9 ) {
			grid.AddTriangle( &points[ i ], &points[ i + 3 ], &points[ i + 6 ] );
		}
		ShadowCutMap map;
		if ( parallel ) {
			map.BeginParallel( sun );
		} else {
			map.Begin( sun );
		}
		Expect( map.AddReceiver( grid ), "the sun is above the ground" );
		for ( int i = 0; i < 2000; ++i ) {
			// a point of the ground, and a caster on its way to the light
			// (the last 80 are the walls and slivers)
			const size_t triangles = points.size() / 9;
			const size_t triangle = ( i & 1 ? triangles - 1 - random() % 80 : random() % triangles ) * 9;
			const float u = pick( 0, 1 ), v = pick( 0, 1 - u ), above = pick( 0, 400 );
			float point[ 3 ];
			for ( int axis = 0; axis < 3; ++axis ) {
				point[ axis ] = points[ triangle + axis ] + u * ( points[ triangle + 3 + axis ] - points[ triangle + axis ] ) +
					v * ( points[ triangle + 6 + axis ] - points[ triangle + axis ] );
			}
			const float share = parallel ? above / sun[ 2 ] : above / ( sun[ 2 ] - point[ 2 ] );
			box_t caster;
			for ( int axis = 0; axis < 3; ++axis ) {
				const float at = point[ axis ] + ( parallel ? sun[ axis ] : sun[ axis ] - point[ axis ] ) * share;
				caster.mins[ axis ] = at - pick( 0, 100 );
				caster.maxs[ axis ] = at + pick( 0, 100 );
			}
			float lowest;
			Expect( map.LowestInShadow( caster.mins, caster.maxs, lowest ), "the sun is above every caster" );
			onGround++;
			tight += lowest > mins[ 2 ] + 100.0f;
			if ( point[ 2 ] < lowest ) {
				std::printf( "FAIL: shadowed ground at z %f, below %f\n", point[ 2 ], lowest );
				failures++;
			}
		}
	}
	Expect( tight > onGround / 2, "a caster on a hill is not given the lowest ground" );
	// a sliver alone, whose plane is mostly rounding
	for ( int i = 0; i < 20000; ++i ) {
		const float sun[ 3 ] = { pick( -0.6f, 0.6f ), pick( -0.6f, 0.6f ), 1.0f };
		const float a[ 3 ] = { pick( -30000, 30000 ), pick( -30000, 30000 ), pick( -3000, 3000 ) };
		const float b[ 3 ] = { a[ 0 ] + pick( -3000, 3000 ), a[ 1 ] + pick( -3000, 3000 ), a[ 2 ] + pick( -800, 800 ) };
		float c[ 3 ], mins[ 3 ], maxs[ 3 ], point[ 3 ];
		const float along = pick( 0, 1 ), at = pick( 0, 1 );
		for ( int axis = 0; axis < 3; ++axis ) {
			c[ axis ] = a[ axis ] + ( b[ axis ] - a[ axis ] ) * along + pick( -0.004f, 0.004f );
			mins[ axis ] = std::min( std::min( a[ axis ], b[ axis ] ), c[ axis ] );
			maxs[ axis ] = std::max( std::max( a[ axis ], b[ axis ] ), c[ axis ] );
			point[ axis ] = a[ axis ] + ( b[ axis ] - a[ axis ] ) * at;
		}
		ShadowReceiverGrid grid;
		grid.Begin( mins, maxs );
		grid.AddTriangle( a, b, c );
		ShadowCutMap map;
		map.BeginParallel( sun );
		const float casterMins[ 3 ] = { point[ 0 ] + sun[ 0 ] * 100 - 5, point[ 1 ] + sun[ 1 ] * 100 - 5, point[ 2 ] + 95 };
		const float casterMaxs[ 3 ] = { casterMins[ 0 ] + 10, casterMins[ 1 ] + 10, casterMins[ 2 ] + 10 };
		float lowest;
		Expect( map.AddReceiver( grid ) && map.LowestInShadow( casterMins, casterMaxs, lowest ) && lowest <= point[ 2 ] + 1.0f, "a sliver in shadow" );
	}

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
		std::printf( "shadow-cut: all checks passed (%d shadowed points, %d on the ground)\n", inShadow, onGround );
		return 0;
	}
	return 1;
}
