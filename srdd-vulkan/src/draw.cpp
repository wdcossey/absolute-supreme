// Drawing: srShader and the other state slots, pipelines, vertex arrays, draws and clears.
//
// State semantics follow srDD_DirectX7.dll (the stock look; spec 3.10, 7.3):
//  - depth: ZFUNC = bits 0-2 + 1 (the same order as VkCompareOp), ZWRITEENABLE = bit 3, the test always on;
//  - colour write off (bit 4) = blend ZERO/ONE in DX7, a zero colour write mask here; alpha is never written;
//  - blending off when source = ONE and destination = ZERO;
//  - alpha test (bit 23): discard alpha == 0, or alpha == 1 (255) when the source factor is 1 - src alpha;
//  - cull: 1 = D3DCULL_CCW (cull counter-clockwise, front faces are clockwise), 2 = D3DCULL_CW;
//  - polygon offset = D3DRENDERSTATE_ZBIAS (bigger = nearer), GL's glPolygonOffset(0, -offset);
//  - the clear covers the scissor rectangle (DX7 clears with the scissor as its one rectangle);
//  - the scissor and the viewport both clip (DX7 sets the D3D viewport to their intersection).
#include <algorithm>
#include <cstring>

#include "log.hpp"
#include "vertex.hpp"
#include "vk_util.hpp"
#include "vulkan_device.hpp"

