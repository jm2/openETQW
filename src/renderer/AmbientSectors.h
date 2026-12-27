// SPDX-License-Identifier: GPL-3.0-or-later
// Which ambient cube map each of the map's areas takes (#482).

#ifndef __RENDERER_AMBIENTSECTORS_H__
#define __RENDERER_AMBIENTSECTORS_H__

#include "PortalFlood.h"

#include <cstddef>
#include <vector>

/*
====================
AmbientSectors

The game gives an ambient cube map to the area that the atmosphere entity, or an ambient
light entity, stands in, and means it for every area that can be reached from there without
going through a portal marked blockAmbient: retail's game (sdAtmosphere::FloodAmbientCubeMap)
asks AreasAreConnected( area, i, PORTAL_BLOCKAMBIENT ) of each area and sets the ones that
are.  Ours answers yes only for area 0 with itself (a stub, #317), so the game sets the one
area alone.  This floods each cube map into its sector in the renderer instead, in the order
the game sets them, so the last one set in a sector is the one it takes, as the game's loop
would leave it.

The map's outside portals (textures/editor/outsideportal) are blockAmbient, so the
atmosphere's cube map, the outdoor ambient, stays outdoors.  An indoor area takes its own
ambient light's, or none.

With sectors off, or without the map's portals (a GUI's world), an area takes the cube map
set on it, or else the world's (area 0's): what it took before.  With sectors, the world's
is the one flooded into area 0, as the game's loop would have set it.
====================
*/
template< typename cube_t >
class AmbientSectors {
public:
	void Clear() {
		flooded.clear();
	}

	// whether any cube map has been flooded since the map was loaded
	bool Active() const {
		return !flooded.empty();
	}

	// the game set an area's cube map
	void Set( const PortalFlood& flood, int blockingFlags, int area, const cube_t* cube ) {
		if ( flood.NumPortals() == 0 || area < 0 || area >= flood.NumAreas() ) {
			return;
		}
		flood.Connected( area, blockingFlags, reached );
		flooded.resize( flood.NumAreas(), NULL );
		for ( size_t i = 0; i < reached.size(); ++i ) {
			if ( reached[ i ] ) {
				flooded[ i ] = cube;
			}
		}
	}

	// The world's cube map, for what is in no area: with sectors, the one flooded into area 0;
	// else `own0`, the one the game set on area 0.
	const cube_t* World( bool sectors, const cube_t* own0 ) const {
		return sectors && !flooded.empty() ? flooded[ 0 ] : own0;
	}

	// The areas that no cube map was flooded into, in order; how many.
	int Unreached( std::vector< int >& areas ) const {
		areas.clear();
		for ( size_t i = 0; i < flooded.size(); ++i ) {
			if ( flooded[ i ] == NULL ) {
				areas.push_back( static_cast< int >( i ) );
			}
		}
		return static_cast< int >( areas.size() );
	}

	// What an area's surfaces take: with sectors, what was flooded into it, or none; else
	// `own` (what the game set on the area itself), or `world`.  Outside the map, `world`.
	const cube_t* ForArea( bool sectors, int area, const cube_t* own, const cube_t* world ) const {
		if ( sectors && area >= 0 && area < static_cast< int >( flooded.size() ) ) {
			return flooded[ area ];
		}
		return own != NULL ? own : world;
	}

	// What a model in several areas takes: one of theirs not marked indoors if there is one,
	// else the first of theirs; with none, `world`, unless sectors left all of its areas
	// without one.  own( area ) is what the game set on that area.
	template< typename ownOf_t >
	const cube_t* ForAreas( bool sectors, const int* areas, int numAreas, const ownOf_t& own, const cube_t* world ) const {
		const cube_t* selected = NULL;
		bool notInSectors = false;
		for ( int index = 0; index < numAreas; ++index ) {
			const int area = areas[ index ];
			notInSectors = notInSectors || !sectors || area < 0 || area >= static_cast< int >( flooded.size() );
			const cube_t* candidate = ForArea( sectors, area, own( area ), world );
			if ( selected == NULL || ( candidate != NULL && !candidate->IsIndoors() ) ) {
				selected = candidate;
			}
		}
		return selected != NULL || ( numAreas > 0 && !notInSectors ) ? selected : world;
	}

	// What a world model takes.  `area` is the one it is all of (an _areaN model's), or -1:
	// with sectors, an area model takes that area's, whatever its list of areas says (it may
	// be empty); else it is one in `areas`, as ForAreas.
	template< typename ownOf_t >
	const cube_t* ForModel( bool sectors, int area, const int* areas, int numAreas, const ownOf_t& own, const cube_t* world ) const {
		if ( sectors && area >= 0 ) {
			return ForArea( sectors, area, own( area ), world );
		}
		return ForAreas( sectors, areas, numAreas, own, world );
	}

private:
	std::vector< const cube_t* >	flooded;	// by area; empty until a cube map is flooded
	std::vector< char >				reached;
};

#endif
