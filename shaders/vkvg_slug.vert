#version 450
// Combined with HarfBuzz hb-gpu-vertex.glsl during CMake shader generation.

layout (location = 0) in vec2 inPos;
layout (location = 1) in vec2 inTexcoord;
layout (location = 2) in vec2 inNormal;
layout (location = 3) in vec4 inJac;
layout (location = 4) in vec4 inColor;
layout (location = 5) in uint inGlyphLoc;

layout (location = 0) out vec2       outTexcoord;
layout (location = 1) out vec4       outColor;
layout (location = 2) out flat float outOpacity;
layout (location = 3) out flat uint  outGlyphLoc;

layout(push_constant) uniform PushConsts {
    vec4   source;
    vec2   size;
    int    fullScreenQuad_srcType;
    float  opacity;
    mat3x2 mat;
    mat3x2 matInv;
    mat3x2 patMat;
    uint   gradOffset;
    uint   _pad;
} pc;

void main()
{
    vec2 pos = vec2(
        pc.mat[0][0] * inPos.x + pc.mat[1][0] * inPos.y + pc.mat[2][0],
        pc.mat[0][1] * inPos.x + pc.mat[1][1] * inPos.y + pc.mat[2][1]
    );
    vec2 tex = inTexcoord;

    mat2 A = mat2(pc.mat[0], pc.mat[1]);
    float det = A[0][0] * A[1][1] - A[1][0] * A[0][1];
    vec2 normal = vec2(0.0);
    vec4 jac = vec4(0.0);

    if (abs(det) > 1e-8) {
        mat2 A_inv = mat2(
            vec2( A[1][1], -A[0][1]),
            vec2(-A[1][0],  A[0][0])
        ) / det;

        // Project object-space edge normals to screen space so non-uniform scale
        // and skew still dilate by >= 0.5 screen pixel on every quad edge.
        vec2 e1 = transpose(A_inv) * vec2(inNormal.x, 0.0);
        vec2 e2 = transpose(A_inv) * vec2(0.0, inNormal.y);
        float l1 = length(e1);
        float l2 = length(e2);
        vec2 u1 = l1 > 0.0 ? e1 / l1 : vec2(0.0);
        vec2 u2 = l2 > 0.0 ? e2 / l2 : vec2(0.0);
        float miter = max(1.0 + dot(u1, u2), 0.1);
        normal = (u1 + u2) / miter;

        mat2 J = mat2(vec2(inJac.x, inJac.z), vec2(inJac.y, inJac.w));
        mat2 J_screen = J * A_inv;
        jac = vec4(J_screen[0][0], J_screen[1][0], J_screen[0][1], J_screen[1][1]);
    }

    mat4 m = mat4(
        vec4(2.0 / pc.size.x, 0.0, 0.0, 0.0),
        vec4(0.0, 2.0 / pc.size.y, 0.0, 0.0),
        vec4(0.0, 0.0, 1.0, 0.0),
        vec4(-1.0, -1.0, 0.0, 1.0)
    );

    if (dot(normal, normal) > 0.0) {
        hb_gpu_dilate(pos, tex, normal, jac, m, pc.size);
    }

    gl_Position = m * vec4(pos, 0.0, 1.0);
    outTexcoord = tex;
    outColor    = inColor;
    outOpacity  = pc.opacity;
    outGlyphLoc = inGlyphLoc;
}
