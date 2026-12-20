// Textures, samplers, palettes and descriptor sets.
// A 1x1 white texture is bound wherever sr.dll binds nothing, so the shader always has two samplers.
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
// Texture slots
//
// sr.dll uploads in bindTexture (spec 3.5): a texture whose +0x68 handle is NULL gets an image with
// every level from firstLevel to lastLevel. Info flag 0x20 lets sr.dll free its pixel copy right after
// the bind, so the levels are read there and then. texSubImage re-sends a rectangle; texImage (never
// called by sr.dll 1.42) a whole level. getTextureFormats offers RGBA8 only, so every texture arrives
// as RGBA8 with tightly packed rows; sr.dll expands palettised and 16-bit images itself.

namespace {

uint32_t levelSize(K size, K level, K first) {
  const K shift = level - first;
  const K s = shift < 32 ? size >> shift : 0;
  return static_cast<uint32_t>(s ? s : 1);
}

}  // namespace

VulkanDevice::TextureObject* VulkanDevice::lookup(Texture* t) {
  auto* obj = static_cast<TextureObject*>(t->driverHandle);
  if (!obj) return nullptr;
  if (!textures_.count(obj) || obj->owner != t) {
    VLOG("texture %p: stale handle %p (from an earlier context), uploading again", static_cast<void*>(t), static_cast<void*>(obj));
    t->driverHandle = nullptr;
    return nullptr;
  }
  return obj;
}

