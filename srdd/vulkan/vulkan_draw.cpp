// Drawing on Vulkan: pipelines, push constants, draws and clears. The state arrives decoded
// (core/shader_state.hpp); this file maps it onto pipeline state and the fragment shader's flags.
#include <algorithm>
#include <cstring>

#include "log.hpp"
#include "vk_util.hpp"
#include "vulkan_backend.hpp"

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

}  // namespace

// ---------------------------------------------------------------------------------------------
// Pipelines

void VulkanBackend::resetDrawState() {
  boundPipeline_ = VK_NULL_HANDLE;
  dynamicDirty_ = true;
  pushDirty_ = true;
  texturesDirty_ = true;
}

bool VulkanBackend::ensurePass() {
  if (inPass_) return true;
  if (!recording_ || !renderPass_) return false;
  VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  bi.renderPass = renderPass_;
  bi.framebuffer = framebuffer_;
  bi.renderArea = {{0, 0}, {width_, height_}};
  vkCmdBeginRenderPass(frames_[frameIndex_].cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
  inPass_ = true;
  dynamicDirty_ = true;
  return true;
}

void VulkanBackend::endPass() {
  if (!inPass_) return;
  vkCmdEndRenderPass(frames_[frameIndex_].cmd);
  inPass_ = false;
}

void VulkanBackend::destroyPipelines() {
  if (!device_) return;
  for (auto& [key, p] : pipelines_) vkDestroyPipeline(device_, p, nullptr);
  pipelines_.clear();
  boundPipeline_ = VK_NULL_HANDLE;
}

VkPipeline VulkanBackend::pipeline(uint32_t key) {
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
  multisample.rasterizationSamples = static_cast<VkSampleCountFlagBits>(samples_);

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
  VkResult r;
  {
    VSLOW("vkCreateGraphicsPipelines", 50.0);
    r = vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &ci, nullptr, &p);
  }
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

void VulkanBackend::updatePushConstants(const DrawState& state) {
  PushConstants p = {};
  // clip = M * v with M row-major (spec 7.3). Vulkan wants z in 0..w: row 2 becomes (row 2 + row 3) / 2.
  // Without a negative-height viewport, y is flipped here instead (row 1 negated).
  const float* m = state.projection;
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

  // The fragment shader's flags (srdd.frag).
  const ShaderState& s = state.shader;
  uint32_t flags = s.alphaTest;  // 1 discard alpha 0, 2 discard alpha 255
  if (s.specular) flags |= 4u;
  if (s.fog) {
    flags |= 8u;
    p.fogColour[0] = state.fogColour.x;  // zero for black fog
    p.fogColour[1] = state.fogColour.y;
    p.fogColour[2] = state.fogColour.z;
    p.fogColour[3] = state.fogColour.w;
  }
  if (s.texture) {
    flags |= 16u | static_cast<uint32_t>(s.stage0) << 5;
    if (s.stage1) {
      flags |= 128u | static_cast<uint32_t>(s.stage1Colour) << 8 | static_cast<uint32_t>(s.stage1Alpha) << 12;
      if (s.stage1Uv1) flags |= 1u << 15;
    }
  }
  if (state.constantColour) {  // the edges pass: one colour, nothing else
    flags = 1u << 16;
    memcpy(p.fogColour, state.lineColour, sizeof(p.fogColour));
  }
  p.flags = flags;
  if (pushDirty_ || memcmp(&p, &push_, sizeof(p)) != 0) {
    push_ = p;
    pushDirty_ = false;
    vkCmdPushConstants(frames_[frameIndex_].cmd, pipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0,
                       sizeof(PushConstants), &push_);
  }
}

// ---------------------------------------------------------------------------------------------
// Draws and clears

bool VulkanBackend::beginDraw(const DrawState& state, uint32_t vertices, uint32_t indices, DrawBuffers& out) {
  if (!windowOpen_) return false;
  if (!beginRecording() || !ensurePass()) return false;
  const ShaderState& s = state.shader;
  const uint32_t key = static_cast<uint32_t>(state.primitive) << kTopologyShift | state.cull << kCullShift |
                       state.polygon << kPolygonShift | static_cast<uint32_t>(s.depthFunc) << kDepthFuncShift |
                       (s.depthWrite ? kDepthWriteBit : 0) | (s.colourWrite ? kColourWriteBit : 0) |
                       static_cast<uint32_t>(s.srcBlend) << kSrcBlendShift | static_cast<uint32_t>(s.dstBlend) << kDstBlendShift;
  VkPipeline p = pipeline(key);
  if (!p) return false;
  VkCommandBuffer cmd = frames_[frameIndex_].cmd;
  if (p != boundPipeline_) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    boundPipeline_ = p;
  }
  if (dynamicDirty_ || memcmp(&state.viewport, &lastViewport_, sizeof(ViewPort)) != 0 ||
      memcmp(&state.scissor, &lastScissor_, sizeof(Rect)) != 0 || state.depthBias != lastDepthBias_) {
    dynamicDirty_ = false;
    lastViewport_ = state.viewport;
    lastScissor_ = state.scissor;
    lastDepthBias_ = state.depthBias;
    const ViewPort& vp = state.viewport;
    VkViewport v = {};
    v.x = static_cast<float>(vp.x);
    v.width = static_cast<float>(vp.width);
    if (negativeViewport_) {  // GL's bottom-up y: start at the bottom edge, negative height
      v.y = static_cast<float>(vp.y + vp.height);
      v.height = -static_cast<float>(vp.height);
    } else {
      v.y = static_cast<float>(vp.y);
      v.height = static_cast<float>(vp.height);
    }
    v.minDepth = static_cast<float>(std::clamp(vp.nearZ, 0.0, 1.0));
    v.maxDepth = static_cast<float>(std::clamp(vp.farZ, 0.0, 1.0));
    vkCmdSetViewport(cmd, 0, 1, &v);
    const VkRect2D scissor = {{static_cast<int32_t>(state.scissor.x), static_cast<int32_t>(state.scissor.y)},
                              {state.scissor.width, state.scissor.height}};
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    // D3D ZBIAS (bigger = nearer) is GL's glPolygonOffset(0, -offset).
    vkCmdSetDepthBias(cmd, -static_cast<float>(state.depthBias), 0.0f, 0.0f);
  }
  updatePushConstants(state);
  if (!bindTextures(state)) return false;

  auto* v = static_cast<Vertex*>(allocate(static_cast<VkDeviceSize>(vertices) * sizeof(Vertex), 16, drawVertexBuffer_, drawVertexOffset_));
  uint32_t* idx = nullptr;
  if (indices) {
    idx = static_cast<uint32_t*>(allocate(static_cast<VkDeviceSize>(indices) * 4, 4, drawIndexBuffer_, drawIndexOffset_));
    if (!idx) return false;
  }
  if (!v) return false;
  drawVertices_ = vertices;
  drawIndices_ = indices;
  out.vertices = v;
  out.indices = idx;
  return true;
}

