// RISC OS port, copyright David Sharp 2026
// NEON versions of the hottest idSIMD_Generic functions, for a Raspberry Pi 4 (Cortex-A72).
// This file alone is compiled with -mfpu=neon (meson.build, riscos_neon_library); the rest of the
// program stays VFPv3-D16, as RoMac's NEON translation corrupts data. Simd.cpp's InitProcessor
// picks this processor only when openQ4$Machine is "pi" (set by !Run when V3DRender is loaded),
// unless openQ4$NEON is 0; com_forceGenericSIMD 1 also goes back to the generic code.

#include "../precompiled.h"
#pragma hdrstop

#include "Simd_generic.h"

#if defined( __riscos__ ) && defined( __ARM_NEON )
#include <arm_neon.h>

class idSIMD_RiscOSNeon : public idSIMD_Generic {
public:
	virtual const char * VPCALL GetName( void ) const { return "generic code with NEON skinning (RISC OS, Pi 4)"; }
	virtual void VPCALL TransformVertsNew( idDrawVert *verts, const int numVerts, idBounds &bounds, const idJointMat *joints, const idVec4 *base, const jointWeight_t *weights, const int numWeights );
	virtual void VPCALL TransformVertsAndTangents( idDrawVert *verts, const int numVerts, idBounds &bounds, const idJointMat *joints, const idVec4 *base, const jointWeight_t *weights, const int numWeights );
};

// Sum the lanes of three vectors: (sum a, sum b, sum c, sum c)
static inline float32x4_t HorizontalSum3( float32x4_t a, float32x4_t b, float32x4_t c ) {
	float32x2_t sa = vadd_f32( vget_low_f32( a ), vget_high_f32( a ) );
	float32x2_t sb = vadd_f32( vget_low_f32( b ), vget_high_f32( b ) );
	float32x2_t sc = vadd_f32( vget_low_f32( c ), vget_high_f32( c ) );
	return vcombine_f32( vpadd_f32( sa, sb ), vpadd_f32( sc, sc ) );
}

static inline void StoreVec3( idVec3 &d, float32x4_t v ) {
	vst1_f32( &d.x, vget_low_f32( v ) );
	d.z = vgetq_lane_f32( v, 2 );
}

/*
============
idSIMD_RiscOSNeon::TransformVertsNew

As the generic version: each vertex is the sum over its weights of joint matrix (3x4) x base
(a weighted joint-local position). The products of each matrix row and base are summed lane by
lane over the weights, then across lanes once per vertex.
============
*/
void VPCALL idSIMD_RiscOSNeon::TransformVertsNew( idDrawVert *verts, const int numVerts, idBounds &bounds, const idJointMat *joints, const idVec4 *base, const jointWeight_t *weights, const int numWeights ) {
	const byte *jointsPtr = (const byte *)joints;
	float32x4_t bmin = vdupq_n_f32( 0.0f );		// bounds.Zero(), as the generic code
	float32x4_t bmax = bmin;

	for ( int j = 0, i = 0; i < numVerts; i++, j++ ) {
		const float *m = (const float *)( jointsPtr + weights[j].jointMatOffset );
		float32x4_t b = vld1q_f32( base[j].ToFloatPtr() );
		float32x4_t r0 = vmulq_f32( vld1q_f32( m + 0 ), b );
		float32x4_t r1 = vmulq_f32( vld1q_f32( m + 4 ), b );
		float32x4_t r2 = vmulq_f32( vld1q_f32( m + 8 ), b );
		while ( weights[j].nextVertexOffset != JOINTWEIGHT_SIZE ) {
			j++;
			m = (const float *)( jointsPtr + weights[j].jointMatOffset );
			b = vld1q_f32( base[j].ToFloatPtr() );
			r0 = vmlaq_f32( r0, vld1q_f32( m + 0 ), b );
			r1 = vmlaq_f32( r1, vld1q_f32( m + 4 ), b );
			r2 = vmlaq_f32( r2, vld1q_f32( m + 8 ), b );
		}
		float32x4_t v = HorizontalSum3( r0, r1, r2 );
		StoreVec3( verts[i].xyz, v );
		bmin = vminq_f32( bmin, v );
		bmax = vmaxq_f32( bmax, v );
	}

	float lo[4], hi[4];
	vst1q_f32( lo, bmin );
	vst1q_f32( hi, bmax );
	bounds[0].Set( lo[0], lo[1], lo[2] );
	bounds[1].Set( hi[0], hi[1], hi[2] );
}

