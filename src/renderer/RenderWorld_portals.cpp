// Copyright (C) 2007 Id Software, Inc.
//
// ETQW render-world implementation reconstructed under the retail PDB path.

#include "../idlib/precompiled.h"
#pragma hdrstop

#include "RenderWorld_local.h"
#include "Image.h"
#include "Material.h"
#include "Model.h"
#include "ModelManager.h"
#include "RenderSystemBackend.h"
#include "GuiModel.h"
#include "DeviceContext.h"
#include "tr_render.h"
#include "../decllib/declTypeHolder.h"
#include "../sys/sys_render.h"

#if defined( __APPLE__ )
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

int idRenderWorldLocal::NumPortals() const {
	return 0;
}

qhandle_t idRenderWorldLocal::FindPortal( const idBounds& ) const {
	return 0;
}

void idRenderWorldLocal::SetPortalState( qhandle_t, int ) {
}

int idRenderWorldLocal::GetPortalState( qhandle_t ) {
	return PS_BLOCK_NONE;
}

void idRenderWorldLocal::UpdatePortalOccTestView( int ) {
}

bool idRenderWorldLocal::AreasAreConnected( int areaNum1, int areaNum2, portalConnection_t ) {
	return areaNum1 == 0 && areaNum2 == 0;
}

bool idRenderWorldLocal::AreasAreConnected( int areaNum1, int areaNum2, portalFlags_t ) {
	return areaNum1 == 0 && areaNum2 == 0;
}

bool idRenderWorldLocal::AreasAreConnected( int areaNum1, int areaNum2 ) {
	return areaNum1 == 0 && areaNum2 == 0;
}

namespace {
	struct portalStats_t {
		unsigned long long floods;
		unsigned long long areas;
		unsigned long long visible;
	} portalStats = { 0, 0, 0 };
}

void R_PrintPortalMetrics() {
	common->Printf( "Vulkan portals: %llu views, %llu of %llu areas visible\n", portalStats.floods,
		portalStats.visible, portalStats.areas );
}

void idRenderWorldLocal::BackendFloodPortals( const idVec3& eye, int numPlanes, const idPlane* planes ) {
	BackendSeeAllAreas();
	if ( portalFlood.NumPortals() == 0 || planes == NULL || numPlanes <= 0 || numPlanes > 6 ) {
		return;
	}
	PortalFlood::plane_t view[ 6 ];
	for ( int plane = 0; plane < numPlanes; ++plane ) {
		for ( int axis = 0; axis < 4; ++axis ) {
			view[ plane ].v[ axis ] = planes[ plane ][ axis ];
		}
	}
	const PortalFlood::vec_t origin = { { eye.x, eye.y, eye.z } };
	portalFlood.Look( origin, PointInArea( eye ), view, numPlanes, viewSight );

	portalStats.floods++;
	portalStats.areas += portalFlood.NumAreas();
	for ( int area = 0; area < portalFlood.NumAreas(); ++area ) {
		portalStats.visible += viewSight.AreaVisible( area );
	}
}

namespace {

	enum boxSight_t {
		BOX_IN_SOLID,
		BOX_HIDDEN,
		BOX_VISIBLE
	};

	boxSight_t BoxSight_r( const idList< areaNode_t >& nodes, int nodeNum, const idBounds& bounds, const PortalFlood::Sight& portalSight ) {
		boxSight_t sight = BOX_IN_SOLID;
		for ( int depth = 0; nodeNum != 0 || depth == 0; ++depth ) {
			if ( nodeNum < 0 ) {
				const idVec3& mins = bounds[ 0 ];
				const idVec3& maxs = bounds[ 1 ];
				const PortalFlood::vec_t boxMins = { { mins.x, mins.y, mins.z } };
				const PortalFlood::vec_t boxMaxs = { { maxs.x, maxs.y, maxs.z } };
				return portalSight.BoxVisible( -1 - nodeNum, boxMins, boxMaxs ) ? BOX_VISIBLE : BOX_HIDDEN;
			}
			if ( nodeNum >= nodes.Num() ) {
				return BOX_VISIBLE;
			}
			const areaNode_t& node = nodes[ nodeNum ];
			const int side = bounds.PlaneSide( node.plane, 1.0f );
			if ( side == PLANESIDE_FRONT ) {
				nodeNum = node.children[ 0 ];
			} else if ( side == PLANESIDE_BACK ) {
				nodeNum = node.children[ 1 ];
			} else {
				if ( node.children[ 1 ] != 0 ) {
					const boxSight_t back = BoxSight_r( nodes, node.children[ 1 ], bounds, portalSight );
					if ( back == BOX_VISIBLE ) {
						return back;
					}
					if ( back == BOX_HIDDEN ) {
						sight = back;
					}
				}
				nodeNum = node.children[ 0 ];
			}
			if ( nodeNum < 0 ) {
				const boxSight_t front = BoxSight_r( nodes, nodeNum, bounds, portalSight );
				return front == BOX_IN_SOLID ? sight : front;
			}
		}
		return sight;
	}

}

bool idRenderWorldLocal::BackendBoxVisible( const idBounds& bounds ) const {
	// A box wholly in solid is drawn: the tree only says what is sealed off, and something
	// that overlaps a wall may still show.
	return viewSight.SeesAll() || areaNodes.Num() == 0 || bounds.IsCleared() ||
		BoxSight_r( areaNodes, 0, bounds, viewSight ) != BOX_HIDDEN;
}

int idRenderWorldLocal::BackendWorldModelArea( const idRenderModel* model ) {
	// "_area12" is area 12's
	int area = -1;
	return model != NULL && sscanf( model->Name(), "_area%d", &area ) == 1 ? area : -1;
}

namespace {
	bool BoundsInSight( const PortalFlood::Sight& sight, int area, const idBounds& bounds ) {
		const PortalFlood::vec_t mins = { { bounds[ 0 ].x, bounds[ 0 ].y, bounds[ 0 ].z } };
		const PortalFlood::vec_t maxs = { { bounds[ 1 ].x, bounds[ 1 ].y, bounds[ 1 ].z } };
		return sight.BoxVisible( area, mins, maxs );
	}
}

bool idRenderWorldLocal::BackendWorldModelVisible( idRenderModel* model ) const {
	return viewSight.SeesAll() || model == NULL || model->Bounds().IsCleared() ||
		BoundsInSight( viewSight, BackendWorldModelArea( model ), model->Bounds() );
}

void idRenderWorldLocal::BackendLookToLight( const idVec3& light, bool parallel ) {
	const PortalFlood::vec_t toward = { { light.x, light.y, light.z } };
	portalFlood.LookToLight( toward, parallel, viewSight, lightSight );
}

bool idRenderWorldLocal::BackendMayShadeView( const idBounds& bounds, int area ) const {
	if ( lightSight.SeesAll() || areaNodes.Num() == 0 || bounds.IsCleared() ) {
		return true;
	}
	return area >= 0 ? BoundsInSight( lightSight, area, bounds ) :
		BoxSight_r( areaNodes, 0, bounds, lightSight ) != BOX_HIDDEN;
}
