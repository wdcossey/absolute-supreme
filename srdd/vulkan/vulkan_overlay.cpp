// The overlay (core/overlay.cpp lays it out) drawn over each presented image at the window's
// resolution, after the game frame has been scaled into the swapchain image; and the debug capture of
// the presented image (srDDCaptureFrame).
#include <cstring>

#include "log.hpp"
#include "overlay.hpp"
#include "shaders.hpp"
#include "vk_util.hpp"
#include "vulkan_backend.hpp"

namespace srdd {

bool VulkanBackend::windowExtent(uint32_t& width, uint32_t& height) const {
  if (!swapchain_ || !extent_.width || !extent_.height) return false;
  width = extent_.width;
  height = extent_.height;
  return true;
}

void VulkanBackend::setOverlay(const OverlayVertex* vertices, uint32_t count) {
  if (!vertices) count = 0;
  overlay_.assign(vertices, vertices + count);
}

bool VulkanBackend::createOverlayDevice() {
  auto module = [&](const shaders::Code& code, VkShaderModule& out) {
    VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    ci.codeSize = code.bytes;
    ci.pCode = code.words;
    return vkCreateShaderModule(device_, &ci, nullptr, &out) == VK_SUCCESS;
  };
  const VkPushConstantRange push[2] = {{VK_SHADER_STAGE_VERTEX_BIT, 0, 8}, {VK_SHADER_STAGE_FRAGMENT_BIT, 16, 4}};
  VkSamplerCreateInfo linear = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  linear.magFilter = linear.minFilter = VK_FILTER_LINEAR;
  linear.addressModeU = linear.addressModeV = linear.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  VkPipelineLayoutCreateInfo li = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  li.setLayoutCount = 1;
  li.pSetLayouts = &singleSetLayout_;
  li.pushConstantRangeCount = 2;
  li.pPushConstantRanges = push;
  VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2};  // the font, the game's frame
  VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pi.maxSets = 2;
  pi.poolSizeCount = 1;
  pi.pPoolSizes = &size;
  return module(shaders::overlayVertex(), overlayVertex_) && module(shaders::overlayFragment(), overlayFragment_) &&
         module(shaders::gamma(), gammaFragment_) && vkCreateSampler(device_, &linear, nullptr, &linearSampler_) == VK_SUCCESS &&
         vkCreatePipelineLayout(device_, &li, nullptr, &overlayLayout_) == VK_SUCCESS &&
         vkCreateDescriptorPool(device_, &pi, nullptr, &overlayPool_) == VK_SUCCESS;
}

void VulkanBackend::destroyOverlayDevice() {
  if (!device_) return;
  if (font_) destroyTextureNow(font_);
  font_ = nullptr;
  if (overlayPool_) vkDestroyDescriptorPool(device_, overlayPool_, nullptr);
  if (overlayLayout_) vkDestroyPipelineLayout(device_, overlayLayout_, nullptr);
  if (overlayVertex_) vkDestroyShaderModule(device_, overlayVertex_, nullptr);
  if (overlayFragment_) vkDestroyShaderModule(device_, overlayFragment_, nullptr);
  if (gammaFragment_) vkDestroyShaderModule(device_, gammaFragment_, nullptr);
  if (linearSampler_) vkDestroySampler(device_, linearSampler_, nullptr);
  gammaFragment_ = VK_NULL_HANDLE;
  linearSampler_ = VK_NULL_HANDLE;
  gammaSet_ = VK_NULL_HANDLE;
  gammaView_ = VK_NULL_HANDLE;
  overlayPool_ = VK_NULL_HANDLE;
  fontSet_ = VK_NULL_HANDLE;
  overlayLayout_ = VK_NULL_HANDLE;
  overlayVertex_ = overlayFragment_ = VK_NULL_HANDLE;
  destroyBuffer(captureBuffer_);
}

