// Copyright (c) 2018-2026 Jean-Philippe Bruyère <jp_bruyere@hotmail.com>
//
// This code is licensed under the MIT license (MIT) (http://opensource.org/licenses/MIT)

#include "vkvg_device_internal.h"
#include "vkvg_surface_internal.h"
#include "vkvg_context_internal.h"
#include "vkvg_pattern.h"

#include "vkh_queue.h"
#include "vkh_image.h"

#include <shaders.h>

void _explicit_ms_resolve(VkvgSurface surf) {
    LOCK_SURFACE(surf)

    VkCommandBuffer cmd = surf->cmd;

    vkh_cmd_begin(cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
    vkh_image_set_layout(cmd, surf->imgMS, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                         VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT);
    vkh_image_set_layout(cmd, surf->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL,
                         VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT);

    VkImageResolve re = {.extent         = {surf->width, surf->height, 1},
                         .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                         .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}};

    vkCmdResolveImage(cmd, vkh_image_get_vkimage(surf->imgMS), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      vkh_image_get_vkimage(surf->img), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &re);
    vkh_image_set_layout(cmd, surf->imgMS, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    vkh_cmd_end(cmd);

    _surface_submit_cmd(surf);

    UNLOCK_SURFACE(surf)
}
void _transition_surf_images(VkvgSurface surf) {
    LOCK_SURFACE(surf)
    VkvgDevice dev = surf->dev;

    //_surface_wait_cmd (surf);

    vkh_cmd_begin(surf->cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);
    VkhImage imgMs = surf->imgMS;
    if (imgMs != NULL)
        vkh_image_set_layout(surf->cmd, imgMs, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);

    if (!surf->img->imported)
        vkh_image_set_layout(surf->cmd, surf->img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                             VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    vkh_image_set_layout(surf->cmd, surf->stencil, dev->stencilAspectFlag, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                         VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    vkh_cmd_end(surf->cmd);

    _surface_submit_cmd(surf);

    UNLOCK_SURFACE(surf)
}
void _clear_surface(VkvgSurface surf, VkImageAspectFlags aspect) {
    LOCK_SURFACE(surf)

    VkCommandBuffer cmd = surf->cmd;

    vkh_cmd_begin(cmd, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT);

    if (aspect & VK_IMAGE_ASPECT_COLOR_BIT) {
        VkClearColorValue       cclr  = {{0, 0, 0, 0}};
        VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

        VkhImage img = surf->imgMS;
        if (surf->surfClass->samples == VK_SAMPLE_COUNT_1_BIT)
            img = surf->img;

        vkh_image_set_layout(cmd, img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                             VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT);

        vkCmdClearColorImage(cmd, vkh_image_get_vkimage(img), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cclr, 1, &range);

        vkh_image_set_layout(cmd, img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    }
    if (aspect & VK_IMAGE_ASPECT_STENCIL_BIT) {
        VkClearDepthStencilValue clr   = {0, 0};
        VkImageSubresourceRange  range = {VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1, 0, 1};

        vkh_image_set_layout(cmd, surf->stencil, VK_IMAGE_ASPECT_STENCIL_BIT,
                             VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);

        vkCmdClearDepthStencilImage(cmd, vkh_image_get_vkimage(surf->stencil), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                    &clr, 1, &range);

        vkh_image_set_layout(cmd, surf->stencil, VK_IMAGE_ASPECT_STENCIL_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                             VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT);
    }
    vkh_cmd_end(cmd);

    _surface_submit_cmd(surf);

    UNLOCK_SURFACE(surf)
}

VkRenderPass _createRenderPassNoResolve(surface_class* surf, VkAttachmentLoadOp loadOp,
                                               VkAttachmentLoadOp stencilLoadOp) {
    VkAttachmentDescription attColor = {.format         = surf->format,
                                        .samples        = surf->samples,
                                        .loadOp         = loadOp,
                                        .storeOp        = VK_ATTACHMENT_STORE_OP_STORE,
                                        .stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                        .initialLayout  = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                        .finalLayout    = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentDescription attDS    = {.format         = surf->dev->stencilFormat,
                                        .samples        = surf->samples,
                                        .loadOp         = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                        .storeOp        = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                        .stencilLoadOp  = stencilLoadOp,
                                        .stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE,
                                        .initialLayout  = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                        .finalLayout    = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkAttachmentDescription attachments[] = {attColor, attDS};
    VkAttachmentReference   colorRef      = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference   dsRef         = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkSubpassDescription subpassDescription = {.pipelineBindPoint       = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                               .colorAttachmentCount    = 1,
                                               .pColorAttachments       = &colorRef,
                                               .pDepthStencilAttachment = &dsRef};

    VkSubpassDependency dependencies[] = {
                                          {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                           VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                           VK_DEPENDENCY_BY_REGION_BIT},
                                          {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                           VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT,
                                           VK_DEPENDENCY_BY_REGION_BIT},
                                          };

    VkRenderPassCreateInfo renderPassInfo = {.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                             .attachmentCount = 2,
                                             .pAttachments    = attachments,
                                             .subpassCount    = 1,
                                             .pSubpasses      = &subpassDescription,
                                             .dependencyCount = 2,
                                             .pDependencies   = dependencies};
    VkRenderPass           rp;
    VK_CHECK_RESULT(vkCreateRenderPass(surf->dev->vkDev, &renderPassInfo, NULL, &rp));
    return rp;
}
VkRenderPass _createRenderPassMS(surface_class* surf, VkAttachmentLoadOp loadOp, VkAttachmentLoadOp stencilLoadOp) {
    VkAttachmentDescription attColor        = {.format         = surf->format,
                                               .samples        = surf->samples,
                                               .loadOp         = loadOp,
                                               .storeOp        = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                               .stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                               .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                               .initialLayout  = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                                               .finalLayout    = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentDescription attColorResolve = {.format         = surf->format,
                                               .samples        = VK_SAMPLE_COUNT_1_BIT,
                                               .loadOp         = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                               .storeOp        = VK_ATTACHMENT_STORE_OP_STORE,
                                               .stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                               .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                               .initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED,
                                               .finalLayout    = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentDescription attDS           = {.format         = surf->dev->stencilFormat,
                                               .samples        = surf->samples,
                                               .loadOp         = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                               .storeOp        = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                               .stencilLoadOp  = stencilLoadOp,
                                               .stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE,
                                               .initialLayout  = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                                               .finalLayout    = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

    VkAttachmentDescription attachments[] = {attColorResolve, attDS, attColor};
    VkAttachmentReference   resolveRef    = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference   dsRef         = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkAttachmentReference   colorRef      = {2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};

    VkSubpassDescription subpassDescription = {.pipelineBindPoint       = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                               .colorAttachmentCount    = 1,
                                               .pColorAttachments       = &colorRef,
                                               .pResolveAttachments     = &resolveRef,
                                               .pDepthStencilAttachment = &dsRef};

    VkSubpassDependency dependencies[] = {
                                          {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                           VK_ACCESS_MEMORY_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                                           VK_DEPENDENCY_BY_REGION_BIT},
                                          {0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                           VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT,
                                           VK_DEPENDENCY_BY_REGION_BIT},
                                          };

    VkRenderPassCreateInfo renderPassInfo = {.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                             .attachmentCount = 3,
                                             .pAttachments    = attachments,
                                             .subpassCount    = 1,
                                             .pSubpasses      = &subpassDescription,
                                             .dependencyCount = 2,
                                             .pDependencies   = dependencies};
    VkRenderPass           rp;
    VK_CHECK_RESULT(vkCreateRenderPass(surf->dev->vkDev, &renderPassInfo, NULL, &rp));
    return rp;
}
void _setupPipelines(surface_class* surf) {
    VkvgDevice dev = surf->dev;
    VkGraphicsPipelineCreateInfo pipelineCreateInfo = {.sType      = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
                                                       .renderPass = surf->renderPass};

    VkPipelineInputAssemblyStateCreateInfo inputAssemblyState = {
                                                                 .sType    = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                                 .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN};

    VkPipelineRasterizationStateCreateInfo rasterizationState = {
                                                                 .sType                   = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                                 .polygonMode             = VK_POLYGON_MODE_FILL,
                                                                 .cullMode                = VK_CULL_MODE_NONE,
                                                                 .frontFace               = VK_FRONT_FACE_COUNTER_CLOCKWISE,
                                                                 .depthClampEnable        = VK_FALSE,
                                                                 .rasterizerDiscardEnable = VK_FALSE,
                                                                 .depthBiasEnable         = VK_FALSE,
                                                                 .lineWidth               = 1.0f};

    VkPipelineColorBlendAttachmentState blendAttachmentState = {
        .colorWriteMask = 0x0,
        .blendEnable    = VK_TRUE,
#ifdef VKVG_PREMULT_ALPHA
        .srcColorBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorBlendOp        = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .alphaBlendOp        = VK_BLEND_OP_ADD,
#else
        .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
        .colorBlendOp        = VK_BLEND_OP_ADD,
        .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO,
        .alphaBlendOp        = VK_BLEND_OP_ADD,
#endif
    };

    VkPipelineColorBlendStateCreateInfo colorBlendState = {.sType =
                                                           VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
                                                           .attachmentCount = 1,
                                                           .pAttachments    = &blendAttachmentState};

    /*failOp,passOp,depthFailOp,compareOp, compareMask, writeMask, reference;*/
    VkStencilOpState polyFillOpState = {VK_STENCIL_OP_KEEP,
                                        VK_STENCIL_OP_INVERT,
                                        VK_STENCIL_OP_KEEP,
                                        VK_COMPARE_OP_LESS_OR_EQUAL,
                                        STENCIL_CLIP_MASK,
                                        STENCIL_FILL_MASK,
                                        0};
    VkStencilOpState clipingOpState  = {VK_STENCIL_OP_KEEP,
                                        VK_STENCIL_OP_INCREMENT_AND_CLAMP,
                                        VK_STENCIL_OP_KEEP,
                                        VK_COMPARE_OP_LESS_OR_EQUAL,
                                        STENCIL_CLIP_MASK,
                                        STENCIL_CLIP_MASK,
                                        0x0};
    VkStencilOpState stencilOpState  = {VK_STENCIL_OP_KEEP,
                                        VK_STENCIL_OP_ZERO,
                                        VK_STENCIL_OP_KEEP,
                                        VK_COMPARE_OP_LESS_OR_EQUAL,
                                        STENCIL_ALL_BIT,
                                        STENCIL_FILL_MASK,
                                        0x0};

    VkPipelineDepthStencilStateCreateInfo dsStateCreateInfo = {
                                                               .sType             = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
                                                               .depthTestEnable   = VK_FALSE,
                                                               .depthWriteEnable  = VK_FALSE,
                                                               .depthCompareOp    = VK_COMPARE_OP_ALWAYS,
                                                               .stencilTestEnable = VK_TRUE,
                                                               .front             = polyFillOpState,
                                                               .back              = polyFillOpState};

    VkDynamicState dynamicStateEnables[] = {
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
        VK_DYNAMIC_STATE_STENCIL_REFERENCE
    };
    VkPipelineDynamicStateCreateInfo dynamicState = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                                     .dynamicStateCount = 3,
                                                     .pDynamicStates    = dynamicStateEnables};

    VkPipelineViewportStateCreateInfo viewportState = {
                                                       .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};

    VkPipelineMultisampleStateCreateInfo multisampleState = {
                                                             .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = surf->samples};
    /*if (dev->samples != VK_SAMPLE_COUNT_1_BIT){
        multisampleState.sampleShadingEnable = VK_TRUE;
        multisampleState.minSampleShading = 0.5f;
    }*/
    VkVertexInputBindingDescription vertexInputBinding = {
                                                          .binding = 0, .stride = sizeof(Vertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};

    VkVertexInputAttributeDescription vertexInputAttributs[3] = {{0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, pos)},
                                                                 {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)},
                                                                 {2, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, uv)}};

    VkPipelineVertexInputStateCreateInfo vertexInputState = {
                                                             .sType                           = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
                                                             .vertexBindingDescriptionCount   = 1,
                                                             .pVertexBindingDescriptions      = &vertexInputBinding,
                                                             .vertexAttributeDescriptionCount = 3,
                                                             .pVertexAttributeDescriptions    = vertexInputAttributs};
#ifdef VKVG_WIRED_DEBUG
    VkShaderModule modVert, modFrag, modFragWired;
#else
    VkShaderModule modVert, modFrag;
#endif
    VkShaderModuleCreateInfo createInfo = {.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
                                           .pCode    = (uint32_t*)vkvg_main_vert_spv,
                                           .codeSize = vkvg_main_vert_spv_len};
    VK_CHECK_RESULT(vkCreateShaderModule(dev->vkDev, &createInfo, NULL, &modVert));
#if defined(VKVG_LCD_FONT_FILTER) && defined(FT_CONFIG_OPTION_SUBPIXEL_RENDERING)
    createInfo.pCode    = (uint32_t*)vkvg_main_lcd_frag_spv;
    createInfo.codeSize = vkvg_main_lcd_frag_spv_len;
#else
    createInfo.pCode    = (uint32_t*)vkvg_main_frag_spv;
    createInfo.codeSize = vkvg_main_frag_spv_len;
#endif
    VK_CHECK_RESULT(vkCreateShaderModule(dev->vkDev, &createInfo, NULL, &modFrag));

    VkPipelineShaderStageCreateInfo vertStage = {
        .sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage  = VK_SHADER_STAGE_VERTEX_BIT,
        .module = modVert,
        .pName  = "main",
    };
    VkPipelineShaderStageCreateInfo fragStage = {
        .sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage  = VK_SHADER_STAGE_FRAGMENT_BIT,
        .module = modFrag,
        .pName  = "main",
    };

           // Use specialization constants to pass number of samples to the shader (used for MSAA resolve)
    /*VkSpecializationMapEntry specializationEntry = {
        .constantID = 0,
        .offset = 0,
        .size = sizeof(uint32_t)};
    uint32_t specializationData = VKVG_SAMPLES;
    VkSpecializationInfo specializationInfo = {
        .mapEntryCount = 1,
        .pMapEntries = &specializationEntry,
        .dataSize = sizeof(specializationData),
        .pData = &specializationData};*/

    VkPipelineShaderStageCreateInfo shaderStages[] = {vertStage, fragStage};

    pipelineCreateInfo.stageCount          = 1;
    pipelineCreateInfo.pStages             = shaderStages;
    pipelineCreateInfo.pVertexInputState   = &vertexInputState;
    pipelineCreateInfo.pInputAssemblyState = &inputAssemblyState;
    pipelineCreateInfo.pViewportState      = &viewportState;
    pipelineCreateInfo.pRasterizationState = &rasterizationState;
    pipelineCreateInfo.pMultisampleState   = &multisampleState;
    pipelineCreateInfo.pColorBlendState    = &colorBlendState;
    pipelineCreateInfo.pDepthStencilState  = &dsStateCreateInfo;
    pipelineCreateInfo.pDynamicState       = &dynamicState;
    pipelineCreateInfo.layout              = dev->pipelineLayout;

#ifndef __APPLE__
    VK_CHECK_RESULT(vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL,
                                              &surf->pipelinePolyFill));
#endif

    inputAssemblyState.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    dsStateCreateInfo.back = dsStateCreateInfo.front = clipingOpState;
    VK_CHECK_RESULT(vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL,
                                              &surf->pipelineClipping));

    VkStencilOpState clipEvenOddOpState = {VK_STENCIL_OP_KEEP,
                                           VK_STENCIL_OP_INCREMENT_AND_CLAMP,
                                           VK_STENCIL_OP_KEEP,
                                           VK_COMPARE_OP_EQUAL,
                                           STENCIL_ALL_BIT,
                                           STENCIL_CLIP_MASK,
                                           0x0};
    dsStateCreateInfo.back = dsStateCreateInfo.front = clipEvenOddOpState;
    VK_CHECK_RESULT(vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL,
                                              &surf->pipelineClipEvenOdd));

    VkStencilOpState clearFillBitOpState = {VK_STENCIL_OP_KEEP,
                                            VK_STENCIL_OP_ZERO,
                                            VK_STENCIL_OP_KEEP,
                                            VK_COMPARE_OP_ALWAYS,
                                            0x0,
                                            STENCIL_FILL_MASK,
                                            0x0};
    dsStateCreateInfo.back = dsStateCreateInfo.front = clearFillBitOpState;
    VK_CHECK_RESULT(vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL,
                                              &surf->pipelineClearFillBit));

    VkStencilOpState clipRestoreOpState = {VK_STENCIL_OP_KEEP,
                                           VK_STENCIL_OP_REPLACE,
                                           VK_STENCIL_OP_KEEP,
                                           VK_COMPARE_OP_LESS,
                                           STENCIL_CLIP_MASK,
                                           STENCIL_CLIP_MASK,
                                           0x0};
    dsStateCreateInfo.back = dsStateCreateInfo.front = clipRestoreOpState;
    VK_CHECK_RESULT(vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL,
                                              &surf->pipelineClipRestore));

    dsStateCreateInfo.back = dsStateCreateInfo.front = stencilOpState;
    blendAttachmentState.colorWriteMask              = 0xf;
    pipelineCreateInfo.stageCount                    = 2;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_OVER));

    VkPipelineColorBlendAttachmentState savedBlend = blendAttachmentState;
    blendAttachmentState.alphaBlendOp = blendAttachmentState.colorBlendOp = VK_BLEND_OP_SUBTRACT;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_SUB));

    blendAttachmentState = savedBlend;
    blendAttachmentState.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.colorBlendOp        = VK_BLEND_OP_ADD;
    blendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.alphaBlendOp        = VK_BLEND_OP_ADD;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_CLEAR));