namespace srdd {
namespace {

// Pipeline key bits.
constexpr uint32_t kTopologyShift = 0;     // 3 bits: e_primitive 0-5
constexpr uint32_t kCullShift = 3;         // 2 bits
constexpr uint32_t kPolygonShift = 5;      // 2 bits
constexpr uint32_t kDepthFuncShift = 7;    // 3 bits
constexpr uint32_t kDepthWriteBit = 1u << 10;
constexpr uint32_t kColourWriteBit = 1u << 11;
constexpr uint32_t kSrcBlendShift = 12;    // 2 bits
constexpr uint32_t kDstBlendShift = 14;    // 3 bits

VkPrimitiveTopology topology(uint32_t primitive) {
  switch (primitive) {
    case 0: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
    case 1: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
    case 2: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
    case 3: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    case 4: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
    default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  }
}

VkBlendFactor srcFactor(uint32_t v) {  // srShader bits 13-14
  static constexpr VkBlendFactor kTable[4] = {VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_ALPHA,
                                              VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
  return kTable[v & 3];
}

VkBlendFactor dstFactor(uint32_t v) {  // srShader bits 5-7
  static constexpr VkBlendFactor kTable[8] = {
      VK_BLEND_FACTOR_ZERO,      VK_BLEND_FACTOR_ONE,       VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,
      VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ZERO};
  return kTable[v & 7];
}

uint32_t triangles(K primitive, uint32_t vertices) {
  switch (primitive) {
    case 3:
    case 4: return vertices >= 3 ? vertices - 2 : 0;
    case 5: return vertices / 3;
    default: return 0;
  }
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// State slots

void VulkanDevice::setScissor(const Scissor* s) {
  if (!s) {
    trace(17, "null");
    return;
  }
  trace(17, "(%lu,%lu)-(%lu,%lu)", s->x0, s->y0, s->x1, s->y1);
  scissor_ = *s;
  scissorSet_ = true;
  dynamicDirty_ = true;
}

void VulkanDevice::setViewPort(const ViewPort* v) {
  if (!v) {
    trace(18, "null");
    return;
  }
  trace(18, "%lu,%lu %lux%lu, depth %.3f-%.3f", v->x, v->y, v->width, v->height, v->nearZ, v->farZ);
  viewport_ = *v;
  dynamicDirty_ = true;
}

void VulkanDevice::setFogColor(const Vector4* c) {
  if (!c) {
    trace(20, "null");
    return;
  }
  trace(20, "%.3f %.3f %.3f %.3f", c->x, c->y, c->z, c->w);
  fogColour_ = *c;
}

void VulkanDevice::setShader(const Shader* s) {
  trace(21, "0x%08lx", s ? s->bits : 0);
  if (s) shader_ = s->bits;
}

void VulkanDevice::setCullMode(K mode) {
  trace(37, "%lu", mode);
  if (mode <= 2) cullMode_ = mode;
}

void VulkanDevice::setPolygonMode(K mode) {
  trace(36, "%lu", mode);
  if (mode <= 2) polygonMode_ = mode;
}

void VulkanDevice::setPolygonOffset(J offset) {
  trace(42, "%ld", offset);
  if (offset != polygonOffset_) dynamicDirty_ = true;
  polygonOffset_ = offset;
}

void VulkanDevice::setProjectionMatrix(const Matrix4* m, K type) {
  if (!m) {
    trace(38, "null, type %lu", type);
    return;
  }
  trace(38, "type %lu, rows %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f", type,
        m->m[0], m->m[1], m->m[2], m->m[3], m->m[4], m->m[5], m->m[6], m->m[7], m->m[8], m->m[9], m->m[10], m->m[11],
        m->m[12], m->m[13], m->m[14], m->m[15]);
  memcpy(projection_, m->m, sizeof(projection_));
}

void VulkanDevice::setVertexArrayInfo(const VertexArrayInfo* v) {
  if (!v) {
    trace(39, "null");
    return;
  }
  trace(39, "mask 0x%lx, %lu vertices, clip 0x%lx; position %lux%s/%lu, diffuse %lux%s/%lu, uv0 %lux%s/%lu", v->mask,
        v->vertexCount, v->clip, v->components[0], v->type[0] ? "f" : "ub", v->stride[0], v->components[1],
        v->type[1] ? "f" : "ub", v->stride[1], v->components[4], v->type[4] ? "f" : "ub", v->stride[4]);
  // The struct is copied; the arrays it points at are read (and copied) only inside the draw calls that
  // follow, while sr.dll guarantees them (spec 4.4). Nothing is kept past a draw.
  arrays_ = *v;
  arraysSet_ = true;
}

// ---------------------------------------------------------------------------------------------
// Pipelines

void VulkanDevice::resetDrawState() {
  boundPipeline_ = VK_NULL_HANDLE;
  dynamicDirty_ = true;
  pushDirty_ = true;
  texturesDirty_ = true;
}

bool VulkanDevice::ensurePass() {
  if (inPass_) return true;
  if (!recording_ || !renderPass_) return false;
  VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  bi.renderPass = renderPass_;
  bi.framebuffer = framebuffer_;
  bi.renderArea = {{0, 0}, {open_.width, open_.height}};
  vkCmdBeginRenderPass(frames_[frameIndex_].cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
  inPass_ = true;
  dynamicDirty_ = true;
  return true;
}

void VulkanDevice::endPass() {
  if (!inPass_) return;
  vkCmdEndRenderPass(frames_[frameIndex_].cmd);
  inPass_ = false;
}

void VulkanDevice::destroyPipelines() {
  if (!device_) return;
  for (auto& [key, p] : pipelines_) vkDestroyPipeline(device_, p, nullptr);
  pipelines_.clear();
  boundPipeline_ = VK_NULL_HANDLE;
}

VkPipeline VulkanDevice::pipeline(uint32_t key) {
  if (const auto it = pipelines_.find(key); it != pipelines_.end()) return it->second;

  VkPipelineShaderStageCreateInfo stages[2] = {};
  stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vertexShader_;
  stages[0].pName = "main";
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = fragmentShader_;
  stages[1].pName = "main";

  const VkVertexInputBindingDescription binding = {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
  const VkVertexInputAttributeDescription attributes[5] = {
      {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, position)},
      {1, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vertex, diffuse)},
      {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(Vertex, specular)},
      {3, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv0)},
      {4, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, uv1)},
  };
  VkPipelineVertexInputStateCreateInfo input = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  input.vertexBindingDescriptionCount = 1;
  input.pVertexBindingDescriptions = &binding;
  input.vertexAttributeDescriptionCount = 5;
  input.pVertexAttributeDescriptions = attributes;

  VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = topology((key >> kTopologyShift) & 7);

  VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport.viewportCount = 1;
  viewport.scissorCount = 1;

  static constexpr VkPolygonMode kPolygon[3] = {VK_POLYGON_MODE_POINT, VK_POLYGON_MODE_LINE, VK_POLYGON_MODE_FILL};
  static constexpr VkCullModeFlags kCull[3] = {VK_CULL_MODE_NONE, VK_CULL_MODE_BACK_BIT, VK_CULL_MODE_FRONT_BIT};
  VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = kPolygon[std::min<uint32_t>((key >> kPolygonShift) & 3, 2)];
  raster.cullMode = kCull[std::min<uint32_t>((key >> kCullShift) & 3, 2)];
  // GL and D3D front faces are clockwise as seen on screen. Winding is decided in framebuffer space,
  // after the y flip, so the same holds here (the harness checks it).
  raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
  raster.depthBiasEnable = VK_TRUE;  // the bias itself is dynamic, 0 unless setPolygonOffset says so
  raster.lineWidth = 1.0f;

  VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

  VkPipelineDepthStencilStateCreateInfo depth = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  depth.depthTestEnable = VK_TRUE;
  depth.depthWriteEnable = (key & kDepthWriteBit) ? VK_TRUE : VK_FALSE;
  depth.depthCompareOp = static_cast<VkCompareOp>((key >> kDepthFuncShift) & 7);  // srShader order = VkCompareOp order

  VkPipelineColorBlendAttachmentState blend = {};
  const uint32_t src = (key >> kSrcBlendShift) & 3, dst = (key >> kDstBlendShift) & 7;
  blend.blendEnable = (src == 1 && dst == 0) ? VK_FALSE : VK_TRUE;
  blend.srcColorBlendFactor = blend.srcAlphaBlendFactor = srcFactor(src);
  blend.dstColorBlendFactor = blend.dstAlphaBlendFactor = dstFactor(dst);
  blend.colorBlendOp = blend.alphaBlendOp = VK_BLEND_OP_ADD;
  blend.colorWriteMask = (key & kColourWriteBit) ? (VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT) : 0;
  VkPipelineColorBlendStateCreateInfo blendState = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blendState.attachmentCount = 1;
  blendState.pAttachments = &blend;

  const VkDynamicState dynamics[3] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS};
  VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = 3;
  dynamic.pDynamicStates = dynamics;

  VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  ci.stageCount = 2;
  ci.pStages = stages;
  ci.pVertexInputState = &input;
  ci.pInputAssemblyState = &assembly;
  ci.pViewportState = &viewport;
  ci.pRasterizationState = &raster;
  ci.pMultisampleState = &multisample;
  ci.pDepthStencilState = &depth;
  ci.pColorBlendState = &blendState;
  ci.pDynamicState = &dynamic;
  ci.layout = pipelineLayout_;
  ci.renderPass = renderPass_;
  VkPipeline p = VK_NULL_HANDLE;
  const VkResult r = vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &ci, nullptr, &p);
  if (r != VK_SUCCESS) {
    vkError("vkCreateGraphicsPipelines", r);
    p = VK_NULL_HANDLE;
  }
  pipelines_[key] = p;  // a failure is remembered too, so it is not retried every draw
  if (pipelines_.size() <= 64 || (pipelines_.size() & (pipelines_.size() - 1)) == 0) {
    VLOG("pipeline %zu: key 0x%05x", pipelines_.size(), key);
  }
  return p;
}

VkRect2D VulkanDevice::scissorRect() const {
  const K x0 = std::min<K>(scissor_.x0, open_.width), y0 = std::min<K>(scissor_.y0, open_.height);
  const K x1 = std::min<K>(scissor_.x1, open_.width), y1 = std::min<K>(scissor_.y1, open_.height);
  VkRect2D r = {};
  r.offset = {static_cast<int32_t>(x0), static_cast<int32_t>(y0)};
  r.extent = {x1 > x0 ? x1 - x0 : 0, y1 > y0 ? y1 - y0 : 0};
  return r;
}

