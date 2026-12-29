// SPDX-License-Identifier: GPL-3.0-or-later
// MegaTexture moving-atlas mip chain dimensions and byte sizes (#492).
//
// A MegaTexture level is a 16x16 grid of 128x128 streamed tiles (2048x2048).
// Each decoded tile generates and uploads mips from MEGA_TEXTURE_TILE_SIZE down
// to MEGA_TEXTURE_MIN_MIP_SIZE (6 levels: 128, 64, 32, 16, 8, 4).  The moving
// atlas must allocate the exact same mip count for both compressed (DXT) and
// uncompressed (RGBA) formats; allocating deeper mips leaves them permanently
// at EmptyLevelImage's grey fallback, which shows as flat grey polygons on
// distant high-gradient terrain (#492).

#ifndef __MEGATEXTURE_MIPS_H__
#define __MEGATEXTURE_MIPS_H__

static const int MEGA_TEXTURE_TILE_SIZE = 128;
static const int MEGA_TEXTURE_TILES_PER_LEVEL = 16;
static const int MEGA_TEXTURE_LEVEL_SIZE = MEGA_TEXTURE_TILE_SIZE * MEGA_TEXTURE_TILES_PER_LEVEL;
static const int MEGA_TEXTURE_MIN_MIP_SIZE = 4;

enum imageCompressionFormat_t {
	IMAGE_COMPRESSION_NONE = 0x8058, // GL_RGBA8
	IMAGE_COMPRESSION_DXT1 = 0x83F0,
	IMAGE_COMPRESSION_DXT5 = 0x83F3
};

inline int MegaTextureTileMipLevels( int tileSize = MEGA_TEXTURE_TILE_SIZE,
	int minMipSize = MEGA_TEXTURE_MIN_MIP_SIZE ) {
	if ( tileSize <= 0 || minMipSize <= 0 || minMipSize > tileSize ) {
		return 1;
	}
	int levels = 0;
	for ( int size = tileSize; size >= minMipSize && size > 0; size >>= 1 ) {
		++levels;
	}
	return levels > 0 ? levels : 1;
}

inline int MegaTextureMipBytes( imageCompressionFormat_t format, int size ) {
	if ( size <= 0 ) {
		return 0;
	}
	if ( format == IMAGE_COMPRESSION_DXT1 ) {
		const int blocks = ( size + 3 ) / 4;
		return 8 * blocks * blocks;
	}
	if ( format == IMAGE_COMPRESSION_DXT5 ) {
		const int blocks = ( size + 3 ) / 4;
		return 16 * blocks * blocks;
	}
	return size * size * 4;
}

inline int MegaTextureTileChainBytes( imageCompressionFormat_t format,
	int tileSize = MEGA_TEXTURE_TILE_SIZE, int minMipSize = MEGA_TEXTURE_MIN_MIP_SIZE ) {
	if ( tileSize <= 0 || minMipSize <= 0 || minMipSize > tileSize ) {
		return 0;
	}
	int bytes = 0;
	for ( int size = tileSize; size >= minMipSize && size > 0; size >>= 1 ) {
		bytes += MegaTextureMipBytes( format, size );
	}
	return bytes;
}

#endif /* !__MEGATEXTURE_MIPS_H__ */