#ifdef VKVG_PREMULT_ALPHA
    blendAttachmentState.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
#else
    blendAttachmentState.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
#endif
    blendAttachmentState.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_SRC));

    blendAttachmentState.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_ADD));

    blendAttachmentState = savedBlend;

#ifdef VKVG_USE_SLUG
    VkShaderModule modSlugVert = VK_NULL_HANDLE, modSlugFrag = VK_NULL_HANDLE;
    createInfo.pCode    = (uint32_t*)vkvg_slug_vert_spv;
    createInfo.codeSize = vkvg_slug_vert_spv_len;
    VK_CHECK_RESULT(vkCreateShaderModule(dev->vkDev, &createInfo, NULL, &modSlugVert));
    createInfo.pCode    = (uint32_t*)vkvg_slug_frag_spv;
    createInfo.codeSize = vkvg_slug_frag_spv_len;
    VK_CHECK_RESULT(vkCreateShaderModule(dev->vkDev, &createInfo, NULL, &modSlugFrag));

    VkVertexInputBindingDescription slugVertexInputBinding = {
        .binding = 0, .stride = sizeof(SlugVertex), .inputRate = VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription slugVertexInputAttribs[6] = {
        {0, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(SlugVertex, pos)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(SlugVertex, texcoord)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT,       offsetof(SlugVertex, normal)},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SlugVertex, jac)},
        {4, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(SlugVertex, color)},
        {5, 0, VK_FORMAT_R32_UINT,            offsetof(SlugVertex, glyph_loc)},
    };
    VkPipelineVertexInputStateCreateInfo slugVertexInputState = {
        .sType                           = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount   = 1,
        .pVertexBindingDescriptions      = &slugVertexInputBinding,
        .vertexAttributeDescriptionCount = 6,
        .pVertexAttributeDescriptions    = slugVertexInputAttribs};

    shaderStages[0].module               = modSlugVert;
    shaderStages[1].module               = modSlugFrag;
    pipelineCreateInfo.pVertexInputState = &slugVertexInputState;
    pipelineCreateInfo.stageCount        = 2;

    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_slug_OVER));

    blendAttachmentState.alphaBlendOp = blendAttachmentState.colorBlendOp = VK_BLEND_OP_SUBTRACT;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_slug_SUB));

    blendAttachmentState                     = savedBlend;
    blendAttachmentState.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.colorBlendOp        = VK_BLEND_OP_ADD;
    blendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.alphaBlendOp        = VK_BLEND_OP_ADD;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_slug_CLEAR));

