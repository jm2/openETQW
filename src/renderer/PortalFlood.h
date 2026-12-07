// SPDX-License-Identifier: GPL-3.0-or-later
// Which of the map's areas a view sees through their portals (#483).

#ifndef __RENDERER_PORTALFLOOD_H__
#define __RENDERER_PORTALFLOOD_H__

#include <algorithm>
#include <cmath>
#include <vector>

/*
====================
PortalFlood

A map is divided into areas that can see into each other only through portals.  Look
starts in the area the eye is in and goes through every portal it can see, clipping each
to what is visible of the one before, as Doom 3's FloodViewThroughArea_r does.  Each way
into an area leaves the planes that bound what is seen of it (a window); a box is in sight
if it is within some window of an area it touches.

LookToLight starts from everything in the areas of another sight and goes toward a light:
what it finds is all that can stand between the light and them, and cast a shadow there.

Where it is not exact it sees too much, never too little: Slop units of slack in every
test, no clipping by a portal the eye is near, and everything in sight once there are too
many windows.

Planes are ( normal, -distance ), positive outside what is visible.
====================
*/
class PortalFlood {
public:
	struct vec_t {
		float	v[ 3 ];
	};
	struct plane_t {
		float	v[ 4 ];

		float Distance( const vec_t& p ) const {
			return v[ 0 ] * p.v[ 0 ] + v[ 1 ] * p.v[ 1 ] + v[ 2 ] * p.v[ 2 ] + v[ 3 ];
		}
	};

	static const int	MAX_WINDOWS = 1024;		// more, and everything is in sight
	static const int	MAX_DEPTH = 64;

	// how far outside a plane still counts as inside
	static float Slop() { return 1.0f; }
	// nearer to a portal than this, its edges don't clip (the near clip plane may be
	// through it)
	static float NearPortal() { return 16.0f; }

	// what is in sight; everything, until something looks
	class Sight {
	public:
		void SeeAll() {
			seeAll = true;
			windows.clear();
			areaWindows.clear();
		}

		bool SeesAll() const { return seeAll; }

		bool AreaVisible( int area ) const {
			return seeAll || area < 0 || area >= static_cast< int >( areaWindows.size() ) || !areaWindows[ area ].empty();
		}

		// whether any of a box's part in an area may be in sight
		bool BoxVisible( int area, const vec_t& mins, const vec_t& maxs ) const {
			if ( seeAll || area < 0 || area >= static_cast< int >( areaWindows.size() ) ) {
				return true;
			}
			const std::vector< int >& ways = areaWindows[ area ];
			for ( size_t way = 0; way < ways.size(); ++way ) {
				const std::vector< plane_t >& planes = windows[ ways[ way ] ];
				bool outside = false;
				for ( size_t i = 0; i < planes.size() && !outside; ++i ) {
					// the corner farthest inside
					vec_t corner;
					for ( int axis = 0; axis < 3; ++axis ) {
						corner.v[ axis ] = planes[ i ].v[ axis ] > 0.0f ? mins.v[ axis ] : maxs.v[ axis ];
					}
					outside = planes[ i ].Distance( corner ) > Slop();
				}
				if ( !outside ) {
					return true;
				}
			}
			return false;
		}

	private:
		friend class PortalFlood;

		bool									seeAll = true;
		std::vector< std::vector< plane_t > >	windows;
		std::vector< std::vector< int > >		areaWindows;

		void Start( int numAreas ) {
			seeAll = false;
			windows.clear();
			areaWindows.assign( numAreas, std::vector< int >() );
		}

		bool Add( int area, const std::vector< plane_t >& planes ) {
			if ( static_cast< int >( windows.size() ) >= MAX_WINDOWS ) {
				return false;
			}
			areaWindows[ area ].push_back( static_cast< int >( windows.size() ) );
			windows.push_back( planes );
			return true;
		}
	};

	void Clear( int areas = 0 ) {
		numAreas = areas;
		portals.clear();
		areaPortals.assign( areas, std::vector< int >() );
	}

	int NumAreas() const { return numAreas; }
	int NumPortals() const { return static_cast< int >( portals.size() ) / 2; }

	// a convex polygon, clockwise as seen from its front side, which area `front` is on
	bool AddPortal( int front, int back, const vec_t* points, int numPoints ) {
		if ( front < 0 || front >= numAreas || back < 0 || back >= numAreas || numPoints < 3 ) {
			return false;
		}
		portal_t portal;
		portal.points.assign( points, points + numPoints );
		portal.into = back;
		if ( !PlaneOf( portal.points, portal.plane ) ) {
			return false;
		}
		areaPortals[ front ].push_back( static_cast< int >( portals.size() ) );
		portals.push_back( portal );

		std::reverse( portal.points.begin(), portal.points.end() );
		portal.into = front;
		for ( int i = 0; i < 4; ++i ) {
			portal.plane.v[ i ] = -portal.plane.v[ i ];
		}
		areaPortals[ back ].push_back( static_cast< int >( portals.size() ) );
		portals.push_back( portal );
		return true;
	}

