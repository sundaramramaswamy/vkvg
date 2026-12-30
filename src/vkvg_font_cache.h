// Copyright (c) 2018-2026 Jean-Philippe Bruyère <jp_bruyere@hotmail.com>
//
// This code is licensed under the MIT license (MIT) (http://opensource.org/licenses/MIT)
#ifndef VKVG_FONT_CACHE_H
#define VKVG_FONT_CACHE_H

// disable warning on iostream functions on windows
#define _CRT_SECURE_NO_WARNINGS

#include "vkvg_internal.h"
#include "vkh_buffer.h"
#include "rwlock.h"

#ifdef VKVG_USE_SLUG
#  if defined(__has_include)
#    if __has_include(<hb.h>)
#      include <hb.h>
#      include <hb-gpu.h>
#      include <hb-ot.h>
#    else
#      include <harfbuzz/hb.h>
#      include <harfbuzz/hb-gpu.h>
#      include <harfbuzz/hb-ot.h>
#    endif
#  else
#    include <hb.h>
#    include <hb-gpu.h>
#    include <hb-ot.h>
#  endif
#else
#  ifdef VKVG_USE_FREETYPE
#    include <ft2build.h>
#    include FT_FREETYPE_H
#    include FT_SIZES_H
#    include FT_MULTIPLE_MASTERS_H
#    if defined(VKVG_LCD_FONT_FILTER) && defined(FT_CONFIG_OPTION_SUBPIXEL_RENDERING)
#      include <freetype/ftlcdfil.h>
#    endif
#    define FT_CHECK_RESULT(f)                                                                                         \
    {                                                                                                                  \
        FT_Error res = (f);                                                                                            \
        if (res != 0) {                                                                                                \
            fprintf(stderr, "Fatal : FreeType error is %x in %s at line %d\n", res, __FILE__, __LINE__);               \
            assert(res == 0);                                                                                          \
        }                                                                                                              \
    }
#  else
#    include "stb_truetype.h"
#  endif

#  ifdef VKVG_USE_HARFBUZZ
#    if defined(__has_include) && __has_include(<hb.h>)
#      include <hb.h>
#    else
#      include <harfbuzz/hb.h>
#    endif
#  endif
#endif

#ifdef VKVG_USE_FONTCONFIG
#include <fontconfig/fontconfig.h>
#endif

#define FONT_PAGE_SIZE          1024
#define FONT_CACHE_INIT_LAYERS  2
#define FONT_FILE_NAME_MAX_SIZE 1024
#define FONT_NAME_MAX_SIZE      128

#define SLUG_GLYPH_PAGE_SHIFT   8
#define SLUG_GLYPH_PAGE_SIZE    (1u << SLUG_GLYPH_PAGE_SHIFT)
#define SLUG_GLYPH_PAGE_MASK    (SLUG_GLYPH_PAGE_SIZE - 1u)
#ifndef VKVG_SLUG_ATLAS_INIT_TEXELS
#define VKVG_SLUG_ATLAS_INIT_TEXELS (64u * 1024u)
#endif
#ifndef VKVG_SLUG_STAGING_INIT_BYTES
#define VKVG_SLUG_STAGING_INIT_BYTES (256u * 1024u)
#endif

typedef struct _cache_line_t       *CacheLine;
typedef struct _vkvg_font_buffer_t *FontBuffer;
typedef struct _vkvg_font_face_t   *FontFace;
typedef struct _vkvg_font_size_t   *FontSize;

typedef struct _font_var_t {
    uint32_t    tag;
#ifdef VKVG_USE_HARFBUZZ
    float       value;
#else
    signed long value;
#endif
} font_var_t;

#ifdef VKVG_USE_SLUG
/**
 * @brief Size-independent cached Slug glyph record in the device RGBA16I curve atlas.
 */
typedef struct _slug_glyph_t {
    uint32_t           texel_offset; /**< Starting texel offset in the RGBA16I atlas. */
    hb_glyph_extents_t extents;      /**< Glyph ink extents in upem (Y-up). */
    bool               valid;        /**< True when cached (either curve-uploaded or empty). */
    bool               is_empty;     /**< True when glyph has no outline ink (e.g. space). */
    bool               failed;       /**< True if encoding failed to prevent repeated work. */
} slug_glyph_t;

/**
 * @brief Retired GPU atlas buffer/view/descriptor set retained until device destruction.
 */
typedef struct _slug_retired_atlas_t {
    vkh_buffer_t    buffer;
    VkBufferView    view;
    VkDescriptorSet ds;
} slug_retired_atlas_t;
#else
// texture coordinates of one character in font cache array texture.
typedef struct _glyph_ref {
    CacheLine   line;       /* glyph bitmap ref, if null, glyph is not in cache */
    vec2i16     bmpDiff;    /* Difference in pixel between char bitmap top left corner and char glyph*/
    vec4        bounds;     /* normalized float bounds of character bitmap in font cache texture. */
#ifdef VKVG_USE_FREETYPE
    FT_Vector   advance;    /* horizontal or vertical advance */
#else
    vec2 advance;
#endif
} glyph_ref;