void VulkanDevice::updatePushConstants() {
  PushConstants p = {};
  // clip = M * v with M row-major (spec 7.3). Vulkan wants z in 0..w: row 2 becomes (row 2 + row 3) / 2.
  // Without a negative-height viewport, y is flipped here instead (row 1 negated).
  const float* m = projection_;
  float rows[4][4];
  for (int c = 0; c < 4; ++c) {
    rows[0][c] = m[c];
    rows[1][c] = negativeViewport_ ? m[4 + c] : -m[4 + c];
    rows[2][c] = 0.5f * (m[8 + c] + m[12 + c]);
    rows[3][c] = m[12 + c];
  }
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) p.projection[c * 4 + r] = rows[r][c];  // column-major for GLSL
  }

  const K s = shader_;
  uint32_t flags = 0;
  const bool colourWrite = (s >> 4) & 1;
  const uint32_t src = colourWrite ? (s >> 13) & 3 : 1;
  if ((s >> 23) & 1) flags |= src == 3 ? 2u : 1u;  // alpha test, ref 255 with a 1 - src alpha source (DX7)
  if ((s >> 12) & 1) flags |= 4u;                   // specular
  const uint32_t fog = (s >> 8) & 3;
  if (fog) {
    flags |= 8u;
    if (fog != 2) {  // mode 2 = black fog (DX7)
      p.fogColour[0] = fogColour_.x;
      p.fogColour[1] = fogColour_.y;
      p.fogColour[2] = fogColour_.z;
      p.fogColour[3] = fogColour_.w;
    }
  }
  if ((s >> 15) & 1) {
    // Stage 0 environment as DX7 maps it: 0 replace = select texture, 1 modulate, 2 "blend" = D3DTOP_ADD
    // (when the card can add), and 3 = modulate (DX7 treats it like 1; GL leaves the old mode).
    const uint32_t env = (s >> 10) & 3;
    flags |= 16u | (env == 0 ? 0u : env == 2 ? 2u : 1u) << 5;
    const uint32_t colourOp = (s >> 25) & 15, alphaOp = (s >> 29) & 7;
    if (colourOp >= 1 && colourOp <= 8 && bound_[1]) {
      flags |= 128u | colourOp << 8 | alphaOp << 12;
      if (hasArray(arrays_, kUv1)) flags |= 1u << 15;
    }
  }
  p.flags = flags;
  if (pushDirty_ || memcmp(&p, &push_, sizeof(p)) != 0) {
    push_ = p;
    pushDirty_ = false;
    vkCmdPushConstants(frames_[frameIndex_].cmd, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(PushConstants), &push_);
  }
}

bool VulkanDevice::prepareDraw(K primitive) {
  if (!windowOpen_ || !arraysSet_ || primitive > 5) return false;
  if (viewport_.width == 0 || viewport_.height == 0) return false;
  const VkRect2D scissor = scissorRect();
  if (scissor.extent.width == 0 || scissor.extent.height == 0) return false;
  if (!beginRecording() || !ensurePass()) return false;

  const K s = shader_;
  const bool colourWrite = (s >> 4) & 1;
  uint32_t src = (s >> 13) & 3, dst = (s >> 5) & 7;
  if (dst == 7) dst = 0;  // 7 is a second "zero" and 6 a second "src colour" (spec 3.10)
  if (dst == 6) dst = 2;
  if (!colourWrite) {
    src = 1;
    dst = 0;
  }
  const uint32_t polygon = fillModeNonSolid_ ? polygonMode_ : 2;
  const uint32_t key = static_cast<uint32_t>(primitive) << kTopologyShift | static_cast<uint32_t>(cullMode_) << kCullShift |
                       polygon << kPolygonShift | static_cast<uint32_t>(s & 7) << kDepthFuncShift |
                       (((s >> 3) & 1) ? kDepthWriteBit : 0) | (colourWrite ? kColourWriteBit : 0) | src << kSrcBlendShift |
                       dst << kDstBlendShift;
  VkPipeline p = pipeline(key);
  if (!p) return false;
  VkCommandBuffer cmd = frames_[frameIndex_].cmd;
  if (p != boundPipeline_) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    boundPipeline_ = p;
  }
  if (dynamicDirty_) {
    dynamicDirty_ = false;
    VkViewport v = {};
    v.x = static_cast<float>(viewport_.x);
    v.width = static_cast<float>(viewport_.width);
    if (negativeViewport_) {  // GL's bottom-up y: start at the bottom edge, negative height
      v.y = static_cast<float>(viewport_.y + viewport_.height);
      v.height = -static_cast<float>(viewport_.height);
    } else {
      v.y = static_cast<float>(viewport_.y);
      v.height = static_cast<float>(viewport_.height);
    }
    v.minDepth = static_cast<float>(std::clamp(viewport_.nearZ, 0.0, 1.0));
    v.maxDepth = static_cast<float>(std::clamp(viewport_.farZ, 0.0, 1.0));
    vkCmdSetViewport(cmd, 0, 1, &v);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    vkCmdSetDepthBias(cmd, -static_cast<float>(polygonOffset_), 0.0f, 0.0f);
  }
  updatePushConstants();
  if (!bindTextures()) return false;
  return true;
}