VulkanDevice::TextureObject* VulkanDevice::upload(Texture* t) {
  if (t->formatIndex != 0 || t->format.bytesPerPixelMinus1 != 3 || t->format.type != 0) {
    VLOG("texture %p: format %lu (type %lu, %lu bytes) is not the RGBA8 this driver offered; drawn white",
         static_cast<void*>(t), t->formatIndex, t->format.type, t->format.bytesPerPixelMinus1 + 1);
    return nullptr;
  }
  if (t->width == 0 || t->height == 0 || t->width > 16384 || t->height > 16384 || t->lastLevel < t->firstLevel ||
      t->lastLevel >= 12) {
    VLOG("texture %p: unusable size %lux%lu, levels %lu-%lu", static_cast<void*>(t), t->width, t->height, t->firstLevel,
         t->lastLevel);
    return nullptr;
  }
  if (!beginRecording()) return nullptr;
  auto* obj = new TextureObject();
  obj->width = static_cast<uint32_t>(t->width);
  obj->height = static_cast<uint32_t>(t->height);
  obj->levels = static_cast<uint32_t>(t->lastLevel - t->firstLevel + 1);
  obj->firstLevel = t->firstLevel;
  obj->owner = t;
  if (!createImage(obj->width, obj->height, obj->levels, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT, obj->image)) {
    delete obj;
    return nullptr;
  }
  textures_.insert(obj);
  t->driverHandle = obj;

  // A new image is not used by anything recorded yet, so it goes into the upload command buffer, which
  // runs before this frame's drawing.
  VkCommandBuffer cmd = uploadCommands();
  imageBarrier(cmd, obj->image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  K missing = 0;
  VkBufferImageCopy copies[12] = {};
  uint32_t n = 0;
  VkBuffer staging = VK_NULL_HANDLE;
  for (K level = t->firstLevel; level <= t->lastLevel; ++level) {
    const uint32_t w = levelSize(t->width, level, t->firstLevel), h = levelSize(t->height, level, t->firstLevel);
    if (!t->levels[level]) {
      ++missing;
      continue;
    }
    VkBuffer buffer;
    VkDeviceSize offset;
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(w) * h * 4;
    void* p = allocate(bytes, 16, buffer, offset);
    if (!p) break;
    memcpy(p, t->levels[level], static_cast<size_t>(bytes));
    if (n && buffer != staging) {  // the ring moved to another chunk: flush what is gathered
      vkCmdCopyBufferToImage(cmd, staging, obj->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, copies);
      n = 0;
    }
    staging = buffer;
    VkBufferImageCopy& c = copies[n++];
    c.bufferOffset = offset;
    c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, static_cast<uint32_t>(level - t->firstLevel), 0, 1};
    c.imageExtent = {w, h, 1};
  }
  if (n) vkCmdCopyBufferToImage(cmd, staging, obj->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, copies);
  imageBarrier(cmd, obj->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
               VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
  obj->initialised = missing == 0;
  if (missing) {
    VLOG("texture %p: %lu of %u levels had no pixels at the first bind", static_cast<void*>(t), missing, obj->levels);
  }
  ++uploads_;
  uploadedBytes_ += t->bytes;
  return obj;
}

void VulkanDevice::uploadLevels(TextureObject* obj, Texture* t, K level, K x0, K y0, K x1, K y1) {
  if (level < obj->firstLevel || level >= obj->firstLevel + obj->levels || !t->levels[level]) return;
  const uint32_t w = levelSize(obj->width, level, obj->firstLevel), h = levelSize(obj->height, level, obj->firstLevel);
  x1 = std::min<K>(x1, w);
  y1 = std::min<K>(y1, h);
  if (x0 >= x1 || y0 >= y1) return;
  if (!beginRecording()) return;
  const uint32_t rw = static_cast<uint32_t>(x1 - x0), rh = static_cast<uint32_t>(y1 - y0);
  VkBuffer buffer;
  VkDeviceSize offset;
  auto* p = static_cast<unsigned char*>(allocate(static_cast<VkDeviceSize>(rw) * rh * 4, 16, buffer, offset));
  if (!p) return;
  // Rows of the level are tightly packed (pitch = level width * 4), as GL's texSubImage reads them.
  const auto* src = static_cast<const unsigned char*>(t->levels[level]);
  for (uint32_t row = 0; row < rh; ++row) {
    memcpy(p + static_cast<size_t>(row) * rw * 4, src + (static_cast<size_t>(y0 + row) * w + x0) * 4, static_cast<size_t>(rw) * 4);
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
  const uint32_t mip = static_cast<uint32_t>(level - obj->firstLevel);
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
  ++subUploads_;
}

void VulkanDevice::setTextureParameters(K stage, const TexParms* p) {
  trace(22, "stage %lu, modes 0x%lx", stage, p ? p->modes : 0);
  if (p && stage < 2) texParms_[stage] = *p;
}

void VulkanDevice::bindTexture(K stage, Texture* t) {
  if (t) {
    trace(23, "stage %lu, %p handle %p, %lux%lu, levels %lu-%lu, format %lu", stage, static_cast<void*>(t), t->driverHandle,
          t->width, t->height, t->firstLevel, t->lastLevel, t->formatIndex);
  } else {
    trace(23, "stage %lu, null", stage);
  }
  if (stage >= 2 || !device_) return;
  TextureObject* obj = nullptr;
  if (t) {
    obj = lookup(t);
    if (!obj) obj = upload(t);
  }
  if (bound_[stage] != obj) {
    bound_[stage] = obj;
    texturesDirty_ = true;
  }
}

void VulkanDevice::deleteTexture(Texture* t) {
  trace(24, "%p handle %p", static_cast<void*>(t), t ? t->driverHandle : nullptr);
  if (!t) return;
  if (TextureObject* obj = t->driverHandle ? lookup(t) : nullptr) deferDestroy(obj);
  t->driverHandle = nullptr;
}

void VulkanDevice::texImage(Texture* t, K level) {
  trace(25, "%p, level %lu", static_cast<void*>(t), level);
  if (!t || !device_) return;
  if (TextureObject* obj = lookup(t)) uploadLevels(obj, t, level, 0, 0, ~0ul, ~0ul);
}

void VulkanDevice::texSubImage(Texture* t, K level, K x0, K y0, K x1, K y1) {
  trace(26, "%p, level %lu, (%lu,%lu)-(%lu,%lu)", static_cast<void*>(t), level, x0, y0, x1, y1);
  if (!t || !device_) return;
  if (TextureObject* obj = lookup(t)) uploadLevels(obj, t, level, x0, y0, x1, y1);  // not uploaded yet: the bind will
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
