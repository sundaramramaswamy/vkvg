#version 450
// Combined with HarfBuzz hb-gpu-fragment.glsl + hb-gpu-draw-fragment.glsl during CMake generation.

layout (location = 0) in vec2       inTexcoord;
layout (location = 1) in vec4       inColor;
layout (location = 2) in flat float inOpacity;
layout (location = 3) in flat uint  inGlyphLoc;

layout (location = 0) out vec4 outFragColor;

void main()
{
    float cov = hb_gpu_draw(inTexcoord, inGlyphLoc);
#ifdef VKVG_PREMULT_ALPHA
    outFragColor = inColor * (cov * inOpacity);
#else
    vec4 c = inColor;
    c.a *= cov * inOpacity;
    outFragColor = c;
#endif
}
