// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __RENDERER_OFFVIEWCASTERS_H__
#define __RENDERER_OFFVIEWCASTERS_H__

/*
===============================================================================

Off-view shadow casters (#128, #536)

Doom 3 takes a light's shadow casters from the light's interactions, whatever the view
sees. idInteraction::AddActiveInteraction instantiates an entity's dynamic model, running
its render callback first, when the entity is out of view but its shadow may be in it
(src/renderer/Interaction.cpp and the Doom 3 R_EntityDefDynamicModel kept in tr_light.cpp,
both compiled out). This engine builds a view's casters from what the view draws, so
tr_light.cpp's off-view pass adds those the view culled. These are its decisions, kept
apart so the unit test can call them.

===============================================================================
*/

// An entity, as the off-view pass sees it
struct offViewEntity_t {
	bool	inView;				// the view made a space for it: what it casts comes from that
	bool	hasModel;
	bool	callback;			// a render callback (the game's idEntity::ModelCallback builds an MD5's animation frame)
	bool	animated;			// its model is posed per view (IsDynamicModel() != DM_STATIC: an MD5 with joints)
	bool	stuffModel;			// grass and rubbish (R_IsStuffModel)
	bool	noShadow;
	bool	weaponDepthHack;
	bool	modelDepthHack;		// modelDepthHack != 0
	bool	instanced;			// numInsts > 0: drawn per instance, never culled whole
	bool	suppressedInView;	// suppressSurfaceInViewID is this view's
	bool	onlyInOtherView;	// allowSurfaceInViewID is another view's
	bool	aboveGpuSpec;		// drawSpec above com_gpuSpec
	bool	beyondVisDist;		// beyond its maxVisDist from this view
};

enum offViewCasterKind_t {
	OVC_NONE,		// casts nothing from outside the view
	OVC_STATIC,		// its model's surfaces, as they are
	OVC_ANIMATED	// posed for its shadow, once a view, when a light's shadow of its bounds may reach the view
};

/*
====================
R_OffViewEntityInView

Whether an entity counts as in view for the off-view pass. hasSpace: the view made a
space for it; spacesCulledWhole: every such space was culled whole, by an empty scissor
rect (R_SetEntityDefViewEntity), so the view draws none of its surfaces. Stencil shadows
cast those from their spaces (GatherOffViewCasters: "spaces culled whole by their
scissor"). Ray tracing has nothing of such an entity in its scene, as its scene is the
view's draw surfaces, so for ray tracing it is out of view (#536 review).
====================
*/
inline bool R_OffViewEntityInView( bool hasSpace, bool spacesCulledWhole, bool rayTracing ) {
	return hasSpace && !( rayTracing && spacesCulledWhole );
}

/*
====================
R_OffViewEntityTraits

An entity's traits from its render entity (tr_light.cpp's OffViewEntityKind). What needs
its model or the view's distance test the caller gives: animated (IsDynamicModel() !=
DM_STATIC), stuffModel (R_IsStuffModel) and beyondVisDist (R_DistanceVisibility at its
maxVisDist, as EntityVisibleBeforeSnapshot tests it). viewID is the view's, gpuSpec
com_gpuSpec. The rest is the render entity's own fields.
====================
*/
inline offViewEntity_t R_OffViewEntityTraits( const renderEntity_t& entity, bool inView, bool animated, bool stuffModel,
		bool beyondVisDist, int viewID, int gpuSpec ) {
	offViewEntity_t traits;
	memset( &traits, 0, sizeof( traits ) );
	traits.inView = inView;
	traits.hasModel = entity.hModel != NULL;
	traits.callback = entity.callback != NULL;
	traits.animated = traits.hasModel && animated;
	traits.stuffModel = traits.hasModel && stuffModel;
	traits.noShadow = entity.flags.noShadow;
	traits.weaponDepthHack = entity.flags.weaponDepthHack;
	traits.modelDepthHack = entity.modelDepthHack != 0.0f;
	traits.instanced = entity.numInsts > 0;
	traits.suppressedInView = entity.suppressSurfaceInViewID != 0 && entity.suppressSurfaceInViewID == viewID;
	traits.onlyInOtherView = entity.allowSurfaceInViewID != 0 && entity.allowSurfaceInViewID != viewID;
	traits.aboveGpuSpec = entity.drawSpec > gpuSpec;
	traits.beyondVisDist = traits.hasModel && beyondVisDist;
	return traits;
}

