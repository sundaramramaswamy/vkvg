/*
 * Copyright (c) 2018-2022 Jean-Philippe Bruyère <jp_bruyere@hotmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy of
 * this software and associated documentation files (the "Software"), to deal in
 * the Software without restriction, including without limitation the rights to use,
 * copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the
 * Software, and to permit persons to whom the Software is furnished to do so, subject
 * to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#version 450

#extension GL_ARB_separate_shader_objects	: enable
#extension GL_ARB_shading_language_420pack	: enable
#extension GL_EXT_scalar_block_layout	: require

layout (set=0, binding = 0) uniform sampler2DArray fontMap;
layout (set=1, binding = 0) uniform sampler2D		source;
layout (std430, set=2, binding = 0) readonly buffer _ssboGrad {
	vec4 data[];
} ssboGrad;

layout (location = 0) in vec3	inFontUV;		//if it is a text drawing, inFontUV.z hold fontMap layer
layout (location = 1) in vec4	inSrc;			//source bounds or color depending on pattern type
layout (location = 2) in flat int inPatType;	//pattern type
layout (location = 3) in flat float inOpacity;
layout (location = 4) in mat3x2 inMat;
layout (location = 7) in flat uint inGradOffset;

layout (location = 0) out vec4 outFragColor;

layout (constant_id = 0) const int NUM_SAMPLES = 8;


#define SOLID			0
#define SURFACE			1
#define LINEAR			2
#define RADIAL			3
#define MESH			4
#define RASTER_SOURCE	5

void main()
{
	vec4 c = vec4(0);
	switch(inPatType){
	case SOLID:
		c = inSrc;
		break;
	case SURFACE:
		vec2 p = (gl_FragCoord.xy - inSrc.xy);
		vec2 uv = vec2(
			inMat[0][0] * p.x + inMat[1][0] * p.y + inMat[2][0],
			inMat[0][1] * p.x + inMat[1][1] * p.y + inMat[2][1]
		);
		c = texture (source, uv / inSrc.zw);
		break;
	case LINEAR: {
		uint base = inGradOffset;
		vec4 h0 = ssboGrad.data[base];
		vec4 h1 = ssboGrad.data[base + 1u];
		uint count = floatBitsToUint(h1.z);
		vec2 lp = vec2(
			inMat[0][0] * gl_FragCoord.x + inMat[1][0] * gl_FragCoord.y + inMat[2][0],
			inMat[0][1] * gl_FragCoord.x + inMat[1][1] * gl_FragCoord.y + inMat[2][1]
		);
		vec2 d = h0.zw - h0.xy;
		float len2 = dot(d, d);
		float t = (len2 > 1e-12) ? clamp(dot(lp - h0.xy, d) / len2, 0.0, 1.0) : 1.0;
		c = (count > 0u) ? ssboGrad.data[base + 2u] : vec4(0.0);
		for (uint i = 0u; i + 1u < count; ++i) {
			float a = ssboGrad.data[base + 2u + i * 2u + 1u].x;
			float b = ssboGrad.data[base + 2u + (i + 1u) * 2u + 1u].x;
			if (t <= b) {
				float span = b - a;
				float f = (span > 1e-7) ? ((t - a) / span) : 1.0;
				c = mix(ssboGrad.data[base + 2u + i * 2u], ssboGrad.data[base + 2u + (i + 1u) * 2u], f);
				break;
			}
			c = ssboGrad.data[base + 2u + (i + 1u) * 2u];
		}
		break;
	}
	case RADIAL:
		break;
	}

	if (inFontUV.z >= 0.0)
		c *= texture(fontMap, inFontUV);

	outFragColor = c;
}

void op_CLEAR () {
	outFragColor = vec4 (0);
}