/*
============
idSIMD_RiscOSNeon::TransformVertsAndTangents

As the generic version: blend the vertex's joint matrices by weight, then transform the position
and the three tangent-space vectors by the blend.
============
*/
void VPCALL idSIMD_RiscOSNeon::TransformVertsAndTangents( idDrawVert *verts, const int numVerts, idBounds &bounds, const idJointMat *joints, const idVec4 *base, const jointWeight_t *weights, const int numWeights ) {
	const byte *jointsPtr = (const byte *)joints;
	float32x4_t bmin = vdupq_n_f32( 0.0f );
	float32x4_t bmax = bmin;

	for ( int j = 0, i = 0; i < numVerts; i++, j++ ) {
		const float *m = (const float *)( jointsPtr + weights[j].jointMatOffset );
		float w = weights[j].weight;
		float32x4_t m0 = vmulq_n_f32( vld1q_f32( m + 0 ), w );
		float32x4_t m1 = vmulq_n_f32( vld1q_f32( m + 4 ), w );
		float32x4_t m2 = vmulq_n_f32( vld1q_f32( m + 8 ), w );
		while ( weights[j].nextVertexOffset != JOINTWEIGHT_SIZE ) {
			j++;
			m = (const float *)( jointsPtr + weights[j].jointMatOffset );
			w = weights[j].weight;
			m0 = vmlaq_n_f32( m0, vld1q_f32( m + 0 ), w );
			m1 = vmlaq_n_f32( m1, vld1q_f32( m + 4 ), w );
			m2 = vmlaq_n_f32( m2, vld1q_f32( m + 8 ), w );
		}
		const float *bv = base[i * 4].ToFloatPtr();
		float32x4_t b0 = vld1q_f32( bv + 0 ), b1 = vld1q_f32( bv + 4 ), b2 = vld1q_f32( bv + 8 ), b3 = vld1q_f32( bv + 12 );
		float32x4_t xyz = HorizontalSum3( vmulq_f32( m0, b0 ), vmulq_f32( m1, b0 ), vmulq_f32( m2, b0 ) );
		StoreVec3( verts[i].xyz, xyz );
		StoreVec3( verts[i].normal, HorizontalSum3( vmulq_f32( m0, b1 ), vmulq_f32( m1, b1 ), vmulq_f32( m2, b1 ) ) );
		StoreVec3( verts[i].tangents[0], HorizontalSum3( vmulq_f32( m0, b2 ), vmulq_f32( m1, b2 ), vmulq_f32( m2, b2 ) ) );
		StoreVec3( verts[i].tangents[1], HorizontalSum3( vmulq_f32( m0, b3 ), vmulq_f32( m1, b3 ), vmulq_f32( m2, b3 ) ) );
		bmin = vminq_f32( bmin, xyz );
		bmax = vmaxq_f32( bmax, xyz );
	}

	float lo[4], hi[4];
	vst1q_f32( lo, bmin );
	vst1q_f32( hi, bmax );
	bounds[0].Set( lo[0], lo[1], lo[2] );
	bounds[1].Set( hi[0], hi[1], hi[2] );
}

// Simd.cpp refers to this weakly, so programs built without this file keep the generic code.
idSIMDProcessor *RiscOS_NewNeonSIMD( void ) {
	return new idSIMD_RiscOSNeon;
}

#endif