/*
====================
R_OffViewCasterKind

What an entity the view culled casts into it; one in view casts from its space. The
view draws nothing of a culled one, so the limits the view would have put on drawing it
hold (spec, distance, the view ids), and so do the shadow limits of the pass in view
(noShadow, the depth hacks). An animated model
is posed only for a light that needs it, with its render callback run first, as
Doom 3's R_EntityDefDynamicModel does; animatedCasters is r_offViewAnimatedShadows. A
static model with a callback is still left out: the callback can change the model.
====================
*/
inline offViewCasterKind_t R_OffViewCasterKind( const offViewEntity_t& entity, bool animatedCasters ) {
	if ( entity.inView || !entity.hasModel || entity.suppressedInView || entity.onlyInOtherView || entity.aboveGpuSpec ||
			entity.beyondVisDist ) {
		return OVC_NONE;
	}
	if ( entity.noShadow || entity.weaponDepthHack || entity.modelDepthHack || entity.instanced ||
			entity.stuffModel ) {
		return OVC_NONE;
	}
	if ( entity.animated ) {
		return animatedCasters ? OVC_ANIMATED : OVC_NONE;
	}
	return entity.callback ? OVC_NONE : OVC_STATIC;
}

// An off-view group's pose across the lights of one view
enum offViewPose_t {
	OVP_STATIC,		// nothing to pose
	OVP_PENDING,	// animated, and no light has needed it yet
	OVP_POSED,		// posed for this view
	OVP_FAILED		// could not be posed (no model after its callback, invalid joints): casts nothing
};

enum offViewLightStep_t {
	OVL_SKIP,			// this light takes none of the group
	OVL_CAST,			// this light takes its casters
	OVL_POSE_AND_CAST	// pose it first, then take its casters
};

/*
====================
R_OffViewLightStep

What one light does with an off-view group (with ray tracing, all of the view's lights
at once). boundsKnown: the group's bounds are not
cleared; mayReach: they touch the light and their shadow may reach the view
(R_PointShadowMayReachView, R_ParallelShadowMayReachView). A group whose bounds are not
known casts, as the static pass always did; an animated one is not posed then, as
nothing would bound the cost (an entity the view culled had bounds to cull it by).
Posing makes the group POSED or FAILED, so it happens once a view however many lights
need it.
====================
*/
inline offViewLightStep_t R_OffViewLightStep( offViewPose_t pose, bool boundsKnown, bool mayReach ) {
	if ( boundsKnown && !mayReach ) {
		return OVL_SKIP;
	}
	switch ( pose ) {
		case OVP_STATIC:
		case OVP_POSED:
			return OVL_CAST;
		case OVP_PENDING:
			return boundsKnown ? OVL_POSE_AND_CAST : OVL_SKIP;
		default:
			return OVL_SKIP;
	}
}

// What posing an animated model the view culled takes, from what the view did with it
enum offViewPoseWork_t {
	OVW_CALLBACK_AND_INSTANTIATE,	// the view did neither: its render callback, then its snapshot
	OVW_INSTANTIATE,				// the view ran its callback, then culled it: the snapshot only
	OVW_REUSE,						// the view instantiated it, then culled it: that snapshot is this view's pose
	OVW_NONE						// the view's instantiation of it failed: not tried again
};

/*
====================
R_OffViewPoseWork

R_BuildDrawView runs the render callback of an entity whose bounds are in the view
frustum, then may still cull it before or after instantiating its model (#536 review).
calledBack: the view ran its callback; instantiateTried: the view instantiated its model,
which gave a snapshot when instantiated. What the view did is not done twice: the game's
callback builds the same frame for the same view (idEntity::ModelCallback), and a second
instantiation would pose the same joints again. A failed one is not retried, so it warns
once a view, as in view.
====================
*/
inline offViewPoseWork_t R_OffViewPoseWork( bool calledBack, bool instantiateTried, bool instantiated ) {
	if ( instantiateTried ) {
		return instantiated ? OVW_REUSE : OVW_NONE;
	}
	return calledBack ? OVW_INSTANTIATE : OVW_CALLBACK_AND_INSTANTIATE;
}

