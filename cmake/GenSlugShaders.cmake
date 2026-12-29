if(NOT DEFINED HB_GPU_SHADER_DIR OR NOT DEFINED VKVG_SLUG_VERT_IN OR NOT DEFINED VKVG_SLUG_FRAG_IN
   OR NOT DEFINED VKVG_SLUG_VERT_OUT OR NOT DEFINED VKVG_SLUG_FRAG_OUT)
    message(FATAL_ERROR "GenSlugShaders.cmake: missing required arguments")
endif()

if(NOT DEFINED ATLAS_SET)
    set(ATLAS_SET 0)
endif()
if(NOT DEFINED ATLAS_BINDING)
    set(ATLAS_BINDING 0)
endif()

set(_preamble "#version 450\n#extension GL_ARB_separate_shader_objects : enable\n#extension GL_ARB_shading_language_420pack : enable\n\n")

file(READ "${HB_GPU_SHADER_DIR}/hb-gpu-vertex.glsl" _hb_vert)
file(READ "${VKVG_SLUG_VERT_IN}" _vkvg_vert)
string(REGEX REPLACE "^#version[^\n]*\r?\n" "" _vkvg_vert "${_vkvg_vert}")

get_filename_component(_vert_dir "${VKVG_SLUG_VERT_OUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_vert_dir}")
file(WRITE "${VKVG_SLUG_VERT_OUT}" "${_preamble}${_hb_vert}\n${_vkvg_vert}")

file(READ "${HB_GPU_SHADER_DIR}/hb-gpu-fragment.glsl" _hb_frag)
set(_atlas_decl "uniform isamplerBuffer hb_gpu_atlas;")
string(FIND "${_hb_frag}" "${_atlas_decl}" _atlas_pos)
if(_atlas_pos EQUAL -1)
    message(FATAL_ERROR "GenSlugShaders.cmake: expected '${_atlas_decl}' in ${HB_GPU_SHADER_DIR}/hb-gpu-fragment.glsl")
endif()
string(REPLACE "${_atlas_decl}"
    "layout(set = ${ATLAS_SET}, binding = ${ATLAS_BINDING}) uniform isamplerBuffer hb_gpu_atlas;"
    _hb_frag "${_hb_frag}")

file(READ "${HB_GPU_SHADER_DIR}/hb-gpu-draw-fragment.glsl" _hb_draw_frag)
file(READ "${VKVG_SLUG_FRAG_IN}" _vkvg_frag)
string(REGEX REPLACE "^#version[^\n]*\r?\n" "" _vkvg_frag "${_vkvg_frag}")

get_filename_component(_frag_dir "${VKVG_SLUG_FRAG_OUT}" DIRECTORY)
file(MAKE_DIRECTORY "${_frag_dir}")
file(WRITE "${VKVG_SLUG_FRAG_OUT}" "${_preamble}${_hb_frag}\n${_hb_draw_frag}\n${_vkvg_frag}")
