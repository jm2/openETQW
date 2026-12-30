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
Since the #536 review:
- R_OffViewEntityTraits: each render entity field gives its own trait, and no other.
- R_OffViewEntityInView: with ray tracing, an entity whose view space its scissor culled
  whole is out of view (nothing of it is in the scene); stencil shadows cast it from
  that space.
- R_OffViewPoseWork: what R_BuildDrawView already did with an entity this view (its
  callback, its snapshot) is not done again for its shadow: its answers, and the calls
  PoseOffViewModel makes for each, in the shape offview-caster-sites holds it to
  (SimulatePose; PoseOffViewModel itself needs a render world).
- R_ParallelShadowExtrusion, R_FarthestBoundsPoint: the lengths the reach tests take
  from a light's bounds.
- A randomized check, fixed seed: for boxes the view culls, every shadow point that
  sampling finds in view is one the reach tests let through (they are conservative).
  The sun's are sampled over each ray's whole run through its light bounds.
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "OffViewCasters.h"

#include <cstdio>
#include <cstring>
#include <string>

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

static void Expect( bool ok, const char* what, const char* detail ) {
	if ( !ok ) {
		std::printf( "FAIL: %s: %s\n", what, detail );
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

// the traits, by name, for R_OffViewEntityTraits' check
static const struct traitField_t {
	const char* name;
	bool offViewEntity_t::*flag;
} traitFields[] = {
	{ "inView", &offViewEntity_t::inView },
	{ "hasModel", &offViewEntity_t::hasModel },
	{ "callback", &offViewEntity_t::callback },
	{ "animated", &offViewEntity_t::animated },
	{ "stuffModel", &offViewEntity_t::stuffModel },
	{ "noShadow", &offViewEntity_t::noShadow },
	{ "weaponDepthHack", &offViewEntity_t::weaponDepthHack },
	{ "modelDepthHack", &offViewEntity_t::modelDepthHack },
	{ "instanced", &offViewEntity_t::instanced },
	{ "suppressedInView", &offViewEntity_t::suppressedInView },
	{ "onlyInOtherView", &offViewEntity_t::onlyInOtherView },
	{ "aboveGpuSpec", &offViewEntity_t::aboveGpuSpec },
	{ "beyondVisDist", &offViewEntity_t::beyondVisDist },
};

// the traits that differ from base, space-separated ("" when none)
static idStr ChangedTraits( const offViewEntity_t& base, const offViewEntity_t& traits ) {
	idStr changed;
	for ( size_t i = 0; i < sizeof( traitFields ) / sizeof( traitFields[ 0 ] ); ++i ) {
		if ( base.*traitFields[ i ].flag != traits.*traitFields[ i ].flag ) {
			if ( changed.Length() > 0 ) {
				changed += " ";
			}
			changed += traitFields[ i ].name;
		}
	}
	return changed;
}

static bool TestCallback( renderEntity_t*, const renderView_s*, int& ) {
	return false;
}

static const char* PoseWorkName( offViewPoseWork_t work ) {
	switch ( work ) {
		case OVW_CALLBACK_AND_INSTANTIATE: return "callback and instantiate";
		case OVW_INSTANTIATE: return "instantiate";
		case OVW_REUSE: return "reuse the view's snapshot";
		case OVW_NONE: return "none";
	}
	return "?";
}

// The calls PoseOffViewModel (tr_light.cpp) makes for each answer of R_OffViewPoseWork,
// in its shape, which offview-caster-sites holds it to: nothing for OVW_NONE, the view's
// snapshot for OVW_REUSE, else the render callback for OVW_CALLBACK_AND_INSTANTIATE
// when the entity has one, and then an instantiation. PoseOffViewModel needs a render
// world, so it is not run here. True: the entity has a pose for its shadow.
struct poseCalls_t {
	bool	hasCallback;	// renderEntity_t::callback
	int		callbacks;
	int		instantiations;
	bool	snapshot;		// the latest instantiation gave one
};

static bool SimulatePose( offViewPoseWork_t work, poseCalls_t& calls ) {
	if ( work == OVW_NONE ) {
		return false;
	}
	if ( work == OVW_REUSE ) {
		return calls.snapshot;
	}
	if ( work == OVW_CALLBACK_AND_INSTANTIATE && calls.hasCallback ) {
		calls.callbacks++;
	}
	calls.instantiations++;
	calls.snapshot = true;	// a model that instantiates
	return calls.snapshot;
}

// a small fixed-seed generator, the same sequence on every platform (xorshift32)
static unsigned int randomState = 2463534242u;
static float Random( float low, float high ) {
	randomState ^= randomState << 13;
	randomState ^= randomState >> 17;
	randomState ^= randomState << 5;
	return low + ( high - low ) * ( static_cast< float >( randomState >> 8 ) / 16777216.0f );
}

// The part of the ray from start along direction inside bounds, [ spanStart, spanEnd ]
// with spanStart >= 0; false if it misses them
static bool RaySpanInBounds( const idVec3& start, const idVec3& direction, const idBounds& bounds, float& spanStart,
		float& spanEnd ) {
	spanStart = 0.0f;
	spanEnd = idMath::INFINITY;
	for ( int axis = 0; axis < 3; ++axis ) {
		if ( idMath::Fabs( direction[ axis ] ) < 1e-6f ) {
			if ( start[ axis ] < bounds[ 0 ][ axis ] || start[ axis ] > bounds[ 1 ][ axis ] ) {
				return false;
			}
			continue;
		}
		const float t0 = ( bounds[ 0 ][ axis ] - start[ axis ] ) / direction[ axis ];
		const float t1 = ( bounds[ 1 ][ axis ] - start[ axis ] ) / direction[ axis ];
		spanStart = Max( spanStart, Min( t0, t1 ) );
		spanEnd = Min( spanEnd, Max( t0, t1 ) );
	}
	return spanStart <= spanEnd;
}

static idVec3 RandomDirection() {
	idVec3 direction;
	do {
		direction.Set( Random( -1.0f, 1.0f ), Random( -1.0f, 1.0f ), Random( -1.0f, 1.0f ) );
	} while ( direction.LengthSqr() > 1.0f || direction.LengthSqr() < 0.01f );
	direction.Normalize();
	return direction;
}

static bool InsidePlanes( const idVec3& point, const idPlane* planes, int numPlanes ) {
	for ( int i = 0; i < numPlanes; ++i ) {
		if ( planes[ i ].Distance( point ) >= 0.0f ) {
			return false;
		}
	}
	return true;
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
			"ray tracing: suppressShadowInLightID leaves that light out of the reach test" );
		Expect( R_RayTracedShadowMayReachView( corners, player, sunRight, 0.0f, lamps, 2, 1, planes, 5 ),
			"ray tracing: suppressShadowInLightID of another light leaves this one in it" );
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

	// Which surfaces of a posed or in-view model ray tracing takes for shadow rays (#480, #536)
	{
		struct surfaceCase_t {
			offViewRaySurface_t surface;
			bool expected;
			const char* name;
		};
		const surfaceCase_t cases[] = {
			{ { true, true, false, false, false }, true, "drawn, casts a shadow" },
			{ { false, true, false, false, false }, true, "shadow-only mesh (no stages), taken in view and off view (#480, #536)" },
			{ { true, false, false, false, false }, false, "drawn, casts no shadow" },
			{ { false, false, false, false, false }, false, "not drawn, casts no shadow" },
			{ { true, true, true, false, false }, false, "drawn, translucent" },
			{ { false, true, true, false, false }, true, "shadow-only mesh, default MC_TRANSLUCENT (numStages == 0, #480, #536)" },
			{ { true, true, false, true, false }, false, "drawn, skinned on the GPU: its vertices are the bind pose" },
			{ { false, true, false, true, false }, false, "shadow-only mesh, skinned on the GPU" },
			{ { true, true, false, false, true }, false, "drawn, built for one frame" },
			{ { false, true, false, false, true }, false, "shadow-only mesh, built for one frame" },
		};
		for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[ 0 ] ); ++i ) {
			const bool taken = R_RayTracedShadowSurface( cases[ i ].surface );
			std::printf( "ray tracing, surface %-68s %s\n", cases[ i ].name, taken ? "taken" : "left out" );
			Expect( taken == cases[ i ].expected, cases[ i ].name );
		}
	}

	// Per-entity ray-tracing shadow limits (in view and off view, #536): each renderEntity_t
	// and viewEntity_s field flips only its own trait, and R_RayTracedEntityShadows maps each
	// limit to TLAS exclusion vs dropping point/sun shadow masks.
	{
		static const struct rtTraitField_t {
			const char* name;
			bool rayTracedShadowEntity_t::*flag;
		} rtFields[] = {
			{ "hasEntity", &rayTracedShadowEntity_t::hasEntity },
			{ "noShadow", &rayTracedShadowEntity_t::noShadow },
			{ "weaponDepthHack", &rayTracedShadowEntity_t::weaponDepthHack },
			{ "modelDepthHack", &rayTracedShadowEntity_t::modelDepthHack },
			{ "suppressedInView", &rayTracedShadowEntity_t::suppressedInView },
			{ "outOfShadowRange", &rayTracedShadowEntity_t::outOfShadowRange },
			{ "dontCastFromAtmosLight", &rayTracedShadowEntity_t::dontCastFromAtmosLight },
			{ "suppressedInSunLight", &rayTracedShadowEntity_t::suppressedInSunLight },
		};
		auto changedRtTraits = []( const rayTracedShadowEntity_t& a, const rayTracedShadowEntity_t& b ) -> std::string {
			std::string changed;
			for ( size_t i = 0; i < sizeof( rtFields ) / sizeof( rtFields[ 0 ] ); ++i ) {
				if ( a.*rtFields[ i ].flag != b.*rtFields[ i ].flag ) {
					if ( !changed.empty() ) {
						changed += " ";
					}
					changed += rtFields[ i ].name;
				}
			}
			return changed;
		};

		const int viewID = 7;
		const int sunLightId = 19;
		const rayTracedShadowEntity_t worldTraits = R_RayTracedEntityShadowTraits( NULL, true, 0.5f, false, viewID, sunLightId );
		Expect( !worldTraits.hasEntity && !worldTraits.noShadow && !worldTraits.weaponDepthHack &&
			!worldTraits.modelDepthHack && !worldTraits.suppressedInView && !worldTraits.outOfShadowRange &&
			!worldTraits.dontCastFromAtmosLight && !worldTraits.suppressedInSunLight,
			"ray tracing shadow traits: world space (NULL entity) has no entity limits" );

		renderEntity_t entity;
		memset( static_cast< void* >( &entity ), 0, sizeof( entity ) );
		const rayTracedShadowEntity_t base = R_RayTracedEntityShadowTraits( &entity, false, 0.0f, true, viewID, sunLightId );
		Expect( base.hasEntity && changedRtTraits( base, base ) == "",
			"ray tracing shadow traits: plain entity has only hasEntity" );

		struct rtFieldCase_t {
			const char* name;
			const char* expected;
		};
		const rtFieldCase_t fieldCases[] = {
			{ "flags.noShadow", "noShadow" },
			{ "flags.weaponDepthHack", "weaponDepthHack" },
			{ "space->weaponDepthHack", "weaponDepthHack" },
			{ "entity.modelDepthHack 0.5", "modelDepthHack" },
			{ "space->modelDepthHack 0.5", "modelDepthHack" },
			{ "suppressShadowInViewID this view's", "suppressedInView" },
			{ "suppressShadowInViewID another view's", "" },
			{ "inShadowRange false (shadowSpec / shadowVisDistMult)", "outOfShadowRange" },
			{ "flags.dontCastFromAtmosLight", "dontCastFromAtmosLight" },
			{ "suppressShadowInLightID is sunLightId", "suppressedInSunLight" },
			{ "suppressShadowInLightID is another light", "" },
			{ "suppressShadowInLightID set when sunLightId is 0", "" },
		};
		for ( size_t i = 0; i < sizeof( fieldCases ) / sizeof( fieldCases[ 0 ] ); ++i ) {
			renderEntity_t changed = entity;
			bool spaceWeaponHack = false;
			float spaceModelHack = 0.0f;
			bool inShadowRange = true;
			int testSunId = sunLightId;
			switch ( i ) {
				case 0: changed.flags.noShadow = true; break;
				case 1: changed.flags.weaponDepthHack = true; break;
				case 2: spaceWeaponHack = true; break;
				case 3: changed.modelDepthHack = 0.5f; break;
				case 4: spaceModelHack = 0.5f; break;
				case 5: changed.suppressShadowInViewID = viewID; break;
				case 6: changed.suppressShadowInViewID = viewID + 1; break;
				case 7: inShadowRange = false; break;
				case 8: changed.flags.dontCastFromAtmosLight = true; break;
				case 9: changed.suppressShadowInLightID = sunLightId; break;
				case 10: changed.suppressShadowInLightID = sunLightId + 1; break;
				case 11: changed.suppressShadowInLightID = 5; testSunId = 0; break;
			}
			const rayTracedShadowEntity_t got = R_RayTracedEntityShadowTraits(
				&changed, spaceWeaponHack, spaceModelHack, inShadowRange, viewID, testSunId );
			const std::string diff = changedRtTraits( base, got );
			std::printf( "ray tracing shadow trait, %-54s -> %s\n", fieldCases[ i ].name,
				!diff.empty() ? diff.c_str() : "(none)" );
			Expect( diff == fieldCases[ i ].expected, fieldCases[ i ].name );
		}

		struct rtCastingCase_t {
			rayTracedShadowEntity_t traits;
			bool excludeFromScene;
			bool castsPointShadow;
			bool castsSunShadow;
			const char* name;
		};
		const rtCastingCase_t castingCases[] = {
			{ { false, true, true, true, true, true, true, true }, false, true, true,
				"world space (hasEntity false): always in scene, casts point and sun shadows" },
			{ { true, false, false, false, false, false, false, false }, false, true, true,
				"plain entity: in scene, casts point and sun shadows" },
			{ { true, false, true, false, false, false, false, false }, true, false, false,
				"weaponDepthHack: excluded from TLAS completely" },
			{ { true, false, false, true, false, false, false, false }, true, false, false,
				"modelDepthHack: excluded from TLAS completely" },
			{ { true, true, false, false, false, false, false, false }, false, false, false,
				"noShadow: kept in SCENE_MASK, casts neither point nor sun shadows" },
			{ { true, false, false, false, true, false, false, false }, false, false, false,
				"suppressShadowInViewID: kept in SCENE_MASK, casts neither point nor sun shadows" },
			{ { true, false, false, false, false, true, false, false }, false, false, false,
				"outOfShadowRange: kept in SCENE_MASK, casts neither point nor sun shadows" },
			{ { true, false, false, false, false, false, true, false }, false, true, false,
				"dontCastFromAtmosLight: casts point shadows, not sun shadows" },
			{ { true, false, false, false, false, false, false, true }, false, true, false,
				"suppressShadowInLightID == sunLightId: casts point shadows, not sun shadows" },
		};
		for ( size_t i = 0; i < sizeof( castingCases ) / sizeof( castingCases[ 0 ] ); ++i ) {
			const rayTracedShadowCasting_t got = R_RayTracedEntityShadows( castingCases[ i ].traits );
			std::printf( "ray tracing casting, %-60s -> excl=%d pt=%d sun=%d\n", castingCases[ i ].name,
				got.excludeFromScene ? 1 : 0, got.castsPointShadow ? 1 : 0, got.castsSunShadow ? 1 : 0 );
			Expect( got.excludeFromScene == castingCases[ i ].excludeFromScene &&
				got.castsPointShadow == castingCases[ i ].castsPointShadow &&
				got.castsSunShadow == castingCases[ i ].castsSunShadow,
				castingCases[ i ].name );
		}
	}

	// What each render entity field gives (OffViewEntityKind's traits): its own trait only,
	// so two fields swapped fail here
	{
		static int model;	// stands for a model: R_OffViewEntityTraits does not look into it
		const int viewID = 7;
		const int gpuSpec = 2;
		renderEntity_t entity;
		memset( static_cast< void* >( &entity ), 0, sizeof( entity ) );	// as the game clears one
		entity.hModel = reinterpret_cast< idRenderModel* >( &model );
		const offViewEntity_t base = R_OffViewEntityTraits( entity, false, false, false, false, viewID, gpuSpec );
		Expect( ChangedTraits( offViewEntity_t(), offViewEntity_t() ) == "" && base.hasModel &&
			ChangedTraits( base, base ) == "", "the base entity has a model and nothing else" );
		struct fieldCase_t {
			const char* name;
			const char* expected;	// the traits it changes
		};
		const fieldCase_t cases[] = {
			{ "callback", "callback" },
			{ "flags.noShadow", "noShadow" },
			{ "flags.weaponDepthHack", "weaponDepthHack" },
			{ "modelDepthHack 0.5", "modelDepthHack" },
			{ "numInsts 3", "instanced" },
			{ "suppressSurfaceInViewID this view's", "suppressedInView" },
			{ "suppressSurfaceInViewID another view's", "" },
			{ "allowSurfaceInViewID another view's", "onlyInOtherView" },
			{ "allowSurfaceInViewID this view's", "" },
			{ "drawSpec above com_gpuSpec", "aboveGpuSpec" },
			{ "drawSpec at com_gpuSpec", "" },
			{ "suppressShadowInViewID this view's (a shadow limit, applied per light)", "" },
			{ "shadowSpec above com_gpuSpec (a shadow limit, applied per light)", "" },
			{ "flags.dontCastFromAtmosLight (a shadow limit, applied per light)", "" },
			{ "the view made a space for it", "inView" },
			{ "its model is animated", "animated" },
			{ "its model is a stuff model", "stuffModel" },
			{ "beyond its maxVisDist", "beyondVisDist" },
			{ "no model (animated, stuff and beyond asked)", "hasModel" },
		};
		for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[ 0 ] ); ++i ) {
			renderEntity_t changed = entity;
			bool inView = false, animated = false, stuffModel = false, beyondVisDist = false;
			switch ( i ) {
				case 0: changed.callback = TestCallback; break;
				case 1: changed.flags.noShadow = true; break;
				case 2: changed.flags.weaponDepthHack = true; break;
				case 3: changed.modelDepthHack = 0.5f; break;
				case 4: changed.numInsts = 3; break;
				case 5: changed.suppressSurfaceInViewID = viewID; break;
				case 6: changed.suppressSurfaceInViewID = viewID + 1; break;
				case 7: changed.allowSurfaceInViewID = viewID + 1; break;
				case 8: changed.allowSurfaceInViewID = viewID; break;
				case 9: changed.drawSpec = gpuSpec + 1; break;
				case 10: changed.drawSpec = gpuSpec; break;
				case 11: changed.suppressShadowInViewID = viewID; break;
				case 12: changed.shadowSpec = gpuSpec + 1; break;
				case 13: changed.flags.dontCastFromAtmosLight = true; break;
				case 14: inView = true; break;
				case 15: animated = true; break;
				case 16: stuffModel = true; break;
				case 17: beyondVisDist = true; break;
				case 18: changed.hModel = NULL; animated = stuffModel = beyondVisDist = true; break;
			}
			const offViewEntity_t traits = R_OffViewEntityTraits( changed, inView, animated, stuffModel, beyondVisDist,
				viewID, gpuSpec );
			const idStr got = ChangedTraits( base, traits );
			std::printf( "render entity, %-70s -> %s\n", cases[ i ].name, got.Length() > 0 ? got.c_str() : "(none)" );
			char expectation[ 192 ];
			idStr::snPrintf( expectation, sizeof( expectation ), "%s changes %s", cases[ i ].name,
				cases[ i ].expected[ 0 ] != '\0' ? cases[ i ].expected : "no trait" );
			Expect( got == cases[ i ].expected, expectation );
		}
	}

	// Which entities count as in view: with ray tracing, not one whose only space the
	// view's scissor culled whole
	{
		struct inViewCase_t {
			bool hasSpace;
			bool culledWhole;
			bool rayTracing;
			bool expected;
			const char* name;
		};
		const inViewCase_t cases[] = {
			{ false, false, false, false, "no space, stencil shadows" },
			{ false, false, true, false, "no space, ray tracing" },
			{ true, false, false, true, "a space the view draws, stencil shadows" },
			{ true, false, true, true, "a space the view draws, ray tracing" },
			{ true, true, false, true, "a space its scissor culled whole, stencil shadows: casts from that space" },
			{ true, true, true, false, "a space its scissor culled whole, ray tracing: nothing of it is in the scene" },
		};
		for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[ 0 ] ); ++i ) {
			const bool inView = R_OffViewEntityInView( cases[ i ].hasSpace, cases[ i ].culledWhole, cases[ i ].rayTracing );
			std::printf( "%-82s %s\n", cases[ i ].name, inView ? "in view" : "off view" );
			Expect( inView == cases[ i ].expected, cases[ i ].name );
		}
		offViewEntity_t animated = CulledAnimated();
		animated.inView = R_OffViewEntityInView( true, true, true );
		Expect( R_OffViewCasterKind( animated, true ) == OVC_ANIMATED,
			"ray tracing: an animated model whose space the scissor culled whole casts as one the view culled" );
		animated.inView = R_OffViewEntityInView( true, true, false );
		Expect( R_OffViewCasterKind( animated, true ) == OVC_NONE,
			"stencil shadows: it casts from its space, not again off view" );
	}

	// What posing an animated model for its shadow takes, after what R_BuildDrawView did:
	// R_OffViewPoseWork's answer, then the calls PoseOffViewModel makes for it
	// (SimulatePose), counted with the view's own. An entity is called back at most once a
	// view and instantiated once, and has a pose when that instantiation gave a snapshot.
	{
		struct poseCase_t {
			bool calledBack;
			bool instantiateTried;
			bool instantiated;
			offViewPoseWork_t expected;
			int callbacks;			// the view's and the shadow's, together
			int instantiations;
			bool posed;
			const char* name;
		};
		const poseCase_t cases[] = {
			{ false, false, false, OVW_CALLBACK_AND_INSTANTIATE, 1, 1, true,
				"the view did nothing with it (its bounds are out of view)" },
			{ true, false, false, OVW_INSTANTIATE, 1, 1, true, "the view ran its callback, then culled it" },
			{ true, true, true, OVW_REUSE, 1, 1, true, "the view ran its callback and instantiated it, then culled it" },
			{ false, true, true, OVW_REUSE, 0, 1, true, "the view instantiated it (no callback), then culled it" },
			{ true, true, false, OVW_NONE, 1, 1, false, "the view's instantiation failed" },
			{ false, true, false, OVW_NONE, 0, 1, false, "the view's instantiation failed (no callback)" },
		};
		for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[ 0 ] ); ++i ) {
			const offViewPoseWork_t work = R_OffViewPoseWork( cases[ i ].calledBack, cases[ i ].instantiateTried,
				cases[ i ].instantiated );
			poseCalls_t calls;
			// the view runs the callback of one that has it, before it instantiates it
			calls.hasCallback = cases[ i ].calledBack || !cases[ i ].instantiateTried;
			calls.callbacks = cases[ i ].calledBack ? 1 : 0;
			calls.instantiations = cases[ i ].instantiateTried ? 1 : 0;
			calls.snapshot = cases[ i ].instantiated;
			const bool posed = SimulatePose( work, calls );
			std::printf( "%-62s %-25s %d callback(s), %d instantiation(s), %s\n", cases[ i ].name, PoseWorkName( work ),
				calls.callbacks, calls.instantiations, posed ? "posed" : "not posed" );
			Expect( work == cases[ i ].expected, cases[ i ].name );
			Expect( calls.callbacks == cases[ i ].callbacks && calls.instantiations == cases[ i ].instantiations &&
				posed == cases[ i ].posed, cases[ i ].name, "called back at most once a view, instantiated once" );
		}
	}

	// The lengths the reach tests take from a light's bounds
	{
		idVec3 corners[ 8 ];
		Corners( idBounds( idVec3( 0.0f, 0.0f, 0.0f ), idVec3( 10.0f, 10.0f, 50.0f ) ), corners );
		const idBounds tall( idVec3( -100.0f, -100.0f, -100.0f ), idVec3( 100.0f, 100.0f, 1000.0f ) );
		const float down = R_ParallelShadowExtrusion( corners, idVec3( 0.0f, 0.0f, -1.0f ), tall );
		std::printf( "sun straight down, box top at 50, light bounds to -100: extrusion %.2f\n", down );
		Expect( idMath::Fabs( down - 150.0f ) < 0.01f, "the sun's shadow runs from the box's top to the light bounds' floor" );
		idVec3 diagonal( 1.0f, -1.0f, 0.0f );
		diagonal.Normalize();
		const idBounds wide( idVec3( -100.0f, -200.0f, 0.0f ), idVec3( 300.0f, 50.0f, 10.0f ) );
		const float slanted = R_ParallelShadowExtrusion( corners, diagonal, wide );
		const float expected = 510.0f * idMath::SQRT_1OVER2;	// from the box's (0, 10) to the bounds' (300, -200)
		std::printf( "rays along (1, -1, 0): extrusion %.2f, expected %.2f\n", slanted, expected );
		Expect( idMath::Fabs( slanted - expected ) < 0.01f,
			"the extrusion takes the light bounds' corner furthest along the rays, whichever corner that is" );
		const idBounds lightBounds( idVec3( -100.0f, -50.0f, 0.0f ), idVec3( 300.0f, 50.0f, 200.0f ) );
		const float farthest = R_FarthestBoundsPoint( lightBounds, idVec3( 250.0f, 40.0f, 10.0f ) );
		const float farthestExpected = idMath::Sqrt( 350.0f * 350.0f + 90.0f * 90.0f + 190.0f * 190.0f );	// to (-100, -50, 200)
		std::printf( "farthest point of the light bounds from (250, 40, 10): %.2f, expected %.2f\n", farthest,
			farthestExpected );
		Expect( idMath::Fabs( farthest - farthestExpected ) < 0.01f,
			"the farthest point is the light bounds' farthest corner, whichever corner that is" );
	}

	// Randomized, with a fixed seed: boxes the view culls, and shadow points found by
	// sampling. Every shadow point in view must be let through by the reach tests.
	{
		const int trials = 40000;
		const int samples = 64;
		int culled = 0, hitsPoint = 0, hitsParallel = 0, hitsRayPoint = 0, hitsRaySun = 0;
		int missedPoint = 0, missedParallel = 0, missedRayPoint = 0, missedRaySun = 0;
		float longestSunSample = 0.0f, longestExtrusion = 0.0f;
		for ( int trial = 0; trial < trials; ++trial ) {
			// a view from the origin: 90 by 74 degrees, planes facing out; the fifth, on
			// -forward with SetDist( 4 ) (idPlane: normal * p = dist), is 4 units behind the eye
			const idVec3 forward = RandomDirection();
			idVec3 left, up;
			forward.NormalVectors( left, up );
			const float sx = idMath::Sin( DEG2RAD( 45.0f ) ), cx = idMath::Cos( DEG2RAD( 45.0f ) );
			const float sy = idMath::Sin( DEG2RAD( 37.0f ) ), cy = idMath::Cos( DEG2RAD( 37.0f ) );
			idPlane planes[ 5 ];
			planes[ 0 ].SetNormal( -( forward * sx + left * cx ) );
			planes[ 1 ].SetNormal( -( forward * sx - left * cx ) );
			planes[ 2 ].SetNormal( -( forward * sy + up * cy ) );
			planes[ 3 ].SetNormal( -( forward * sy - up * cy ) );
			planes[ 4 ].SetNormal( -forward );
			for ( int i = 0; i < 4; ++i ) {
				planes[ i ].SetDist( 0.0f );
			}
			planes[ 4 ].SetDist( 4.0f );
			// an oriented box near the view, which the view culls
			const idVec3 center( Random( -800.0f, 800.0f ), Random( -800.0f, 800.0f ), Random( -800.0f, 800.0f ) );
			const idVec3 extent( Random( 5.0f, 80.0f ), Random( 5.0f, 80.0f ), Random( 5.0f, 80.0f ) );
			const idMat3 axis = RandomDirection().ToMat3();
			idVec3 corners[ 8 ];
			idBounds world;
			world.Clear();
			for ( int corner = 0; corner < 8; ++corner ) {
				const idVec3 local( ( corner & 1 ) ? extent.x : -extent.x, ( corner & 2 ) ? extent.y : -extent.y,
					( corner & 4 ) ? extent.z : -extent.z );
				corners[ corner ] = center + axis * local;
				world.AddPoint( corners[ corner ] );
			}
			if ( !R_PointsOutsidePlanes( corners, 8, planes, 5 ) ) {
				continue;
			}
			culled++;
			// a point light and the sun, with light bounds as the stencil pass takes them
			const idVec3 origin( Random( -1500.0f, 1500.0f ), Random( -1500.0f, 1500.0f ), Random( -1500.0f, 1500.0f ) );
			const float radius = Random( 50.0f, 3000.0f );
			// bounds round the light, not centred on it (a projected light's are not)
			idBounds lightBounds( origin );
			lightBounds.AddPoint( origin + idVec3( Random( -radius, -0.2f * radius ), Random( -radius, -0.2f * radius ),
				Random( -radius, -0.2f * radius ) ) );
			lightBounds.AddPoint( origin + idVec3( Random( 0.2f * radius, radius ), Random( 0.2f * radius, radius ),
				Random( 0.2f * radius, radius ) ) );
			const idVec3 towardsSun = RandomDirection();
			const idVec3 sunRays = -towardsSun;
			idBounds sunBounds( idVec3( Random( -2000.0f, 0.0f ), Random( -2000.0f, 0.0f ), Random( -2000.0f, 0.0f ) ) );
			sunBounds.AddPoint( idVec3( Random( 0.0f, 2000.0f ), Random( 0.0f, 2000.0f ), Random( 0.0f, 2000.0f ) ) );
			const bool point = R_PointShadowMayReachView( corners, world, origin, R_FarthestBoundsPoint( lightBounds, origin ),
				planes, 5 );
			const float extrusion = R_ParallelShadowExtrusion( corners, sunRays, sunBounds );
			longestExtrusion = Max( longestExtrusion, extrusion );
			const bool parallel = R_ParallelShadowMayReachView( corners, sunRays, extrusion, planes, 5 );
			offViewRayLight_t rayLight;
			rayLight.origin = origin;
			rayLight.radius = radius;
			rayLight.lightId = 1;
			const bool rayPoint = R_RayTracedShadowMayReachView( corners, world, towardsSun, 0.0f, &rayLight, 1, 0, planes, 5 );
			const bool raySun = R_RayTracedShadowMayReachView( corners, world, towardsSun, 100000.0f, NULL, 0, 0, planes, 5 );
			bool foundPoint = false, foundParallel = false, foundRayPoint = false, foundRaySun = false;
			for ( int sample = 0; sample < samples; ++sample ) {
				const idVec3 q = center + axis * idVec3( Random( -extent.x, extent.x ), Random( -extent.y, extent.y ),
					Random( -extent.z, extent.z ) );
				// the point light's shadow of q: beyond q from the light, within its bounds
				// (stencil) or its sphere (ray tracing: a ray to the light stays within it)
				const idVec3 fromLight = q - origin;
				const float length = fromLight.Length();
				if ( length > 0.001f && length < 2.0f * radius ) {
					const idVec3 p = origin + fromLight * Random( 1.0f, 2.0f * radius / length );
					if ( InsidePlanes( p, planes, 5 ) ) {
						if ( lightBounds.ContainsPoint( p ) ) foundPoint = true;
						if ( ( p - origin ).Length() < radius ) foundRayPoint = true;
					}
				}
				// the sun's: along its rays, within the light bounds (stencil: anywhere on the
				// ray's run through them) or 100000 units (ray tracing)
				float spanStart, spanEnd;
				if ( RaySpanInBounds( q, sunRays, sunBounds, spanStart, spanEnd ) ) {
					longestSunSample = Max( longestSunSample, spanEnd );
					const idVec3 s = q + sunRays * Random( spanStart, spanEnd );
					if ( InsidePlanes( s, planes, 5 ) && sunBounds.ContainsPoint( s ) ) foundParallel = true;
				}
				if ( InsidePlanes( q + sunRays * Random( 0.0f, 100000.0f ), planes, 5 ) ) foundRaySun = true;
			}
			hitsPoint += foundPoint;
			hitsParallel += foundParallel;
			hitsRayPoint += foundRayPoint;
			hitsRaySun += foundRaySun;
			missedPoint += foundPoint && !point;
			missedParallel += foundParallel && !parallel;
			missedRayPoint += foundRayPoint && !rayPoint;
			missedRaySun += foundRaySun && !raySun;
		}
		std::printf( "randomized: %d culled boxes; shadows found in view (point, sun, ray-traced point, ray-traced sun):"
			" %d %d %d %d; of those the tests dropped: %d %d %d %d\n", culled, hitsPoint, hitsParallel, hitsRayPoint,
			hitsRaySun, missedPoint, missedParallel, missedRayPoint, missedRaySun );
		std::printf( "randomized: the sun's samples run to %.0f units along its rays (the longest extrusion %.0f)\n",
			longestSunSample, longestExtrusion );
		Expect( hitsPoint >= 100 && hitsParallel >= 100 && hitsRayPoint >= 100 && hitsRaySun >= 100,
			"randomized: sampling finds enough shadows in view to test the reach tests on" );
		Expect( missedPoint == 0, "randomized: no point light's shadow in view is dropped" );
		Expect( missedParallel == 0, "randomized: no sun shadow in view is dropped" );
		Expect( missedRayPoint == 0, "randomized: no ray-traced point light's shadow in view is dropped" );
		Expect( missedRaySun == 0, "randomized: no ray-traced sun shadow in view is dropped" );
	}

	if ( failures == 0 ) {
		std::printf( "offview-casters: all checks passed\n" );
		return 0;
	}
	std::printf( "offview-casters: %d check(s) failed\n", failures );
	return 1;
}