// all of points[ 0, count ) outside one of the planes
inline bool R_PointsOutsidePlanes( const idVec3* points, int count, const idPlane* planes, int numPlanes ) {
	for ( int planeIndex = 0; planeIndex < numPlanes; ++planeIndex ) {
		int outside = 0;
		for ( ; outside < count; ++outside ) {
			if ( planes[ planeIndex ].Distance( points[ outside ] ) <= 0.0f ) {
				break;
			}
		}
		if ( outside == count ) {
			return true;
		}
	}
	return false;
}

/*
====================
R_PointShadowMayReachView

Whether the shadow of a box cast by a point light at origin can reach the view
(planes, which face out of it): the box and its copy scaled about the light until it
holds every shadow point within `farthest` of the light are not all outside one plane. A
shadow point is at most `farthest` from the light, and the box is at least `nearest` from
it, so scaling by farthest / nearest covers it; the hull of the box and its scaled copy
holds every point between them. Conservative, as R_CullLocalBox (#149 review).
corners are the box's eight world corners, worldBox the world box around them.
====================
*/
// how far a point is from a box (0 inside it)
inline float R_BoxDistance( const idBounds& box, const idVec3& point ) {
	idVec3 closest;
	for ( int axis = 0; axis < 3; ++axis ) {
		closest[ axis ] = idMath::ClampFloat( box[ 0 ][ axis ], box[ 1 ][ axis ], point[ axis ] );
	}
	return ( closest - point ).Length();
}

inline bool R_PointShadowMayReachView( const idVec3 corners[ 8 ], const idBounds& worldBox, const idVec3& origin,
		float farthest, const idPlane* planes, int numPlanes ) {
	// the world box holds the transformed box, so its nearest point is no farther
	const float nearest = R_BoxDistance( worldBox, origin );
	if ( nearest < 1.0f ) {
		return true;	// the light is in the box: its shadow goes every way
	}
	const float scale = Max( farthest / nearest, 1.0f );
	idVec3 points[ 16 ];
	for ( int corner = 0; corner < 8; ++corner ) {
		points[ corner ] = corners[ corner ];
		points[ 8 + corner ] = origin + ( corners[ corner ] - origin ) * scale;
	}
	return !R_PointsOutsidePlanes( points, 16, planes, numPlanes );
}

/*
====================
R_ParallelShadowMayReachView

The same for a parallel light (the sun) whose rays run along direction (unit length):
the box and its copy moved along the rays by extrusion, as far as its shadow goes.
====================
*/
inline bool R_ParallelShadowMayReachView( const idVec3 corners[ 8 ], const idVec3& direction, float extrusion,
		const idPlane* planes, int numPlanes ) {
	idVec3 points[ 16 ];
	for ( int corner = 0; corner < 8; ++corner ) {
		points[ corner ] = corners[ corner ];
		points[ 8 + corner ] = corners[ corner ] + direction * Max( extrusion, 0.0f );
	}
	return !R_PointsOutsidePlanes( points, 16, planes, numPlanes );
}

/*
====================
R_ParallelShadowExtrusion, R_FarthestBoundsPoint

The lengths tr_light.cpp's ShadowMayReachView gives the two tests above, from a light's
bounds (its frustum's). A parallel light's rays carry the shadow of a box (corners) no
further than from the box's nearest corner along them to the far end of the light's
bounds. No point within a point light's bounds is further from its origin than their
farthest corner, so no shadow point is.
====================
*/
inline float R_ParallelShadowExtrusion( const idVec3 corners[ 8 ], const idVec3& direction, const idBounds& lightBounds ) {
	float start = idMath::INFINITY;
	float end = -idMath::INFINITY;
	for ( int corner = 0; corner < 8; ++corner ) {
		const idVec3 lightCorner( lightBounds[ ( corner >> 0 ) & 1 ].x, lightBounds[ ( corner >> 1 ) & 1 ].y,
			lightBounds[ ( corner >> 2 ) & 1 ].z );
		start = Min( start, corners[ corner ] * direction );
		end = Max( end, lightCorner * direction );
	}
	return end - start;
}

