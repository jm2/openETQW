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
#include "../decllib/declTypeHolder.h"

namespace {

static float LargestValue( const rvBSEDomain &domain ) {
	float largest = 0.0f;
	for ( int i = 0; i < domain.values.Num(); i++ ) {
		largest = Max( largest, idMath::Fabs( domain.values[i] ) );
	}
	return largest;
}

static float LargestValue( const idDeclTable &table ) {
	float largest = 1.0f;	// TableLookup's for a linear or a short one
	for ( int i = 0; i < table.NumValues(); i++ ) {
		largest = Max( largest, idMath::Fabs( table.GetValue( i ) ) );
	}
	return largest;
}

// The most that a component of what rvBSEParm::Evaluate gives can be, either way.
static float LargestComponent( const rvBSEParm &parm, float defaultValue ) {
	const float start = parm.hasStart ? LargestValue( parm.start ) : defaultValue;
	float end = start;
	if ( parm.hasEnd ) {
		end = LargestValue( parm.end ) + ( parm.end.relative ? start : 0.0f );
	}
	// from the start to the end, or with a table, past them
	float past = 0.0f;
	if ( parm.envelope.table != NULL ) {
		past = LargestValue( *parm.envelope.table ) * ( start + end );
	}
	return Max( start, end ) + past;
}

static bool SampledFromModel( const rvBSEParm &parm ) {
	return ( parm.hasStart && parm.start.type == BSE_DOMAIN_MODEL ) || ( parm.hasEnd && parm.end.type == BSE_DOMAIN_MODEL );
}

static float ParmMagnitude( const rvBSEParm &parm, int components ) {
	float magnitude = 0.0f;
	const rvBSEDomain *domains[2] = { &parm.start, &parm.end };
	for ( int d = 0; d < 2; d++ ) {
		const rvBSEDomain &domain = *domains[d];
		for ( int i = 0; i < domain.values.Num(); i++ ) {
			magnitude = Max( magnitude, idMath::Fabs( domain.values[i] ) );
		}
	}
	return magnitude * idMath::Sqrt( static_cast<float>( Max( 1, components ) ) );
}

} // namespace

void bseEffectTemplate::CalculateBounds() {
	bounds.Clear();
	bounds.AddPoint( vec3_origin );
	float calculatedRadius = Max( 8.0f, size );
	for ( int i = 0; i < segments.Num(); i++ ) {
		const bseSegmentTemplate &segment = segments[i];
		if ( !segment.HasVisualParticle() ) continue;
		const bseParticleTemplate &particle = segment.particle;
		idBounds positionBounds = particle.parms[BSE_PARM_POSITION].start.GetBounds( 3 );
		positionBounds.AddBounds( particle.parms[BSE_PARM_POSITION].end.GetBounds( 3 ) );
		positionBounds.AddBounds( particle.parms[BSE_PARM_OFFSET].start.GetBounds( 3 ) );
		positionBounds.AddBounds( particle.parms[BSE_PARM_OFFSET].end.GetBounds( 3 ) );
		bounds.AddBounds( positionBounds );

		const float life = Max( particle.duration.x, particle.duration.y );
		const float velocity = ParmMagnitude( particle.parms[BSE_PARM_VELOCITY], 3 );
		const float acceleration = ParmMagnitude( particle.parms[BSE_PARM_ACCELERATION], 3 );
		const float gravity = Max( idMath::Fabs( particle.gravity.x ), idMath::Fabs( particle.gravity.y ) ) * 1066.0f;
		const float sizeRadius = ParmMagnitude( particle.parms[BSE_PARM_SIZE], 3 ) * Max( 1.0f, segment.scale );
		const float lengthRadius = ParmMagnitude( particle.parms[BSE_PARM_LENGTH], 3 );
		calculatedRadius = Max( calculatedRadius,
			positionBounds.GetRadius() + velocity * life + 0.5f * ( acceleration + gravity ) * life * life +
			sizeRadius + lengthRadius );
	}
	// Authored sizes are normally tighter; cap malformed analytical input while
	// retaining a conservative expansion for moving particles.
	calculatedRadius = idMath::ClampFloat( Max( 8.0f, size ), 131072.0f, calculatedRadius );
	bounds.AddPoint( idVec3( -calculatedRadius, -calculatedRadius, -calculatedRadius ) );
	bounds.AddPoint( idVec3( calculatedRadius, calculatedRadius, calculatedRadius ) );
}

