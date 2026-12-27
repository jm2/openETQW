// SPDX-License-Identifier: GPL-3.0-or-later
/*
===========================================================================
openETQW Asset-Free Test Harness: ImageMatchTest.cpp
FindImageForFileRequest (src/renderer/ImageMatch.h), the image that
idImageManager::ImageFromFile gives a material naming an image it already holds.
A built-in (_white, _black, _flat ...) is that image whatever filter, repeat or
cube-map option the material names, as in Doom 3's ImageFromFile.  Matching the
options made a second _white, which has no file and so was defaulted; it sat
ahead of the built-in in the hash chain with the built-in's own options, so after
the next material reparse (the menu's Apply resets r_shaderQuality) every
material naming _white got the defaulted copy, and the GUI skips a defaulted
image (#416).
===========================================================================
*/

// Compiled as the engine compiles its sources (the force-included precompiled.h)
#include "Image.h"
#include "ImageMatch.h"

#include <cstdio>

// Globals idLib refers to; nothing here calls through them
idCommon * common = NULL;
idSys * sys = NULL;
idDeclManager * declManager = NULL;
idCVar * idCVar::staticVars = NULL;
idCVarSystem * cvarSystem = NULL;
idFileSystem * fileSystem = NULL;

static int failures = 0;

static void Expect( bool ok, const char* what ) {
	if ( !ok ) {
		std::printf( "FAIL: %s\n", what );
		failures++;
	}
}

// The fields of idImage that the lookup reads, under idImage's names.  An idImage
// can't be made here: its virtual functions are in the renderer's image units.
struct testImage_t {
	idStr								imgName;
	const idImageGeneratorFunctorBase *	generatorFunction;
	bool								fromParams;
	textureFilter_t						filter;
	textureRepeat_t						repeat;
	cubeFiles_t							cubeFiles;
	bool								defaulted;
	testImage_t *						hashNext;
};

static void GenerateNothing( idImage* ) {
}
static const idImageGeneratorFunctorGlobal generator( GenerateNothing );

// One hash chain of the image manager, kept as idImageManager keeps it: AllocImage
// puts a new image at the head (Image_init.cpp, AllocImage).
class testChain_t {
public:
	testChain_t() : head( NULL ), count( 0 ) {}

	// ImageFromFunction: a built-in, with idImage's default options
	testImage_t* Builtin( const char* name ) {
		testImage_t* image = Alloc( name );
		image->generatorFunction = &generator;
		return image;
	}

	// ImageFromParameters: a render target
	testImage_t* RenderTarget( const char* name, textureFilter_t filter, textureRepeat_t repeat ) {
		testImage_t* image = Alloc( name );
		image->fromParams = true;
		image->filter = filter;
		image->repeat = repeat;
		return image;
	}

	// A file loaded with the request's options
	testImage_t* File( const char* name, const imageParams_t& params ) {
		testImage_t* image = Alloc( name );
		image->filter = params.tf;
		image->repeat = params.trp;
		image->cubeFiles = params.cubeMap;
		return image;
	}

	// ImageFromFile on names with no file: the lookup, else a new image, which fails
	// to load and is defaulted.  MakeDefault leaves it with TF_DEFAULT and TR_REPEAT
	// (Image_load.cpp, MakeDefault), the options a built-in has.
	testImage_t* Request( const char* name, const imageParams_t& params ) {
		testImage_t* image = FindImageForFileRequest( head, name, params );
		if ( image != NULL ) {
			return image;
		}
		image = Alloc( name );
		image->filter = TF_DEFAULT;
		image->repeat = TR_REPEAT;
		image->cubeFiles = params.cubeMap;
		image->defaulted = true;
		return image;
	}

	testImage_t* Head() const { return head; }
	int Count() const { return count; }

private:
	testImage_t* Alloc( const char* name ) {
		testImage_t& image = images[ count++ ];
		image.imgName = name;
		image.generatorFunction = NULL;
		image.fromParams = false;
		image.filter = TF_DEFAULT;
		image.repeat = TR_REPEAT;
		image.cubeFiles = CF_2D;
		image.defaulted = false;
		image.hashNext = head;
		head = &image;
		return &image;
	}

	testImage_t		images[ 16 ];
	testImage_t *	head;
	int				count;
};

static imageParams_t Params( textureFilter_t filter, textureRepeat_t repeat, cubeFiles_t cubeMap = CF_2D ) {
	imageParams_t params;
	params.tf = filter;
	params.trp = repeat;
	params.cubeMap = cubeMap;
	return params;
}