	// from an eye in `area` (outside the map sees everything) with a view's planes
	void Look( const vec_t& eye, int area, const plane_t* planes, int numPlanes, Sight& sight ) {
		sight.SeeAll();
		if ( area < 0 || area >= numAreas ) {
			return;
		}
		sight.Start( numAreas );
		inStack.assign( portals.size(), 0 );
		const std::vector< plane_t > view( planes, planes + numPlanes );
		if ( !Look_r( eye, area, view, 0, sight ) ) {
			sight.SeeAll();
		}
	}

	// from all of the areas in sight toward a light: where it is, or the direction to it
	void LookToLight( const vec_t& light, bool parallel, const Sight& from, Sight& sight ) {
		sight.SeeAll();
		if ( from.seeAll ) {
			return;
		}
		sight.Start( numAreas );
		inStack.assign( portals.size(), 0 );
		const std::vector< plane_t > everything;
		for ( int area = 0; area < numAreas; ++area ) {
			if ( from.AreaVisible( area ) && !LookToLight_r( light, parallel, area, everything, 0, sight ) ) {
				sight.SeeAll();
				return;
			}
		}
	}

private:
	struct portal_t {
		std::vector< vec_t >	points;
		plane_t					plane;		// positive on the side it is seen from
		int						into;
	};

	int									numAreas = 0;
	std::vector< portal_t >				portals;		// each twice, once from each side
	std::vector< std::vector< int > >	areaPortals;
	std::vector< char >					inStack;

	static vec_t Sub( const vec_t& a, const vec_t& b ) {
		return vec_t{ { a.v[ 0 ] - b.v[ 0 ], a.v[ 1 ] - b.v[ 1 ], a.v[ 2 ] - b.v[ 2 ] } };
	}

	static vec_t Cross( const vec_t& a, const vec_t& b ) {
		return vec_t{ { a.v[ 1 ] * b.v[ 2 ] - a.v[ 2 ] * b.v[ 1 ],
			a.v[ 2 ] * b.v[ 0 ] - a.v[ 0 ] * b.v[ 2 ],
			a.v[ 0 ] * b.v[ 1 ] - a.v[ 1 ] * b.v[ 0 ] } };
	}

	static vec_t Center( const std::vector< vec_t >& points ) {
		vec_t center = { { 0.0f, 0.0f, 0.0f } };
		for ( size_t i = 0; i < points.size(); ++i ) {
			for ( int axis = 0; axis < 3; ++axis ) {
				center.v[ axis ] += points[ i ].v[ axis ] / points.size();
			}
		}
		return center;
	}

	static bool MakePlane( vec_t normal, const vec_t& through, plane_t& plane, float minLength ) {
		const float length = std::sqrt( normal.v[ 0 ] * normal.v[ 0 ] + normal.v[ 1 ] * normal.v[ 1 ] + normal.v[ 2 ] * normal.v[ 2 ] );
		if ( !( length > minLength ) ) {		// nor NaN
			return false;
		}
		plane.v[ 3 ] = 0.0f;
		for ( int axis = 0; axis < 3; ++axis ) {
			plane.v[ axis ] = normal.v[ axis ] / length;
			plane.v[ 3 ] -= plane.v[ axis ] * through.v[ axis ];
		}
		return std::isfinite( plane.v[ 3 ] );
	}

	// the sum over the edges, so that a point on an edge does no harm
	static bool PlaneOf( const std::vector< vec_t >& points, plane_t& plane ) {
		const vec_t center = Center( points );
		vec_t normal = { { 0.0f, 0.0f, 0.0f } };
		for ( size_t i = 0; i < points.size(); ++i ) {
			const vec_t cross = Cross( Sub( points[ ( i + 1 ) % points.size() ], center ), Sub( points[ i ], center ) );
			for ( int axis = 0; axis < 3; ++axis ) {
				normal.v[ axis ] += cross.v[ axis ];
			}
		}
		return MakePlane( normal, center, plane, 1.0f );
	}

	// what is left of a polygon inside a plane; false if nothing is
	static bool Clip( std::vector< vec_t >& points, const plane_t& plane ) {
		std::vector< vec_t > kept;
		for ( size_t i = 0; i < points.size(); ++i ) {
			const vec_t& a = points[ i ];
			const vec_t& b = points[ ( i + 1 ) % points.size() ];
			const float da = plane.Distance( a ) - Slop();
			const float db = plane.Distance( b ) - Slop();
			if ( da <= 0.0f ) {
				kept.push_back( a );
			}
			if ( ( da < 0.0f && db > 0.0f ) || ( da > 0.0f && db < 0.0f ) ) {
				const float f = da / ( da - db );
				vec_t p;
				for ( int axis = 0; axis < 3; ++axis ) {
					p.v[ axis ] = a.v[ axis ] + ( b.v[ axis ] - a.v[ axis ] ) * f;
				}
				kept.push_back( p );
			}
		}
		points.swap( kept );
		return points.size() >= 3;
	}

