// Textures, samplers and descriptor sets on Vulkan. The core has checked the sizes and prepared the
// levels (core/texture_rules.hpp); this file creates the images and records the copies.
// A 1x1 white texture is bound wherever nothing is, so the shader always has two samplers.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "log.hpp"
#include "vk_util.hpp"
#include "vulkan_backend.hpp"

namespace srdd {

bool VulkanBackend::createDefaultTexture() {
  auto* t = new TextureObject();
  if (!createImage(1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, t->image)) {
    delete t;
    return false;
  }
  t->width = t->height = t->levels = 1;
  textures_.insert(t);
  white_ = t;
  if (!beginRecording()) return false;
  VkBuffer buffer;
  VkDeviceSize offset;
  auto* pixel = static_cast<uint32_t*>(allocate(4, 16, buffer, offset));
  if (!pixel) return false;
  *pixel = 0xffffffffu;
  VkCommandBuffer cmd = uploadCommands();
  imageBarrier(cmd, t->image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy copy = {};
  copy.bufferOffset = offset;
  copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  copy.imageExtent = {1, 1, 1};
  vkCmdCopyBufferToImage(cmd, buffer, t->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
  imageBarrier(cmd, t->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  return submitAndWait();
}

void VulkanBackend::destroyTextureNow(TextureObject* t) {
  if (!t) return;
  destroyImage(t->image);
  textures_.erase(t);
  delete t;
}

void VulkanBackend::destroyTexture(BackendTexture* t) {
  if (!t) return;
  texturesDirty_ = true;
  boundSet_ = VK_NULL_HANDLE;  // a later texture may get the same view handle
  if (t->usedSerial <= completedSerial_) {
    destroyTextureNow(t);
  } else {
    deferred_.push_back({t->usedSerial, t});
  }
}

VkSampler VulkanBackend::sampler(K modes, uint32_t anisotropy) {
  modes &= 0x3ff0;  // bits 4-13 (spec 3.7); 0-3 are ignored by both stock drivers
  const bool linearMin = ((modes >> 6) & 3) != 0;
  // Anisotropic filtering only where the game filters linearly: nearest stays nearest.
  if (!linearMin || !samplerAnisotropy_) anisotropy = 1;
  const K key = modes | static_cast<K>(anisotropy) << 16;
  if (const auto it = samplers_.find(key); it != samplers_.end()) return it->second;
  VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  si.magFilter = ((modes >> 4) & 3) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
  si.minFilter = linearMin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
  const K mip = (modes >> 8) & 3;
  si.mipmapMode = mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
  si.addressModeU = ((modes >> 10) & 3) == 1 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
  si.addressModeV = ((modes >> 12) & 3) == 1 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
  si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  si.minLod = 0.0f;
  si.maxLod = mip ? VK_LOD_CLAMP_NONE : 0.25f;  // no mipmapping: the first level only (GL's non-mip filters)
  si.anisotropyEnable = anisotropy > 1 ? VK_TRUE : VK_FALSE;
  si.maxAnisotropy = static_cast<float>(anisotropy);
  VkSampler s = VK_NULL_HANDLE;
  const VkResult r = vkCreateSampler(device_, &si, nullptr, &s);
  if (r != VK_SUCCESS) {
    vkError("vkCreateSampler", r);
    return VK_NULL_HANDLE;
  }
  samplers_[key] = s;
  char text[96];
  snprintf(text, sizeof(text), "modes 0x%lx, anisotropyEnable %d, maxAnisotropy %.0f", modes, si.anisotropyEnable,
           si.maxAnisotropy);
  samplerInfo_[s] = text;
  return s;
}

bool VulkanBackend::bindTextures(const DrawState& state) {
  TextureObject* t[2] = {state.textures[0] ? state.textures[0] : white_, state.textures[1] ? state.textures[1] : white_};
  VkImageView views[2] = {t[0]->image.view, t[1]->image.view};
  VkSampler samplers[2] = {sampler(state.samplerModes[0], state.anisotropy), sampler(state.samplerModes[1], state.anisotropy)};
  if (!samplers[0] || !samplers[1]) return false;
  lastSampler_ = &samplerInfo_[samplers[0]];  // for srDDQuery("lastSampler")
  t[0]->usedSerial = t[1]->usedSerial = submitSerial_ + 1;  // the submit this command buffer goes into
  const bool same = boundSet_ && memcmp(views, setViews_, sizeof(views)) == 0 && memcmp(samplers, setSamplers_, sizeof(samplers)) == 0;
  if (same && !texturesDirty_) return true;
  if (!same) {
    Frame& f = frames_[frameIndex_];
    VkDescriptorSet set = VK_NULL_HANDLE;
    for (;;) {
      if (f.pool == f.pools.size()) {
        const VkDescriptorPoolSize size = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2048};
        VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets = 1024;
        pi.poolSizeCount = 1;
        pi.pPoolSizes = &size;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        const VkResult r = vkCreateDescriptorPool(device_, &pi, nullptr, &pool);
        if (r != VK_SUCCESS) {
          vkError("vkCreateDescriptorPool", r);
          return false;
        }
        f.pools.push_back(pool);
      }
      VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
      ai.descriptorPool = f.pools[f.pool];
      ai.descriptorSetCount = 1;
      ai.pSetLayouts = &setLayout_;
      if (vkAllocateDescriptorSets(device_, &ai, &set) == VK_SUCCESS) break;
      ++f.pool;  // full: the next one
    }
    VkDescriptorImageInfo images[2] = {};
    VkWriteDescriptorSet writes[2] = {};
    for (uint32_t i = 0; i < 2; ++i) {
      images[i] = {samplers[i], views[i], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
      writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[i].dstSet = set;
      writes[i].dstBinding = i;
      writes[i].descriptorCount = 1;
      writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
      writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(device_, 2, writes, 0, nullptr);
    boundSet_ = set;
    memcpy(setViews_, views, sizeof(views));
    memcpy(setSamplers_, samplers, sizeof(samplers));
  }
  vkCmdBindDescriptorSets(frames_[frameIndex_].cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout_, 0, 1, &boundSet_, 0, nullptr);
  texturesDirty_ = false;
  return true;
}

// ---------------------------------------------------------------------------------------------
// Uploads

BackendTexture* VulkanBackend::createTexture(uint32_t width, uint32_t height, uint32_t levels, const TextureLevel* data) {
  VSLOW("createTexture (Vulkan)");
  VSTEP("createTexture %ux%u, %u level(s): beginRecording", width, height, levels);
  if (!device_ || !beginRecording()) return nullptr;
  auto* obj = new TextureObject();
  obj->width = width;
  obj->height = height;
  obj->levels = levels;
  if (!createImage(width, height, levels, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT, obj->image)) {
    delete obj;
    return nullptr;
  }
  textures_.insert(obj);

  // A new image is not used by anything recorded yet, so it goes into the upload command buffer, which
  // runs before this frame's drawing.
  VSTEP("createTexture: uploadCommands");
  VkCommandBuffer cmd = uploadCommands();
  imageBarrier(cmd, obj->image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkBufferImageCopy copies[16] = {};
  uint32_t n = 0;
  VkBuffer staging = VK_NULL_HANDLE;
  for (uint32_t level = 0; level < levels && level < 16; ++level) {
    const TextureLevel& l = data[level];
    if (!l.data) continue;
    VkBuffer buffer;
    VkDeviceSize offset;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(l.width) * l.height * 4;
    VSTEP("createTexture: level %u, %llu bytes: allocate + memcpy", level, static_cast<unsigned long long>(bytes));
    void* p = allocate(bytes, 16, buffer, offset);
    if (!p) break;
    memcpy(p, l.data, static_cast<size_t>(bytes));
    if (n && buffer != staging) {  // the ring moved to another chunk: flush what is gathered
      vkCmdCopyBufferToImage(cmd, staging, obj->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, copies);
      n = 0;
    }
    staging = buffer;
    VkBufferImageCopy& c = copies[n++];
    c.bufferOffset = offset;
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
    c.imageExtent = {l.width, l.height, 1};
  }
  VSTEP("createTexture: vkCmdCopyBufferToImage");
  if (n) vkCmdCopyBufferToImage(cmd, staging, obj->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, copies);
  imageBarrier(cmd, obj->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  return obj;
}

bool VulkanBackend::updateTexture(BackendTexture* obj, uint32_t mip, uint32_t x0, uint32_t y0, uint32_t rw, uint32_t rh,
                                  const void* pixels, uint32_t pitch) {
  if (!obj || mip >= obj->levels || !beginRecording()) return false;
  VkBuffer buffer;
  VkDeviceSize offset;
  auto* p = static_cast<unsigned char*>(allocate(static_cast<VkDeviceSize>(rw) * rh * 4, 16, buffer, offset));
  if (!p) return false;
  const auto* src = static_cast<const unsigned char*>(pixels);
  for (uint32_t row = 0; row < rh; ++row) {
    memcpy(p + static_cast<size_t>(row) * rw * 4, src + static_cast<size_t>(row) * pitch, static_cast<size_t>(rw) * 4);
  }
  // Already sampled by something recorded in this frame: the update has to come after it, so it goes into
  // the frame's command buffer (outside the render pass). Otherwise the upload command buffer will do.
  const bool inUse = obj->usedSerial > submitSerial_;
  VkCommandBuffer cmd;
  if (inUse) {
    endPass();
    cmd = frames_[frameIndex_].cmd;
  } else {
    cmd = uploadCommands();
  }
  VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  b.srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
  b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.oldLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = obj->image.image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  VkBufferImageCopy c = {};
  c.bufferOffset = offset;
  c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, mip, 0, 1};
  c.imageOffset = {static_cast<int32_t>(x0), static_cast<int32_t>(y0), 0};
  c.imageExtent = {rw, rh, 1};
  vkCmdCopyBufferToImage(cmd, buffer, obj->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
  b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
  b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
  b.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
  return true;
}

}  // namespace srdd
