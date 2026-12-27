// SPDX-License-Identifier: GPL-3.0-or-later
// Which image the image manager already holds answers a material's request for an
// image by name (idImageManager::ImageFromFile).  Include Image.h first.
//
// These are templates on the image type so that the unit test can run them on a
// stand-in with idImage's fields: an idImage can't be made without the renderer,
// whose image units hold its virtual functions.

#ifndef __RENDERER_IMAGEMATCH_H__
#define __RENDERER_IMAGEMATCH_H__

/*
====================
ImageMatchesFileRequest

An image with no file to load is the image its name means, whatever filter, repeat
and cube-map options the request carries:
- a render target (_currentRender, _postProcessBuffer_0/1 ...).  Matching the options
  made a second, defaulted image of the same name, so the GUI post-process stages drew
  nothing (#233).
- a generated image (generatorFunction set: the built-ins _white, _black, _flat ...,
  and the ambient cube decls' images), which Doom 3's ImageFromFile matches whatever
  the other options.  A map's material naming _white with a clamp made a defaulted
  copy, which MakeDefault then left with _white's own options, ahead of it in the hash
  chain: after the next reparse (r_shaderQuality, the menu's Apply) every material
  naming _white got the copy and drew nothing (#416).
An image loaded from a file matches only a request with its own filter, repeat and
cube-map options; any other makes another image.
====================
*/
template< class image_t >
ID_INLINE bool ImageMatchesFileRequest( const image_t& image, const imageParams_t& params ) {
	if ( image.fromParams || image.generatorFunction != NULL ) {
		return true;
	}
	return image.filter == params.tf && image.repeat == params.trp && image.cubeFiles == params.cubeMap;
}

/*
====================
FindImageForFileRequest

The first image named name in a hash chain that matches the request, or NULL when
the manager has to make a new one.
====================
*/
template< class image_t >
ID_INLINE image_t* FindImageForFileRequest( image_t* chain, const char* name, const imageParams_t& params ) {
	for ( image_t* image = chain; image != NULL; image = image->hashNext ) {
		if ( idStr::Icmp( image->imgName, name ) == 0 && ImageMatchesFileRequest( *image, params ) ) {
			return image;
		}
	}
	return NULL;
}

#endif // !__RENDERER_IMAGEMATCH_H__
