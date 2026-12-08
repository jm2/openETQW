// SPDX-License-Identifier: GPL-3.0-or-later
// How far down the sun's shadow volumes have to reach (#475).

#ifndef __RENDERER_SHADOWCUT_H__
#define __RENDERER_SHADOWCUT_H__

#include <algorithm>
#include <cmath>
#include <vector>

/*
====================
ShadowReceiverGrid

Where a large surface is, as squares on the map: how low and how high it goes in each.
====================
*/
class ShadowReceiverGrid {
public:
	// mins and maxs are round all of it
	void Begin( const float newMins[ 3 ], const float newMaxs[ 3 ] ) {
		const float SQUARE = 128.0f;
		const int MOST = 128;	// squares a side
		for ( int axis = 0; axis < 3; ++axis ) {
			mins[ axis ] = newMins[ axis ];
			maxs[ axis ] = newMaxs[ axis ];
		}
		for ( int axis = 0; axis < 2; ++axis ) {
			const float length = std::max( maxs[ axis ] - mins[ axis ], 1.0f );
			side[ axis ] = std::max( SQUARE, length / MOST );
			squares[ axis ] = std::min( std::max( static_cast< int >( std::ceil( length / side[ axis ] ) ), 1 ), MOST );
		}
		low.assign( squares[ 0 ] * squares[ 1 ], 1e30f );
		high.assign( squares[ 0 ] * squares[ 1 ], -1e30f );
	}

	void AddTriangle( const float a[ 3 ], const float b[ 3 ], const float c[ 3 ] ) {
		float triangleMins[ 3 ], triangleMaxs[ 3 ], ab[ 3 ], ac[ 3 ];
		for ( int axis = 0; axis < 3; ++axis ) {
			triangleMins[ axis ] = std::min( std::min( a[ axis ], b[ axis ] ), c[ axis ] );
			triangleMaxs[ axis ] = std::max( std::max( a[ axis ], b[ axis ] ), c[ axis ] );
			ab[ axis ] = b[ axis ] - a[ axis ];
			ac[ axis ] = c[ axis ] - a[ axis ];
		}
		const float normal[ 3 ] = { ab[ 1 ] * ac[ 2 ] - ab[ 2 ] * ac[ 1 ], ab[ 2 ] * ac[ 0 ] - ab[ 0 ] * ac[ 2 ],
			ab[ 0 ] * ac[ 1 ] - ab[ 1 ] * ac[ 0 ] };
		// the plane says little about the heights of a steep one, or of a sliver (it is less
		// than 0.05 across)
		const float level = normal[ 2 ] * normal[ 2 ], upright = normal[ 0 ] * normal[ 0 ] + normal[ 1 ] * normal[ 1 ];
		const float longest = std::max( ab[ 0 ] * ab[ 0 ] + ab[ 1 ] * ab[ 1 ] + ab[ 2 ] * ab[ 2 ],
			ac[ 0 ] * ac[ 0 ] + ac[ 1 ] * ac[ 1 ] + ac[ 2 ] * ac[ 2 ] );
		const bool usePlane = level > 0.01f * upright && level + upright > 0.0025f * longest;
		int from[ 2 ], to[ 2 ];
		Squares( triangleMins, triangleMaxs, from, to );
		for ( int y = from[ 1 ]; y <= to[ 1 ]; ++y ) {
			for ( int x = from[ 0 ]; x <= to[ 0 ]; ++x ) {
				float bottom = triangleMins[ 2 ], top = triangleMaxs[ 2 ];
				if ( usePlane && ( from[ 0 ] != to[ 0 ] || from[ 1 ] != to[ 1 ] ) ) {
					// its plane's heights over the part of its box in this square
					float squareMins[ 2 ], squareMaxs[ 2 ];
					Square( x, y, squareMins, squareMaxs );
					float planeBottom = 1e30f, planeTop = -1e30f;
					for ( int corner = 0; corner < 4; ++corner ) {
						const float px = corner & 1 ? std::min( squareMaxs[ 0 ], triangleMaxs[ 0 ] ) : std::max( squareMins[ 0 ], triangleMins[ 0 ] );
						const float py = corner & 2 ? std::min( squareMaxs[ 1 ], triangleMaxs[ 1 ] ) : std::max( squareMins[ 1 ], triangleMins[ 1 ] );
						const float z = a[ 2 ] - ( normal[ 0 ] * ( px - a[ 0 ] ) + normal[ 1 ] * ( py - a[ 1 ] ) ) / normal[ 2 ];
						planeBottom = std::min( planeBottom, z );
						planeTop = std::max( planeTop, z );
					}
					bottom = std::max( bottom, std::min( planeBottom - 1.0f, top ) );
					top = std::min( top, std::max( planeTop + 1.0f, bottom ) );
				}
				float& squareLow = low[ y * squares[ 0 ] + x ];
				float& squareHigh = high[ y * squares[ 0 ] + x ];
				squareLow = std::min( squareLow, bottom );
				squareHigh = std::max( squareHigh, top );
			}
		}
	}

	// calls visit( mins, maxs ) with the box round each part of it in the squares of this one
	// that goes below a height, which may change on the way
	template< typename visit_t >
	void VisitBelow( const float& height, const float boxMins[ 2 ], const float boxMaxs[ 2 ], visit_t&& visit ) const {
		int from[ 2 ], to[ 2 ];
		if ( low.empty() || !Squares( boxMins, boxMaxs, from, to ) ) {
			return;
		}
		for ( int y = from[ 1 ]; y <= to[ 1 ]; ++y ) {
			for ( int x = from[ 0 ]; x <= to[ 0 ]; ++x ) {
				const int square = y * squares[ 0 ] + x;
				if ( low[ square ] < height && low[ square ] <= high[ square ] ) {
					float partMins[ 3 ], partMaxs[ 3 ];
					Square( x, y, partMins, partMaxs );
					partMins[ 2 ] = low[ square ];
					partMaxs[ 2 ] = high[ square ];
					visit( partMins, partMaxs );
				}
			}
		}
	}