inline float R_FarthestBoundsPoint( const idBounds& bounds, const idVec3& origin ) {
	float farthest = 0.0f;
	for ( int corner = 0; corner < 8; ++corner ) {
		const idVec3 boundsCorner( bounds[ ( corner >> 0 ) & 1 ].x, bounds[ ( corner >> 1 ) & 1 ].y,
			bounds[ ( corner >> 2 ) & 1 ].z );
		farthest = Max( farthest, ( boundsCorner - origin ).Length() );
	}
	return farthest;
}

// A point light the ray-traced shadow rays go to (raytracing/lighting.comp): its sphere
struct offViewRayLight_t {
	idVec3	origin;
	float	radius;
	int		lightId;	// renderLight_t::lightId, for suppressShadowInLightID
};

/*
====================
R_RayTracedShadowMayReachView

With ray tracing, whether a box outside the view can stop a shadow ray traced from what
the view sees (#536). lighting.comp traces each lit point's ray towards the sun,
sunDistance long (0: the sun casts no shadow), and towards each point light it is within
the sphere of, up to the light. So the box shadows the view if the sun's rays carry its
shadow there (R_ParallelShadowMayReachView, against the rays), or if it is inside a
light's sphere and that light's shadow of it, which ends at the sphere, may reach the view
(R_PointShadowMayReachView). suppressedLightId: the entity's suppressShadowInLightID;
for the sun (atmosphere light), SUN_SHADOW_CASTER_MASK is dropped on the instance itself;
for a non-sun point light, it leaves that light out of the reach test (once posed for
another light, the model still stops non-sun point-light rays under SHADOW_CASTER_MASK,
which is shared across point lights). Conservative, as the tests it takes.
====================
*/
inline bool R_RayTracedShadowMayReachView( const idVec3 corners[ 8 ], const idBounds& worldBox,
		const idVec3& towardsSun, float sunDistance, const offViewRayLight_t* lights, int numLights,
		int suppressedLightId, const idPlane* planes, int numPlanes ) {
	if ( sunDistance > 0.0f && R_ParallelShadowMayReachView( corners, -towardsSun, sunDistance, planes, numPlanes ) ) {
		return true;
	}
	for ( int lightIndex = 0; lightIndex < numLights; ++lightIndex ) {
		const offViewRayLight_t& light = lights[ lightIndex ];
		if ( suppressedLightId != 0 && light.lightId == suppressedLightId ) {
			continue;
		}
		// a ray from a lit point to the light stays within its sphere
		if ( R_BoxDistance( worldBox, light.origin ) >= light.radius ) {
			continue;
		}
		if ( R_PointShadowMayReachView( corners, worldBox, light.origin, light.radius, planes, numPlanes ) ) {
			return true;
		}
	}
	return false;
}

// A surface's material, as ray tracing takes surfaces into its scene
struct offViewRaySurface_t {
	bool	drawn;				// idMaterial::IsDrawn: it has stages
	bool	castsShadow;		// idMaterial::SurfaceCastsShadow
	bool	translucent;		// Coverage() == MC_TRANSLUCENT
	bool	hardwareSkinned;	// srfTriangles_t::hardwareSkinnedSurface: its vertices are the bind pose
	bool	frameAlloced;		// built for one frame (the imposter cards, #315)
};

/*
====================
R_RayTracedShadowSurface

Whether ray tracing takes a surface into its shadow rays' scene (#536): any CPU-accessible
surface whose material casts a shadow, excluding translucent drawn surfaces and frame-temp
imposters.  Shadow-only meshes (!drawn: forceShadows with no draw stages, #480) default to
MC_TRANSLUCENT in idMaterial::Parse (numStages == 0) unless forceOpaque is set, so
!surface.drawn bypasses the drawn-surface translucency filter.
====================
*/
inline bool R_RayTracedShadowSurface( const offViewRaySurface_t& surface ) {
	return surface.castsShadow && ( !surface.drawn || !surface.translucent ) &&
		!surface.hardwareSkinned && !surface.frameAlloced;
}