#ifdef VKVG_PREMULT_ALPHA
    blendAttachmentState.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
#else
    blendAttachmentState.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachmentState.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
#endif
    blendAttachmentState.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_slug_SRC));

    blendAttachmentState.dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachmentState.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &surf->pipe_slug_ADD));

    blendAttachmentState                 = savedBlend;
    shaderStages[0].module               = modVert;
    shaderStages[1].module               = modFrag;
    pipelineCreateInfo.pVertexInputState = &vertexInputState;

    vkDestroyShaderModule(dev->vkDev, modSlugVert, NULL);
    vkDestroyShaderModule(dev->vkDev, modSlugFrag, NULL);
#endif

#ifdef VKVG_WIRED_DEBUG
    blendAttachmentState.blendEnable    = VK_TRUE;
    blendAttachmentState.colorBlendOp   = VK_BLEND_OP_ADD;
    blendAttachmentState.alphaBlendOp   = VK_BLEND_OP_ADD;

    createInfo.pCode = (uint32_t*)wired_frag_spv;

    createInfo.codeSize = wired_frag_spv_len;
    VK_CHECK_RESULT(vkCreateShaderModule(dev->vkDev, &createInfo, NULL, &modFragWired));

    shaderStages[1].module = modFragWired;

    rasterizationState.polygonMode = VK_POLYGON_MODE_LINE;
    VK_CHECK_RESULT(vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL,
                                              &dev->pipelineLineList));

    inputAssemblyState.topology    = VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    rasterizationState.polygonMode = VK_POLYGON_MODE_FILL;
    VK_CHECK_RESULT(
        vkCreateGraphicsPipelines(dev->vkDev, dev->pipelineCache, 1, &pipelineCreateInfo, NULL, &dev->pipelineWired));

    vkDestroyShaderModule(dev->vkDev, modFragWired, NULL);
