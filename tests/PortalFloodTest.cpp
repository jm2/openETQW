// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: PortalFloodTest.cpp
PortalFlood (src/renderer/PortalFlood.h, #483): nothing that a ray from the
eye through the portals reaches may be hidden, and what no ray reaches is.
===========================================================================
*/

#include "PortalFlood.h"

#include <cstdio>
#include <random>

typedef PortalFlood::vec_t vec_t;
typedef PortalFlood::plane_t plane_t;

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

/*
A grid of rooms, ROOM units a side, on one floor; each pair of neighbours may have a
doorway between them, at a random place in their wall.
*/
static const int GRID = 4;
static const float ROOM = 512.0f;

static int RoomAt( float x, float y ) {
	return static_cast< int >( x / ROOM ) + GRID * static_cast< int >( y / ROOM );
}

struct door_t {
	bool	open;
	float	low, high;		// along the wall
};

struct house_t {
	door_t		east[ GRID * GRID ];		// to the room at x + 1
	door_t		north[ GRID * GRID ];		// to the room at y + 1
	PortalFlood	flood;
};

static void Build( house_t& house, std::mt19937& random ) {
	std::uniform_real_distribution< float > unit( 0.0f, 1.0f );
	house.flood.Clear( GRID * GRID );
	for ( int room = 0; room < GRID * GRID; ++room ) {
		const int x = room % GRID;
		const int y = room / GRID;
		for ( int side = 0; side < 2; ++side ) {
			door_t& door = side == 0 ? house.east[ room ] : house.north[ room ];
			door.open = ( side == 0 ? x : y ) + 1 < GRID && unit( random ) < 0.7f;
			if ( !door.open ) {
				continue;
			}
			door.low = 32.0f + unit( random ) * 300.0f;
			door.high = door.low + 48.0f + unit( random ) * 100.0f;
			const float wall = ( ( side == 0 ? x : y ) + 1 ) * ROOM;
			const float from = ( side == 0 ? y : x ) * ROOM + door.low;
			const float to = ( side == 0 ? y : x ) * ROOM + door.high;
			vec_t points[ 4 ];
			const float along[ 4 ] = { from, from, to, to };
			const float up[ 4 ] = { 0.0f, 128.0f, 128.0f, 0.0f };
			for ( int i = 0; i < 4; ++i ) {
				points[ i ].v[ 0 ] = side == 0 ? wall : along[ i ];
				points[ i ].v[ 1 ] = side == 0 ? along[ i ] : wall;
				points[ i ].v[ 2 ] = up[ i ];
			}
			const int other = side == 0 ? room + 1 : room + GRID;
			// these points are clockwise as seen from `seen`
			const int seen = side == 0 ? other : room;
			const int behind = side == 0 ? room : other;
			// either side may be the front one
			if ( unit( random ) < 0.5f ) {
				std::swap( points[ 1 ], points[ 3 ] );
				Expect( house.flood.AddPortal( behind, seen, points, 4 ), "a portal is added" );
			} else {
				Expect( house.flood.AddPortal( seen, behind, points, 4 ), "a portal is added" );
			}
		}
	}
}

// the rooms a level ray from x, y passes through, up to end; marks what it sees
static void Trace( const house_t& house, float x, float y, float dx, float dy, bool seen[ GRID * GRID ],
		std::vector< vec_t >& points, float end = 1e30f ) {
	int room = RoomAt( x, y );
	for ( int steps = 0; steps < 64; ++steps ) {
		seen[ room ] = true;
		const int rx = room % GRID;
		const int ry = room / GRID;
		const float tx = dx > 0.0f ? ( ( rx + 1 ) * ROOM - x ) / dx : dx < 0.0f ? ( rx * ROOM - x ) / dx : 1e30f;
		const float ty = dy > 0.0f ? ( ( ry + 1 ) * ROOM - y ) / dy : dy < 0.0f ? ( ry * ROOM - y ) / dy : 1e30f;
		const float t = std::min( std::min( tx, ty ), end );
		points.push_back( vec_t{ { x + dx * t * 0.999f, y + dy * t * 0.999f, static_cast< float >( room ) } } );
		if ( t >= end ) return;
		const door_t* door;
		int next;
		float at;
		if ( tx < ty ) {
			next = room + ( dx > 0.0f ? 1 : -1 );
			if ( rx + ( dx > 0.0f ? 1 : -1 ) < 0 || rx + ( dx > 0.0f ? 1 : -1 ) >= GRID ) return;
			door = &house.east[ dx > 0.0f ? room : next ];
			at = y + dy * t - ry * ROOM;
		} else {
			next = room + ( dy > 0.0f ? GRID : -GRID );
			if ( ry + ( dy > 0.0f ? 1 : -1 ) < 0 || ry + ( dy > 0.0f ? 1 : -1 ) >= GRID ) return;
			door = &house.north[ dy > 0.0f ? room : next ];
			at = x + dx * t - rx * ROOM;
		}
		if ( !door->open || at < door->low || at > door->high ) {
			return;
		}
		room = next;
	}
}

int main() {
	const float pi = 3.14159265f;
	std::mt19937 random( 483 );
	std::uniform_real_distribution< float > unit( 0.0f, 1.0f );
	int hiddenRooms = 0, falselySeen = 0, views = 0, notBetween = 0, falselyBetween = 0;
	for ( int trial = 0; trial < 400; ++trial ) {
		house_t house;
		Build( house, random );
		const float x = 1.0f + unit( random ) * ( GRID * ROOM - 2.0f );
		const float y = 1.0f + unit( random ) * ( GRID * ROOM - 2.0f );
		const float yaw = unit( random ) * 2.0f * pi;
		const float half = 0.25f * pi;
		const vec_t eye = { { x, y, 64.0f } };
		// a 90 degree view, as R_SetupViewFrustum's planes: positive outside
		const vec_t normals[ 3 ] = {
			{ { -std::sin( yaw + half ), std::cos( yaw + half ), 0.0f } },
			{ { std::sin( yaw - half ), -std::cos( yaw - half ), 0.0f } },
			{ { -std::cos( yaw ), -std::sin( yaw ), 0.0f } } };
		plane_t planes[ 3 ];
		for ( int i = 0; i < 3; ++i ) {
			planes[ i ].v[ 3 ] = 0.0f;
			for ( int axis = 0; axis < 3; ++axis ) {
				planes[ i ].v[ axis ] = normals[ i ].v[ axis ];
				planes[ i ].v[ 3 ] -= normals[ i ].v[ axis ] * eye.v[ axis ];
			}
		}
		PortalFlood::Sight sight;
		Expect( sight.SeesAll() && sight.AreaVisible( 0 ), "everything is in sight until something looks" );
		house.flood.Look( eye, RoomAt( x, y ), planes, 3, sight );
		Expect( !sight.SeesAll(), "16 rooms are not too many" );
		bool seen[ GRID * GRID ] = { false };
		std::vector< vec_t > points;
		for ( int ray = 0; ray < 2000; ++ray ) {
			const float angle = yaw - half + 2.0f * half * ( ray + 0.5f ) / 2000.0f;
			Trace( house, x, y, std::cos( angle ), std::sin( angle ), seen, points );
		}
		for ( size_t i = 0; i < points.size(); ++i ) {
			// a small thing where the ray ends in each room
			const vec_t mins = { { points[ i ].v[ 0 ] - 1.0f, points[ i ].v[ 1 ] - 1.0f, 60.0f } };
			const vec_t maxs = { { points[ i ].v[ 0 ] + 1.0f, points[ i ].v[ 1 ] + 1.0f, 70.0f } };
			if ( !sight.BoxVisible( static_cast< int >( points[ i ].v[ 2 ] ), mins, maxs ) ) {
				std::printf( "trial %d: room %d at %.0f %.0f is hidden from %.0f %.0f\n", trial,
					static_cast< int >( points[ i ].v[ 2 ] ), points[ i ].v[ 0 ], points[ i ].v[ 1 ], x, y );
				Expect( false, "what a ray reaches is visible" );
				break;
			}
		}
		for ( int room = 0; room < GRID * GRID; ++room ) {
			hiddenRooms += !seen[ room ];
			falselySeen += !seen[ room ] && sight.AreaVisible( room );
		}
		views++;

		// what can shade what is in sight: from anywhere in those rooms toward a light
		for ( int kind = 0; kind < 2; ++kind ) {
			const bool parallel = kind == 0;
			const float lightYaw = unit( random ) * 2.0f * pi;
			const vec_t light = parallel ? vec_t{ { std::cos( lightYaw ), std::sin( lightYaw ), 0.0f } } :
				vec_t{ { unit( random ) * GRID * ROOM, unit( random ) * GRID * ROOM, 64.0f } };
			PortalFlood::Sight casters;
			house.flood.LookToLight( light, parallel, sight, casters );
			Expect( !casters.SeesAll(), "16 rooms are not too many toward a light" );
			bool between[ GRID * GRID ] = { false };
			bool ok = true;
			for ( int ray = 0; ray < 1000; ++ray ) {
				const float fromX = 1.0f + unit( random ) * ( GRID * ROOM - 2.0f );
				const float fromY = 1.0f + unit( random ) * ( GRID * ROOM - 2.0f );
				if ( !sight.AreaVisible( RoomAt( fromX, fromY ) ) ) {
					continue;
				}
				points.clear();
				Trace( house, fromX, fromY, parallel ? light.v[ 0 ] : light.v[ 0 ] - fromX,
					parallel ? light.v[ 1 ] : light.v[ 1 ] - fromY, between, points, parallel ? 1e30f : 1.0f );
				for ( size_t i = 0; i < points.size() && ok; ++i ) {
					const vec_t mins = { { points[ i ].v[ 0 ] - 1.0f, points[ i ].v[ 1 ] - 1.0f, 60.0f } };
					const vec_t maxs = { { points[ i ].v[ 0 ] + 1.0f, points[ i ].v[ 1 ] + 1.0f, 70.0f } };
					ok = casters.BoxVisible( static_cast< int >( points[ i ].v[ 2 ] ), mins, maxs );
				}
			}
			Expect( ok, "what is between a light and what is in sight can shade it" );
			for ( int room = 0; room < GRID * GRID; ++room ) {
				notBetween += !between[ room ];
				falselyBetween += !between[ room ] && casters.AreaVisible( room );
			}
			PortalFlood::Sight all;
			house.flood.LookToLight( light, parallel, all, casters );
			Expect( casters.SeesAll(), "with everything in sight, anything can shade it" );
		}

		sight.SeeAll();
		Expect( sight.AreaVisible( 0 ) && sight.BoxVisible( 15, eye, eye ), "SeeAll undoes a look" );
		house.flood.Look( eye, -1, planes, 3, sight );
		Expect( sight.SeesAll(), "an eye outside the map sees everything" );
	}
	// near doorways and grazing angles may let a hidden room through, but not most
	std::printf( "%d views: %d hidden rooms, %d of them not culled\n", views, hiddenRooms, falselySeen );
	Expect( hiddenRooms > views, "the houses hide rooms" );
	Expect( falselySeen * 20 < hiddenRooms, "at most 5% of the hidden rooms are drawn" );
	std::printf( "%d rooms not between a light and what is in sight, %d of them kept\n", notBetween, falselyBetween );
	Expect( falselyBetween * 10 < notBetween, "at most 10% of those rooms are kept" );

	{
		PortalFlood flood;
		flood.Clear( 2 );
		const vec_t line[ 3 ] = { { { 0, 0, 0 } }, { { 1, 0, 0 } }, { { 2, 0, 0 } } };
		const vec_t square[ 4 ] = { { { 0, 0, 0 } }, { { 0, 64, 0 } }, { { 64, 64, 0 } }, { { 64, 0, 0 } } };
		Expect( !flood.AddPortal( 0, 1, line, 3 ), "a portal without an area is refused" );
		Expect( !flood.AddPortal( 0, 2, square, 4 ), "a portal to no area is refused" );
		Expect( !flood.AddPortal( 0, 1, square, 2 ), "a portal of two points is refused" );
		Expect( flood.NumPortals() == 0, "and not kept" );
		// its front side is the one it is clockwise from
		Expect( flood.AddPortal( 0, 1, square, 4 ) && flood.NumPortals() == 1, "a square is a portal" );
		const plane_t down = { { 0, 0, 1, -100 } };		// what is below z = 100
		const vec_t above = { { 32, 32, 90 } };
		PortalFlood::Sight sight;
		flood.Look( above, 0, &down, 1, sight );
		Expect( sight.AreaVisible( 1 ), "seen from the front" );
		const vec_t below = { { 32, 32, -90 } };
		const plane_t up = { { 0, 0, -1, -100 } };
		flood.Look( below, 1, &up, 1, sight );
		Expect( sight.AreaVisible( 0 ), "and from the back" );
		const vec_t mins = { { 1000, 32, 90 } };
		const vec_t maxs = { { 1010, 40, 95 } };
		Expect( !sight.BoxVisible( 0, mins, maxs ), "but not what is off to the side of it" );
	}

	if ( failures > 0 ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: PortalFlood\n" );
	return 0;
}
