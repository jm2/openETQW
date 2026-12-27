// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: PortalFloodTest.cpp
PortalFlood (src/renderer/PortalFlood.h, #483): nothing that a ray from the
eye through the portals reaches may be hidden, and what no ray reaches is.
AmbientSectors (src/renderer/AmbientSectors.h, #482): an ambient cube map
reaches the areas the game means it for, and the outdoor one no indoor area.
===========================================================================
*/

#include "AmbientSectors.h"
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

// the rooms a level ray from x, y passes through; marks what it sees
static void Trace( const house_t& house, float x, float y, float dx, float dy, bool seen[ GRID * GRID ],
		std::vector< vec_t >& points ) {
	int room = RoomAt( x, y );
	for ( int steps = 0; steps < 64; ++steps ) {
		seen[ room ] = true;
		const int rx = room % GRID;
		const int ry = room / GRID;
		const float tx = dx > 0.0f ? ( ( rx + 1 ) * ROOM - x ) / dx : dx < 0.0f ? ( rx * ROOM - x ) / dx : 1e30f;
		const float ty = dy > 0.0f ? ( ( ry + 1 ) * ROOM - y ) / dy : dy < 0.0f ? ( ry * ROOM - y ) / dy : 1e30f;
		const float t = std::min( tx, ty );
		points.push_back( vec_t{ { x + dx * t * 0.999f, y + dy * t * 0.999f, static_cast< float >( room ) } } );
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

/*
Which ambient cube map each area takes (AmbientSectors, #482).  Outdoors (0) with a porch (1);
a hall (2) through an outside portal (vis, outside and blockAmbient, as
textures/editor/outsideportal) with a back room (3) through a vis portal; a cave (4) with no
portals; and a store room (5) behind the back room through a portal that only blocks ambient
light.  The game sets the atmosphere's cube map on the area the atmosphere stands in (0), and
an ambient light's on the back room it stands in (3), as our game does with
AreasAreConnected stubbed.
*/
struct cube_t {
	const char*	name;
	bool		indoors;

	bool IsIndoors() const { return indoors; }
};

static void AmbientSectorsTest() {
	// portalFlags_t's bits (RenderWorld_portals.cpp checks them against the enum)
	const int vis = PortalFlood::FLAG_VIS, outsidePortal = PortalFlood::FLAG_OUTSIDE, blockAmbient = PortalFlood::FLAG_BLOCKAMBIENT;
	Expect( vis == 1 && outsidePortal == 2 && blockAmbient == 4, "the portal flags are the .procb's bits (7 on an outside portal)" );
	PortalFlood flood;
	flood.Clear( 6 );
	const vec_t square[ 4 ] = { { { 0, 0, 0 } }, { { 0, 64, 0 } }, { { 64, 64, 0 } }, { { 64, 0, 0 } } };
	Expect( flood.AddPortal( 0, 1, square, 4, vis ) && flood.AddPortal( 1, 2, square, 4, vis | outsidePortal | blockAmbient ) &&
		flood.AddPortal( 2, 3, square, 4, vis ) && flood.AddPortal( 3, 5, square, 4, vis | blockAmbient ), "the house's portals are added" );

	const cube_t sky = { "sky", false };
	const cube_t hall = { "hall", true };
	const cube_t* own[ 6 ] = { &sky, NULL, NULL, &hall, NULL, NULL };
	const cube_t* world = &sky;		// area 0's
	auto ownOf = [&]( int area ) { return area >= 0 && area < 6 ? own[ area ] : static_cast< const cube_t* >( NULL ); };

	AmbientSectors< cube_t > sectors;
	Expect( !sectors.Active(), "no sectors before the game sets a cube map" );
	Expect( sectors.ForArea( true, 2, NULL, world ) == &sky, "and an area takes the world's until then" );
	sectors.Set( flood, blockAmbient, 0, &sky );
	sectors.Set( flood, blockAmbient, 3, &hall );
	Expect( sectors.Active(), "the game's cube maps make sectors" );

	// sectors on
	Expect( sectors.ForArea( true, 0, own[ 0 ], world ) == &sky, "outdoors keeps the atmosphere's ambient" );
	Expect( sectors.ForArea( true, 1, own[ 1 ], world ) == &sky, "and so does the porch, through a vis portal" );
	Expect( sectors.ForArea( true, 2, own[ 2 ], world ) == &hall, "the hall behind the outside portal takes its ambient light's, not the atmosphere's" );
	Expect( sectors.ForArea( true, 3, own[ 3 ], world ) == &hall, "and so does the back room the light stands in" );
	Expect( sectors.ForArea( true, 4, own[ 4 ], world ) == NULL, "the cave takes no ambient cube map, not the atmosphere's" );
	Expect( sectors.ForArea( true, 5, own[ 5 ], world ) == NULL, "nor does the store room, behind a portal that blocks ambient light" );
	Expect( sectors.ForArea( true, -1, NULL, world ) == &sky, "outside the map, the world's" );
	const int doorway[ 2 ] = { 2, 1 }, rooms[ 2 ] = { 2, 3 }, store[ 1 ] = { 5 }, lost[ 2 ] = { 5, -1 };
	Expect( sectors.ForAreas( true, doorway, 2, ownOf, world ) == &sky, "a model in the doorway takes the outdoor one" );
	Expect( sectors.ForAreas( true, rooms, 2, ownOf, world ) == &hall, "a model in the rooms takes the hall's" );
	Expect( sectors.ForAreas( true, store, 1, ownOf, world ) == NULL, "a model in the store room takes none" );
	Expect( sectors.ForAreas( true, lost, 2, ownOf, world ) == &sky, "one partly outside the map, the world's" );
	Expect( sectors.ForAreas( true, store, 0, ownOf, world ) == &sky, "one in no area, the world's" );

	// sectors off (r_ambientSectors 0): each area its own, else the world's, as before
	Expect( sectors.ForArea( false, 2, own[ 2 ], world ) == &sky && sectors.ForArea( false, 4, own[ 4 ], world ) == &sky &&
		sectors.ForArea( false, 5, own[ 5 ], world ) == &sky, "with sectors off, indoor areas take the world's" );
	Expect( sectors.ForArea( false, 3, own[ 3 ], world ) == &hall, "and the light's own area its own" );
	Expect( sectors.ForAreas( false, store, 1, ownOf, world ) == &sky, "and a model in the store room the world's" );

	// a world model, _areaN, whose list of areas may be empty
	Expect( sectors.ForModel( true, 2, NULL, 0, ownOf, world ) == &hall, "the hall's _area model with no list takes the hall's, not the world's" );
	Expect( sectors.ForModel( true, 5, NULL, 0, ownOf, world ) == NULL, "and the store room's takes none" );
	Expect( sectors.ForModel( true, 2, doorway, 2, ownOf, world ) == &hall, "an _area model goes by its name, not its list" );
	Expect( sectors.ForModel( true, -1, store, 1, ownOf, world ) == NULL && sectors.ForModel( true, -1, doorway, 2, ownOf, world ) == &sky,
		"another world model goes by its list" );
	const int lightRoom[ 1 ] = { 3 };
	Expect( sectors.ForModel( false, 2, NULL, 0, ownOf, world ) == &sky && sectors.ForModel( false, 3, NULL, 0, ownOf, world ) == &sky &&
		sectors.ForModel( false, 2, lightRoom, 1, ownOf, world ) == &hall, "with sectors off, by its list, else the world's, as before" );

	// the world's, and the areas no cube map reaches
	Expect( sectors.World( true, own[ 0 ] ) == &sky && sectors.World( false, own[ 0 ] ) == &sky, "the world takes area 0's" );
	std::vector< int > unreached;
	Expect( sectors.Unreached( unreached ) == 2 && unreached.size() == 2 && unreached[ 0 ] == 4 && unreached[ 1 ] == 5,
		"no cube map reaches the cave and the store room" );

	// the last cube map set in a sector is the one it takes, as after the game's loop
	const cube_t dusk = { "dusk", false };
	sectors.Set( flood, blockAmbient, 1, &dusk );
	Expect( sectors.ForArea( true, 0, own[ 0 ], world ) == &dusk && sectors.ForArea( true, 2, own[ 2 ], world ) == &hall,
		"a cube map set again outdoors replaces the outdoor one only" );
	Expect( sectors.World( true, own[ 0 ] ) == &dusk && sectors.World( false, own[ 0 ] ) == &sky,
		"with sectors, the world takes the one flooded into area 0" );

	// an atmosphere on the porch: area 0 is set by the flood alone
	AmbientSectors< cube_t > porch;
	Expect( porch.World( true, NULL ) == NULL, "no world cube map before one is set" );
	porch.Set( flood, blockAmbient, 1, &sky );
	Expect( porch.World( true, NULL ) == &sky && porch.World( false, NULL ) == NULL,
		"the world takes the atmosphere's through the flood, as the game's loop would set area 0" );

	// without the map's portals (a GUI's world), as before
	AmbientSectors< cube_t > gui;
	PortalFlood none;
	none.Clear( 1 );
	gui.Set( none, blockAmbient, 0, &hall );
	Expect( !gui.Active() && gui.ForArea( true, 0, &hall, &hall ) == &hall && gui.ForArea( true, 0, NULL, &sky ) == &sky,
		"a world without portals takes each area's own, else the world's" );

	sectors.Clear();
	Expect( !sectors.Active() && sectors.ForArea( true, 4, NULL, world ) == &sky, "a new map starts without sectors" );
}

int main() {
	const float pi = 3.14159265f;
	std::mt19937 random( 483 );
	std::uniform_real_distribution< float > unit( 0.0f, 1.0f );
	int hiddenRooms = 0, falselySeen = 0, views = 0, sealedRooms = 0;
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
		const int room = RoomAt( x, y );
		const bool sealed = !house.east[ room ].open && !house.north[ room ].open &&
			( room % GRID == 0 || !house.east[ room - 1 ].open ) && ( room < GRID || !house.north[ room - GRID ].open );
		Expect( sight.SeesAll() == sealed, "everything is in sight from a room with no doors only" );
		if ( sealed ) {
			sealedRooms++;
			continue;
		}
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

		sight.SeeAll();
		Expect( sight.AreaVisible( 0 ) && sight.BoxVisible( 15, eye, eye ), "SeeAll undoes a look" );
		house.flood.Look( eye, -1, planes, 3, sight );
		Expect( sight.SeesAll(), "an eye outside the map sees everything" );
	}
	// near doorways and grazing angles may let a hidden room through, but not most
	std::printf( "%d views: %d hidden rooms, %d of them not culled\n", views, hiddenRooms, falselySeen );
	Expect( hiddenRooms > views, "the houses hide rooms" );
	Expect( sealedRooms > 0, "some eyes are in rooms with no doors" );
	Expect( falselySeen * 20 < hiddenRooms, "at most 5% of the hidden rooms are drawn" );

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

	// outdoors (0), a porch (1), a room indoors (2) with a back room (3), and a cave (4)
	{
		const int outside = PortalFlood::FLAG_OUTSIDE;
		PortalFlood flood;
		flood.Clear( 5 );
		const vec_t square[ 4 ] = { { { 0, 0, 0 } }, { { 0, 64, 0 } }, { { 64, 64, 0 } }, { { 64, 0, 0 } } };
		const int vis = PortalFlood::FLAG_VIS;
		Expect( flood.AddPortal( 0, 1, square, 4, vis ) && flood.AddPortal( 2, 1, square, 4, vis | outside | PortalFlood::FLAG_BLOCKAMBIENT ) &&
			flood.AddPortal( 2, 3, square, 4, vis ), "the house's portals are added" );
		std::vector< char > areas;
		flood.Connected( 0, outside, areas );
		Expect( areas[ 0 ] && areas[ 1 ] && !areas[ 2 ] && !areas[ 3 ] && !areas[ 4 ], "the porch is outdoors; the rooms are not" );
		flood.Connected( 3, outside, areas );
		Expect( !areas[ 0 ] && !areas[ 1 ] && areas[ 2 ] && areas[ 3 ] && !areas[ 4 ], "from indoors, the rooms are" );
		flood.Connected( 0, 0, areas );
		Expect( areas[ 0 ] && areas[ 1 ] && areas[ 2 ] && areas[ 3 ] && !areas[ 4 ], "with nothing in the way, all but the cave" );
		flood.Connected( -1, outside, areas );
		Expect( areas.size() == 5 && !areas[ 0 ], "nothing is connected to no area" );
	}

	AmbientSectorsTest();

	if ( failures > 0 ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: PortalFlood\n" );
	return 0;
}