#endif

    vkDestroyShaderModule(dev->vkDev, modVert, NULL);
    vkDestroyShaderModule(dev->vkDev, modFrag, NULL);

    _device_save_pipeline_cache(dev);
}

static uint64_t _fnv1a_64_mix(uint64_t hash, const void* data, size_t size) {
    const uint8_t* p = (const uint8_t*)data;
    for (size_t i = 0; i < size; ++i) {
        hash ^= p[i];
        hash *= 0x00000100000001B3ULL;
    }
    return hash;
}

uint64_t _surface_shaders_hash(void) {
    uint64_t h   = 0xcbf29ce484222325ULL;
    uint32_t cfg = (uint32_t)sizeof(void*);
#ifdef VKVG_PREMULT_ALPHA
    cfg |= 0x100u;
#endif
#ifdef VKVG_FP16
    cfg |= 0x200u;
#endif
#ifdef VKVG_USE_SLUG
    cfg |= 0x400u;
#endif
#ifdef VKVG_ENABLE_VK_SCALAR_BLOCK_LAYOUT
    cfg |= 0x800u;
#endif
#if defined(VKVG_LCD_FONT_FILTER) && defined(FT_CONFIG_OPTION_SUBPIXEL_RENDERING)
    cfg |= 0x1000u;
#endif
#ifdef VKVG_WIRED_DEBUG
    cfg |= 0x2000u;
#endif
    h = _fnv1a_64_mix(h, &cfg, sizeof(cfg));
    h = _fnv1a_64_mix(h, vkvg_main_vert_spv, vkvg_main_vert_spv_len);
#if defined(VKVG_LCD_FONT_FILTER) && defined(FT_CONFIG_OPTION_SUBPIXEL_RENDERING)
    h = _fnv1a_64_mix(h, vkvg_main_lcd_frag_spv, vkvg_main_lcd_frag_spv_len);
#else
    h = _fnv1a_64_mix(h, vkvg_main_frag_spv, vkvg_main_frag_spv_len);
#endif
#ifdef VKVG_USE_SLUG
    h = _fnv1a_64_mix(h, vkvg_slug_vert_spv, vkvg_slug_vert_spv_len);
    h = _fnv1a_64_mix(h, vkvg_slug_frag_spv, vkvg_slug_frag_spv_len);
#endif
#ifdef VKVG_WIRED_DEBUG
    h = _fnv1a_64_mix(h, wired_frag_spv, wired_frag_spv_len);
#endif
    return h;
}