// bseParticle::Evaluate's motion and BSE_Render.cpp's geometry, each part at its most.
void bseEffectTemplate::AddSegmentReach( const bseSegmentTemplate &segment, reach_t &reach ) {
	const bseParticleTemplate &particle = segment.particle;
	if ( particle.type == PTYPE_LIGHT && particle.trailType == BSE_TRAIL_NONE ) {
		return;		// no geometry
	}
	if ( particle.type == PTYPE_MODEL || particle.type == PTYPE_DEBRIS ) {
		reach.known = false;	// as large as its model
		return;
	}
	for ( int i = 0; i < BSE_PARM_COUNT; i++ ) {
		if ( SampledFromModel( particle.parms[i] ) ) {
			reach.known = false;
			return;
		}
	}
	const float diagonal = idMath::Sqrt( 3.0f );
	const float life = Max3( 0.002f, particle.duration.x, particle.duration.y );
	const float position = diagonal * ( LargestComponent( particle.parms[BSE_PARM_POSITION], 0.0f ) +
		LargestComponent( particle.parms[BSE_PARM_OFFSET], 0.0f ) );
	// its direction, or a generated normal, adds to the velocity
	const float speed = diagonal * ( LargestComponent( particle.parms[BSE_PARM_VELOCITY], 0.0f ) +
		Max( 1.0f, LargestComponent( particle.parms[BSE_PARM_DIRECTION], 0.0f ) ) );
	const float acceleration = diagonal * LargestComponent( particle.parms[BSE_PARM_ACCELERATION], 0.0f );
	const float gravity = Max( idMath::Fabs( particle.gravity.x ), idMath::Fabs( particle.gravity.y ) );
	const float trailTime = particle.trailType == BSE_TRAIL_NONE ? 0.0f :
		Max3( 0.0f, particle.trailTime.x, particle.trailTime.y );
	// from the middle of a quad to its corner
	const float size = 2.0f * LargestComponent( particle.parms[BSE_PARM_SIZE], 1.0f ) * idMath::Fabs( segment.scale ) *
		Max( 1.0f, idMath::Fabs( particle.trailScale ) ) + 0.01f;
	const float length = diagonal * LargestComponent( particle.parms[BSE_PARM_LENGTH], 1.0f );
	float bolt = 0.0f;
	if ( particle.type == PTYPE_ELECTRICITY ) {
		const float jitter = particle.jitterSize.Length() *
			( particle.jitterTable != NULL ? LargestValue( *particle.jitterTable ) : 1.0f );
		bolt = jitter + 2.0f * particle.jitterSize.Length() + particle.forkMins.Length() + particle.forkMaxs.Length();
	}
	reach.fixed = Max( reach.fixed, position + speed * life + 0.5f * acceleration * life * life +
		( speed + acceleration * life ) * trailTime + size + length + bolt );
	reach.perGravity = Max( reach.perGravity, gravity * life * ( 0.5f * life + trailTime ) );
	reach.perWind = Max( reach.perWind, LargestComponent( particle.parms[BSE_PARM_WINDSTRENGTH], 0.0f ) * life );
	reach.fromEndOrigin |= particle.parms[BSE_PARM_POSITION].start.useEndOrigin ||
		particle.parms[BSE_PARM_LENGTH].start.useEndOrigin || particle.parms[BSE_PARM_LENGTH].end.useEndOrigin;
}

const bseEffectTemplate::reach_t &bseEffectTemplate::FindReach( int depth ) const {
	if ( reach.epoch == BSE_EffectTemplateEpoch() ) {
		return reach;
	}
	reach_t found;
	memset( &found, 0, sizeof( found ) );
	found.known = true;
	for ( int i = 0; i < segments.Num() && found.known; i++ ) {
		const bseSegmentTemplate &segment = segments[i];
		if ( segment.type != SEG_EFFECT ) {
			if ( segment.HasVisualParticle() ) {
				AddSegmentReach( segment, found );
			}
			continue;
		}
		for ( int j = 0; j < segment.spawnEffects.Num() && found.known; j++ ) {
			const bseEffectTemplate *nested = segment.SpawnEffect( j );
			if ( nested == NULL || nested == this ) {
				continue;	// as bseSimulation::ServiceInternal
			}
			if ( depth >= 8 ) {
				found.known = false;
				break;
			}
			const reach_t &other = nested->FindReach( depth + 1 );
			found.known = other.known;
			found.fixed = Max( found.fixed, other.fixed );
			found.perGravity = Max( found.perGravity, other.perGravity );
			found.perWind = Max( found.perWind, other.perWind );
			found.fromEndOrigin |= other.fromEndOrigin;
		}
	}
	// after the nested effects, which may have been parsed for this
	found.epoch = BSE_EffectTemplateEpoch();
	reach = found;
	return reach;
}

void bseEffectTemplate::LoadMaterials( int depth ) const {
	for ( int i = 0; i < segments.Num(); i++ ) {
		const bseSegmentTemplate &segment = segments[i];
		if ( segment.type == SEG_EFFECT ) {
			for ( int j = 0; j < segment.spawnEffects.Num() && depth < 8; j++ ) {
				const bseEffectTemplate *nested = segment.SpawnEffect( j );
				if ( nested != NULL && nested != this ) nested->LoadMaterials( depth + 1 );
			}
		} else if ( segment.HasVisualParticle() ) {
			const bseParticleTemplate &particle = segment.particle;
			if ( !particle.materialName.IsEmpty() && particle.type != PTYPE_LIGHT ) declHolder.FindMaterial( particle.materialName, true );
			if ( !particle.trailMaterialName.IsEmpty() ) declHolder.FindMaterial( particle.trailMaterialName, true );
		}
	}
}

bool bseEffectTemplate::Reach( const rvBSEOwner &owner, float &distance ) const {
	const reach_t &found = FindReach( 0 );
	distance = found.fixed + found.perGravity * owner.gravity.Length() + found.perWind * owner.wind.Length() +
		( found.fromEndOrigin && owner.hasEndOrigin ? owner.endOrigin.Length() : 0.0f );
	return found.known;
}