// ---------------------------------------------------------------------------------------------
// Draws and clears

void VulkanDevice::drawElements(K primitive, K count, K indexType, const void* indices) {
  trace(40, "primitive %lu, %lu indices, type %lu, %p", primitive, count, indexType, indices);
  if (!indices || count == 0 || count > (1u << 24) || indexType > 2) return;
  uint32_t lowest = 0, highest = 0;
  indexRange(indexType, indices, count, lowest, highest);
  const uint32_t vertices = highest - lowest + 1;
  if (vertices > (1u << 24)) return;
  if (!prepareDraw(primitive)) return;
  VkBuffer vb, ib;
  VkDeviceSize vo, io;
  auto* v = static_cast<Vertex*>(allocate(static_cast<VkDeviceSize>(vertices) * sizeof(Vertex), 16, vb, vo));
  auto* idx = static_cast<uint32_t*>(allocate(static_cast<VkDeviceSize>(count) * 4, 4, ib, io));
  if (!v || !idx) return;
  convertVertices(arrays_, lowest, vertices, v);
  rebaseIndices(indexType, indices, count, lowest, idx);
  VkCommandBuffer cmd = frames_[frameIndex_].cmd;
  vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &vo);
  vkCmdBindIndexBuffer(cmd, ib, io, VK_INDEX_TYPE_UINT32);
  vkCmdDrawIndexed(cmd, count, 1, 0, 0, 0);
  ++draws_;
  triangles_ += triangles(primitive, count);
  stats_.counters[6] += triangles(primitive, count);
  stats_.counters[7] += count;
  readValid_ = false;
}

void VulkanDevice::drawArrays(K primitive, J first, K count) {
  trace(41, "primitive %lu, first %ld, %lu", primitive, first, count);
  if (first < 0 || count == 0 || count > (1u << 24)) return;
  if (!prepareDraw(primitive)) return;
  VkBuffer vb;
  VkDeviceSize vo;
  auto* v = static_cast<Vertex*>(allocate(static_cast<VkDeviceSize>(count) * sizeof(Vertex), 16, vb, vo));
  if (!v) return;
  convertVertices(arrays_, static_cast<uint32_t>(first), count, v);
  VkCommandBuffer cmd = frames_[frameIndex_].cmd;
  vkCmdBindVertexBuffers(cmd, 0, 1, &vb, &vo);
  vkCmdDraw(cmd, count, 1, 0, 0);
  ++draws_;
  triangles_ += triangles(primitive, count);
  stats_.counters[6] += triangles(primitive, count);
  stats_.counters[7] += count;
  readValid_ = false;
}

void VulkanDevice::clearBuffers(const BufferFlags* flags) {
  const K bits = flags ? flags->bits : 0;
  trace(14, "0x%lx", bits);
  // Colour (bit 0) and depth (bit 1); there is no stencil buffer (bit 2), as in DX7's clear.
  if (!windowOpen_ || !(bits & 3)) return;
  const VkRect2D rect = scissorRect();
  if (rect.extent.width == 0 || rect.extent.height == 0) return;
  if (!beginRecording() || !ensurePass()) return;
  VkClearAttachment attachments[2] = {};
  uint32_t n = 0;
  if (bits & 1) {
    attachments[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    attachments[n].colorAttachment = 0;
    attachments[n].clearValue.color.float32[0] = std::clamp(clear_.r, 0.0f, 1.0f);
    attachments[n].clearValue.color.float32[1] = std::clamp(clear_.g, 0.0f, 1.0f);
    attachments[n].clearValue.color.float32[2] = std::clamp(clear_.b, 0.0f, 1.0f);
    attachments[n].clearValue.color.float32[3] = std::clamp(clear_.a, 0.0f, 1.0f);
    ++n;
  }
  if (bits & 2) {
    attachments[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    attachments[n].clearValue.depthStencil.depth = static_cast<float>(std::clamp(clear_.depth, 0.0, 1.0));
    ++n;
  }
  const VkClearRect clearRect = {rect, 0, 1};
  vkCmdClearAttachments(frames_[frameIndex_].cmd, n, attachments, 1, &clearRect);
  readValid_ = false;
}

}  // namespace srdd