void VulkanBackend::endDraw() {
  VkCommandBuffer cmd = frames_[frameIndex_].cmd;
  vkCmdBindVertexBuffers(cmd, 0, 1, &drawVertexBuffer_, &drawVertexOffset_);
  if (drawIndices_) {
    vkCmdBindIndexBuffer(cmd, drawIndexBuffer_, drawIndexOffset_, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(cmd, drawIndices_, 1, 0, 0, 0);
  } else {
    vkCmdDraw(cmd, drawVertices_, 1, 0, 0);
  }
}

void VulkanBackend::clear(const Rect& rect, const float* rgba, const float* depth) {
  if (!windowOpen_) return;
  if (!beginRecording() || !ensurePass()) return;
  VkClearAttachment attachments[2] = {};
  uint32_t n = 0;
  if (rgba) {
    attachments[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    attachments[n].colorAttachment = 0;
    for (int i = 0; i < 4; ++i) attachments[n].clearValue.color.float32[i] = rgba[i];
    ++n;
  }
  if (depth) {
    attachments[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    attachments[n].clearValue.depthStencil.depth = *depth;
    ++n;
  }
  const VkClearRect clearRect = {{{static_cast<int32_t>(rect.x), static_cast<int32_t>(rect.y)}, {rect.width, rect.height}}, 0, 1};
  vkCmdClearAttachments(frames_[frameIndex_].cmd, n, attachments, 1, &clearRect);
}

}  // namespace srdd