	float						mins[ 3 ], maxs[ 3 ];

private:
	// the squares a box touches, with one more each way for the rounding; false if it is
	// beside them all, and then those nearest it
	bool Squares( const float* boxMins, const float* boxMaxs, int from[ 2 ], int to[ 2 ] ) const {
		bool touches = true;
		for ( int axis = 0; axis < 2; ++axis ) {
			const float first = std::floor( ( boxMins[ axis ] - mins[ axis ] ) / side[ axis ] - 0.01f );
			const float last = std::floor( ( boxMaxs[ axis ] - mins[ axis ] ) / side[ axis ] + 0.01f );
			touches = touches && last >= 0.0f && first < static_cast< float >( squares[ axis ] );
			from[ axis ] = static_cast< int >( std::min( std::max( first, 0.0f ), squares[ axis ] - 1.0f ) );
			to[ axis ] = static_cast< int >( std::min( std::max( last, 0.0f ), squares[ axis ] - 1.0f ) );
		}
		return touches;
	}

	// a little more than the square
	void Square( int x, int y, float squareMins[ 2 ], float squareMaxs[ 2 ] ) const {
		const int at[ 2 ] = { x, y };
		for ( int axis = 0; axis < 2; ++axis ) {
			const float margin = side[ axis ] * 0.02f;
			squareMins[ axis ] = mins[ axis ] + at[ axis ] * side[ axis ] - margin;
			squareMaxs[ axis ] = mins[ axis ] + ( at[ axis ] + 1 ) * side[ axis ] + margin;
		}
	}

	float						side[ 2 ];
	int							squares[ 2 ];
	std::vector< float >		low, high;	// low is above high in a square without any
};

/*
====================
ShadowCutMap

Everything the sun lights, to find the lowest of it in a caster's shadow.  The caster's
volume can end below that: there is nothing further down for it to shade.  Most of an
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

	// a large surface, which has to stay as it is until the last LowestInShadow
	bool AddReceiver( const ShadowReceiverGrid& grid ) {
		largeReceiver_t receiver;
		if ( !Project( grid.mins, grid.maxs, receiver.range ) ) {
			return false;
		}
		receiver.grid = &grid;
		largeReceivers.push_back( receiver );
		return true;
	}

	// The lowest lit z in the shadow of a world-space box, or Nothing(); false if the
	// light is not above the box.
	bool LowestInShadow( const float mins[ 3 ], const float maxs[ 3 ], float& lowest ) const {
		lowest = Nothing();
		float grownMins[ 3 ], grownMaxs[ 3 ];	// for the rounding
		for ( int axis = 0; axis < 3; ++axis ) {
			grownMins[ axis ] = mins[ axis ] - 1.0f;
			grownMaxs[ axis ] = maxs[ axis ] + 1.0f;
		}
		range_t range;
		if ( !Project( grownMins, grownMaxs, range ) ) {
			return false;
		}
		for ( const receiver_t& receiver : receivers ) {
			if ( receiver.lowest < lowest && Overlap( range, receiver.range ) ) {
				lowest = receiver.lowest;
			}
		}
		for ( const largeReceiver_t& receiver : largeReceivers ) {
			const ShadowReceiverGrid& grid = *receiver.grid;
			if ( grid.mins[ 2 ] >= lowest || !Overlap( range, receiver.range ) ) {
				continue;
			}
			// where the rays are between its highest and its lowest
			float columnMins[ 2 ], columnMaxs[ 2 ];
			for ( int axis = 0; axis < 2; ++axis ) {
				const float ends[ 4 ] = { Along( range.v[ axis ], axis, grid.mins[ 2 ] ), Along( range.v[ axis ], axis, grid.maxs[ 2 ] ),
					Along( range.v[ axis + 2 ], axis, grid.mins[ 2 ] ), Along( range.v[ axis + 2 ], axis, grid.maxs[ 2 ] ) };
				columnMins[ axis ] = *std::min_element( ends, ends + 4 );
				columnMaxs[ axis ] = *std::max_element( ends, ends + 4 );
			}
			grid.VisitBelow( lowest, columnMins, columnMaxs, [&]( const float* partMins, const float* partMaxs ) {
				range_t part;
				if ( !Project( partMins, partMaxs, part ) || Overlap( range, part ) ) {
					lowest = partMins[ 2 ];
				}
			} );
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
		largeReceivers.clear();
	}

	struct receiver_t { range_t range; float lowest; };
	struct largeReceiver_t { range_t range; const ShadowReceiverGrid* grid; };

	static bool Overlap( const range_t& a, const range_t& b ) {
		return a.v[ 0 ] <= b.v[ 2 ] && a.v[ 2 ] >= b.v[ 0 ] && a.v[ 1 ] <= b.v[ 3 ] && a.v[ 3 ] >= b.v[ 1 ];
	}

	// where a ray is at a height
	float Along( float ray, int axis, float z ) const {
		return parallel ? ray + light[ axis ] / light[ 2 ] * z : light[ axis ] + ray * ( light[ 2 ] - z );
	}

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

	float						light[ 3 ];		// where it is, or the direction to it
	bool						parallel;
	std::vector< receiver_t >	receivers;
	std::vector< largeReceiver_t > largeReceivers;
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
