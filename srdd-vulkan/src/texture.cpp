// Textures, samplers, palettes and descriptor sets.
// Phase 2: only the default white texture exists (bound wherever sr.dll binds nothing); the texture
// slots are counted no-ops until phase 3.
#include <algorithm>
#include <cstring>

#include "log.hpp"
#include "vk_util.hpp"
#include "vulkan_device.hpp"

namespace srdd {

bool VulkanDevice::createDefaultTexture() {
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
  t->initialised = true;
  return submitAndWait();
}

void VulkanDevice::destroyTexture(TextureObject* t) {
  if (!t) return;
  destroyImage(t->image);
  textures_.erase(t);
  delete t;
}

void VulkanDevice::deferDestroy(TextureObject* t) {
  if (!t) return;
  for (TextureObject*& b : bound_) {
    if (b == t) b = nullptr;
  }
  texturesDirty_ = true;
  if (t->usedSerial <= completedSerial_) {
    destroyTexture(t);
  } else {
    deferred_.push_back({t->usedSerial, t});
  }
}

VkSampler VulkanDevice::sampler(K modes) {
  modes &= 0x3ff0;  // bits 4-13 (spec 3.7); 0-3 are ignored by both stock drivers
  if (const auto it = samplers_.find(modes); it != samplers_.end()) return it->second;
  VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  si.magFilter = ((modes >> 4) & 3) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
  si.minFilter = ((modes >> 6) & 3) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
  const K mip = (modes >> 8) & 3;
  si.mipmapMode = mip == 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
  si.addressModeU = ((modes >> 10) & 3) == 1 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
  si.addressModeV = ((modes >> 12) & 3) == 1 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
  si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  si.minLod = 0.0f;
  si.maxLod = mip ? VK_LOD_CLAMP_NONE : 0.25f;  // no mipmapping: the first level only (GL's non-mip filters)
  VkSampler s = VK_NULL_HANDLE;
  const VkResult r = vkCreateSampler(device_, &si, nullptr, &s);
  if (r != VK_SUCCESS) {
    vkError("vkCreateSampler", r);
    return VK_NULL_HANDLE;
  }
  samplers_[modes] = s;
  return s;
}

bool VulkanDevice::bindTextures() {
  TextureObject* t[2] = {bound_[0] ? bound_[0] : white_, bound_[1] ? bound_[1] : white_};
  VkImageView views[2] = {t[0]->image.view, t[1]->image.view};
  VkSampler samplers[2] = {sampler(texParms_[0].modes), sampler(texParms_[1].modes)};
  if (!samplers[0] || !samplers[1]) return false;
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
// Texture slots (phase 3)

void VulkanDevice::setTextureParameters(K stage, const TexParms* p) {
  trace(22, "stage %lu, modes 0x%lx", stage, p ? p->modes : 0);
  if (p && stage < 2) texParms_[stage] = *p;
}

void VulkanDevice::bindTexture(K stage, Texture* t) {
  if (t) trace(23, "stage %lu, %lux%lu, levels %lu-%lu, format %lu", stage, t->width, t->height, t->firstLevel, t->lastLevel, t->formatIndex);
  else trace(23, "stage %lu, null", stage);
}

void VulkanDevice::deleteTexture(Texture* t) {
  trace(24, "%p", static_cast<void*>(t));
  if (t) t->driverHandle = nullptr;
}

void VulkanDevice::texImage(Texture* t, K level) {
  trace(25, "%p, level %lu", static_cast<void*>(t), level);
}

void VulkanDevice::texSubImage(Texture* t, K level, K x0, K y0, K x1, K y1) {
  trace(26, "%p, level %lu, (%lu,%lu)-(%lu,%lu)", static_cast<void*>(t), level, x0, y0, x1, y1);
}

void VulkanDevice::setGlobalPalette(K* argb, K count) {
  trace(27, "%p, %lu colours", static_cast<void*>(argb), count);
}

void VulkanDevice::bindPalette(Palette* p) {
  trace(28, "%p, %lu colours", static_cast<void*>(p), p ? p->count : 0);
}

void VulkanDevice::deletePalette(Palette* p) {
  trace(29, "%p", static_cast<void*>(p));
  if (p) p->driverHandle = nullptr;
}

}  // namespace srdd