	// false if there were too many windows
	bool Look_r( const vec_t& eye, int area, const std::vector< plane_t >& planes, int depth, Sight& sight ) {
		if ( depth >= MAX_DEPTH || !sight.Add( area, planes ) ) {
			return false;
		}

		for ( size_t i = 0; i < areaPortals[ area ].size(); ++i ) {
			const int index = areaPortals[ area ][ i ];
			const portal_t& portal = portals[ index ];
			// nor back out through one it came in by
			if ( inStack[ index ] || inStack[ index ^ 1 ] ) {
				continue;
			}
			const float distance = portal.plane.Distance( eye );
			if ( distance < -NearPortal() ) {
				continue;		// the eye is behind it
			}

			std::vector< vec_t > visible = portal.points;
			bool seen = true;
			for ( size_t p = 0; p < planes.size() && seen; ++p ) {
				seen = Clip( visible, planes[ p ] );
			}
			if ( distance < NearPortal() ) {
				// its plane is too near the eye to clip by, unless the portal itself is
				// elsewhere on that plane
				if ( !EyeNear( eye, portal.points ) && !seen ) {
					continue;
				}
				inStack[ index ] = 1;
				const bool room = Look_r( eye, portal.into, planes, depth + 1, sight );
				inStack[ index ] = 0;
				if ( !room ) {
					return false;
				}
				continue;
			}
			if ( !seen ) {
				continue;
			}

			std::vector< plane_t > through;
			const vec_t center = Center( visible );
			for ( size_t p = 0; p < visible.size(); ++p ) {
				const vec_t a = Sub( visible[ p ], eye );
				const vec_t b = Sub( visible[ ( p + 1 ) % visible.size() ], eye );
				plane_t plane;
				if ( !MakePlane( Cross( a, b ), eye, plane, 0.01f ) ) {
					continue;
				}
				if ( plane.Distance( center ) > 0.0f ) {
					for ( int axis = 0; axis < 4; ++axis ) {
						plane.v[ axis ] = -plane.v[ axis ];
					}
				}
				through.push_back( plane );
			}
			through.push_back( portal.plane );

			inStack[ index ] = 1;
			const bool room = Look_r( eye, portal.into, through, depth + 1, sight );
			inStack[ index ] = 0;
			if ( !room ) {
				return false;
			}
		}
		return true;
	}

	bool LookToLight_r( const vec_t& light, bool parallel, int area, const std::vector< plane_t >& planes, int depth,
			Sight& sight ) {
		if ( depth >= MAX_DEPTH || !sight.Add( area, planes ) ) {
			return false;
		}
		for ( size_t i = 0; i < areaPortals[ area ].size(); ++i ) {
			const int index = areaPortals[ area ][ i ];
			const portal_t& portal = portals[ index ];
			if ( inStack[ index ] || inStack[ index ^ 1 ] ) {
				continue;
			}
			// the light has to be behind it
			const float before = parallel ? portal.plane.v[ 0 ] * light.v[ 0 ] + portal.plane.v[ 1 ] * light.v[ 1 ] +
				portal.plane.v[ 2 ] * light.v[ 2 ] : portal.plane.Distance( light );
			if ( before > ( parallel ? 0.01f : Slop() ) ) {
				continue;
			}
			std::vector< vec_t > visible = portal.points;
			bool seen = true;
			for ( size_t p = 0; p < planes.size() && seen; ++p ) {
				seen = Clip( visible, planes[ p ] );
			}
			if ( !seen ) {
				continue;
			}
			std::vector< plane_t > through;
			const vec_t center = Center( visible );
			for ( size_t p = 0; p < visible.size(); ++p ) {
				const vec_t& a = visible[ p ];
				const vec_t& b = visible[ ( p + 1 ) % visible.size() ];
				plane_t plane;
				if ( !MakePlane( Cross( Sub( b, a ), parallel ? light : Sub( light, a ) ), a, plane, 0.01f ) ) {
					continue;
				}
				if ( plane.Distance( center ) > 0.0f ) {
					for ( int axis = 0; axis < 4; ++axis ) {
						plane.v[ axis ] = -plane.v[ axis ];
					}
				}
				through.push_back( plane );
			}
			if ( before < ( parallel ? -0.01f : -Slop() ) ) {
				through.push_back( portal.plane );
			} else {
				through.clear();	// edge on: too thin to clip by
			}

			inStack[ index ] = 1;
			const bool room = LookToLight_r( light, parallel, portal.into, through, depth + 1, sight );
			inStack[ index ] = 0;
			if ( !room ) {
				return false;
			}
		}
		return true;
	}

	static bool EyeNear( const vec_t& eye, const std::vector< vec_t >& points ) {
		for ( int axis = 0; axis < 3; ++axis ) {
			float low = points[ 0 ].v[ axis ], high = low;
			for ( size_t i = 1; i < points.size(); ++i ) {
				if ( points[ i ].v[ axis ] < low ) low = points[ i ].v[ axis ];
				if ( points[ i ].v[ axis ] > high ) high = points[ i ].v[ axis ];
			}
			if ( eye.v[ axis ] < low - NearPortal() || eye.v[ axis ] > high + NearPortal() ) {
				return false;
			}
		}
		return true;
	}
};

#endif
