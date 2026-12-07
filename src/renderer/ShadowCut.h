// SPDX-License-Identifier: GPL-3.0-or-later
// How far down the sun's shadow volumes have to reach (#475).

#ifndef __RENDERER_SHADOWCUT_H__
#define __RENDERER_SHADOWCUT_H__

#include <algorithm>
#include <cmath>
#include <vector>

/*
====================
ShadowCutMap

A coarse map, as seen from a light above the world, of the lowest surface it lights along
each ray.  A caster's volume can end below the lowest lit surface on the rays the caster
is on: there is nothing further down for it to shade.  Most of an
endless volume is underground, and drawing that took half the frame with 4x MSAA on an
Apple M1 Max.

Why the picture does not change: an endless volume is the cut one plus the part below
the cut, which is a closed shape of its own once the cut gets a cap.  The stencil count
between the eye and a lit point differs by that part's count, which is 0 when neither of
them is inside it.  So the eye has to be added as something lit.

A ray is two numbers: for a light at a point, a point's x and y offsets from the light over
its distance below it; for parallel rays, where the ray through the point crosses z = 0.
====================
*/
class ShadowCutMap {
public:
	static const int	SIZE = 128;

	// for a light at a point
	void Begin( const float lightOrigin[ 3 ] ) {
		Begin( lightOrigin, false );
	}

	// for parallel rays, from the direction to the light
	void BeginParallel( const float toLight[ 3 ] ) {
		Begin( toLight, true );
	}

	// a world-space box around something lit; false if the light is not above it
	bool AddReceiver( const float mins[ 3 ], const float maxs[ 3 ] ) {
		receiver_t receiver;
		if ( !Project( mins, maxs, receiver.range ) ) {
			return false;
		}
		receiver.lowest = mins[ 2 ];
		receivers.push_back( receiver );
		return true;
	}

	void Finish() {
		cells.assign( SIZE * SIZE, Nothing() );
		for ( int i = 0; i < 4; ++i ) {
			all.v[ i ] = 0.0f;
		}
		if ( receivers.empty() ) {
			return;
		}
		all = receivers[ 0 ].range;
		for ( const receiver_t& receiver : receivers ) {
			for ( int axis = 0; axis < 2; ++axis ) {
				all.v[ axis ] = std::min( all.v[ axis ], receiver.range.v[ axis ] );
				all.v[ axis + 2 ] = std::max( all.v[ axis + 2 ], receiver.range.v[ axis + 2 ] );
			}
		}
		for ( const receiver_t& receiver : receivers ) {
			int from[ 2 ], to[ 2 ];
			Cells( receiver.range, 0.0f, from, to );
			for ( int y = from[ 1 ]; y <= to[ 1 ]; ++y ) {
				for ( int x = from[ 0 ]; x <= to[ 0 ]; ++x ) {
					float& cell = cells[ y * SIZE + x ];
					cell = std::min( cell, receiver.lowest );
				}
			}
		}
	}

	// The lowest lit z in the shadow of a world-space box, or Nothing(); false if the
	// light is not above the box.
	bool LowestInShadow( const float mins[ 3 ], const float maxs[ 3 ], float& lowest ) const {
		lowest = Nothing();
		range_t range;
		if ( !Project( mins, maxs, range ) ) {
			return false;
		}
		for ( int axis = 0; axis < 2; ++axis ) {
			if ( range.v[ axis ] > all.v[ axis + 2 ] || range.v[ axis + 2 ] < all.v[ axis ] ) {
				return true;
			}
		}
		int from[ 2 ], to[ 2 ];
		// one cell more on each side, for the rounding
		Cells( range, 1.0f, from, to );
		for ( int y = from[ 1 ]; y <= to[ 1 ]; ++y ) {
			for ( int x = from[ 0 ]; x <= to[ 0 ]; ++x ) {
				lowest = std::min( lowest, cells[ y * SIZE + x ] );
			}
		}
		return true;
	}

	static float Nothing() { return 1e30f; }

private:
	struct range_t { float v[ 4 ]; };	// least x and y, greatest x and y

	void Begin( const float lightVector[ 3 ], bool parallelRays ) {
		for ( int i = 0; i < 3; ++i ) {
			light[ i ] = lightVector[ i ];
		}
		parallel = parallelRays;
		receivers.clear();
		cells.clear();
	}

	struct receiver_t { range_t range; float lowest; };

	// the rays a box is on; false unless the light is well above it
	bool Project( const float mins[ 3 ], const float maxs[ 3 ], range_t& range ) const {
		for ( int i = 0; i < 3; ++i ) {
			if ( !std::isfinite( mins[ i ] ) || !std::isfinite( maxs[ i ] ) ) {
				return false;
			}
		}
		if ( parallel ) {
			if ( !( light[ 2 ] >= 0.01f ) || !( mins[ 2 ] <= maxs[ 2 ] ) ) {
				return false;
			}
			for ( int axis = 0; axis < 2; ++axis ) {
				if ( !( mins[ axis ] <= maxs[ axis ] ) ) {
					return false;
				}
				const float slope = light[ axis ] / light[ 2 ];
				range.v[ axis ] = mins[ axis ] - std::max( slope * mins[ 2 ], slope * maxs[ 2 ] );
				range.v[ axis + 2 ] = maxs[ axis ] - std::min( slope * mins[ 2 ], slope * maxs[ 2 ] );
			}
			return true;
		}
		const float nearest = light[ 2 ] - maxs[ 2 ];
		const float farthest = light[ 2 ] - mins[ 2 ];
		if ( !( nearest >= 1024.0f ) || !( farthest >= nearest ) ) {
			return false;
		}
		for ( int axis = 0; axis < 2; ++axis ) {
			const float low = mins[ axis ] - light[ axis ];
			const float high = maxs[ axis ] - light[ axis ];
			if ( !( low <= high ) ) {
				return false;
			}
			range.v[ axis ] = low < 0.0f ? low / nearest : low / farthest;
			range.v[ axis + 2 ] = high > 0.0f ? high / nearest : high / farthest;
		}
		return true;
	}

	// The cells a range touches, with margin more on each side.
	void Cells( const range_t& range, float margin, int from[ 2 ], int to[ 2 ] ) const {
		for ( int axis = 0; axis < 2; ++axis ) {
			const float size = std::max( all.v[ axis + 2 ] - all.v[ axis ], 1e-6f );
			const float first = ( range.v[ axis ] - all.v[ axis ] ) / size * SIZE;
			const float last = ( range.v[ axis + 2 ] - all.v[ axis ] ) / size * SIZE;
			from[ axis ] = static_cast< int >( std::min( std::max( std::floor( first ) - margin, 0.0f ), SIZE - 1.0f ) );
			to[ axis ] = static_cast< int >( std::min( std::max( std::floor( last ) + margin, 0.0f ), SIZE - 1.0f ) );
		}
	}

	float						light[ 3 ];		// where it is, or the direction to it
	bool						parallel;
	range_t						all;
	std::vector< receiver_t >	receivers;
	std::vector< float >		cells;
};

#endif /* !__RENDERER_SHADOWCUT_H__ */
