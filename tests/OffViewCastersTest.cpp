// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: OffViewCastersTest.cpp
src/renderer/OffViewCasters.h (#536), the off-view shadow casters' decisions, which
src/renderer/tr_light.cpp takes (offview-caster-sites checks that it does):
- R_OffViewCasterKind: what an entity the view culled casts into it. Static models
  cast, as since #128. An animated model (an MD5 player or vehicle) casts too, posed
  for its shadow, render callback and all, as Doom 3's interactions do; before #536 it
  cast nothing. The view's limits and the shadow limits still hold.
- R_OffViewLightStep: an animated one is posed only for a light whose shadow of its
  bounds may reach the view, and once a view, however many lights need it.
- R_PointShadowMayReachView, R_ParallelShadowMayReachView: whether the shadow of a box
  just outside the view falls into it, for a lamp and for the sun.
- R_RayTracedShadowMayReachView, R_RayTracedShadowSurface: with ray tracing, whether the
  box can stop a shadow ray from the view (towards the sun, or a point light within its
  sphere), and which posed surfaces go into the scene for those rays.
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "OffViewCasters.h"

#include <cstdio>
#include <cstring>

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

static const char* KindName( offViewCasterKind_t kind ) {
	switch ( kind ) {
		case OVC_NONE: return "none";
		case OVC_STATIC: return "static";
		case OVC_ANIMATED: return "animated";
	}
	return "?";
}

static const char* StepName( offViewLightStep_t step ) {
	switch ( step ) {
		case OVL_SKIP: return "skip";
		case OVL_CAST: return "cast";
		case OVL_POSE_AND_CAST: return "pose and cast";
	}
	return "?";
}

static offViewCasterKind_t Kind( const char* name, const offViewEntity_t& entity, bool animatedCasters = true ) {
	const offViewCasterKind_t kind = R_OffViewCasterKind( entity, animatedCasters );
	std::printf( "%-58s %s\n", name, KindName( kind ) );
	return kind;
}

static offViewEntity_t CulledStatic() {
	offViewEntity_t entity;
	memset( &entity, 0, sizeof( entity ) );
	entity.hasModel = true;
	return entity;
}

// an MD5 player or vehicle: the game sets idEntity::ModelCallback on every animated entity
static offViewEntity_t CulledAnimated() {
	offViewEntity_t entity = CulledStatic();
	entity.animated = true;
	entity.callback = true;
	return entity;
}

// eight corners of a world box, in R_PointShadowMayReachView's order (any order holds)
static void Corners( const idBounds& box, idVec3 corners[ 8 ] ) {
	for ( int corner = 0; corner < 8; ++corner ) {
		corners[ corner ].Set( box[ corner & 1 ].x, box[ ( corner >> 1 ) & 1 ].y, box[ ( corner >> 2 ) & 1 ].z );
	}
}

int main() {
	// Which entities the view culled cast into it
	{
		Expect( Kind( "static model, culled", CulledStatic() ) == OVC_STATIC,
			"a static model the view culled casts its surfaces (#128)" );
		offViewEntity_t animated = CulledAnimated();
		Expect( Kind( "animated model with its callback, culled", animated ) == OVC_ANIMATED,
			"an animated model the view culled casts, posed for its shadow (#536)" );
		animated.callback = false;
		Expect( Kind( "animated model without a callback, culled", animated ) == OVC_ANIMATED,
			"an animated model without a callback casts too" );
		Expect( Kind( "animated model, r_offViewAnimatedShadows 0", CulledAnimated(), false ) == OVC_NONE,
			"r_offViewAnimatedShadows 0: an animated model the view culled casts nothing" );
		Expect( Kind( "static model, r_offViewAnimatedShadows 0", CulledStatic(), false ) == OVC_STATIC,
			"r_offViewAnimatedShadows 0 leaves the static casters" );
		offViewEntity_t staticCallback = CulledStatic();
		staticCallback.callback = true;
		Expect( Kind( "static model with a callback, culled", staticCallback ) == OVC_NONE,
			"a static model with a callback is left out, as before: the callback can change the model" );

		for ( int shape = 0; shape < 2; ++shape ) {
			const offViewEntity_t base = shape == 0 ? CulledStatic() : CulledAnimated();
			const char* what = shape == 0 ? "static" : "animated";
			struct exclusion_t {
				const char* name;
				bool offViewEntity_t::*flag;
			};
			const exclusion_t exclusions[] = {
				{ "in view (the view made a space for it)", &offViewEntity_t::inView },
				{ "noShadow", &offViewEntity_t::noShadow },
				{ "weaponDepthHack", &offViewEntity_t::weaponDepthHack },
				{ "modelDepthHack", &offViewEntity_t::modelDepthHack },
				{ "instanced", &offViewEntity_t::instanced },
				{ "suppressSurfaceInViewID is this view's", &offViewEntity_t::suppressedInView },
				{ "allowSurfaceInViewID is another view's", &offViewEntity_t::onlyInOtherView },
				{ "drawSpec above com_gpuSpec", &offViewEntity_t::aboveGpuSpec },
				{ "beyond maxVisDist", &offViewEntity_t::beyondVisDist },
				{ "stuff model", &offViewEntity_t::stuffModel },
			};
			for ( size_t i = 0; i < sizeof( exclusions ) / sizeof( exclusions[ 0 ] ); ++i ) {
				offViewEntity_t entity = base;
				entity.*exclusions[ i ].flag = true;
				char name[ 128 ];
				idStr::snPrintf( name, sizeof( name ), "%s model, %s", what, exclusions[ i ].name );
				char expectation[ 160 ];
				idStr::snPrintf( expectation, sizeof( expectation ), "%s: no off-view caster", name );
				Expect( Kind( name, entity ) == OVC_NONE, expectation );
			}
		}
		offViewEntity_t noModel = CulledAnimated();
		noModel.hasModel = false;
		Expect( Kind( "no model", noModel ) == OVC_NONE, "an entity without a model casts nothing" );
	}

	// What each light does with a group
	{
		struct stepCase_t {
			offViewPose_t pose;
			bool boundsKnown;
			bool mayReach;
			offViewLightStep_t expected;
			const char* name;
		};
		const stepCase_t cases[] = {
			{ OVP_STATIC, true, true, OVL_CAST, "static, its shadow may reach the view: cast" },
			{ OVP_STATIC, true, false, OVL_SKIP, "static, its shadow cannot reach the view: skip" },
			{ OVP_STATIC, false, false, OVL_CAST, "static, bounds unknown: cast, as since #128" },
			{ OVP_PENDING, true, true, OVL_POSE_AND_CAST, "animated, not posed, its shadow may reach the view: pose and cast" },
			{ OVP_PENDING, true, false, OVL_SKIP, "animated, not posed, its shadow cannot reach the view: skip, not posed" },
			{ OVP_PENDING, false, false, OVL_SKIP, "animated, bounds unknown: skip, not posed (nothing bounds the cost)" },
			{ OVP_POSED, true, true, OVL_CAST, "animated, posed for an earlier light: cast, not posed again" },
			{ OVP_POSED, true, false, OVL_SKIP, "animated, posed, this light's shadow cannot reach the view: skip" },
			{ OVP_FAILED, true, true, OVL_SKIP, "animated, could not be posed: skip" },
		};
		for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[ 0 ] ); ++i ) {
			const offViewLightStep_t step = R_OffViewLightStep( cases[ i ].pose, cases[ i ].boundsKnown, cases[ i ].mayReach );
			std::printf( "%-90s %s\n", cases[ i ].name, StepName( step ) );
			Expect( step == cases[ i ].expected, cases[ i ].name );
		}

		// four lights, as AddOffViewShadows walks them: posed once, for the second
		offViewPose_t pose = OVP_PENDING;
		const bool reaches[ 4 ] = { false, true, true, true };
		int poses = 0;
		int casts = 0;
		for ( int light = 0; light < 4; ++light ) {
			const offViewLightStep_t step = R_OffViewLightStep( pose, true, reaches[ light ] );
			if ( step == OVL_POSE_AND_CAST ) {
				poses++;
				pose = OVP_POSED;
			}
			if ( step != OVL_SKIP ) {
				casts++;
			}
		}
		std::printf( "four lights, the first's shadow out of view: %d pose(s), %d light(s) cast\n", poses, casts );
		Expect( poses == 1, "an animated model is posed once a view however many lights need it" );
		Expect( casts == 3, "every light whose shadow of it may reach the view casts it" );
	}

	// Whether the shadow of a box just outside the view falls into it. The view: the eye
	// at the origin looking along +x, 90 degrees each way; planes face out of it.
	{
		const float s = idMath::SQRT_1OVER2;
		const idPlane planes[ 5 ] = {
			idPlane( -s, s, 0.0f, 0.0f ),		// left: outside where y > x
			idPlane( -s, -s, 0.0f, 0.0f ),		// right: outside where -y > x
			idPlane( -s, 0.0f, s, 0.0f ),		// top: outside where z > x
			idPlane( -s, 0.0f, -s, 0.0f ),		// bottom: outside where -z > x
			idPlane( -1.0f, 0.0f, 0.0f, 4.0f ),	// near: outside where x < 4
		};
		// a player just off the left edge, 500 units ahead
		const idBounds player( idVec3( 470.0f, 570.0f, -40.0f ), idVec3( 530.0f, 630.0f, 40.0f ) );
		idVec3 corners[ 8 ];
		Corners( player, corners );
		idVec3 inside[ 8 ];
		Corners( idBounds( idVec3( 490.0f, -10.0f, -10.0f ), idVec3( 510.0f, 10.0f, 10.0f ) ), inside );
		Expect( !R_PointsOutsidePlanes( inside, 8, planes, 5 ), "the test view holds a box in front of it" );
		Expect( R_PointsOutsidePlanes( corners, 8, planes, 5 ), "the player is outside the test view" );

		// a lamp further left throws its shadow right, into the view
		const bool lampBeyond = R_PointShadowMayReachView( corners, player, idVec3( 500.0f, 900.0f, 0.0f ), 2000.0f, planes, 5 );
		std::printf( "lamp beyond the player, shadow towards the view: %s\n", lampBeyond ? "may reach" : "cannot reach" );
		Expect( lampBeyond, "a lamp beyond a player just off screen throws its shadow into the view" );
		// a lamp in view throws it further left, away from the view
		const bool lampInView = R_PointShadowMayReachView( corners, player, idVec3( 500.0f, 200.0f, 0.0f ), 2000.0f, planes, 5 );
		std::printf( "lamp in view, shadow away from the view: %s\n", lampInView ? "may reach" : "cannot reach" );
		Expect( !lampInView, "a lamp in view throws the shadow of a player off screen away from the view" );
		// the shadow ends where the light does: a lamp beyond, reaching 280 units, 10 past the player
		const bool lampShort = R_PointShadowMayReachView( corners, player, idVec3( 500.0f, 900.0f, 0.0f ), 280.0f, planes, 5 );
		std::printf( "lamp beyond, its light ending 280 units away: %s\n", lampShort ? "may reach" : "cannot reach" );
		Expect( !lampShort, "a shadow ends where its light does" );
		const bool lampInside = R_PointShadowMayReachView( corners, player, idVec3( 500.0f, 600.0f, 0.0f ), 2000.0f, planes, 5 );
		Expect( lampInside, "a light inside the box: its shadow goes every way" );

		// the sun, rays running right (into the view) or left (away from it)
		idVec3 towardsView( 0.0f, -1.0f, -1.0f );
		towardsView.Normalize();
		idVec3 awayFromView( 0.0f, 1.0f, -1.0f );
		awayFromView.Normalize();
		const bool sunInto = R_ParallelShadowMayReachView( corners, towardsView, 4000.0f, planes, 5 );
		const bool sunAway = R_ParallelShadowMayReachView( corners, awayFromView, 4000.0f, planes, 5 );
		std::printf( "sun, rays towards the view: %s; away from it: %s\n", sunInto ? "may reach" : "cannot reach",
			sunAway ? "may reach" : "cannot reach" );
		Expect( sunInto, "the sun throws the shadow of a player just off screen into the view" );
		Expect( !sunAway, "the sun throws it away from the view" );
		Expect( !R_ParallelShadowMayReachView( corners, towardsView, 0.0f, planes, 5 ),
			"with no length the shadow is the box, outside the view" );
		Expect( !R_ParallelShadowMayReachView( corners, towardsView, -100.0f, planes, 5 ),
			"a negative length is no length" );

		// all together, for an animated player off the left edge and a lamp beyond it
		const offViewCasterKind_t kind = R_OffViewCasterKind( CulledAnimated(), true );
		const offViewLightStep_t step = R_OffViewLightStep( kind == OVC_ANIMATED ? OVP_PENDING : OVP_STATIC, true, lampBeyond );
		std::printf( "animated player off screen, lamp beyond: %s, %s\n", KindName( kind ), StepName( step ) );
		Expect( kind == OVC_ANIMATED && step == OVL_POSE_AND_CAST,
			"an animated player just off screen is posed and casts into the view" );

		// With ray tracing: lighting.comp's shadow rays, from what the view sees towards
		// the sun (100000 units) and towards each point light within its sphere
		idVec3 sunLeft( 0.0f, 1.0f, 1.0f );		// up and to the left: shadows fall right, into the view
		sunLeft.Normalize();
		idVec3 sunRight( 0.0f, -1.0f, 1.0f );
		sunRight.Normalize();
		const bool raySunLeft = R_RayTracedShadowMayReachView( corners, player, sunLeft, 100000.0f, NULL, 0, 0, planes, 5 );
		const bool raySunRight = R_RayTracedShadowMayReachView( corners, player, sunRight, 100000.0f, NULL, 0, 0, planes, 5 );
		std::printf( "ray tracing, sun on the left: %s; on the right: %s\n", raySunLeft ? "may reach" : "cannot reach",
			raySunRight ? "may reach" : "cannot reach" );
		Expect( raySunLeft, "ray tracing: a sun on the player's far side throws its shadow into the view" );
		Expect( !raySunRight, "ray tracing: a sun on the view's side throws it away" );
		Expect( !R_RayTracedShadowMayReachView( corners, player, sunLeft, 0.0f, NULL, 0, 0, planes, 5 ),
			"ray tracing: no sun shadows (r_rayTracingShadowStrength 0), no lights: nothing reaches" );

		offViewRayLight_t lamps[ 2 ];
		lamps[ 0 ].origin.Set( 500.0f, 200.0f, 0.0f );	// in view: the shadow goes left
		lamps[ 0 ].radius = 2000.0f;
		lamps[ 0 ].lightId = 1;
		lamps[ 1 ].origin.Set( 500.0f, 900.0f, 0.0f );	// beyond the player: the shadow goes right
		lamps[ 1 ].radius = 2000.0f;
		lamps[ 1 ].lightId = 2;
		const bool rayLampInView = R_RayTracedShadowMayReachView( corners, player, sunRight, 0.0f, lamps, 1, 0, planes, 5 );
		const bool rayLamps = R_RayTracedShadowMayReachView( corners, player, sunRight, 0.0f, lamps, 2, 0, planes, 5 );
		std::printf( "ray tracing, a lamp in view: %s; and a lamp beyond the player: %s\n",
			rayLampInView ? "may reach" : "cannot reach", rayLamps ? "may reach" : "cannot reach" );
		Expect( !rayLampInView, "ray tracing: a lamp in view throws the shadow of a player off screen away" );
		Expect( rayLamps, "ray tracing: a lamp beyond a player off screen throws its shadow into the view" );
		Expect( !R_RayTracedShadowMayReachView( corners, player, sunRight, 0.0f, lamps, 2, 2, planes, 5 ),
			"ray tracing: suppressShadowInLightID leaves out that light" );
		Expect( R_RayTracedShadowMayReachView( corners, player, sunRight, 0.0f, lamps, 2, 1, planes, 5 ),
			"ray tracing: suppressShadowInLightID of another light leaves this one" );
		lamps[ 1 ].radius = 250.0f;	// the player is 270 units from it
		const bool rayLampShort = R_RayTracedShadowMayReachView( corners, player, sunRight, 0.0f, lamps, 2, 0, planes, 5 );
		std::printf( "ray tracing, the lamp beyond lighting 250 units, the player 270 away: %s\n",
			rayLampShort ? "may reach" : "cannot reach" );
		Expect( !rayLampShort, "ray tracing: a box outside a light's sphere stops none of its rays" );

		// all together, as AddRayTracingOffViewCasters takes them: all the lights at once
		const offViewLightStep_t rayStep = kind == OVC_ANIMATED ? R_OffViewLightStep( OVP_PENDING, true, raySunLeft ) : OVL_SKIP;
		std::printf( "ray tracing, animated player off screen, sun on the left: %s, %s\n", KindName( kind ),
			StepName( rayStep ) );
		Expect( rayStep == OVL_POSE_AND_CAST, "ray tracing: an animated player just off screen is posed for the shadow rays" );
	}

	// Which surfaces of a posed model ray tracing takes for the shadow rays: what it takes in view
	{
		struct surfaceCase_t {
			offViewRaySurface_t surface;
			bool expected;
			const char* name;
		};
		const surfaceCase_t cases[] = {
			{ { true, true, false, false, false }, true, "drawn, casts a shadow" },
			{ { false, true, false, false, false }, false, "shadow-only mesh (no stages), left out in view too" },
			{ { true, false, false, false, false }, false, "drawn, casts no shadow" },
			{ { true, true, true, false, false }, false, "translucent" },
			{ { true, true, false, true, false }, false, "skinned on the GPU: its vertices are the bind pose" },
			{ { true, true, false, false, true }, false, "built for one frame" },
		};
		for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[ 0 ] ); ++i ) {
			const bool taken = R_RayTracedShadowSurface( cases[ i ].surface );
			std::printf( "ray tracing, surface %-54s %s\n", cases[ i ].name, taken ? "taken" : "left out" );
			Expect( taken == cases[ i ].expected, cases[ i ].name );
		}
	}

	if ( failures == 0 ) {
		std::printf( "offview-casters: all checks passed\n" );
		return 0;
	}
	std::printf( "offview-casters: %d check(s) failed\n", failures );
	return 1;
}
