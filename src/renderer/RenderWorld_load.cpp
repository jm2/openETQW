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
#include "VertexCache.h"
#include "tr_render.h"
#include "../decllib/declTypeHolder.h"
#include "../sys/sys_render.h"

#if defined( __APPLE__ )
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

namespace {

bool ReadProcInt( idFile* file, int& value ) {
	return file != NULL && file->ReadInt( value ) == sizeof( value );
}

bool ReadProcFloat( idFile* file, float& value ) {
	return file != NULL && file->ReadFloat( value ) == sizeof( value );
}

bool ReadProcString( idFile* file, idStr& value ) {
	if ( file == NULL || file->Tell() + static_cast< int >( sizeof( int ) ) > file->Length() ) {
		return false;
	}
	const int before = file->Tell();
	file->ReadString( value );
	return file->Tell() > before && file->Tell() <= file->Length();
}

bool ReadProcBounds( idFile* file, idBounds& bounds ) {
	return file->ReadVec3( bounds[ 0 ] ) == sizeof( idVec3 ) &&
		file->ReadVec3( bounds[ 1 ] ) == sizeof( idVec3 );
}

bool ReadProcFloatArray( idFile* file, float* values, int expectedCount ) {
	int count = 0;
	if ( !ReadProcInt( file, count ) || count != expectedCount || values == NULL ) return false;
	for ( int index = 0; index < count; ++index ) {
		if ( !ReadProcFloat( file, values[ index ] ) ) return false;
	}
	return true;
}

void DeriveProcFacePlanes( srfTriangles_t* triangles ) {
	if ( triangles == NULL || triangles->numIndexes < 3 ) {
		return;
	}

	const int numFaces = triangles->numIndexes / 3;
	triangles->facePlanes = static_cast< idPlane* >( Mem_ClearedAlloc( numFaces * sizeof( idPlane ) ) );
	triangles->numAllocatedFacePlanes = numFaces;
	for ( int i = 0; i < numFaces; ++i ) {
		const int i0 = triangles->indexes[ i * 3 + 0 ];
		const int i1 = triangles->indexes[ i * 3 + 1 ];
		const int i2 = triangles->indexes[ i * 3 + 2 ];
		if ( i0 < 0 || i0 >= triangles->numVerts ||
			i1 < 0 || i1 >= triangles->numVerts ||
			i2 < 0 || i2 >= triangles->numVerts ) {
			continue;
		}
		triangles->facePlanes[ i ].FromPoints(
			triangles->verts[ i0 ].xyz,
			triangles->verts[ i1 ].xyz,
			triangles->verts[ i2 ].xyz
		);
	}
	triangles->facePlanesCalculated = true;
}

idRenderModel* ParseProcModelBinary(
	idFile* file,
	const int chunkEnd,
	const idStrList& materials,
	const bool proc009
) {
	idStr modelName;
	int numSurfaces = 0;
	if ( !ReadProcString( file, modelName ) || modelName.IsEmpty() ||
		!ReadProcInt( file, numSurfaces ) || numSurfaces < 0 || numSurfaces > 65536 ) {
		return NULL;
	}

	idRenderModel* model = renderModelManager->AllocModel();
	if ( model == NULL ) {
		return NULL;
	}
	model->InitEmpty( modelName );

	idList< int > fixedAreas;
	if ( !proc009 ) {
		int numFixedAreas = 0;
		if ( !ReadProcInt( file, numFixedAreas ) || numFixedAreas < 0 || numFixedAreas > 65536 ) {
			renderModelManager->FreeModel( model );
			return NULL;
		}
		fixedAreas.SetNum( numFixedAreas );
		for ( int i = 0; i < numFixedAreas; ++i ) {
			if ( !ReadProcInt( file, fixedAreas[ i ] ) ) {
				renderModelManager->FreeModel( model );
				return NULL;
			}
		}
		model->SetFixedAreas( fixedAreas );
	}

	idBounds modelBounds;
	modelBounds.Clear();
	bool valid = true;
	for ( int surfaceIndex = 0; valid && surfaceIndex < numSurfaces; ++surfaceIndex ) {
		int materialIndex = -1;
		bool hasVertexColors = false;
		idBounds surfaceBounds;
		int numVerts = 0;
		int numIndexes = 0;
		int numIndexTree = 0;

		valid = ReadProcInt( file, materialIndex ) &&
			materialIndex >= 0 && materialIndex < materials.Num();
		valid = valid && file->ReadBool( hasVertexColors ) == sizeof( byte );
		valid = valid && ReadProcBounds( file, surfaceBounds );
		valid = valid && ReadProcInt( file, numVerts ) && numVerts >= 0 && numVerts <= ( 1 << 24 );
		valid = valid && ReadProcInt( file, numIndexes ) && numIndexes >= 0 && numIndexes <= ( 1 << 27 );
		if ( valid && !proc009 ) {
			valid = ReadProcInt( file, numIndexTree ) && numIndexTree >= 0 && numIndexTree <= ( 1 << 24 );
		}
		if ( !valid ) {
			break;
		}

		// ETQW materials can request the wider low-range UV packing used by the
		// interaction programs (notably the MegaTexture materials).  Packing all
		// proc vertices with the regular 4096 scale makes those programs divide
		// the coordinates by 32768 and collapses the terrain onto a tiny part of
		// the MegaTexture atlas.
		const idMaterial* surfaceMaterial = declHolder.FindMaterial( materials[ materialIndex ], true );
		const bool lowRangeTexCoords = surfaceMaterial != NULL &&
			surfaceMaterial->TestMaterialFlag( MF_LOWRANGEUVCOMPRESS );

		srfTriangles_t* triangles = model->AllocSurfaceTriangles( numVerts, numIndexes );
		if ( triangles == NULL ) {
			valid = false;
			break;
		}
		triangles->bounds = surfaceBounds;
		triangles->tangentsCalculated = true;

		for ( int vertexIndex = 0; valid && vertexIndex < numVerts; ++vertexIndex ) {
			int floatCount = 0;
			valid = ReadProcInt( file, floatCount ) && floatCount >= 8 && floatCount <= 32;
			float values[ 32 ] = { 0.0f };
			if ( valid ) {
				valid = file->Read( values, floatCount * sizeof( float ) ) == floatCount * sizeof( float );
				if ( valid ) {
					LittleRevBytes( values, sizeof( float ), floatCount );
				}
			}

			int colorCount = 0;
			valid = valid && ReadProcInt( file, colorCount ) && colorCount >= 0 && colorCount <= 16;
			byte colors[ 16 ] = { 255, 255, 255, 255 };
			if ( valid && colorCount > 0 ) {
				valid = file->Read( colors, colorCount ) == colorCount;
			}
			if ( !valid ) {
				break;
			}

			idDrawVert& vertex = triangles->verts[ vertexIndex ];
			vertex.xyz.Set( values[ 0 ], values[ 1 ], values[ 2 ] );
			vertex.SetST( lowRangeTexCoords, idVec2( values[ 3 ], values[ 4 ] ) );
			vertex.SetNormal( idVec3( values[ 5 ], values[ 6 ], values[ 7 ] ) );
			if ( floatCount >= 12 ) {
				vertex.SetTangent( idVec3( values[ 8 ], values[ 9 ], values[ 10 ] ) );
				vertex.SetBiTangentSign( values[ 11 ] );
			}
			for ( int i = 0; i < 4; ++i ) {
				vertex.color[ i ] = hasVertexColors && colorCount >= 4 ? colors[ i ] : 255;
			}
		}

		for ( int index = 0; valid && index < numIndexes; ++index ) {
			int value = 0;
			valid = ReadProcInt( file, value ) && value >= 0 && value < numVerts;
			if ( valid ) {
				triangles->indexes[ index ] = static_cast< glIndex_t >( value );
			}
		}

		const int indexTreeBytes = numIndexTree * static_cast< int >( sizeof( srfIndexTree_t ) );
		if ( valid && ( indexTreeBytes < 0 || file->Tell() + indexTreeBytes > chunkEnd ) ) {
			valid = false;
		}
		if ( valid && numIndexTree > 0 ) {
			triangles->numIndexTree = numIndexTree;
			triangles->indexTree = static_cast< srfIndexTree_t* >( Mem_Alloc( indexTreeBytes ) );
			memset( triangles->indexTree, 0, indexTreeBytes );
			for ( int treeIndex = 0; valid && treeIndex < numIndexTree; ++treeIndex ) {
				srfIndexTree_t& node = triangles->indexTree[ treeIndex ];
				valid = ReadProcBounds( file, node.bb );
				int rangeStart = 0;
				int rangeEnd = 0;
				valid = valid && ReadProcInt( file, rangeStart ) && ReadProcInt( file, rangeEnd );
				valid = valid && rangeStart >= 0 && rangeStart <= rangeEnd && rangeEnd <= numIndexes && rangeEnd <= 0xFFFF;
				valid = valid && ReadProcInt( file, node.kids[ 0 ] ) && ReadProcInt( file, node.kids[ 1 ] );
				if ( !valid ) {
					break;
				}
				node.range[ 0 ] = static_cast< unsigned short >( rangeStart );
				node.range[ 1 ] = static_cast< unsigned short >( rangeEnd );
				unsigned short minimumIndex = 0;
				unsigned short maximumIndex = 0;
				if ( rangeStart < rangeEnd ) {
					minimumIndex = maximumIndex = triangles->indexes[ rangeStart ];
					for ( int index = rangeStart + 1; index < rangeEnd; ++index ) {
						minimumIndex = Min( minimumIndex, triangles->indexes[ index ] );
						maximumIndex = Max( maximumIndex, triangles->indexes[ index ] );
					}
				}
				node.range[ 2 ] = minimumIndex;
				node.range[ 3 ] = maximumIndex + 1;
			}
		}

		if ( !valid ) {
			model->FreeSurfaceTriangles( triangles );
			break;
		}

		DeriveProcFacePlanes( triangles );
		modelSurface_t surface;
		surface.id = surfaceIndex;
		surface.material = surfaceMaterial;
		surface.geometry = triangles;
		model->AddSurface( surface );
		modelBounds += surfaceBounds;
	}

	valid = valid && file->Tell() <= chunkEnd;
	if ( !valid ) {
		renderModelManager->FreeModel( model );
		return NULL;
	}

	file->Seek( chunkEnd, FS_SEEK_SET );
	model->SetBounds( modelBounds );
	model->FinishSurfaces();
	return model;
}

bool LoadProcBinary( const char* fileName, idRenderWorldLocal* world, idList< idRenderModel* >& localModels ) {
	idFile* sourceFile = fileSystem->OpenFileRead( fileName, true, NULL, true );
	if ( sourceFile == NULL ) {
		return false;
	}
	idFile* file = fileSystem->OpenBufferedFile( sourceFile );

	idStr header;
	bool valid = ReadProcString( file, header );
	const bool proc009 = valid && !header.Icmp( "mapProcFile009" );
	valid = valid && ( proc009 || !header.Icmp( "mapProcFile010" ) );
	idStrList materials;
	int modelCount = 0;

	while ( valid && file->Tell() < file->Length() ) {
		idStr section;
		valid = ReadProcString( file, section );
		if ( !valid ) {
			break;
		}

		if ( !section.Icmp( "materials" ) ) {
			int numMaterials = 0;
			valid = ReadProcInt( file, numMaterials ) && numMaterials >= 0 && numMaterials <= 65536;
			materials.SetNum( valid ? numMaterials : 0 );
			for ( int i = 0; valid && i < numMaterials; ++i ) {
				valid = ReadProcString( file, materials[ i ] ) && !materials[ i ].IsEmpty();
			}
			continue;
		}

		if ( !section.Icmp( "model" ) ) {
			int chunkLength = 0;
			valid = ReadProcInt( file, chunkLength );
			const int chunkStart = file->Tell();
			const int chunkEnd = chunkStart + chunkLength;
			valid = valid && chunkLength >= 0 && chunkEnd >= chunkStart && chunkEnd <= file->Length();
			if ( !valid ) break;
			idRenderModel* model = ParseProcModelBinary( file, chunkEnd, materials, proc009 );
			if ( model == NULL ) {
				valid = false;
				break;
			}
			renderModelManager->AddModel( model );
			localModels.Append( model );
			++modelCount;
		} else if ( !section.Icmp( "nodes" ) ) {
			valid = world != NULL && world->ParseNodes_Binary( file );
		} else if ( !section.Icmp( "interAreaPortals" ) ) {
			valid = world != NULL && world->ParseInterAreaPortals_Binary( file );
		} else if ( !section.Icmp( "shadowModel" ) ) {
			valid = world != NULL && world->ParseShadowModel_Binary( file );
		} else if ( !section.Icmp( "megaTextureInfo" ) ) {
			valid = world != NULL && world->ParseMegatextureInfo_Binary( file );
		} else {
			// Every remaining binary proc section starts with its byte length.
			// Preserve stream alignment even while shadow models, environment
			// bounds and atmosphere projections are reconstructed separately.
			int chunkLength = 0;
			valid = ReadProcInt( file, chunkLength );
			const int chunkStart = file->Tell();
			const int chunkEnd = chunkStart + chunkLength;
			valid = valid && chunkLength >= 0 && chunkEnd >= chunkStart && chunkEnd <= file->Length() &&
				file->Seek( chunkEnd, FS_SEEK_SET ) >= 0;
		}
	}

	fileSystem->CloseFile( file );
	if ( valid ) {
		common->Printf( "Loaded %d inline render models from %s\n", modelCount, fileName );
	}
	return valid;
}


}