void _create_surface_main_image(VkvgSurface surf) {
    VkhDevice vkhd = surf->dev->vkhDev;
    surf->img      = vkh_image_create(vkhd, surf->surfClass->format, surf->width, surf->height, surf->dev->supportedTiling,
                                      VKH_MEMORY_USAGE_GPU_ONLY,
                                      VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                          VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    vkh_image_create_view(surf->img, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT);
#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
    vkh_image_set_name(surf->img, "SURF main color");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_IMAGE_VIEW, (uint64_t)vkh_image_get_view(surf->img),
                               "SURF main color VIEW");
    /*vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_SAMPLER, (uint64_t)vkh_image_get_sampler(surf->img),
                               "SURF main color SAMPLER");*/
#endif
}
// create multisample color img if sample count > 1 and the stencil buffer multisampled or not
void _create_surface_secondary_images(VkvgSurface surf) {
    VkhDevice vkhd = surf->dev->vkhDev;
    if (surf->surfClass->samples > VK_SAMPLE_COUNT_1_BIT) {
        surf->imgMS = vkh_image_ms_create(
            vkhd, surf->surfClass->format, surf->surfClass->samples, surf->width, surf->height, VKH_MEMORY_USAGE_GPU_ONLY,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        vkh_image_create_view(surf->imgMS, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT);
        /*vkh_image_create_descriptor(surf->imgMS, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT, VK_FILTER_NEAREST,
                                    VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                    VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);*/
#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
        vkh_image_set_name(surf->imgMS, "SURF MS color IMG");
        vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_IMAGE_VIEW, (uint64_t)vkh_image_get_view(surf->imgMS),
                                   "SURF MS color VIEW");
        /*vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_SAMPLER, (uint64_t)vkh_image_get_sampler(surf->imgMS),
                                   "SURF MS color SAMPLER");*/
#endif
    }
    surf->stencil = vkh_image_ms_create(vkhd, surf->dev->stencilFormat, surf->surfClass->samples, surf->width, surf->height,
                                        VKH_MEMORY_USAGE_GPU_ONLY,
                                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                            VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    vkh_image_create_view(surf->stencil, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_STENCIL_BIT);
    /*vkh_image_create_descriptor(surf->stencil, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_STENCIL_BIT, VK_FILTER_NEAREST,
                                VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST,
                                VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);*/
#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
    vkh_image_set_name(surf->stencil, "SURF stencil");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_IMAGE_VIEW, (uint64_t)vkh_image_get_view(surf->stencil),
                               "SURF stencil VIEW");
    /*vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_SAMPLER, (uint64_t)vkh_image_get_sampler(surf->stencil),
                               "SURF stencil SAMPLER");*/
#endif
}
void _create_framebuffer(VkvgSurface surf) {
    VkImageView attachments[] = {
        vkh_image_get_view(surf->img),
        vkh_image_get_view(surf->stencil),
        vkh_image_get_view(surf->imgMS),
    };
    VkFramebufferCreateInfo frameBufferCreateInfo = {.sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                                     .renderPass      = surf->surfClass->renderPass,
                                                     .attachmentCount = 3,
                                                     .pAttachments    = attachments,
                                                     .width           = surf->width,
                                                     .height          = surf->height,
                                                     .layers          = 1};
    if (surf->surfClass->samples == VK_SAMPLE_COUNT_1_BIT)
        frameBufferCreateInfo.attachmentCount = 2;
    else if (surf->dev->deferredResolve) {
        attachments[0]                        = attachments[2];
        frameBufferCreateInfo.attachmentCount = 2;
    }
    VK_CHECK_RESULT(vkCreateFramebuffer(surf->dev->vkDev, &frameBufferCreateInfo, NULL, &surf->fb));
#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
    vkh_device_set_object_name(surf->dev->vkhDev, VK_OBJECT_TYPE_FRAMEBUFFER, (uint64_t)surf->fb, "SURF FB");
#endif
}
void _create_surface_images(VkvgSurface surf) {

    _create_surface_main_image(surf);
    _create_surface_secondary_images(surf);
    _create_framebuffer(surf);

#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
    vkh_image_set_name(surf->img, "surfImg");
    vkh_image_set_name(surf->imgMS, "surfImgMS");
    vkh_image_set_name(surf->stencil, "surfStencil");
#endif
}

