// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: MegaTextureMipsTest.cpp
MegaTexture moving-atlas mip chain dimensions and byte sizes
(src/renderer/megatexture/MegaTextureMips.h): the atlas mip count matches
the exact range built by idMipMap::CreateMips and uploaded by
idMegaTextureTile::Upload (MEGA_TEXTURE_TILE_SIZE down to
MEGA_TEXTURE_MIN_MIP_SIZE), for both compressed (DXT) and uncompressed
(RGBA) atlases (#492).
===========================================================================
*/

#include "MegaTextureMips.h"

#include <cstdio>

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

int main() {
	// Default moving atlas: 128x128 tiles down to 4x4 (6 mip levels: 128, 64, 32, 16, 8, 4)
	Expect( MEGA_TEXTURE_TILE_SIZE == 128, "tile size is 128" );
	Expect( MEGA_TEXTURE_MIN_MIP_SIZE == 4, "minimum uploaded tile mip size is 4" );
	Expect( MEGA_TEXTURE_LEVEL_SIZE == 2048, "level atlas is 16x16 tiles = 2048" );
	Expect( MegaTextureTileMipLevels() == 6, "default tile mip chain has 6 levels (128..4)" );

	// Uploaded mip loop matches MegaTextureTileMipLevels() and MegaTextureTileChainBytes()
	// across all three runtime formats (uncompressed RGBA, DXT1, DXT5)
	const imageCompressionFormat_t formats[ 3 ] = {
		IMAGE_COMPRESSION_NONE,
		IMAGE_COMPRESSION_DXT1,
		IMAGE_COMPRESSION_DXT5
	};
	const int expectedBytes[ 3 ] = {
		( 128 * 128 + 64 * 64 + 32 * 32 + 16 * 16 + 8 * 8 + 4 * 4 ) * 4,	// 87360
		( 32 * 32 + 16 * 16 + 8 * 8 + 4 * 4 + 2 * 2 + 1 * 1 ) * 8,			// 10920
		( 32 * 32 + 16 * 16 + 8 * 8 + 4 * 4 + 2 * 2 + 1 * 1 ) * 16			// 21840
	};
	for ( int i = 0; i < 3; ++i ) {
		int mips = 0;
		int bytes = 0;
		int lastSize = 0;
		for ( int size = MEGA_TEXTURE_TILE_SIZE; size >= MEGA_TEXTURE_MIN_MIP_SIZE; size >>= 1 ) {
			++mips;
			bytes += MegaTextureMipBytes( formats[ i ], size );
			lastSize = size;
		}
		Expect( mips == MegaTextureTileMipLevels(), "upload loop iteration count equals MegaTextureTileMipLevels()" );
		Expect( lastSize == MEGA_TEXTURE_MIN_MIP_SIZE, "upload loop stops at MEGA_TEXTURE_MIN_MIP_SIZE" );
		Expect( bytes == expectedBytes[ i ], "per-mip byte sum matches expected chain bytes" );
		Expect( MegaTextureTileChainBytes( formats[ i ] ) == expectedBytes[ i ],
			"MegaTextureTileChainBytes matches per-mip byte sum" );
	}

	// Custom sizes, non-power-of-two ratios and defensive boundary checks
	Expect( MegaTextureTileMipLevels( 128, 1 ) == 8, "128 down to 1 is 8 levels" );
	Expect( MegaTextureTileMipLevels( 4, 4 ) == 1, "4 down to 4 is 1 level" );
	Expect( MegaTextureTileMipLevels( 6, 4 ) == 1, "non-POT 6 down to 4 is 1 level (matches byte chain)" );
	Expect( MegaTextureTileChainBytes( IMAGE_COMPRESSION_NONE, 6, 4 ) == 6 * 6 * 4,
		"non-POT 6 down to 4 chain bytes sums only the 6x6 mip" );
	Expect( MegaTextureTileMipLevels( 128, 3 ) == 6, "non-POT 128 down to 3 stops at 4x4 (6 levels)" );
	Expect( MegaTextureTileChainBytes( IMAGE_COMPRESSION_NONE, 128, 3 ) == expectedBytes[ 0 ],
		"non-POT 128 down to 3 chain bytes matches 128..4" );
	Expect( MegaTextureTileMipLevels( 0, 4 ) == 1, "zero tile size clamps to 1 level" );
	Expect( MegaTextureTileMipLevels( 128, 0 ) == 1, "zero min mip size clamps to 1 level" );
	Expect( MegaTextureTileMipLevels( -4, 4 ) == 1, "negative tile size clamps to 1 level" );
	Expect( MegaTextureTileMipLevels( 128, -4 ) == 1, "negative min mip size clamps to 1 level" );
	Expect( MegaTextureTileMipLevels( 8, 16 ) == 1, "minMipSize > tileSize clamps to 1 level" );
	Expect( MegaTextureMipBytes( IMAGE_COMPRESSION_NONE, 0 ) == 0, "zero mip size is 0 bytes" );
	Expect( MegaTextureMipBytes( IMAGE_COMPRESSION_NONE, -4 ) == 0, "negative mip size is 0 bytes" );
	Expect( MegaTextureMipBytes( IMAGE_COMPRESSION_DXT1, 2 ) == 8, "sub-block DXT1 mip rounds up to 1 block" );
	Expect( MegaTextureMipBytes( IMAGE_COMPRESSION_DXT5, 2 ) == 16, "sub-block DXT5 mip rounds up to 1 block" );
	Expect( MegaTextureTileChainBytes( IMAGE_COMPRESSION_NONE, 0, 4 ) == 0,
		"zero tile size chain returns 0 bytes" );
	Expect( MegaTextureTileChainBytes( IMAGE_COMPRESSION_NONE, -4, 4 ) == 0,
		"negative tile size chain returns 0 bytes" );
	Expect( MegaTextureTileChainBytes( IMAGE_COMPRESSION_NONE, 128, 0 ) == 0,
		"zero min mip size chain returns 0 bytes" );
	Expect( MegaTextureTileChainBytes( IMAGE_COMPRESSION_NONE, 128, -4 ) == 0,
		"negative min mip size chain returns 0 bytes" );
	Expect( MegaTextureTileChainBytes( IMAGE_COMPRESSION_NONE, 8, 16 ) == 0,
		"invalid chain range returns 0 bytes" );

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: MegaTexture mip chain dimensions and byte sizes agree across all formats\n" );
	return 0;
}