bool idRenderWorldLocal::InitFromMap( const char *name ) {
	Clear();
	mapName = name != NULL ? name : "";
	if ( mapName.IsEmpty() ) {
		return true;
	}

	idStr procName = mapName;
	procName.SetFileExtension( "procb" );
	if ( !LoadProcBinary( procName, this, localModels ) ) {
		common->Warning( "idRenderWorldLocal::InitFromMap: failed to load '%s'", procName.c_str() );
		for ( int i = 0; i < localModels.Num(); ++i ) {
			renderModelManager->FreeModel( localModels[ i ] );
		}
		localModels.Clear();
		return false;
	}
	if ( portalAreas.Num() == 0 ) portalAreas.SetNum( 1 );
	return true;
}

bool idRenderWorldLocal::ParseNodes_Binary( idFile* file ) {
	int chunkLength = 0;
	if ( !ReadProcInt( file, chunkLength ) || chunkLength < 0 ) return false;
	const int chunkStart = file->Tell();
	const int chunkEnd = chunkStart + chunkLength;
	if ( chunkEnd < chunkStart || chunkEnd > file->Length() ) return false;

	int count = 0;
	if ( !ReadProcInt( file, count ) || count < 0 || count > ( 1 << 24 ) ) return false;
	areaNodes.SetNum( count );
	for ( int index = 0; index < count; ++index ) {
		if ( !ReadProcFloatArray( file, areaNodes[ index ].plane.ToFloatPtr(), 4 ) ||
			!ReadProcInt( file, areaNodes[ index ].children[ 0 ] ) ||
			!ReadProcInt( file, areaNodes[ index ].children[ 1 ] ) ) {
			areaNodes.Clear();
			return false;
		}
		for ( int child = 0; child < 2; ++child ) {
			// one that led back up the tree would be walked for ever
			const int node = areaNodes[ index ].children[ child ];
			if ( node > 0 && ( node <= index || node >= count ) ) {
				common->Warning( "'%s': bad area node %d; the map's areas are not used", file->GetName(), index );
				areaNodes.Clear();
				return file->Seek( chunkEnd, FS_SEEK_SET ) >= 0;
			}
		}
	}
	return file->Tell() <= chunkEnd && file->Seek( chunkEnd, FS_SEEK_SET ) >= 0;
}

