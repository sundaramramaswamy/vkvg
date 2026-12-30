// Copyright (c) 2018-2026 Jean-Philippe Bruyère <jp_bruyere@hotmail.com>
//
// This code is licensed under the MIT license (MIT) (http://opensource.org/licenses/MIT)

#define GetInstProcAddress(inst, func) (PFN_##func) vkGetInstanceProcAddr(inst, #func);

#define GetVkProcAddress(dev, inst, func)                                                                              \
    (vkGetDeviceProcAddr(dev, #func) == NULL) ? (PFN_##func)vkGetInstanceProcAddr(inst, #func)                         \
                                              : (PFN_##func)vkGetDeviceProcAddr(dev, #func)

#include "vkvg_device_internal.h"
#include "vkvg_context_internal.h"
#include "vkvg_surface_internal.h"

#include <inttypes.h>
#ifndef _WIN32
#include <unistd.h>
#endif

uint32_t vkvg_log_level = VKVG_LOG_DEBUG;
#ifdef VKVG_WIRED_DEBUG
vkvg_wired_debug_mode vkvg_wired_debug = vkvg_wired_debug_mode_normal;
#endif

PFN_vkCmdBindPipeline       CmdBindPipeline;
PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets;
PFN_vkCmdBindIndexBuffer    CmdBindIndexBuffer;
PFN_vkCmdBindVertexBuffers  CmdBindVertexBuffers;

PFN_vkCmdDrawIndexed        CmdDrawIndexed;
PFN_vkCmdDraw               CmdDraw;

PFN_vkCmdSetStencilCompareMask CmdSetStencilCompareMask;
PFN_vkCmdSetStencilReference   CmdSetStencilReference;
PFN_vkCmdSetStencilWriteMask   CmdSetStencilWriteMask;
PFN_vkCmdBeginRenderPass       CmdBeginRenderPass;
PFN_vkCmdEndRenderPass         CmdEndRenderPass;
PFN_vkCmdSetViewport           CmdSetViewport;
PFN_vkCmdSetScissor            CmdSetScissor;

PFN_vkCmdPushConstants   CmdPushConstants;

PFN_vkWaitForFences      WaitForFences;
PFN_vkResetFences        ResetFences;
PFN_vkResetCommandBuffer ResetCommandBuffer;

bool _device_try_get_phyinfo(VkhPhyInfo* phys, uint32_t phyCount, VkPhysicalDeviceType gpuType, VkhPhyInfo* phy) {
    for (uint32_t i = 0; i < phyCount; i++) {
        if (vkh_phyinfo_get_properties(phys[i]).deviceType == gpuType) {
#ifdef VKVG_USE_SLUG
            VkFormatProperties fmtProps = {0};
            vkGetPhysicalDeviceFormatProperties(vkh_phyinfo_get_phy(phys[i]), VK_FORMAT_R16G16B16A16_SINT, &fmtProps);
            if (!(fmtProps.bufferFeatures & VK_FORMAT_FEATURE_UNIFORM_TEXEL_BUFFER_BIT))
                continue;
#endif
            *phy = phys[i];
            return true;
        }
    }
    return false;
}
static bool _device_get_cache_dir(char* dir, size_t cap) {
#if defined(_WIN32)
    DWORD n = GetEnvironmentVariableA("LOCALAPPDATA", dir, (DWORD)cap);
    if (n > 0 && n < cap) {
        int w = snprintf(dir + n, cap - n, "\\vkvg");
        if (w > 0 && (size_t)w < (cap - n))
            return true;
    }
    n = GetTempPathA((DWORD)cap, dir);
    if (n > 0 && n < cap) {
        while (n > 0 && (dir[n - 1] == '\\' || dir[n - 1] == '/'))
            dir[--n] = '\0';
        int w = snprintf(dir + n, cap - n, "\\vkvg");
        if (w > 0 && (size_t)w < (cap - n))
            return true;
    }
    return false;
#elif defined(__APPLE__)
    const char* home = getenv("HOME");
    if (home && home[0] != '\0') {
        int w = snprintf(dir, cap, "%s/Library/Caches/vkvg", home);
        if (w > 0 && (size_t)w < cap)
            return true;
    }
    const char* tmp = getenv("TMPDIR");
    if (tmp && tmp[0] != '\0') {
        size_t len = strlen(tmp);
        while (len > 1 && tmp[len - 1] == '/')
            len--;
        int w = snprintf(dir, cap, "%.*s/vkvg", (int)len, tmp);
        if (w > 0 && (size_t)w < cap)
            return true;
    }
    return snprintf(dir, cap, "/tmp/vkvg") > 0;
#else
    const char* xdg = getenv("XDG_CACHE_HOME");
    if (xdg && xdg[0] != '\0') {
        int w = snprintf(dir, cap, "%s/vkvg", xdg);
        if (w > 0 && (size_t)w < cap)
            return true;
    }
    const char* home = getenv("HOME");
    if (home && home[0] != '\0') {
        int w = snprintf(dir, cap, "%s/.cache/vkvg", home);
        if (w > 0 && (size_t)w < cap)
            return true;
    }
    return snprintf(dir, cap, "/tmp/vkvg") > 0;
#endif
}

static bool _device_build_pipeline_cache_path(char* out, size_t cap, const VkPhysicalDeviceProperties* phyProps,
                                              uint64_t shaderHash) {
    char cacheDir[256];
    if (!_device_get_cache_dir(cacheDir, sizeof(cacheDir)))
        return false;

    char uuidHex[VK_UUID_SIZE * 2 + 1];
    for (uint32_t i = 0; i < VK_UUID_SIZE; ++i)
        snprintf(uuidHex + (i * 2), 3, "%02x", phyProps->pipelineCacheUUID[i]);

    const char sep =
#if defined(_WIN32)
        '\\';
#else
        '/';
#endif
    int w = snprintf(out, cap, "%s%cvkvg_pc_%04x_%04x_%s_%016" PRIx64 ".bin", cacheDir, sep, phyProps->vendorID,
                     phyProps->deviceID, uuidHex, shaderHash);
    return w > 0 && (size_t)w < cap;
}

void _device_create_pipeline_cache(VkvgDevice dev, const VkPhysicalDeviceProperties* phyProps) {
    dev->pipelineCache          = VK_NULL_HANDLE;
    dev->pipelineCachePath[0]   = '\0';
    dev->pipelineCacheSavedSize = 0;

    void*  initialData     = NULL;
    size_t initialDataSize = 0;

    if (phyProps && _device_build_pipeline_cache_path(dev->pipelineCachePath, sizeof(dev->pipelineCachePath), phyProps,
                                                      _surface_shaders_hash())) {
        FILE* f = fopen(dev->pipelineCachePath, "rb");
        if (f) {
            if (fseek(f, 0, SEEK_END) == 0) {
                long fsize = ftell(f);
                if (fsize >= (long)sizeof(VkPipelineCacheHeaderVersionOne) && fsize <= (64L * 1024L * 1024L) &&
                    fseek(f, 0, SEEK_SET) == 0) {
                    void* buf = malloc((size_t)fsize);
                    if (buf) {
                        if (fread(buf, 1, (size_t)fsize, f) == (size_t)fsize) {
                            VkPipelineCacheHeaderVersionOne hdr;
                            memcpy(&hdr, buf, sizeof(hdr));
                            if (hdr.headerSize >= sizeof(hdr) &&
                                hdr.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
                                hdr.vendorID == phyProps->vendorID && hdr.deviceID == phyProps->deviceID &&
                                memcmp(hdr.pipelineCacheUUID, phyProps->pipelineCacheUUID, VK_UUID_SIZE) == 0) {
                                initialData     = buf;
                                initialDataSize = (size_t)fsize;
                                buf             = NULL;
                            }
                        }
                        free(buf);
                    }
                }
            }
            fclose(f);
        }
    }

    VkPipelineCacheCreateInfo pipelineCacheCreateInfo = {.sType           = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO,
                                                       .initialDataSize = initialDataSize,
                                                       .pInitialData    = initialData};
    VkResult res = vkCreatePipelineCache(dev->vkDev, &pipelineCacheCreateInfo, NULL, &dev->pipelineCache);
    if (res != VK_SUCCESS && initialData != NULL) {
        initialDataSize                         = 0;
        pipelineCacheCreateInfo.initialDataSize = 0;
        pipelineCacheCreateInfo.pInitialData    = NULL;
        res = vkCreatePipelineCache(dev->vkDev, &pipelineCacheCreateInfo, NULL, &dev->pipelineCache);
    }
    free(initialData);

    if (res == VK_SUCCESS)
        dev->pipelineCacheSavedSize = initialDataSize;
    else
        dev->pipelineCache = VK_NULL_HANDLE;
}

void _device_save_pipeline_cache(VkvgDevice dev) {
    if (!dev || dev->pipelineCache == VK_NULL_HANDLE || dev->pipelineCachePath[0] == '\0')
        return;

    LOCK_DEVICE

    size_t dataSize = 0;
    if (vkGetPipelineCacheData(dev->vkDev, dev->pipelineCache, &dataSize, NULL) != VK_SUCCESS ||
        dataSize <= sizeof(VkPipelineCacheHeaderVersionOne) || dataSize == dev->pipelineCacheSavedSize) {
        UNLOCK_DEVICE
        return;
    }

    void* data = malloc(dataSize);
    if (!data) {
        UNLOCK_DEVICE
        return;
    }

    if (vkGetPipelineCacheData(dev->vkDev, dev->pipelineCache, &dataSize, data) != VK_SUCCESS ||
        dataSize <= sizeof(VkPipelineCacheHeaderVersionOne)) {
        free(data);
        UNLOCK_DEVICE
        return;
    }

    char dirBuf[512];
    memcpy(dirBuf, dev->pipelineCachePath, sizeof(dirBuf));
    char* lastSlash = strrchr(dirBuf, '/');
    char* lastBack  = strrchr(dirBuf, '\\');
    char* sep       = (lastBack && (!lastSlash || lastBack > lastSlash)) ? lastBack : lastSlash;
    if (!sep || !create_dir_tree((sep[0] = '\0', dirBuf))) {
        free(data);
        UNLOCK_DEVICE
        return;
    }

    char tmpPath[560];
#if defined(_WIN32)
    unsigned long pid = (unsigned long)GetCurrentProcessId();
#else
    unsigned long pid = (unsigned long)getpid();
#endif
    int w = snprintf(tmpPath, sizeof(tmpPath), "%s.%lu.tmp", dev->pipelineCachePath, pid);
    if (w <= 0 || (size_t)w >= sizeof(tmpPath)) {
        free(data);
        UNLOCK_DEVICE
        return;
    }

    FILE* f = fopen(tmpPath, "wb");
    if (!f) {
        free(data);
        UNLOCK_DEVICE
        return;
    }

    size_t written = fwrite(data, 1, dataSize, f);
    bool   ok      = (fclose(f) == 0 && written == dataSize);
    free(data);

    if (ok) {
#if defined(_WIN32)
        if (MoveFileExA(tmpPath, dev->pipelineCachePath, MOVEFILE_REPLACE_EXISTING))
            dev->pipelineCacheSavedSize = dataSize;
        else
            DeleteFileA(tmpPath);
#else
        if (rename(tmpPath, dev->pipelineCachePath) == 0)
            dev->pipelineCacheSavedSize = dataSize;
        else
            unlink(tmpPath);
#endif
    } else {
#if defined(_WIN32)
        DeleteFileA(tmpPath);
#else
        unlink(tmpPath);
#endif
    }

    UNLOCK_DEVICE
}

void _device_createDescriptorSetLayout(VkvgDevice dev) {
    VkDescriptorBindingFlags bindingFlags[] = {
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT,  // Allows empty/unbound slots in this binding
        VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT
    };
    VkDescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
        .bindingCount = 2,
        .pBindingFlags = bindingFlags
    };
    VkDescriptorSetLayoutBinding    dsLayoutBinding[]    = {
        {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL},
        {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}
    };
    VkDescriptorSetLayoutCreateInfo dsLayoutCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .pNext = &bindingFlagsInfo,
        .bindingCount = 2,
        .pBindings = dsLayoutBinding
    };
    VK_CHECK_RESULT(vkCreateDescriptorSetLayout(dev->vkDev, &dsLayoutCreateInfo, NULL, &dev->dslSrc));

    bindingFlagsInfo.bindingCount = 1;
    dsLayoutCreateInfo.bindingCount = 1;
#ifdef VKVG_USE_SLUG
    dsLayoutBinding[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
#else
    dsLayoutBinding[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
#endif
    VK_CHECK_RESULT(vkCreateDescriptorSetLayout(dev->vkDev, &dsLayoutCreateInfo, NULL, &dev->dslFont));

    dsLayoutBinding[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    VK_CHECK_RESULT(vkCreateDescriptorSetLayout(dev->vkDev, &dsLayoutCreateInfo, NULL, &dev->dslGrad));

    VkPushConstantRange pushConstantRange[] = {
        {VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push_constants)},
        //{VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(push_constants)}
    };
    VkDescriptorSetLayout dsls[] = {dev->dslFont, dev->dslSrc, dev->dslGrad};
    VkPipelineLayoutCreateInfo pipelineLayoutCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = (VkPushConstantRange*)&pushConstantRange,
        .setLayoutCount = 3,
        .pSetLayouts    = dsls};
    VK_CHECK_RESULT(vkCreatePipelineLayout(dev->vkDev, &pipelineLayoutCreateInfo, NULL, &dev->pipelineLayout));
}
void _device_allocalte_dummy_descriptors (VkvgDevice dev) {
    const VkDescriptorPoolSize descriptorPoolSize[] = {
                {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1},
                {VK_DESCRIPTOR_TYPE_SAMPLER, 1},
                {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1}
    };
    VkDescriptorPoolCreateInfo descriptorPoolCreateInfo = {.sType   = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                                           .maxSets = 2,
                                                           .flags   = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
                                                           .poolSizeCount = 3,
                                                           .pPoolSizes    = descriptorPoolSize};
    VK_CHECK_RESULT(vkCreateDescriptorPool(dev->vkDev, &descriptorPoolCreateInfo, NULL, &dev->descriptorPool));

    VkDescriptorSetAllocateInfo descriptorSetAllocateInfo = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                             .descriptorPool     = dev->descriptorPool,
                                                             .descriptorSetCount = 1,
                                                             .pSetLayouts        = &dev->dslSrc};
    VK_CHECK_RESULT(vkAllocateDescriptorSets(dev->vkDev, &descriptorSetAllocateInfo, &dev->dummySrcSet));
    descriptorSetAllocateInfo.pSetLayouts = &dev->dslGrad;
    VK_CHECK_RESULT(vkAllocateDescriptorSets(dev->vkDev, &descriptorSetAllocateInfo, &dev->dummyGradSet));
}
void _device_wait_idle(VkvgDevice dev) { vkDeviceWaitIdle(dev->vkDev); }
void _device_wait_and_reset_device_fence(VkvgDevice dev) {
    vkWaitForFences(dev->vkDev, 1, &dev->fence, VK_TRUE, UINT64_MAX);
    ResetFences(dev->vkDev, 1, &dev->fence);
}

bool _device_try_get_cached_context(VkvgDevice dev, VkvgContext* pCtx) {
    LOCK_DEVICE

    if (dev->cachedContextCount) {
        thrd_t       curThread = thrd_current();
        _cached_ctx* prev      = NULL;
        _cached_ctx* cur       = dev->cachedContextLast;
        while (cur) {
            if (thrd_equal(cur->thread, curThread)) {
                if (prev)
                    prev->pNext = cur->pNext;
                else
                    dev->cachedContextLast = cur->pNext;

                dev->cachedContextCount--;

                LOG(VKVG_LOG_THREAD, "get cached context: %p, thd:%lu cached ctx: %d\n", cur->ctx, cur->thread,
                    dev->cachedContextCount);

                *pCtx = cur->ctx;
                free(cur);
                UNLOCK_DEVICE
                return true;
            }
            prev = cur;
            cur  = cur->pNext;
        }
    }
    *pCtx = NULL;
    UNLOCK_DEVICE
    return false;
}
void _device_store_context(VkvgContext ctx) {
    VkvgDevice dev = ctx->dev;

    LOCK_DEVICE

    _cached_ctx* cur = (_cached_ctx*)calloc(1, sizeof(_cached_ctx));
    cur->ctx         = ctx;
    cur->thread      = thrd_current();
    cur->pNext       = dev->cachedContextLast;

    dev->cachedContextLast = cur;
    dev->cachedContextCount++;

    LOG(VKVG_LOG_THREAD, "store context: %p, thd:%lu cached ctx: %d\n", cur->ctx, cur->thread, dev->cachedContextCount);

    ctx->references++;

    UNLOCK_DEVICE
}
void _device_submit_cmd(VkvgDevice dev, VkCommandBuffer* cmd, VkFence fence) {
    LOCK_DEVICE
    vkh_cmd_submit(dev->gQueue, cmd, fence);
    UNLOCK_DEVICE
}

bool _device_init_function_pointers(VkvgDevice dev) {
#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
    if (vkGetInstanceProcAddr(dev->instance, "vkSetDebugUtilsObjectNameEXT") == VK_NULL_HANDLE) {
        LOGE("vkvg create device failed: 'VK_EXT_debug_utils' has to be loaded for Debug build\n");
        return false;
    }
    vkh_device_init_debug_utils(dev->vkhDev);
#endif
    CmdBindPipeline          = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdBindPipeline);
    CmdBindDescriptorSets    = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdBindDescriptorSets);
    CmdBindIndexBuffer       = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdBindIndexBuffer);
    CmdBindVertexBuffers     = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdBindVertexBuffers);
    CmdDrawIndexed           = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdDrawIndexed);
    CmdDraw                  = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdDraw);
    CmdSetStencilReference   = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdSetStencilReference);
    CmdBeginRenderPass       = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdBeginRenderPass);
    CmdEndRenderPass         = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdEndRenderPass);
    CmdSetViewport           = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdSetViewport);
    CmdSetScissor            = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdSetScissor);
    CmdPushConstants         = GetVkProcAddress(dev->vkDev, dev->instance, vkCmdPushConstants);
    WaitForFences            = GetVkProcAddress(dev->vkDev, dev->instance, vkWaitForFences);
    ResetFences              = GetVkProcAddress(dev->vkDev, dev->instance, vkResetFences);
    ResetCommandBuffer       = GetVkProcAddress(dev->vkDev, dev->instance, vkResetCommandBuffer);
    return true;
}