// The font atlas, made the first time the overlay is shown. It is created like a game texture (upload
// before the frame's drawing) but kept out of textures_, so the game's counts are unchanged.
bool VulkanBackend::ensureFont() {
  if (fontSet_) return true;
  if (!overlayPool_) return false;
  std::vector<uint32_t> atlas;
  overlayAtlas(atlas);
  const TextureLevel level = {atlas.data(), kAtlasWidth, kAtlasHeight};
  font_ = createTexture(kAtlasWidth, kAtlasHeight, 1, &level);
  if (!font_) return false;
  textures_.erase(font_);
  VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  ai.descriptorPool = overlayPool_;
  ai.descriptorSetCount = 1;
  ai.pSetLayouts = &singleSetLayout_;
  if (vkAllocateDescriptorSets(device_, &ai, &fontSet_) != VK_SUCCESS) {
    fontSet_ = VK_NULL_HANDLE;
    return false;
  }
  VkDescriptorImageInfo image = {nearestSampler_, font_->image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  write.dstSet = fontSet_;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  write.pImageInfo = &image;
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
  return true;
}

bool VulkanBackend::createOverlayTargets() {
  VkAttachmentDescription a = {};
  a.format = format_;
  a.samples = VK_SAMPLE_COUNT_1_BIT;
  a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
  a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  a.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  a.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
  VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass = {};
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &ref;
  VkSubpassDependency deps[2] = {};
  deps[0].srcSubpass = VK_SUBPASS_EXTERNAL;
  deps[0].dstSubpass = 0;
  deps[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  deps[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  deps[1].srcSubpass = 0;
  deps[1].dstSubpass = VK_SUBPASS_EXTERNAL;
  deps[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  deps[1].dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  deps[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
  VkRenderPassCreateInfo rp = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  rp.attachmentCount = 1;
  rp.pAttachments = &a;
  rp.subpassCount = 1;
  rp.pSubpasses = &subpass;
  rp.dependencyCount = 2;
  rp.pDependencies = deps;
  if (vkCreateRenderPass(device_, &rp, nullptr, &overlayPass_) != VK_SUCCESS) {
    overlayPass_ = VK_NULL_HANDLE;
    return false;
  }
  for (VkImage image : images_) {
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image = image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = format_;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    if (vkCreateImageView(device_, &vi, nullptr, &view) != VK_SUCCESS) return false;
    swapViews_.push_back(view);
    VkFramebufferCreateInfo fb = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fb.renderPass = overlayPass_;
    fb.attachmentCount = 1;
    fb.pAttachments = &view;
    fb.width = extent_.width;
    fb.height = extent_.height;
    fb.layers = 1;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    if (vkCreateFramebuffer(device_, &fb, nullptr, &framebuffer) != VK_SUCCESS) return false;
    swapFramebuffers_.push_back(framebuffer);
  }

  VkPipelineShaderStageCreateInfo stages[2] = {};
  stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = overlayVertex_;
  stages[0].pName = "main";
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = overlayFragment_;
  stages[1].pName = "main";
  const VkVertexInputBindingDescription binding = {0, sizeof(OverlayVertex), VK_VERTEX_INPUT_RATE_VERTEX};
  const VkVertexInputAttributeDescription attributes[3] = {
      {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(OverlayVertex, x)},
      {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(OverlayVertex, u)},
      {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(OverlayVertex, rgba)},
  };
  VkPipelineVertexInputStateCreateInfo input = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  input.vertexBindingDescriptionCount = 1;
  input.pVertexBindingDescriptions = &binding;
  input.vertexAttributeDescriptionCount = 3;
  input.pVertexAttributeDescriptions = attributes;
  VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
  assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
  viewport.viewportCount = 1;
  viewport.scissorCount = 1;
  VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.lineWidth = 1.0f;
  VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
  multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
  VkPipelineColorBlendAttachmentState blend = {};
  blend.blendEnable = VK_TRUE;
  blend.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
  blend.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
  blend.colorBlendOp = VK_BLEND_OP_ADD;
  blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
  blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
  blend.alphaBlendOp = VK_BLEND_OP_ADD;
  blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
  VkPipelineColorBlendStateCreateInfo blendState = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blendState.attachmentCount = 1;
  blendState.pAttachments = &blend;
  const VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
  VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
  dynamic.dynamicStateCount = 2;
  dynamic.pDynamicStates = dynamics;
  VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  ci.stageCount = 2;
  ci.pStages = stages;
  ci.pVertexInputState = &input;
  ci.pInputAssemblyState = &assembly;
  ci.pViewportState = &viewport;
  ci.pRasterizationState = &raster;
  ci.pMultisampleState = &multisample;
  ci.pColorBlendState = &blendState;
  ci.pDynamicState = &dynamic;
  ci.layout = overlayLayout_;
  ci.renderPass = overlayPass_;
  if (vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &ci, nullptr, &overlayPipeline_) != VK_SUCCESS) {
    overlayPipeline_ = VK_NULL_HANDLE;
    return false;
  }
  stages[1].module = gammaFragment_;
  blend.blendEnable = VK_FALSE;
  if (vkCreateGraphicsPipelines(device_, pipelineCache_, 1, &ci, nullptr, &gammaPipeline_) != VK_SUCCESS) {
    gammaPipeline_ = VK_NULL_HANDLE;  // frames are then blitted without the correction
    VLOG("WARNING: could not create the gamma pipeline: Gamma has no effect");
  }
  return true;
}

// True if this frame is drawn through the gamma pass; its descriptor set then refers to colour_.
bool VulkanBackend::gammaReady() {
  if (gammaExponent_ == 1.0f || !gammaPipeline_ || imageIndex_ >= swapFramebuffers_.size()) return false;
  if (gammaView_ == colour_.view) return true;
  if (!gammaSet_) {
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = overlayPool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &singleSetLayout_;
    if (vkAllocateDescriptorSets(device_, &ai, &gammaSet_) != VK_SUCCESS) {
      gammaSet_ = VK_NULL_HANDLE;
      return false;
    }
  }
  // The view only changes with the frame buffer, and closeWindow waits for the GPU before that: no frame in
  // flight uses the set here.
  VkDescriptorImageInfo image = {linearSampler_, colour_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
  VkWriteDescriptorSet write = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  write.dstSet = gammaSet_;
  write.descriptorCount = 1;
  write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  write.pImageInfo = &image;
  vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
  gammaView_ = colour_.view;
  return true;
}

void VulkanBackend::destroyOverlayTargets() {
  if (!device_) return;
  if (overlayPipeline_) vkDestroyPipeline(device_, overlayPipeline_, nullptr);
  if (gammaPipeline_) vkDestroyPipeline(device_, gammaPipeline_, nullptr);
  gammaPipeline_ = VK_NULL_HANDLE;
  for (VkFramebuffer f : swapFramebuffers_) vkDestroyFramebuffer(device_, f, nullptr);
  for (VkImageView v : swapViews_) vkDestroyImageView(device_, v, nullptr);
  if (overlayPass_) vkDestroyRenderPass(device_, overlayPass_, nullptr);
  overlayPipeline_ = VK_NULL_HANDLE;
  swapFramebuffers_.clear();
  swapViews_.clear();
  overlayPass_ = VK_NULL_HANDLE;
}

bool VulkanBackend::recordOverlay(VkCommandBuffer cmd) {
  if (!overlayPipeline_ || imageIndex_ >= swapFramebuffers_.size()) return false;
  const bool overlay = !overlay_.empty() && ensureFont();
  if (!overlay && gammaBlits_.empty()) return false;
  std::vector<OverlayVertex> vertices;
  for (const VkImageBlit& b : gammaBlits_) {
    const float x0 = static_cast<float>(b.dstOffsets[0].x), x1 = static_cast<float>(b.dstOffsets[1].x);
    const float y0 = static_cast<float>(b.dstOffsets[0].y), y1 = static_cast<float>(b.dstOffsets[1].y);
    const float u0 = static_cast<float>(b.srcOffsets[0].x) / width_, u1 = static_cast<float>(b.srcOffsets[1].x) / width_;
    const float v0 = static_cast<float>(b.srcOffsets[0].y) / height_, v1 = static_cast<float>(b.srcOffsets[1].y) / height_;
    constexpr uint32_t kWhite = 0xffffffffu;
    const OverlayVertex a = {x0, y0, u0, v0, kWhite}, c = {x1, y0, u1, v0, kWhite}, d = {x0, y1, u0, v1, kWhite},
                        e = {x1, y1, u1, v1, kWhite};
    vertices.insert(vertices.end(), {a, c, d, d, c, e});
  }
  const uint32_t frameVertices = static_cast<uint32_t>(vertices.size());
  if (overlay) vertices.insert(vertices.end(), overlay_.begin(), overlay_.end());
  VkBuffer buffer;
  VkDeviceSize offset;
  const VkDeviceSize bytes = vertices.size() * sizeof(OverlayVertex);
  void* p = allocate(bytes, 16, buffer, offset);
  if (!p) return false;
  memcpy(p, vertices.data(), static_cast<size_t>(bytes));
  imageBarrier(cmd, images_[imageIndex_], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
  VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
  bi.renderPass = overlayPass_;
  bi.framebuffer = swapFramebuffers_[imageIndex_];
  bi.renderArea = {{0, 0}, extent_};
  vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
  const VkViewport viewport = {0, 0, static_cast<float>(extent_.width), static_cast<float>(extent_.height), 0, 1};
  const VkRect2D scissor = {{0, 0}, extent_};
  vkCmdSetViewport(cmd, 0, 1, &viewport);
  vkCmdSetScissor(cmd, 0, 1, &scissor);
  const float scale[2] = {2.0f / extent_.width, 2.0f / extent_.height};
  vkCmdPushConstants(cmd, overlayLayout_, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(scale), scale);
  vkCmdBindVertexBuffers(cmd, 0, 1, &buffer, &offset);
  if (frameVertices) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, gammaPipeline_);
    vkCmdPushConstants(cmd, overlayLayout_, VK_SHADER_STAGE_FRAGMENT_BIT, 16, sizeof(gammaExponent_), &gammaExponent_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, overlayLayout_, 0, 1, &gammaSet_, 0, nullptr);
    vkCmdDraw(cmd, frameVertices, 1, 0, 0);
  }
  if (overlay) {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, overlayPipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, overlayLayout_, 0, 1, &fontSet_, 0, nullptr);
    vkCmdDraw(cmd, static_cast<uint32_t>(overlay_.size()), 1, frameVertices, 0);
  }
  vkCmdEndRenderPass(cmd);  // leaves the image in PRESENT_SRC
  // The game's draws bind their own pipeline, sets and buffers again after this.
  boundPipeline_ = VK_NULL_HANDLE;
  boundSet_ = VK_NULL_HANDLE;
  dynamicDirty_ = pushDirty_ = texturesDirty_ = true;
  return true;
}

void VulkanBackend::recordCapture(VkCommandBuffer cmd) {
  if (!captureArmed_ || !swapCopySource_ || captureRecorded_) return;
  const VkDeviceSize size = static_cast<VkDeviceSize>(extent_.width) * extent_.height * 4;
  if (captureBuffer_.size < size) {
    destroyBuffer(captureBuffer_);
    if (!createBuffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, captureBuffer_)) return;
  }
  VkImage image = images_[imageIndex_];
  imageBarrier(cmd, image, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
               VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy copy = {};
  copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copy.imageExtent = {extent_.width, extent_.height, 1};
  vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, captureBuffer_.buffer, 1, &copy);
  imageBarrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_READ_BIT, 0,
               VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
  VkBufferMemoryBarrier host = {VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
  host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  host.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  host.buffer = captureBuffer_.buffer;
  host.size = VK_WHOLE_SIZE;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &host, 0, nullptr);
  captureRecorded_ = true;
  capturedWidth_ = extent_.width;
  capturedHeight_ = extent_.height;
}

void VulkanBackend::finishCapture() {
  if (!captureRecorded_) return;
  captureRecorded_ = false;
  if (vkDeviceWaitIdle(device_) != VK_SUCCESS) return;  // debug only: the harness asks for it
  if (!captureBuffer_.coherent) {
    VkMappedMemoryRange range = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
    range.memory = captureBuffer_.memory;
    range.size = VK_WHOLE_SIZE;
    vkInvalidateMappedMemoryRanges(device_, 1, &range);
  }
  const size_t pixels = static_cast<size_t>(capturedWidth_) * capturedHeight_;
  captured_.resize(pixels);
  memcpy(captured_.data(), captureBuffer_.mapped, pixels * 4);
  const bool bgra = format_ == VK_FORMAT_B8G8R8A8_UNORM || format_ == VK_FORMAT_B8G8R8A8_SRGB;
  for (uint32_t& p : captured_) {
    if (bgra) p = (p & 0xff00ff00u) | (p >> 16 & 0xffu) | (p & 0xffu) << 16;
  }
  captureArmed_ = false;
  captureReady_ = true;
}

bool VulkanBackend::takeCapture(std::vector<uint32_t>& rgba, uint32_t& width, uint32_t& height) {
  if (!captureReady_) return false;
  captureReady_ = false;
  rgba.swap(captured_);
  captured_.clear();
  width = capturedWidth_;
  height = capturedHeight_;
  return true;
}

}  // namespace srdd
