/*
===========================================================================

DarklightNG Source Code
Copyright (C) 2026 - Justin Marshall(aka IceColdDuke).

This file is part of the DarklightNG GPL source code.
This file is part of the Doom 3 GPL Source Code (?Doom 3 Source Code?).

DarklightNG is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

DarklightNG is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

===========================================================================
*/

#include "../idlib/precompiled.h"
#pragma hdrstop

#include "BSESim.h"
#include "../decllib/declTable.h"

rvBSEEnvelope::rvBSEEnvelope() {
	Clear();
}

void rvBSEEnvelope::Clear() {
	name.Clear();
	table = NULL;
	count.Set( 1.0f, 1.0f, 1.0f, 1.0f );
	offset.Zero();
	rate.Zero();
	hasCount = false;
	hasOffset = false;
	hasRate = false;
	curve = CURVE_UNKNOWN;
	inverse = false;
}

void rvBSEEnvelope::FindCurve() const {
	curve = CURVE_LINEAR;
	inverse = false;
	if ( name.IsEmpty() || !name.Icmp( "linear" ) ) {
		return;
	}
	idStr curveName = name;
	curveName.ToLower();
	inverse = curveName.Find( "inverse" ) >= 0 || curveName.Find( "1minusx" ) >= 0;
	if ( curveName.Find( "sin" ) >= 0 ) {
		curve = CURVE_SINE;
	} else if ( curveName.Find( "fastin" ) >= 0 || curveName.Find( "convex" ) >= 0 ) {
		curve = CURVE_FASTIN;
	} else if ( curveName.Find( "slowin" ) >= 0 || curveName.Find( "concave" ) >= 0 || curveName.Find( "x2" ) >= 0 ) {
		curve = CURVE_SLOWIN;
	} else if ( curveName.Find( "smooth" ) >= 0 ) {
		curve = CURVE_SMOOTH;
	}
}

float rvBSEEnvelope::EvaluateCurve( float fraction ) const {
	fraction = idMath::ClampFloat( 0.0f, 1.0f, fraction );
	if ( table != NULL ) {
		return table->TableLookup( fraction );
	}
	if ( curve == CURVE_UNKNOWN ) {
		FindCurve();
	}
	if ( inverse ) {
		fraction = 1.0f - fraction;
	}
	switch ( curve ) {
		case CURVE_SINE:	return idMath::Sin( fraction * idMath::HALF_PI );
		case CURVE_FASTIN:	return 1.0f - ( 1.0f - fraction ) * ( 1.0f - fraction );
		case CURVE_SLOWIN:	return fraction * fraction;
		case CURVE_SMOOTH:	return fraction * fraction * ( 3.0f - 2.0f * fraction );
		default:		return fraction;
	}
}

float rvBSEEnvelope::Evaluate( float fraction, int component ) const {
	component = idMath::ClampInt( 0, 3, component );
	float phase = fraction;
	if ( hasRate ) {
		phase *= Max( 0.0f, rate[component] );
	} else if ( hasCount ) {
		phase *= Max( 0.0f, count[component] );
	}
	if ( hasOffset ) {
		phase += offset[component];
	}

	// Counts/rates above one repeat the envelope.  Preserve the exact terminal
	// sample so a whole-number count still reaches its authored endpoint.
	if ( phase > 1.0f ) {
		const float whole = idMath::Floor( phase );
		phase -= whole;
		if ( fraction >= 1.0f && phase <= 0.00001f ) {
			phase = 1.0f;
		}
	}
	return EvaluateCurve( phase );
}