bool idRenderWorldLocal::ParseInterAreaPortals_Binary( idFile* file ) {
	int chunkLength = 0;
	if ( !ReadProcInt( file, chunkLength ) || chunkLength < 0 ) return false;
	const int chunkStart = file->Tell();
	const int chunkEnd = chunkStart + chunkLength;
	if ( chunkEnd < chunkStart || chunkEnd > file->Length() ) return false;

	int numAreas = 0;
	int numPortals = 0;
	if ( !ReadProcInt( file, numAreas ) || numAreas < 0 || numAreas > ( 1 << 20 ) ||
		!ReadProcInt( file, numPortals ) || numPortals < 0 || numPortals > ( 1 << 24 ) ) return false;
	portalAreas.SetNum( numAreas );

	// Each portal: its point count, the areas before and behind it, portalFlags_t bits, two
	// members that nothing here uses (a distance and a colour: a guess is that retail fills
	// a portal beyond the distance with the colour), and its points.
	portalFlood.Clear( numAreas );
	for ( int portal = 0; portal < numPortals; ++portal ) {
		int numPoints = 0;
		int areas[ 2 ] = { -1, -1 };
		int flags = 0;
		int distance = 0;
		idVec3 color;
		idList< PortalFlood::vec_t > points;
		bool valid = ReadProcInt( file, numPoints ) && ReadProcInt( file, areas[ 0 ] ) &&
			ReadProcInt( file, areas[ 1 ] ) && ReadProcInt( file, flags ) && ReadProcInt( file, distance ) &&
			ReadProcFloatArray( file, color.ToFloatPtr(), 3 ) && numPoints >= 3 && numPoints <= 64;
		points.SetNum( valid ? numPoints : 0 );
		for ( int point = 0; valid && point < numPoints; ++point ) {
			valid = ReadProcFloatArray( file, points[ point ].v, 3 );
		}
		valid = valid && file->Tell() <= chunkEnd &&
			portalFlood.AddPortal( areas[ 0 ], areas[ 1 ], points.Begin(), numPoints, flags );
		if ( !valid ) {
			common->Warning( "'%s': bad portal %d of %d; the map's portals are not used", file->GetName(), portal, numPortals );
			portalFlood.Clear();
			break;
		}
	}
	return file->Seek( chunkEnd, FS_SEEK_SET ) >= 0;
}