surface_class* _create_surface_class (VkvgDevice dev, VkFormat format, VkSampleCountFlags samples) {
    LOG(VKVG_LOG_INFO, "CREATE Surface Class\n");
    surface_class* surf = (surface_class*)calloc(1, sizeof(surface_class));
    if (!surf) {
        LOGE("CREATE Surface class failed, no memory\n");
        return NULL;
    }

    VkhDevice vkhd = dev->vkhDev;

    surf->dev     = dev;
    surf->format  = format;
    surf->samples = samples;

    if (dev->deferredResolve || surf->samples == VK_SAMPLE_COUNT_1_BIT) {
        surf->renderPass =
            _createRenderPassNoResolve(surf, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_LOAD_OP_LOAD);
        surf->renderPass_ClearStencil =
            _createRenderPassNoResolve(surf, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_LOAD_OP_CLEAR);
        surf->renderPass_ClearAll =
            _createRenderPassNoResolve(surf, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_LOAD_OP_CLEAR);
    } else {
        surf->renderPass =
            _createRenderPassMS(surf, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_LOAD_OP_LOAD);
        surf->renderPass_ClearStencil =
            _createRenderPassMS(surf, VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_LOAD_OP_CLEAR);
        surf->renderPass_ClearAll =
            _createRenderPassMS(surf, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_LOAD_OP_CLEAR);
    }

    _setupPipelines(surf);

#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_RENDER_PASS, (uint64_t)surf->renderPass, "RP load img/stencil");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_RENDER_PASS, (uint64_t)surf->renderPass_ClearStencil, "RP clear stencil");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_RENDER_PASS, (uint64_t)surf->renderPass_ClearAll, "RP clear all");
#ifndef __APPLE__
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipelinePolyFill, "PL Poly fill");
#endif
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipelineClipping, "PL Clipping");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipelineClipEvenOdd, "PL Clip EvenOdd");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipelineClearFillBit, "PL Clear FillBit");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipelineClipRestore, "PL Clip Restore");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_OVER, "PL draw Over");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_SUB, "PL draw Substract");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_CLEAR, "PL draw Clear");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_SRC, "PL draw Source");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_ADD, "PL draw Add");
#ifdef VKVG_USE_SLUG
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_slug_OVER, "PL slug Over");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_slug_SUB, "PL slug Substract");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_slug_CLEAR, "PL slug Clear");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_slug_SRC, "PL slug Source");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_PIPELINE, (uint64_t)surf->pipe_slug_ADD, "PL slug Add");
#endif
#endif

    atomic_init(&surf->references, 1);

    array_add_SurfaceClass(&dev->surfaceClasses, surf);
    return surf;
}
void _destroy_surface_class (surface_class* surf) {
    if (atomic_fetch_sub_explicit(&surf->references, 1, memory_order_acq_rel) != 1)
        return;

    LOG(VKVG_LOG_INFO, "DESTROY Surface class.\n");

    VkvgDevice dev = surf->dev;
    array_del_SurfaceClass(&dev->surfaceClasses, surf);

#ifndef __APPLE__
    vkDestroyPipeline(dev->vkDev, surf->pipelinePolyFill, NULL);
#endif
    vkDestroyPipeline(dev->vkDev, surf->pipelineClipping, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipelineClipEvenOdd, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipelineClearFillBit, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipelineClipRestore, NULL);

    vkDestroyPipeline(dev->vkDev, surf->pipe_OVER, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_SUB, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_CLEAR, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_SRC, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_ADD, NULL);
#ifdef VKVG_USE_SLUG
    vkDestroyPipeline(dev->vkDev, surf->pipe_slug_OVER, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_slug_SUB, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_slug_CLEAR, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_slug_SRC, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipe_slug_ADD, NULL);
#endif

#ifdef VKVG_WIRED_DEBUG
    vkDestroyPipeline(dev->vkDev, surf->pipelineWired, NULL);
    vkDestroyPipeline(dev->vkDev, surf->pipelineLineList, NULL);
#endif

    vkDestroyRenderPass(surf->dev->vkDev, surf->renderPass, NULL);
    vkDestroyRenderPass(surf->dev->vkDev, surf->renderPass_ClearStencil, NULL);
    vkDestroyRenderPass(surf->dev->vkDev, surf->renderPass_ClearAll, NULL);

    free(surf);
}
surface_class* _get_surface_class (VkvgDevice dev, VkFormat format, VkSampleCountFlags samples) {
    for (int i = 0; i < dev->surfaceClasses.count; ++i) {
        surface_class* sc = dev->surfaceClasses.elements[i];
        if (sc->format == format && sc->samples == samples) {
            atomic_fetch_add_explicit(&sc->references, 1, memory_order_relaxed);
            return sc;
        }
    }
    return _create_surface_class (dev, format, samples);
}