void _device_check_best_image_tiling(VkvgDevice dev, VkFormat format) {
    VkFlags            stencilFormats[] = {VK_FORMAT_S8_UINT, VK_FORMAT_D16_UNORM_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT,
                                           VK_FORMAT_D32_SFLOAT_S8_UINT};
    VkFormatProperties phyStencilProps = {0}, phyImgProps = {0};

    // check png blit format
    VkFlags pngBlitFormats[] = {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SRGB};
    dev->pngStagFormat       = VK_FORMAT_UNDEFINED;
    for (int i = 0; i < 2; i++) {
        vkGetPhysicalDeviceFormatProperties(dev->phy, pngBlitFormats[i], &phyImgProps);
        if ((phyImgProps.linearTilingFeatures & VKVG_PNG_WRITE_IMG_REQUIREMENTS) == VKVG_PNG_WRITE_IMG_REQUIREMENTS) {
            dev->pngStagFormat = pngBlitFormats[i];
            dev->pngStagTiling = VK_IMAGE_TILING_LINEAR;
            break;
        } else if ((phyImgProps.optimalTilingFeatures & VKVG_PNG_WRITE_IMG_REQUIREMENTS) ==
                   VKVG_PNG_WRITE_IMG_REQUIREMENTS) {
            dev->pngStagFormat = pngBlitFormats[i];
            dev->pngStagTiling = VK_IMAGE_TILING_OPTIMAL;
            break;
        }
    }

    if (dev->pngStagFormat == VK_FORMAT_UNDEFINED)
        LOGW("vkvg create device warning: no suitable image format for png write\n");

    dev->stencilFormat     = VK_FORMAT_UNDEFINED;
    dev->stencilAspectFlag = VK_IMAGE_ASPECT_STENCIL_BIT;
    dev->supportedTiling   = 0xff;

    vkGetPhysicalDeviceFormatProperties(dev->phy, format, &phyImgProps);

    if ((phyImgProps.optimalTilingFeatures & VKVG_SURFACE_IMGS_REQUIREMENTS) == VKVG_SURFACE_IMGS_REQUIREMENTS) {
        for (int i = 0; i < 4; i++) {
            vkGetPhysicalDeviceFormatProperties(dev->phy, stencilFormats[i], &phyStencilProps);
            if (phyStencilProps.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
                dev->stencilFormat = stencilFormats[i];
                if (i > 0)
                    dev->stencilAspectFlag |= VK_IMAGE_ASPECT_DEPTH_BIT;
                dev->supportedTiling = VK_IMAGE_TILING_OPTIMAL;
                return;
            }
        }
    }
    if ((phyImgProps.linearTilingFeatures & VKVG_SURFACE_IMGS_REQUIREMENTS) == VKVG_SURFACE_IMGS_REQUIREMENTS) {
        for (int i = 0; i < 4; i++) {
            vkGetPhysicalDeviceFormatProperties(dev->phy, stencilFormats[i], &phyStencilProps);
            if (phyStencilProps.linearTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) {
                dev->stencilFormat = stencilFormats[i];
                if (i > 0)
                    dev->stencilAspectFlag |= VK_IMAGE_ASPECT_DEPTH_BIT;
                dev->supportedTiling = VK_IMAGE_TILING_LINEAR;
                return;
            }
        }
    }
    dev->status = VKVG_STATUS_INVALID_FORMAT;
    LOGE("vkvg create device failed: image format not supported: %d\n", format);
}