// A shadow volume dmap made for the sun (#485): its name; its point count; its index counts
// without caps, with the rear ones, and with both; a 63 (Doom 3's shadowCapPlaneBits, which
// say nothing here); its points, the second half being the first moved along the sun's rays
// to just below the ground; and its indexes.
bool idRenderWorldLocal::ParseShadowModel_Binary( idFile* file ) {
	int chunkLength = 0;
	if ( !ReadProcInt( file, chunkLength ) || chunkLength < 0 ) return false;
	const int chunkStart = file->Tell();
	const int chunkEnd = chunkStart + chunkLength;
	if ( chunkEnd < chunkStart || chunkEnd > file->Length() ) return false;

	bakedShadow_t baked;
	baked.sun = baked.entity = 0;
	baked.bounds.Clear();
	idStr name;
	int part = 0;
	int numVerts = 0;
	int numIndexes[ 3 ] = { 0, 0, 0 };
	int capBits = 0;
	const bool known = ReadProcString( file, name ) &&
		( sscanf( name.c_str(), "_prelightatmosphere_%d_%d", &baked.sun, &part ) == 2 ||
		sscanf( name.c_str(), "_prelightinteraction_%d_%d_%d", &baked.sun, &baked.entity, &part ) == 3 );
	bool valid = known && ReadProcInt( file, numVerts ) && ReadProcInt( file, numIndexes[ 0 ] ) &&
		ReadProcInt( file, numIndexes[ 1 ] ) && ReadProcInt( file, numIndexes[ 2 ] ) && ReadProcInt( file, capBits ) &&
		numVerts >= 6 && numVerts <= 0xffff && ( numVerts & 1 ) == 0 &&
		numIndexes[ 0 ] >= 0 && numIndexes[ 1 ] >= numIndexes[ 0 ] && numIndexes[ 2 ] >= numIndexes[ 1 ] &&
		numIndexes[ 2 ] <= ( 1 << 24 ) && numIndexes[ 0 ] % 3 == 0 && numIndexes[ 1 ] % 3 == 0 && numIndexes[ 2 ] % 3 == 0;
	idList< shadowCache_t > verts;
	verts.SetNum( valid ? numVerts : 0 );
	for ( int vert = 0; valid && vert < numVerts; ++vert ) {
		idVec3 point;
		valid = ReadProcFloatArray( file, point.ToFloatPtr(), 3 );
		verts[ vert ].xyz.Set( point.x, point.y, point.z, 1.0f );	// 0 would be extruded again
		baked.bounds.AddPoint( point );
	}
	idList< glIndex_t > indexes;
	indexes.SetNum( valid ? numIndexes[ 2 ] : 0 );
	for ( int index = 0; valid && index < indexes.Num(); ++index ) {
		int vert = 0;
		valid = ReadProcInt( file, vert ) && vert >= 0 && vert < numVerts;
		indexes[ index ] = static_cast< glIndex_t >( vert );
	}
	if ( valid ) {
		baked.direction = verts[ numVerts / 2 ].xyz.ToVec3() - verts[ 0 ].xyz.ToVec3();
		valid = baked.direction.Normalize() > 0.0f && file->Tell() <= chunkEnd;
	}
	if ( !valid ) {
		if ( known ) {
			common->Warning( "'%s': bad shadow model '%s'", file->GetName(), name.c_str() );
		}
		return file->Seek( chunkEnd, FS_SEEK_SET ) >= 0;	// built instead, unless its caster has another one
	}

	srfTriangles_t* volume = static_cast< srfTriangles_t* >( Mem_ClearedAlloc( sizeof( srfTriangles_t ) ) );
	volume->numVerts = numVerts;
	volume->shadowVertexes = static_cast< shadowCache_t* >( Mem_Alloc( numVerts * sizeof( shadowCache_t ) ) );
	memcpy( volume->shadowVertexes, verts.Begin(), numVerts * sizeof( shadowCache_t ) );
	volume->numIndexes = indexes.Num();
	volume->indexes = static_cast< glIndex_t* >( Mem_Alloc( Max( 1, indexes.Num() ) * static_cast< int >( sizeof( glIndex_t ) ) ) );
	memcpy( volume->indexes, indexes.Begin(), indexes.Num() * sizeof( glIndex_t ) );
	// its rear caps may be in sight where the ground falls away, so they are always drawn
	volume->numShadowIndexesNoCaps = numIndexes[ 1 ];
	volume->numShadowIndexesNoFrontCaps = numIndexes[ 1 ];
	volume->shadowCapPlaneBits = 0x40;	// SHADOW_CAP_INFINITE: ShadowIndexCount asks nothing of the light
	volume->bounds = baked.bounds;
	baked.volume = volume;

	const unsigned long long key = ( static_cast< unsigned long long >( static_cast< unsigned int >( baked.sun ) ) << 32 ) |
		static_cast< unsigned int >( baked.entity );
	std::unordered_map< unsigned long long, int >::iterator head = bakedShadowHeads.find( key );
	bakedShadowNext.push_back( head != bakedShadowHeads.end() ? head->second : -1 );
	bakedShadowHeads[ key ] = bakedShadows.Append( baked );
	return file->Seek( chunkEnd, FS_SEEK_SET ) >= 0;
}