// An entity's shadow-casting traits for a view (ray tracing, in view and off view, #536)
struct rayTracedShadowEntity_t {
	bool	hasEntity;				// space->entityDef != NULL (world space has none: casts everywhere)
	bool	noShadow;				// entity->flags.noShadow
	bool	weaponDepthHack;		// space->weaponDepthHack || entity->flags.weaponDepthHack
	bool	modelDepthHack;			// space->modelDepthHack != 0 || entity->modelDepthHack != 0
	bool	suppressedInView;		// entity->suppressShadowInViewID != 0 && == viewID
	bool	outOfShadowRange;		// !R_EntityShadowInViewRange (shadowSpec or shadowVisDistMult)
	bool	dontCastFromAtmosLight;	// entity->flags.dontCastFromAtmosLight
	bool	suppressedInSunLight;	// entity->suppressShadowInLightID != 0 && == sunLightId
};

// What ray-traced roles a space's geometry may take in the TLAS (#536)
struct rayTracedShadowCasting_t {
	bool	excludeFromScene;		// depth-hacked (weaponDepthHack / modelDepthHack): leave out of TLAS whole
	bool	castsPointShadow;		// SHADOW_CASTER_MASK (point-light shadow rays)
	bool	castsSunShadow;			// SUN_SHADOW_CASTER_MASK (sun shadow rays)
};

/*
====================
R_RayTracedEntityShadowTraits

An entity's ray-traced shadow limits from its renderEntity_t and viewEntity_s depth
hacks, matching the stencil pass's per-view limits (noShadow, depth hacks,
suppressShadowInViewID, shadowSpec/shadowVisDistMult, dontCastFromAtmosLight, and
suppressShadowInLightID against the atmosphere light).
====================
*/
inline rayTracedShadowEntity_t R_RayTracedEntityShadowTraits( const renderEntity_t* entity,
		bool spaceWeaponDepthHack, float spaceModelDepthHack, bool inShadowRange,
		int viewID, int sunLightId ) {
	rayTracedShadowEntity_t traits;
	memset( &traits, 0, sizeof( traits ) );
	if ( entity == NULL ) {
		return traits;
	}
	traits.hasEntity = true;
	traits.noShadow = entity->flags.noShadow;
	traits.weaponDepthHack = spaceWeaponDepthHack || entity->flags.weaponDepthHack;
	traits.modelDepthHack = spaceModelDepthHack != 0.0f || entity->modelDepthHack != 0.0f;
	traits.suppressedInView = entity->suppressShadowInViewID != 0 && entity->suppressShadowInViewID == viewID;
	traits.outOfShadowRange = !inShadowRange;
	traits.dontCastFromAtmosLight = entity->flags.dontCastFromAtmosLight;
	traits.suppressedInSunLight = sunLightId != 0 && entity->suppressShadowInLightID != 0 &&
		entity->suppressShadowInLightID == sunLightId;
	return traits;
}

/*
====================
R_RayTracedEntityShadows

Whether ray tracing excludes a space from the TLAS (depth-hacked viewmodels/models),
and whether its geometry casts point-light shadows and sun shadows (#536). Drawn
surfaces of a noShadow/suppressed/out-of-range entity keep SCENE_MASK (for camera
self-hit and water reflections) while dropping both shadow masks.
====================
*/
inline rayTracedShadowCasting_t R_RayTracedEntityShadows( const rayTracedShadowEntity_t& entity ) {
	rayTracedShadowCasting_t casting;
	casting.excludeFromScene = entity.hasEntity && ( entity.weaponDepthHack || entity.modelDepthHack );
	if ( casting.excludeFromScene ||
			( entity.hasEntity && ( entity.noShadow || entity.suppressedInView || entity.outOfShadowRange ) ) ) {
		casting.castsPointShadow = false;
		casting.castsSunShadow = false;
		return casting;
	}
	casting.castsPointShadow = true;
	casting.castsSunShadow = !( entity.hasEntity && ( entity.dontCastFromAtmosLight || entity.suppressedInSunLight ) );
	return casting;
}

#endif /* !__RENDERER_OFFVIEWCASTERS_H__ */