VkvgSurface _create_surface(VkvgDevice dev, VkFormat format, VkSampleCountFlags samples) {
    LOG(VKVG_LOG_INFO, "CREATE Surface\n");
    if (vkvg_device_status(dev)) {
        LOGE("CREATE Surface failed, invalid Device\n");
        return (VkvgSurface)&_vkvg_status_device_error;
    }

    VkvgSurface surf = (vkvg_surface*)calloc(1, sizeof(vkvg_surface));
    if (!surf) {
        LOGE("CREATE Surface failed, no memory\n");
        return (VkvgSurface)&_vkvg_status_no_memory;
    }

    if (!(dev->framebufferColorSampleCounts & samples)) {
        LOGE("CREATE Surface failed, sample count not supported: %d\n", samples);
        surf->status = VKVG_STATUS_INVALID_SURFACE;
        return surf;
    }

    surf->dev     = dev;
    surf->hdpi    = 72;
    surf->vdpi    = 72;

    if (dev->threadAware)
        mtx_init(&surf->mutex, mtx_plain);

    VkhDevice vkhd = surf->dev->vkhDev;
    surf->cmdPool =
        vkh_cmd_pool_create(vkhd, dev->gQueue->familyIndex, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT);
    vkh_cmd_buffs_create(vkhd, surf->cmdPool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1, &surf->cmd);

    surf->surfClass = _get_surface_class (dev, format, samples);

#if VKVG_ENABLE_VK_TIMELINE_SEMAPHORE
    surf->timeline = vkh_timeline_create(vkhd, 0);
#else
    surf->flushFence = vkh_fence_create(vkhd);
#endif

    const VkDescriptorPoolSize descriptorPoolSize = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1};
    VkDescriptorPoolCreateInfo descriptorPoolCreateInfo = {.sType   = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                                           .maxSets = 1,
                                                           .flags   = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
                                                           .poolSizeCount = 1,
                                                           .pPoolSizes    = &descriptorPoolSize};
    VK_CHECK_RESULT(vkCreateDescriptorPool(dev->vkDev, &descriptorPoolCreateInfo, NULL, &surf->descPool));

    VkDescriptorSetAllocateInfo descriptorSetAllocateInfo = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                                             .descriptorPool     = surf->descPool,
                                                             .descriptorSetCount = 1,
                                                             .pSetLayouts        = &dev->dslGrad};
    VK_CHECK_RESULT(vkAllocateDescriptorSets(dev->vkDev, &descriptorSetAllocateInfo, &surf->dsGradient));

    vkh_buffer_init(dev->vkhDev, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VKH_MEMORY_USAGE_CPU_TO_GPU,
                    MAX_GRAD * sizeof(vkvg_gradient_t), &surf->uboGrad, true);

    VkDescriptorBufferInfo dbi                = {surf->uboGrad.buffer, 0, sizeof(vkvg_gradient_t)};
    VkWriteDescriptorSet   writeDescriptorSet = {.sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                                                 .dstSet          = surf->dsGradient,
                                                 .dstBinding      = 0,
                                                 .descriptorCount = 1,
                                                 .descriptorType  = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                                                 .pBufferInfo     = &dbi};
    vkUpdateDescriptorSets(dev->vkDev, 1, &writeDescriptorSet, 0, NULL);