// Current location in font cache texture array for new character addition. Each font holds such structure to locate
// where to upload new chars.
typedef struct _cache_line_t {
    uint8_t  pageIdx;  /* Current page number in font cache */
    int      penY;     /* Current Y in cache for next char addition */
    int      height;   /* Height of current line pointed by this structure in pixel */
    FontSize fontSize; /* True after font destroy, may be reused for another font */
} cache_line_t;
#endif

DIAGNOSTIC_DISABLE_UNUSED

#ifndef VKVG_USE_SLUG
CTOR_ARRAY(CacheLine)
ARRAY_DEL_ELT(CacheLine)
CTOR_ARRAY(FontSize)
ARRAY_DEL_ELT(FontSize)

typedef struct _cache_page_t {
    array_CacheLine lines;
    float           penY;
    atomic_uint_fast64_t lastUse;
} cache_page_t;

CTOR_ARRAY(cache_page_t)
#endif
CTOR_ARRAY(uint64_t)

/* Font identification structure */
typedef struct _vkvg_font_face_t{
    VkvgDevice      dev;        // to access font cache when required
    FontBuffer      fontBuffer;
    array_uint64_t  queryHashes;
    int             faceIndex;
#if defined(VKVG_USE_SLUG)
    hb_face_t*      hb_face;
    hb_font_t*      hb_font;    /**< HarfBuzz font kept at default upem scale. */
    uint32_t        upem;
    uint32_t        glyphCount;
    char            familyName[FONT_NAME_MAX_SIZE];
    slug_glyph_t**  slugPages;
    uint32_t        slugPageCount;
#else
#  ifdef VKVG_USE_FREETYPE
    FT_Face         face;     /* FreeType face*/
    signed long*    coords;   /* Active coordinates for variable fonts */
    unsigned int    numAxis;  /* face axis count */
#  else
    stbtt_fontinfo  stbInfo; /* stb_truetype structure */
    int             ascent;  /* unscalled stb font metrics */
    int             descent;
    int             lineGap;
#  endif
#  ifdef VKVG_USE_HARFBUZZ
    hb_face_t*      hb_face;
#  endif
    array_FontSize  sizes;   /* loaded font size array */
#endif
} vkvg_font_face_t;

CTOR_ARRAY(FontFace)
ARRAY_DEL_ELT(FontFace)

typedef struct _vkvg_font_buffer_t {
    uint64_t    fontPathHash;
    size_t      bufferSize;
    unsigned char*  buffer;
#ifdef VKVG_USE_HARFBUZZ
    hb_blob_t*      hb_blob;
#endif
    bool            hasExternalKey;
    array_FontFace  faces;
} vkvg_font_buffer_t;

CTOR_ARRAY(FontBuffer)
ARRAY_DEL_ELT(FontBuffer)

DIAGNOSTIC_RESTORE_UNUSED

#ifndef VKVG_USE_SLUG
typedef struct _vkvg_font_size_t {
    FontFace        face;
    uint32_t        pxSize;     // self computed pix size from pt with surface dpy used for size matching.
#ifdef VKVG_USE_FREETYPE
    FT_Size         ftSize;   /* FT size rec */
    //font_var_t*     coords;   /* Variable fonts axes coordinates */
#else
    float           scale;    /* scale factor for the given size */
    int             ascent;   /* scalled stb font metrics */
    int             descent;
    int             lineGap;
#endif
#ifdef VKVG_USE_HARFBUZZ
    hb_font_t*      hb_font;    /* HarfBuzz font instance*/
#endif
    glyph_ref*      charLookup; /* Lookup table of characteres in cache, if not found, upload is queued*/
    array_CacheLine lines;      /* texture reference where to add new glyph bmp's in cache */
    int             penX;       /* Current X in cache for next char addition */
    float           height;     /* Height in pixel */
} vkvg_font_size_t;
#endif