int idRenderWorldLocal::BackendFindBakedShadow( int sun, int entity ) const {
	const unsigned long long key = ( static_cast< unsigned long long >( static_cast< unsigned int >( sun ) ) << 32 ) |
		static_cast< unsigned int >( entity );
	std::unordered_map< unsigned long long, int >::const_iterator head = bakedShadowHeads.find( key );
	return head != bakedShadowHeads.end() ? head->second : -1;
}

int idRenderWorldLocal::BackendNextBakedShadow( int index ) const {
	return bakedShadowNext[ index ];
}

void idRenderWorldLocal::ClearBakedShadows() {
	for ( int index = 0; index < bakedShadows.Num(); ++index ) {
		srfTriangles_t* volume = bakedShadows[ index ].volume;
		// a renderer that has shut down took its caches with it (idRenderModelStatic's rule)
		if ( renderSystem != NULL && renderSystem->IsOpenGLRunning() ) {
			if ( volume->shadowCache != NULL && volume->shadowCache->tag == TAG_USED ) {
				vertexCache.Free( volume->shadowCache );
			}
			if ( volume->indexCache != NULL && volume->indexCache->tag == TAG_USED ) {
				vertexCache.Free( volume->indexCache );
			}
		}
		Mem_Free( volume->shadowVertexes );
		Mem_Free( volume->indexes );
		Mem_Free( volume );
	}
	bakedShadows.Clear();
	bakedShadowHeads.clear();
	bakedShadowNext.clear();
}