#if defined(DEBUG) && defined(VKVG_DBG_UTILS)
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_COMMAND_BUFFER, (uint64_t)surf->cmd, "vkvgSurfCmd");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_DESCRIPTOR_POOL, (uint64_t)surf->descPool,
                               "Surface Descriptor Pool");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_DESCRIPTOR_SET, (uint64_t)surf->dsGradient, "Gradient DescSet");
    vkh_device_set_object_name(vkhd, VK_OBJECT_TYPE_BUFFER, (uint64_t)surf->uboGrad.buffer, "CTX Index Buff");
#endif

    atomic_init(&surf->references, 1);

    vkvg_device_reference(surf->dev);
    return surf;
}
// if fence sync, surf mutex must be locked.
/*bool _surface_wait_cmd (VkvgSurface surf) {
    LOG(VKVG_LOG_INFO, "SURF: _surface__wait_flush_fence\n");
#ifdef VKVG_ENABLE_VK_TIMELINE_SEMAPHORE
    if (vkh_timeline_wait (surf->dev->vkhDev, surf->timeline, surf->timelineStep) == VK_SUCCESS)
        return true;
#else
    if (WaitForFences (surf->dev->vkDev, 1, &surf->flushFence, VK_TRUE, VKVG_FENCE_TIMEOUT) == VK_SUCCESS) {
        ResetFences (surf->dev->vkDev, 1, &surf->flushFence);
        return true;
    }
#endif
    LOG(VKVG_LOG_DEBUG, "CTX: _wait_flush_fence timeout\n");
    surf->status = VKVG_STATUS_TIMEOUT;
    return false;
}*/
// surface mutex must be locked to call this method, locking to guard also the surf->cmd local buffer usage.
void _surface_submit_cmd(VkvgSurface surf) {
    VkvgDevice dev = surf->dev;
#ifdef VKVG_ENABLE_VK_TIMELINE_SEMAPHORE
    LOCK_DEVICE
    vkh_cmd_submit_timelined(dev->gQueue, &surf->cmd, surf->timeline, surf->timelineStep, surf->timelineStep + 1);
    surf->timelineStep++;
    UNLOCK_DEVICE
    vkh_timeline_wait(dev->vkhDev, surf->timeline, surf->timelineStep);
#else
    LOCK_DEVICE
    vkh_cmd_submit(surf->dev->gQueue, &surf->cmd, surf->flushFence);
    UNLOCK_DEVICE
    WaitForFences(surf->dev->vkDev, 1, &surf->flushFence, VK_TRUE, VKVG_FENCE_TIMEOUT);
    ResetFences(surf->dev->vkDev, 1, &surf->flushFence);
#endif
}
