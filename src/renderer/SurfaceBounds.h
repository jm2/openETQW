// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __RENDERER_SURFACEBOUNDS_H__
#define __RENDERER_SURFACEBOUNDS_H__

/*
====================
R_DrawVertBounds

The bounds of numVerts vertices, cleared when there are none. Each vertex is added with
idBounds::AddPoint. idBounds += idVec3 moves the bounds instead (idlib/bv/Bounds.h), and
a cleared box moved by any amount is still cleared. The CPU-skinned MD5 surfaces, the
deferred MD5 meshes and the binary MD5 meshes (Model.cpp) built their bounds that way
and had none (#478), so the view never culled them and the lighting took them as of
unknown extent. Ground cover had the same bug (#490).
====================
*/
inline idBounds R_DrawVertBounds( const idDrawVert* verts, int numVerts ) {
	idBounds bounds;
	bounds.Clear();
	for ( int i = 0; i < numVerts; i++ ) {
		bounds.AddPoint( verts[ i ].xyz );
	}
	return bounds;
}

// How an animated model's snapshot draws one of its surfaces (Model.cpp, CreateDynamicSnapshot)
enum dynamicSurfacePose_t {
	DSP_UNPOSED,		// as loaded: a noAnimate mesh, or one with no joints or weights to skin
	DSP_CPU_SKINNED,	// posed on the CPU: the snapshot's vertices are the posed ones
	DSP_GPU_SKINNED		// posed by the vertex shader: the snapshot's vertices are the bind pose's
};

/*
====================
R_DynamicSurfaceBounds

The bounds of one surface of an animated model's snapshot. verts and numVerts are the
vertices the snapshot holds for it, entityBounds the render entity's bounds (cleared
when the game gives none), and loadBounds its source surface's bounds, those of its
vertices as loaded (R_DrawVertBounds).
- CPU-skinned: the bounds of its posed vertices.
- GPU-skinned: the entity's bounds. Without them its extent is unknown, so its bounds
  are cleared and it is never culled: its vertices and load bounds are the bind pose's,
  which need not hold the posed mesh the GPU draws (#478).
- unposed: the entity's bounds, or without them its load bounds.
====================
*/
inline idBounds R_DynamicSurfaceBounds( dynamicSurfacePose_t pose, const idBounds& entityBounds,
	const idDrawVert* verts, int numVerts, const idBounds& loadBounds ) {
	if ( pose == DSP_CPU_SKINNED ) {
		return R_DrawVertBounds( verts, numVerts );
	}
	if ( !entityBounds.IsCleared() ) {
		return entityBounds;
	}
	if ( pose == DSP_GPU_SKINNED ) {
		return R_DrawVertBounds( NULL, 0 );		// cleared: the posed extent is unknown
	}
	return loadBounds;
}

#endif /* !__RENDERER_SURFACEBOUNDS_H__ */
