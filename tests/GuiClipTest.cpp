// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: GuiClipTest.cpp
GuiClipWindingToBounds and GuiTextClipBounds (src/renderer/GuiClip.h).
GuiClipWindingToBounds cuts a GUI draw to a window's clip rectangle or to its
mask's range: a quad inside is kept whole, a quad outside is dropped, and a
quad that overhangs any combination of sides is cut to exactly the overlap,
with its texture coordinates interpolated.  idWinding2D::ClipByBounds, used
before, kept nothing that was inside a clip rectangle and made a triangle of a
quad overhanging two opposite sides.  GuiTextClipBounds resolves DrawText's
clipping from the active PushClipRect stack alone (#484).
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "GuiClip.h"

#include <cmath>
#include <cstdio>
#include <limits>

// Globals idLib refers to; nothing here calls through them
idCommon * common = NULL;
idSys * sys = NULL;
idDeclManager * declManager = NULL;
idCVar * idCVar::staticVars = NULL;
idCVarSystem * cvarSystem = NULL;
idFileSystem * fileSystem = NULL;

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

static bool Near( float a, float b ) {
	return std::fabs( a - b ) < 1e-3f;
}

// a quad from (x0, y0) to (x1, y1) with s, t running 0..1 across it
static idWinding2D Quad( float x0, float y0, float x1, float y1 ) {
	idWinding2D w;
	w.AddPoint( x0, y0, 0.0f, 0.0f );
	w.AddPoint( x1, y0, 1.0f, 0.0f );
	w.AddPoint( x1, y1, 1.0f, 1.0f );
	w.AddPoint( x0, y1, 0.0f, 1.0f );
	return w;
}

static float Area( const idWinding2D& w ) {
	float area = 0.0f;
	for ( int i = 0; i < w.GetNumPoints(); i++ ) {
		const idVec2& a = w[ i ];
		const idVec2& b = w[ ( i + 1 ) % w.GetNumPoints() ];
		area += a.x * b.y - b.x * a.y;
	}
	return std::fabs( area ) * 0.5f;
}

// every point within the bounds, and s, t matching the point's place in the
// original quad from (x0, y0) to (x1, y1)
static bool Consistent( const idWinding2D& w, const sdBounds2D& b, float x0, float y0, float x1, float y1 ) {
	for ( int i = 0; i < w.GetNumPoints(); i++ ) {
		const idVec2& p = w[ i ];
		const idVec2& st = w.GetST( i );
		if ( p.x < b.GetMins().x - 1e-3f || p.x > b.GetMaxs().x + 1e-3f ||
			p.y < b.GetMins().y - 1e-3f || p.y > b.GetMaxs().y + 1e-3f ) {
			return false;
		}
		if ( !Near( st.x, ( p.x - x0 ) / ( x1 - x0 ) ) || !Near( st.y, ( p.y - y0 ) / ( y1 - y0 ) ) ) {
			return false;
		}
	}
	return true;
}

static void Check( const char* name, float x0, float y0, float x1, float y1, float expectedArea ) {
	const sdBounds2D bounds( 0.0f, 0.0f, 50.0f, 50.0f );
	idWinding2D w = Quad( x0, y0, x1, y1 );
	const bool kept = GuiClipWindingToBounds( w, bounds );
	char what[ 256 ];
	if ( expectedArea == 0.0f ) {
		idStr::snPrintf( what, sizeof( what ), "%s: dropped", name );
		Expect( !kept, what );
		return;
	}
	idStr::snPrintf( what, sizeof( what ), "%s: kept with area %.1f (got %s, area %.1f, %d points)", name, expectedArea,
		kept ? "kept" : "dropped", Area( w ), w.GetNumPoints() );
	Expect( kept && Near( Area( w ), expectedArea ), what );
	idStr::snPrintf( what, sizeof( what ), "%s: points inside the bounds, texture coordinates interpolated", name );
	Expect( !kept || Consistent( w, bounds, x0, y0, x1, y1 ), what );
}

int main() {
	// bounds 0..50 x 0..50
	Check( "inside", 10, 10, 40, 40, 900 );
	Check( "equal to the bounds", 0, 0, 50, 50, 2500 );
	Check( "outside", 60, 10, 90, 40, 0 );
	Check( "touching an edge from outside", 50, 10, 80, 40, 0 );
	Check( "overhanging the left", -10, 10, 40, 40, 1200 );
	Check( "overhanging the left and top", -10, -10, 40, 40, 1600 );
	Check( "overhanging the left and right", -10, 10, 100, 30, 1000 );
	Check( "overhanging the top and bottom", 10, -10, 30, 100, 1000 );
	Check( "on the left edge, overhanging top and bottom", 0, -10, 20, 100, 1000 );
	Check( "covering the bounds", -10, -10, 100, 100, 2500 );
	Check( "a vertex on each edge, overhanging all sides", -10, 0, 60, 50, 2500 );

	// a mask range far larger (the 1e6 'unbounded' of ClipToMask) keeps the quad whole
	{
		idWinding2D w = Quad( 10, 10, 40, 40 );
		Expect( GuiClipWindingToBounds( w, sdBounds2D( -1.0e6f, 20.0f, 2.0e6f, 1.0e6f ) ) && Near( Area( w ), 600 ),
			"an unbounded axis: cut only on the other" );
	}
	// a 32-sided circle overhanging one edge keeps every point it has inside
	{
		idWinding2D w;
		for ( int i = 0; i < idWinding2D::MAX_POINTS; i++ ) {
			const float a = i * idMath::TWO_PI / idWinding2D::MAX_POINTS;
			w.AddPoint( 25.0f + 30.0f * idMath::Cos( a ), 25.0f + 20.0f * idMath::Sin( a ), 0.0f, 0.0f );
		}
		const bool kept = GuiClipWindingToBounds( w, sdBounds2D( 0, 0, 50, 50 ) );
		bool inside = true;
		for ( int i = 0; i < w.GetNumPoints(); i++ ) {
			inside &= w[ i ].x >= -1e-3f && w[ i ].x <= 50.001f;
		}
		Expect( kept && inside && w.GetNumPoints() >= 8, "a circle overhanging left and right: cut to the bounds" );
	}
	// a concave star with many points outside is dropped, not written past the arrays
	{
		idWinding2D w;
		for ( int i = 0; i < idWinding2D::MAX_POINTS; i++ ) {
			const float a = i * idMath::TWO_PI / idWinding2D::MAX_POINTS;
			const float r = ( i & 1 ) ? 10.0f : 80.0f;
			w.AddPoint( 25.0f + r * idMath::Cos( a ), 25.0f + r * idMath::Sin( a ), 0.0f, 0.0f );
		}
		GuiClipWindingToBounds( w, sdBounds2D( 0, 0, 50, 50 ) );
		Expect( w.GetNumPoints() <= idWinding2D::MAX_POINTS, "a concave star: at most MAX_POINTS points" );
	}
	// a winding of fewer than three points is never drawn
	{
		idWinding2D w;
		w.AddPoint( 10, 10, 0, 0 );
		w.AddPoint( 20, 20, 1, 1 );
		Expect( !GuiClipWindingToBounds( w, sdBounds2D( 0, 0, 50, 50 ) ), "two points: dropped" );
	}

	// DrawText clip stack resolution (#484): clips only to active PushClipRect
	// entries, never to the text's layout rectangle
	{
		const unsigned int NO_CLIP = 1u << 6;	// DTF_NOCLIPPING
		sdBounds2D out( 1.0f, 2.0f, 3.0f, 4.0f );

		// empty clip stack without DTF_NOCLIPPING: unclipped (HUD spare ammo "80" in a 4-unit rect)
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, NULL, 0, out ) == GUI_TEXT_UNCLIPPED &&
			Near( out.GetMins().x, 0.0f ) && Near( out.GetMins().y, 0.0f ) &&
			Near( out.GetMaxs().x, 0.0f ) && Near( out.GetMaxs().y, 0.0f ),
			"empty clip stack leaves DrawText unclipped and zeroes outClip" );

		// single active clip rect
		const sdBounds2D stack1[ 1 ] = { sdBounds2D( 10.0f, 20.0f, 100.0f, 50.0f ) };
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, stack1, 1, out ) == GUI_TEXT_CLIPPED &&
			Near( out.GetMins().x, 10.0f ) && Near( out.GetMins().y, 20.0f ) &&
			Near( out.GetMaxs().x, 110.0f ) && Near( out.GetMaxs().y, 70.0f ),
			"single clip rect clips DrawText to that rect" );

		// non-NULL pointer with count 0 or -1 (idList::Begin() after SetNum(0, false))
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, stack1, 0, out ) == GUI_TEXT_UNCLIPPED &&
			Near( out.GetMaxs().x, 0.0f ),
			"non-NULL clipRects with count 0 leaves DrawText unclipped" );
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, stack1, -1, out ) == GUI_TEXT_UNCLIPPED,
			"non-NULL clipRects with negative count leaves DrawText unclipped" );

		// single zero-width or inverted clip rect (e.g. sdUIProgress at 0%)
		const sdBounds2D zeroWidth[ 1 ] = { sdBounds2D( 10.0f, 20.0f, 0.0f, 50.0f ) };
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, zeroWidth, 1, out ) == GUI_TEXT_CULLED &&
			Near( out.GetMins().x, 0.0f ) && Near( out.GetMaxs().x, 0.0f ),
			"single zero-width clip rect culls DrawText and zeroes outClip" );
		sdBounds2D inverted;
		inverted.GetMins().Set( 50.0f, 20.0f );
		inverted.GetMaxs().Set( 10.0f, 70.0f );
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, &inverted, 1, out ) == GUI_TEXT_CULLED,
			"single inverted clip rect culls DrawText" );

		// NaN bound in clip rect is culled rather than passing as clipped
		const float nan = std::numeric_limits< float >::quiet_NaN();
		const sdBounds2D nanRect[ 1 ] = { sdBounds2D( nan, 0.0f, 50.0f, 50.0f ) };
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, nanRect, 1, out ) == GUI_TEXT_CULLED,
			"NaN clip rect culls DrawText" );

		// nested overlapping clip rects
		const sdBounds2D stack2[ 2 ] = {
			sdBounds2D( 10.0f, 20.0f, 100.0f, 50.0f ),
			sdBounds2D( 40.0f, 10.0f, 120.0f, 40.0f )
		};
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, stack2, 2, out ) == GUI_TEXT_CLIPPED &&
			Near( out.GetMins().x, 40.0f ) && Near( out.GetMins().y, 20.0f ) &&
			Near( out.GetMaxs().x, 110.0f ) && Near( out.GetMaxs().y, 50.0f ),
			"nested clip rects intersect to their overlap" );

		// disjoint nested clip rects: culled cleanly rather than producing inverted bounds
		const sdBounds2D disjoint[ 2 ] = {
			sdBounds2D( 0.0f, 0.0f, 20.0f, 20.0f ),
			sdBounds2D( 30.0f, 0.0f, 20.0f, 20.0f )
		};
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, disjoint, 2, out ) == GUI_TEXT_CULLED,
			"disjoint nested clip rects cull DrawText" );

		// three nested clip rects where 0 and 1 are disjoint and 2 overlaps 0: stays culled
		const sdBounds2D disjoint3[ 3 ] = {
			sdBounds2D( 0.0f, 0.0f, 20.0f, 20.0f ),
			sdBounds2D( 30.0f, 0.0f, 20.0f, 20.0f ),
			sdBounds2D( 5.0f, 5.0f, 10.0f, 10.0f )
		};
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, disjoint3, 3, out ) == GUI_TEXT_CULLED,
			"disjoint nested clip stack stays culled after a third overlapping rect" );

		// touching-only clip rects (zero width): culled
		const sdBounds2D touching[ 2 ] = {
			sdBounds2D( 0.0f, 0.0f, 20.0f, 20.0f ),
			sdBounds2D( 20.0f, 0.0f, 20.0f, 20.0f )
		};
		Expect( GuiTextClipBounds( true, 0x91u, NO_CLIP, touching, 2, out ) == GUI_TEXT_CULLED,
			"zero-area clip intersection culls DrawText" );

		// DTF_NOCLIPPING bypasses an active clip stack (IME popups outside edit boxes)
		Expect( GuiTextClipBounds( true, 0x91u | NO_CLIP, NO_CLIP, stack1, 1, out ) == GUI_TEXT_UNCLIPPED,
			"DTF_NOCLIPPING bypasses the active clip stack" );

		// EnableClipping(false) bypasses an active clip stack
		Expect( GuiTextClipBounds( false, 0x91u, NO_CLIP, stack1, 1, out ) == GUI_TEXT_UNCLIPPED,
			"clippingEnabled=false bypasses the active clip stack" );
	}

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: GUI winding and DrawText clipping keep exactly the overlap\n" );
	return 0;
}