bool idRenderWorldLocal::ParseMegatextureInfo_Binary( idFile* file ) {
	int chunkLength = 0;
	if ( !ReadProcInt( file, chunkLength ) || chunkLength < 0 ) return false;
	const int chunkStart = file->Tell();
	const int chunkEnd = chunkStart + chunkLength;
	if ( chunkEnd < chunkStart || chunkEnd > file->Length() ) return false;

	idBounds bounds;
	if ( !ReadProcFloatArray( file, bounds[ 0 ].ToFloatPtr(), 3 ) ||
		!ReadProcFloatArray( file, bounds[ 1 ].ToFloatPtr(), 3 ) ) return false;
	int width = 0;
	int height = 0;
	if ( !ReadProcInt( file, width ) || !ReadProcInt( file, height ) ||
		width < 0 || height < 0 || width > ( 1 << 16 ) || height > ( 1 << 16 ) ) return false;
	const int64_t gridCount = static_cast< int64_t >( width ) * height;
	if ( gridCount > ( 1 << 26 ) || gridCount > INT_MAX ) return false;
	idList< idVec2 > grid;
	grid.SetNum( static_cast< int >( gridCount ) );
	for ( int index = 0; index < grid.Num(); ++index ) {
		if ( !ReadProcFloatArray( file, grid[ index ].ToFloatPtr(), 2 ) ) return false;
	}
	SetMegaTextureSTGrid( bounds, grid.Begin(), width, height );
	return file->Tell() <= chunkEnd && file->Seek( chunkEnd, FS_SEEK_SET ) >= 0;
}

void idRenderWorldLocal::LinkCullSectorsToArea( int area ) {
}

void idRenderWorldLocal::SetMegaTextureSTGrid( const idBounds& bounds, const idVec2* grid, int width, int height ) {
	megaTextureBounds = bounds;
	megaTextureSTGridWidth = Max( 0, width );
	megaTextureSTGridHeight = Max( 0, height );
	const int count = megaTextureSTGridWidth * megaTextureSTGridHeight;
	megaTextureSTGrid.SetNum( count, false );
	if ( count > 0 && grid != NULL ) {
		memcpy( megaTextureSTGrid.Begin(), grid, count * sizeof( grid[ 0 ] ) );
	} else if ( count > 0 ) {
		memset( megaTextureSTGrid.Begin(), 0, count * sizeof( megaTextureSTGrid[ 0 ] ) );
	}
}

atmosLightProjection_t *idRenderWorldLocal::FindAtmosLightProjection( int ) {
	return NULL;
}