// Font cache global structure, entry point for all font related operations.
typedef struct _font_cache_t {
#ifdef VKVG_USE_SLUG
    hb_gpu_draw_t*        slugEncoder;
    VkCommandBuffer       cmd;
    vkh_buffer_t          buff;              /**< Host-mapped staging buffer for curve blobs. */
    uint32_t              stagingSize;
    uint32_t              stagingUsed;
    vkh_buffer_t          slugBuffer;        /**< GPU RGBA16I curve atlas buffer. */
    VkBufferView          slugBufferView;    /**< VK_FORMAT_R16G16B16A16_SINT view over slugBuffer. */
    uint32_t              slugCapacityTexels;
    uint32_t              slugUsedTexels;
    VkBufferCopy*         pendingCopies;
    uint32_t              pendingCopiesCount;
    uint32_t              pendingCopiesCap;
    VkDescriptorPool      descriptorPool;
    VkDescriptorSet       dsFont;
    slug_retired_atlas_t* retiredAtlases;
    uint32_t              retiredAtlasCount;
    uint32_t              retiredAtlasCap;
    VkFence               uploadFence;
    rwlock_t              rwlock;
    array_FontBuffer      fontBuffers;
#else
#ifdef VKVG_USE_FREETYPE
    FT_Library library; /* FreeType library*/
#endif
#ifdef VKVG_USE_FONTCONFIG
    FcConfig*       config;       /* Font config, used to find font files by font names*/
    FcObjectSet*    fcReqElts;    /* Font config requested metadata elements */
#endif

    int             stagingX;     /* x pen in host buffer */
    uint8_t*        hostBuff;     /* host memory where bitmaps are first loaded */

    VkCommandBuffer cmd;          /* vulkan command buffer for font textures upload */
    vkh_buffer_t    buff;         /* stagin buffer */
    VkhImage        texture;      /* 2d array texture used by contexts to draw characteres */

    VkDescriptorPool descriptorPool;
    VkDescriptorSet  dsFont;      /* fonts glyphs texture atlas descriptor set */

    VkFormat        texFormat;    /* Format of the fonts texture array */
    uint32_t        maxPages;     /* Max array layer count for texture cache*/
    uint8_t         texPixelSize; /* Size in byte of a single pixel in a font texture */
    VkFence         uploadFence;  /* Signaled when upload is finished */
    rwlock_t        rwlock;       /* font cache global rw lock, used only if device is in thread aware mode
                                     (see: vkvg_device_set_thread_aware) */

    array_FontBuffer     fontBuffers;
    array_cache_page_t   texPages;
    atomic_uint_fast64_t tick;    /* page age tick */
#endif
} font_cache_t;

vkvg_inline const char* get_face_family_name (FontFace face) {
#if defined(VKVG_USE_SLUG)
    return face ? face->familyName : "";
#elif defined(VKVG_USE_FREETYPE)
    return face->face->family_name;
#else
    int length = 0;
    const char *name_ptr = stbtt_GetFontNameString(&face->stbInfo, &length, 1, 0, 0, 1);
    return name_ptr;
#endif
}
void _fonts_cache_create(VkvgDevice dev, const char *fontDirs, uint32_t maxCachePages);
void _font_cache_destroy(VkvgDevice dev);
bool _font_cache_load_font_file_in_memory(vkvg_font_face_t* fontId);
void _font_cache_show_text(VkvgContext ctx, const char* text);
void _font_cache_text_extents(VkvgContext ctx, const char* text, int length, vkvg_text_extents_t* extents);
void _font_cache_font_extents(VkvgContext ctx, vkvg_font_extents_t* extents);
void _font_cache_update_context_descset(VkvgContext ctx);

#ifdef VKVG_USE_SLUG
/**
 * @brief Create or reuse a FontFace from an in-memory font buffer (copied internally).
 */
bool try_create_font_face_from_memory(VkvgDevice dev, const void* data, size_t size, int faceIndex,
                                      FontFace *const face);
/**
 * @brief Create or reuse a FontFace from caller-retained font bytes without copying when keyed.
 */
bool try_create_font_face_from_memory_with_key(VkvgDevice dev, const void* data, size_t size, int faceIndex,
                                               uint64_t cacheKey, vkvg_destroy_func_t destroyFn, void* userData,
                                               FontFace *const face);
/**
 * @brief Render positioned glyph IDs into @p ctx using an explicit face and user-space font size.
 */
void _slug_emit_glyph_run(VkvgContext ctx, FontFace face, float fontSize, const vkvg_glyph_pos_t* glyphs, uint32_t count);
/**
 * @brief Render positioned glyph IDs into @p ctx using the active font and color via Slug.
 */
void _slug_show_glyphs(VkvgContext ctx, const vkvg_glyph_pos_t* glyphs, uint32_t count);
/**
 * @brief Ensure all @p gids in @p face are encoded and uploaded to the GPU Slug curve atlas.
 */
bool _slug_ensure_glyphs_cached(VkvgDevice dev, FontFace face, const uint32_t* gids, uint32_t count);
/**
 * @brief Lookup a cached Slug glyph record (must be valid after _slug_ensure_glyphs_cached).
 */
const slug_glyph_t* _slug_lookup_glyph(FontFace face, uint32_t gid);
#else
static inline void _font_cache_touch_page(font_cache_t *cache, cache_page_t *page) {
    uint64_t now = atomic_fetch_add_explicit(&cache->tick, 1, memory_order_relaxed) + 1;
    atomic_store_explicit(&page->lastUse, now, memory_order_relaxed);
}

glyph_ref get_cached_glyph (VkvgDevice dev, FontSize font, uint32_t gIndex);
glyph_ref _put_glyph_in_cache(VkvgDevice dev, FontSize font, uint32_t gindex);
void _flush_chars_to_tex(FontSize f);
bool try_get_or_create_font_size (VkvgContext ctx, VkvgFont font);
void _font_size_destroy (FontSize font);
#endif

bool try_create_font_face_from_path (VkvgDevice dev, const char *fontFile, int faceIndex, FontFace *const face);
bool try_get_or_create_font_face_from_query (VkvgDevice dev, const char* queryString, FontFace *const face,
                                            font_var_t** pCoords);
#endif