int main() {
	idStr::InitMemory();	// as idLib::Init: an idStr past its base buffer allocates from it

	// a built-in matches whatever the request's options
	{
		testChain_t chain;
		testImage_t* white = chain.Builtin( "_white" );
		chain.Builtin( "_black" );
		Expect( FindImageForFileRequest( chain.Head(), "_white", defaultImageParms ) == white,
			"_white, default options: the built-in" );
		Expect( FindImageForFileRequest( chain.Head(), "_white", Params( TF_DEFAULT, TR_CLAMP ) ) == white,
			"_white with clamp: the built-in" );
		Expect( FindImageForFileRequest( chain.Head(), "_white", Params( TF_NEAREST, TR_REPEAT ) ) == white,
			"_white with nearest: the built-in" );
		Expect( FindImageForFileRequest( chain.Head(), "_white", Params( TF_LINEAR, TR_CLAMP_TO_ZERO ) ) == white,
			"_white with linear and zeroclamp: the built-in" );
		Expect( FindImageForFileRequest( chain.Head(), "_white", Params( TF_DEFAULT, TR_REPEAT, CF_NATIVE ) ) == white,
			"_white with cubeMap: the built-in" );
		Expect( FindImageForFileRequest( chain.Head(), "_WHITE", defaultImageParms ) == white,
			"the name is matched without case" );
		Expect( FindImageForFileRequest( chain.Head(), "_gray", defaultImageParms ) == NULL,
			"another name: no image" );
	}

	// #416: a map's material names _white with a clamp, then a reparse (Apply) asks
	// for _white again with the default options, as guis/assets/white does
	{
		testChain_t chain;
		testImage_t* white = chain.Builtin( "_white" );
		testImage_t* clamped = chain.Request( "_white", Params( TF_DEFAULT, TR_CLAMP ) );
		Expect( clamped == white, "the map's _white with clamp is the built-in" );
		Expect( chain.Count() == 1, "no second _white is made" );
		testImage_t* reparsed = chain.Request( "_white", defaultImageParms );
		Expect( reparsed == white, "after the reparse, _white is still the built-in" );
		Expect( !reparsed->defaulted, "after the reparse, _white is not a defaulted image" );
	}

	// a render target matches whatever the request's options (#233)
	{
		testChain_t chain;
		testImage_t* target = chain.RenderTarget( "_currentRender", TF_LINEAR, TR_CLAMP );
		Expect( FindImageForFileRequest( chain.Head(), "_currentRender", defaultImageParms ) == target,
			"_currentRender, default options: the render target" );
		Expect( FindImageForFileRequest( chain.Head(), "_currentRender", Params( TF_NEAREST, TR_REPEAT ) ) == target,
			"_currentRender with nearest: the render target" );
	}

	// a file matches only its own options; another filter, repeat or cube map is another image
	{
		testChain_t chain;
		testImage_t* file = chain.File( "textures/common/test", defaultImageParms );
		Expect( FindImageForFileRequest( chain.Head(), "textures/common/test", defaultImageParms ) == file,
			"a file, its own options: that image" );
		Expect( FindImageForFileRequest( chain.Head(), "textures/common/test", Params( TF_DEFAULT, TR_CLAMP ) ) == NULL,
			"a file with another repeat: a new image" );
		Expect( FindImageForFileRequest( chain.Head(), "textures/common/test", Params( TF_NEAREST, TR_REPEAT ) ) == NULL,
			"a file with another filter: a new image" );
		Expect( FindImageForFileRequest( chain.Head(), "textures/common/test", Params( TF_DEFAULT, TR_REPEAT, CF_NATIVE ) ) == NULL,
			"a file with another cube map: a new image" );
		testImage_t* clamped = chain.File( "textures/common/test", Params( TF_DEFAULT, TR_CLAMP ) );
		Expect( FindImageForFileRequest( chain.Head(), "textures/common/test", Params( TF_DEFAULT, TR_CLAMP ) ) == clamped,
			"the clamped file: the clamped image" );
		Expect( FindImageForFileRequest( chain.Head(), "textures/common/test", defaultImageParms ) == file,
			"the file with its own options, behind the clamped one: the image with those options" );
	}

	if ( failures ) {
		std::printf( "FAIL: %d check(s) failed\n", failures );
		return 1;
	}
	std::printf( "PASS: a built-in or render target is the image its name means, whatever the material's options\n" );
	return 0;
}
