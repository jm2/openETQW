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

/*
====================
ShadowScreen

How much of the screen, from 0 to 1, a box's shadow volume covers, and how much the shape at
its end does.  That is what there is to fill, whatever may hide it.
====================
*/
class ShadowScreen {
public:
	struct share_t { float volume, end; };

	// light is where it is, or the direction to it.  The shadow ends at endZ, or goes on if
	// that is far below any map.  worldToClip turns x, y, z to x m[ 0 ] + y m[ 4 ] + z m[ 8 ] +
	// m[ 12 ] and so on, as the renderer's matrixes do.
	static share_t Share( const float mins[ 3 ], const float maxs[ 3 ], const float light[ 3 ], bool parallel,
		float endZ, const float worldToClip[ 16 ] ) {
		const double ENDLESS = 262144.0;	// past the far side of any map
		clip_t corners[ 16 ];	// the box's, then where the shadow takes them
		for ( int i = 0; i < 8; ++i ) {
			const double corner[ 3 ] = { i & 1 ? maxs[ 0 ] : mins[ 0 ], i & 2 ? maxs[ 1 ] : mins[ 1 ], i & 4 ? maxs[ 2 ] : mins[ 2 ] };
			double away[ 3 ];
			double length = 0.0;
			for ( int axis = 0; axis < 3; ++axis ) {
				away[ axis ] = parallel ? -light[ axis ] : corner[ axis ] - light[ axis ];
				length += away[ axis ] * away[ axis ];
			}
			length = std::sqrt( std::max( length, 1e-12 ) );
			double distance = ENDLESS;
			if ( away[ 2 ] < 0.0 ) {
				distance = std::min( std::max( corner[ 2 ] - endZ, 0.0 ) * length / -away[ 2 ], ENDLESS );
			}
			double end[ 3 ];
			for ( int axis = 0; axis < 3; ++axis ) {
				end[ axis ] = corner[ axis ] + away[ axis ] / length * distance;
			}
			corners[ i ] = Clip( corner, worldToClip );
			corners[ i + 8 ] = Clip( end, worldToClip );
		}
		// The outline goes round the corners in front of the eye, and the points where an edge
		// between two corners passes it.
		points_t volume, end;
		volume.num = end.num = 0;
		for ( int i = 0; i < 8; ++i ) {
			Add( corners[ i ], volume );
			Add( corners[ i + 8 ], end );
			AddCrossing( corners[ i ], corners[ i + 8 ], volume );
			for ( int bit = 1; bit < 8; bit <<= 1 ) {
				if ( ( i & bit ) == 0 ) {
					AddCrossing( corners[ i ], corners[ i | bit ], volume );
					AddCrossing( corners[ i + 8 ], corners[ ( i | bit ) + 8 ], end );
				}
			}
		}
		for ( int i = 0; i < end.num; ++i ) {
			volume.point[ volume.num++ ] = end.point[ i ];
		}
		share_t share;
		share.end = Covered( end );
		share.volume = Covered( volume );
		return share;
	}

private:
	struct clip_t { double x, y, w; };
	struct point_t { double x, y; };
	// at most 16 corners and 32 edges that cross; as an outline, one more for each side of the
	// screen that it crosses
	struct points_t { point_t point[ 64 ]; int num; };

	static constexpr double NEAREST = 1.0;	// what w is at the eye's nearest point

	static clip_t Clip( const double point[ 3 ], const float m[ 16 ] ) {
		clip_t clip;
		clip.x = point[ 0 ] * m[ 0 ] + point[ 1 ] * m[ 4 ] + point[ 2 ] * m[ 8 ] + m[ 12 ];
		clip.y = point[ 0 ] * m[ 1 ] + point[ 1 ] * m[ 5 ] + point[ 2 ] * m[ 9 ] + m[ 13 ];
		clip.w = point[ 0 ] * m[ 3 ] + point[ 1 ] * m[ 7 ] + point[ 2 ] * m[ 11 ] + m[ 15 ];
		return clip;
	}

	static void Add( const clip_t& a, points_t& points ) {
		if ( a.w >= NEAREST ) {
			points.point[ points.num++ ] = { a.x / a.w, a.y / a.w };
		}
	}

	static void AddCrossing( const clip_t& a, const clip_t& b, points_t& points ) {
		if ( ( a.w >= NEAREST ) != ( b.w >= NEAREST ) ) {
			const double t = ( NEAREST - a.w ) / ( b.w - a.w );
			points.point[ points.num++ ] = { ( a.x + ( b.x - a.x ) * t ) / NEAREST, ( a.y + ( b.y - a.y ) * t ) / NEAREST };
		}
	}

	static double Cross( const point_t& from, const point_t& a, const point_t& b ) {
		return ( a.x - from.x ) * ( b.y - from.y ) - ( a.y - from.y ) * ( b.x - from.x );
	}

	// how much of the screen, which is from -1 to 1 both ways, is inside the points' outline
	static float Covered( points_t& points ) {
		if ( points.num < 3 ) {
			return 0.0f;
		}
		std::sort( points.point, points.point + points.num, []( const point_t& a, const point_t& b ) {
			return a.x < b.x || ( a.x == b.x && a.y < b.y ); } );
		// the lower side of the outline from left to right, then the upper one back
		points_t outline;
		outline.num = 0;
		for ( int side = 0; side < 2; ++side ) {
			const int start = outline.num;
			for ( int i = 0; i < points.num; ++i ) {
				const point_t& point = points.point[ side == 0 ? i : points.num - 1 - i ];
				while ( outline.num >= start + 2 && Cross( outline.point[ outline.num - 2 ], outline.point[ outline.num - 1 ], point ) <= 0.0 ) {
					outline.num--;
				}
				outline.point[ outline.num++ ] = point;
			}
			outline.num--;	// the other side starts with it
		}
		for ( int edge = 0; edge < 4; ++edge ) {
			points_t inside;
			inside.num = 0;
			for ( int i = 0; i < outline.num; ++i ) {
				const point_t& a = outline.point[ i ];
				const point_t& b = outline.point[ ( i + 1 ) % outline.num ];
				const double depthA = Depth( a, edge ), depthB = Depth( b, edge );
				if ( depthA >= 0.0 ) {
					inside.point[ inside.num++ ] = a;
				}
				if ( ( depthA >= 0.0 ) != ( depthB >= 0.0 ) ) {
					const double t = depthA / ( depthA - depthB );
					inside.point[ inside.num++ ] = { a.x + ( b.x - a.x ) * t, a.y + ( b.y - a.y ) * t };
				}
			}
			outline = inside;
		}
		double area = 0.0;
		for ( int i = 2; i < outline.num; ++i ) {
			area += Cross( outline.point[ 0 ], outline.point[ i - 1 ], outline.point[ i ] ) * 0.5;
		}
		return static_cast< float >( area * 0.25 );
	}

	// how far inside an edge of the screen a point is
	static double Depth( const point_t& point, int edge ) {
		const double along = edge < 2 ? point.x : point.y;
		return edge & 1 ? 1.0 - along : 1.0 + along;
	}
};

#endif /* !__RENDERER_SHADOWCUT_H__ */