void _dump_image_format_properties(VkvgDevice dev, VkFormat format) {
    /*VkImageFormatProperties imgProps;
    VK_CHECK_RESULT(vkGetPhysicalDeviceImageFormatProperties(dev->phy,
                                                             format, VK_IMAGE_TYPE_2D, VKVG_TILING,
                                                             VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                                             0, &imgProps));
    printf ("tiling			  = %d\n", VKVG_TILING);
    printf ("max extend		  = (%d, %d, %d)\n", imgProps.maxExtent.width, imgProps.maxExtent.height,
    imgProps.maxExtent.depth); printf ("max mip levels	  = %d\n", imgProps.maxMipLevels); printf ("max array layers =
    %d\n", imgProps.maxArrayLayers); printf ("sample counts	  = "); if (imgProps.sampleCounts & VK_SAMPLE_COUNT_1_BIT)
        printf ("1,");
    if (imgProps.sampleCounts & VK_SAMPLE_COUNT_2_BIT)
        printf ("2,");
    if (imgProps.sampleCounts & VK_SAMPLE_COUNT_4_BIT)
        printf ("4,");
    if (imgProps.sampleCounts & VK_SAMPLE_COUNT_8_BIT)
        printf ("8,");
    if (imgProps.sampleCounts & VK_SAMPLE_COUNT_16_BIT)
        printf ("16,");
    if (imgProps.sampleCounts & VK_SAMPLE_COUNT_32_BIT)
        printf ("32,");
    printf ("\n");
    printf ("max resource size= %lu\n", imgProps.maxResourceSize);
*/
}
