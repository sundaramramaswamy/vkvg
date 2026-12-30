// Copyright (c) 2018-2026 Jean-Philippe Bruyère <jp_bruyere@hotmail.com>
//
// This code is licensed under the MIT license (MIT) (http://opensource.org/licenses/MIT)
#version 450

#extension GL_ARB_separate_shader_objects	: enable
#extension GL_ARB_shading_language_420pack	: enable
#extension GL_EXT_samplerless_texture_functions : require
#ifdef VKVG_ENABLE_VK_SCALAR_BLOCK_LAYOUT
    #extension GL_EXT_scalar_block_layout		: enable
#endif

#ifndef VKVG_USE_SLUG
layout (set=0, binding = 0) uniform texture2DArray	fontMap;
#endif
layout (set=1, binding = 0) uniform texture2D		source;
layout (set=1, binding = 1) uniform sampler			sourceSampler;
layout (std430, set=2, binding = 0) readonly buffer _ssboGrad {
	vec4 data[];
} ssboGrad;

layout (location = 0) centroid in vec3	inFontUV;	//if it is a text drawing, inFontUV.z hold fontMap layer
layout (location = 1) in vec4			inSrc;		//source bounds or color depending on pattern type
layout (location = 2) in flat int		inPatType;	//pattern type
layout (location = 3) in flat float		inOpacity;
layout (location = 4) in mat3x2			inMat;
layout (location = 7) in flat uint		inGradOffset;

layout (location = 0) out vec4 outFragColor;

layout (constant_id = 0) const int NUM_SAMPLES = 8;


#define SOLID			0
#define SURFACE			1
#define LINEAR			2
#define RADIAL			3
#define MESH			4
#define RASTER_SOURCE	5

#define EXTEND_NONE		0u
#define EXTEND_REPEAT	1u
#define EXTEND_REFLECT	2u
#define EXTEND_PAD		3u

vec2 map_to_brush(vec2 frag_xy)
{
	return vec2(
		inMat[0][0] * frag_xy.x + inMat[1][0] * frag_xy.y + inMat[2][0],
		inMat[0][1] * frag_xy.x + inMat[1][1] * frag_xy.y + inMat[2][1]
	);
}

vec4 eval_gradient(uint base, uint count, uint extend, float t)
{
	if (count == 0u)
		return vec4(0.0);
	if (extend == EXTEND_NONE) {
		if (t < 0.0 || t > 1.0)
			return vec4(0.0);
	} else if (extend == EXTEND_REPEAT) {
		t = t - floor(t);
	} else if (extend == EXTEND_REFLECT) {
		float d = t - 2.0 * floor(t * 0.5);
		t = (d <= 1.0) ? d : (2.0 - d);
	} else {
		t = clamp(t, 0.0, 1.0);
	}

	vec4 c0 = ssboGrad.data[base + 2u];
	float s0 = ssboGrad.data[base + 3u].x;
	if (t <= s0 || count == 1u)
		return c0;

	for (uint i = 0u; i + 1u < count; ++i) {
		float b = ssboGrad.data[base + 2u + (i + 1u) * 2u + 1u].x;
		if (t <= b) {
			float a = ssboGrad.data[base + 2u + i * 2u + 1u].x;
			vec4 ca = ssboGrad.data[base + 2u + i * 2u];
			vec4 cb = ssboGrad.data[base + 2u + (i + 1u) * 2u];
			float span = b - a;
			float f = (span > 1e-7) ? ((t - a) / span) : 1.0;
			return mix(ca, cb, f);
		}
	}
	return ssboGrad.data[base + 2u + (count - 1u) * 2u];
}

void main()
{
	vec4 c = inSrc;
	switch(inPatType){
	case SURFACE: {
		vec2 p = gl_FragCoord.xy - inSrc.xy;
		vec2 uv = map_to_brush(p) / inSrc.zw;
		c = texture(sampler2D(source, sourceSampler), uv);
		break;
	}
	case LINEAR: {
		uint base = inGradOffset;
		vec4 h0 = ssboGrad.data[base];
		vec4 h1 = ssboGrad.data[base + 1u];
		uint count = floatBitsToUint(h1.z);
		uint extend = floatBitsToUint(h1.w);
		vec2 p = map_to_brush(gl_FragCoord.xy);
		vec2 p0 = h0.xy;
		vec2 p1 = h0.zw;
		vec2 d = p1 - p0;
		float len2 = dot(d, d);
		if (len2 <= 1e-12) {
			c = (count > 0u) ? ssboGrad.data[base + 2u + (count - 1u) * 2u] : vec4(0.0);
		} else {
			float t = dot(p - p0, d) / len2;
			c = eval_gradient(base, count, extend, t);
		}
		break;
	}
	case RADIAL: {
		uint base = inGradOffset;
		vec4 h0 = ssboGrad.data[base];
		vec4 h1 = ssboGrad.data[base + 1u];
		uint count = floatBitsToUint(h1.z);
		uint extend = floatBitsToUint(h1.w);
		vec2 p = map_to_brush(gl_FragCoord.xy);
		vec2 dp = p - h0.xy;
		vec2 dc = h1.xy - h0.xy;
		float r0 = h0.z;
		float r1 = h0.w;
		float dr = r1 - r0;
		float A = dot(dc, dc) - dr * dr;
		float halfB = -(dot(dp, dc) + r0 * dr);
		float C = dot(dp, dp) - r0 * r0;
		if (abs(A) <= 1e-7) {
			if (abs(halfB) > 1e-7) {
				float t = -C / (2.0 * halfB);
				c = (r0 + t * dr >= -1e-6) ? eval_gradient(base, count, extend, t) : vec4(0.0);
			} else {
				c = vec4(0.0);
			}
		} else {
			float disc = halfB * halfB - A * C;
			if (disc < 0.0) {
				c = vec4(0.0);
			} else {
				float s = sqrt(disc);
				float tMax = (A > 0.0) ? (-halfB + s) / A : (-halfB - s) / A;
				float tMin = (A > 0.0) ? (-halfB - s) / A : (-halfB + s) / A;
				if (r0 + tMax * dr >= -1e-6) {
					c = eval_gradient(base, count, extend, tMax);
				} else if (r0 + tMin * dr >= -1e-6) {
					c = eval_gradient(base, count, extend, tMin);
				} else {
					c = vec4(0.0);
				}
			}
		}
		break;
	}
	}

#ifndef VKVG_USE_SLUG
	if (inFontUV.z >= 0) {
		ivec2 texelCoords = ivec2(floor(inFontUV.xy));
		c *= texelFetch(fontMap, ivec3(texelCoords, int(inFontUV.z)), 0).r;
	}
#endif

#ifdef VKVG_PREMULT_ALPHA
	c *= inOpacity;
#else
	c.a *= inOpacity;
#endif

	outFragColor = c;
}

void op_CLEAR () {
	outFragColor = vec4 (0);
}
