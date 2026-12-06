// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __RENDERER_SHADOWCUT_H__
#define __RENDERER_SHADOWCUT_H__

/*
====================
ShadowCut_HeightRange

The lowest and highest world z of a box given in model space, under modelMatrix (column
major, as viewEntity_s::modelMatrix).  The sun's shadow volumes end below the lowest
surface it lights in the view (#475): see ShadowCutHeight in VulkanBackend.cpp.
====================
*/
inline void ShadowCut_HeightRange( const float mins[ 3 ], const float maxs[ 3 ], const float modelMatrix[ 16 ],
		float& lowest, float& highest ) {
	lowest = highest = modelMatrix[ 14 ];
	for ( int axis = 0; axis < 3; ++axis ) {
		const float zPerUnit = modelMatrix[ axis * 4 + 2 ];
		lowest += zPerUnit * ( zPerUnit >= 0.0f ? mins[ axis ] : maxs[ axis ] );
		highest += zPerUnit * ( zPerUnit >= 0.0f ? maxs[ axis ] : mins[ axis ] );
	}
}

#endif /* !__RENDERER_SHADOWCUT_H__ */
