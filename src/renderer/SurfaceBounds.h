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

#endif /* !__RENDERER_SURFACEBOUNDS_H__ */
