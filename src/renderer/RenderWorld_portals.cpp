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

	enum boxTest_t {
		BOX_IN_SOLID,
		BOX_FAILS,
		BOX_PASSES
	};

	// whether a box passes a test for any of the areas it touches
	template< typename areaTest_t >
	boxTest_t TestBox_r( const idList< areaNode_t >& nodes, int nodeNum, const idBounds& bounds, const areaTest_t& passes ) {
		if ( nodeNum < 0 ) {
			return passes( -1 - nodeNum ) ? BOX_PASSES : BOX_FAILS;
		}
		if ( nodeNum >= nodes.Num() ) {
			return BOX_PASSES;
		}
		const areaNode_t& node = nodes[ nodeNum ];
		const int side = bounds.PlaneSide( node.plane, 1.0f );
		boxTest_t result = BOX_IN_SOLID;
		for ( int child = 0; child < 2; ++child ) {
			if ( side == ( child == 0 ? PLANESIDE_BACK : PLANESIDE_FRONT ) || node.children[ child ] == 0 ) {
				continue;	// not on that side, or it is solid
			}
			const boxTest_t below = TestBox_r( nodes, node.children[ child ], bounds, passes );
			if ( below == BOX_PASSES ) {
				return below;
			}
			if ( below == BOX_FAILS ) {
				result = below;
			}
		}
		return result;
	}

}

bool idRenderWorldLocal::BackendBoxVisible( const idBounds& bounds ) const {
	if ( viewSight.SeesAll() || areaNodes.Num() == 0 || bounds.IsCleared() ) {
		return true;
	}
	const PortalFlood::vec_t mins = { { bounds[ 0 ].x, bounds[ 0 ].y, bounds[ 0 ].z } };
	const PortalFlood::vec_t maxs = { { bounds[ 1 ].x, bounds[ 1 ].y, bounds[ 1 ].z } };
	// A box wholly in solid is drawn: the tree only says what is sealed off, and something
	// that overlaps a wall may still show.
	return TestBox_r( areaNodes, 0, bounds, [&]( int area ) { return viewSight.BoxVisible( area, mins, maxs ); } ) != BOX_FAILS;
}

int idRenderWorldLocal::BackendWorldModelArea( const idRenderModel* model ) {
	// "_area12" is area 12's
	int area = -1;
	return model != NULL && sscanf( model->Name(), "_area%d", &area ) == 1 ? area : -1;
}

bool idRenderWorldLocal::BackendWorldModelVisible( idRenderModel* model ) const {
	if ( viewSight.SeesAll() || model == NULL ) {
		return true;
	}
	const idBounds bounds = model->Bounds();
	const PortalFlood::vec_t mins = { { bounds[ 0 ].x, bounds[ 0 ].y, bounds[ 0 ].z } };
	const PortalFlood::vec_t maxs = { { bounds[ 1 ].x, bounds[ 1 ].y, bounds[ 1 ].z } };
	return bounds.IsCleared() || viewSight.BoxVisible( BackendWorldModelArea( model ), mins, maxs );
}


static_assert( PortalFlood::FLAG_VIS == BIT( PORTAL_VIS ) && PortalFlood::FLAG_OUTSIDE == BIT( PORTAL_OUTSIDE ) &&
	PortalFlood::FLAG_BLOCKAMBIENT == BIT( PORTAL_BLOCKAMBIENT ), "PortalFlood's flags are portalFlags_t's bits" );

void idRenderWorldLocal::BackendSetSun( const idVec3& origin ) {
	const int area = PointInArea( origin );
	if ( area == sunArea ) {
		return;
	}
	sunArea = area;
	portalFlood.Connected( area, BIT( PORTAL_OUTSIDE ), outsideAreas );
}

bool idRenderWorldLocal::BackendSunInArea( int area ) const {
	return sunArea < 0 || area < 0 || area >= static_cast< int >( outsideAreas.size() ) || outsideAreas[ area ] != 0;
}

bool idRenderWorldLocal::BackendSunInBox( const idBounds& bounds ) const {
	return sunArea < 0 || areaNodes.Num() == 0 || bounds.IsCleared() ||
		TestBox_r( areaNodes, 0, bounds, [&]( int area ) { return BackendSunInArea( area ); } ) != BOX_FAILS;
}
