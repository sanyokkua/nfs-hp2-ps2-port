// SPDX-License-Identifier: MIT
// Copyright (c) 2026 The porting kit authors
//
// The Vulkan backend (MoltenVK on the Mac): draws the menu onto the swapchain image after the game's frame is in it,
// before present. The renderer loads Vulkan by hand, so every function here comes from its vkGetInstanceProcAddr
// (build with IMGUI_IMPL_VULKAN_NO_PROTOTYPES). The image must have COLOR_ATTACHMENT usage, and TRANSFER_SRC for
// <PREFIX>_OVERLAY_SHOT. Render thread only; a closed menu costs one cheap check.
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_impl_vulkan.h"

#include "../core/overlay_core.h"

namespace {

#define OV_VK_FUNCS(X)                                                                                              \
  X(vkGetDeviceProcAddr) X(vkGetPhysicalDeviceMemoryProperties) X(vkCreateRenderPass) X(vkDestroyRenderPass)        \
  X(vkCreateImageView) X(vkDestroyImageView) X(vkCreateFramebuffer) X(vkDestroyFramebuffer) X(vkCmdPipelineBarrier) \
  X(vkCmdBeginRenderPass) X(vkCmdEndRenderPass) X(vkCmdCopyImageToBuffer) X(vkCreateBuffer) X(vkDestroyBuffer)      \
  X(vkDeviceWaitIdle) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) X(vkBindBufferMemory) X(vkMapMemory)
#define OV_VK_DECLARE(name) PFN_##name name = nullptr;
OV_VK_FUNCS(OV_VK_DECLARE)

OverlayVulkan g_vk;
bool g_loaded = false, g_failed = false, g_backend = false;
VkFormat g_format = VK_FORMAT_UNDEFINED;
VkRenderPass g_pass = VK_NULL_HANDLE;

struct Target { VkImage image; VkImageView view; VkFramebuffer fb; uint32_t w, h; };
std::vector<Target> g_targets;

// the shot: the image is copied to a buffer in this frame; the file is written at the next present, after a device wait
struct Shot {
  VkBuffer buffer = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; void *map = nullptr;
  VkDeviceSize size = 0; uint32_t w = 0, h = 0; bool rgba = false, pending = false; std::string path;
} g_shot;

template <class T> T vk_struct(VkStructureType type) {
  T s = {};
  s.sType = type;
  return s;
}

void check(VkResult r) { if (r != VK_SUCCESS) std::fprintf(stderr, "[overlay] Vulkan error %d\n", (int)r); }

PFN_vkVoidFunction loader(const char *name, void *) {
  PFN_vkVoidFunction f = vkGetDeviceProcAddr ? vkGetDeviceProcAddr(g_vk.device, name) : nullptr;
  return f ? f : g_vk.get_instance_proc_addr(g_vk.instance, name);
}

bool load_functions() {
  vkGetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)g_vk.get_instance_proc_addr(g_vk.instance, "vkGetDeviceProcAddr");
#define OV_VK_LOAD(name)                                          \
  name = (PFN_##name)loader(#name, nullptr);                      \
  if (!name) { std::fprintf(stderr, "[overlay] missing %s\n", #name); return false; }
  OV_VK_FUNCS(OV_VK_LOAD)
#undef OV_VK_LOAD
  return ImGui_ImplVulkan_LoadFunctions(VK_API_VERSION_1_0, loader);
}

void drop_targets() {
  for (Target &t : g_targets) {
    vkDestroyFramebuffer(g_vk.device, t.fb, nullptr);
    vkDestroyImageView(g_vk.device, t.view, nullptr);
  }
  g_targets.clear();
}

void drop_backend() {
  if (!g_backend) return;
  ImGui_ImplVulkan_Shutdown();
  drop_targets();
  vkDestroyRenderPass(g_vk.device, g_pass, nullptr);
  g_pass = VK_NULL_HANDLE;
  g_backend = false;
}

// The render pass and ImGui's pipeline for this image format; made again when the format changes.
bool ensure_backend(VkFormat format) {
  if (g_backend && format == g_format) return true;
  drop_backend();
  VkAttachmentDescription att = {};
  att.format = format;
  att.samples = VK_SAMPLE_COUNT_1_BIT;
  att.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;                 // on top of the game's picture
  att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  att.initialLayout = att.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sub = {};
  sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sub.colorAttachmentCount = 1;
  sub.pColorAttachments = &ref;
  VkRenderPassCreateInfo rp = vk_struct<VkRenderPassCreateInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO);
  rp.attachmentCount = 1; rp.pAttachments = &att; rp.subpassCount = 1; rp.pSubpasses = &sub;
  if (vkCreateRenderPass(g_vk.device, &rp, nullptr, &g_pass) != VK_SUCCESS) return false;

  ImGui_ImplVulkan_InitInfo info = {};
  info.ApiVersion = VK_API_VERSION_1_0;
  info.Instance = g_vk.instance;
  info.PhysicalDevice = g_vk.physical_device;
  info.Device = g_vk.device;
  info.QueueFamily = g_vk.queue_family;
  info.Queue = g_vk.queue;
  info.DescriptorPoolSize = IMGUI_IMPL_VULKAN_MINIMUM_SAMPLED_IMAGE_POOL_SIZE + 8;
  info.MinImageCount = 2;
  info.ImageCount = 3;
  info.PipelineInfoMain.RenderPass = g_pass;
  info.CheckVkResultFn = check;
  if (!ImGui_ImplVulkan_Init(&info)) { vkDestroyRenderPass(g_vk.device, g_pass, nullptr); g_pass = VK_NULL_HANDLE; return false; }
  g_backend = true;
  g_format = format;
  return true;
}

const Target *target_for(VkImage image, uint32_t w, uint32_t h, VkFormat format) {
  for (const Target &t : g_targets)
    if (t.image == image && t.w == w && t.h == h) return &t;
  Target t = {image, VK_NULL_HANDLE, VK_NULL_HANDLE, w, h};
  VkImageViewCreateInfo vi = vk_struct<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
  vi.image = image;
  vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
  vi.format = format;
  vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  if (vkCreateImageView(g_vk.device, &vi, nullptr, &t.view) != VK_SUCCESS) return nullptr;
  VkFramebufferCreateInfo fi = vk_struct<VkFramebufferCreateInfo>(VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO);
  fi.renderPass = g_pass; fi.attachmentCount = 1; fi.pAttachments = &t.view; fi.width = w; fi.height = h; fi.layers = 1;
  if (vkCreateFramebuffer(g_vk.device, &fi, nullptr, &t.fb) != VK_SUCCESS) { vkDestroyImageView(g_vk.device, t.view, nullptr); return nullptr; }
  g_targets.push_back(t);
  return &g_targets.back();
}

void barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to) {
  VkImageMemoryBarrier b = vk_struct<VkImageMemoryBarrier>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER);
  b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
  b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
  b.oldLayout = from; b.newLayout = to;
  b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  b.image = image;
  b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
}

// A shot is rare and the frames in flight are unknown: wait for the device, then the copy is surely done.
void write_pending_shot() {
  if (!g_shot.pending) return;
  vkDeviceWaitIdle(g_vk.device);
  g_shot.pending = false;
  bool ok = ov::write_bmp(g_shot.path.c_str(), (int)g_shot.w, (int)g_shot.h, (const uint8_t *)g_shot.map, g_shot.rgba);
  std::fprintf(stderr, "[overlay] shot %s %s\n", g_shot.path.c_str(), ok ? "written" : "FAILED");
}

void drop_shot_buffer() {
  write_pending_shot();
  if (g_shot.buffer) vkDeviceWaitIdle(g_vk.device);
  if (g_shot.buffer) { vkDestroyBuffer(g_vk.device, g_shot.buffer, nullptr); vkFreeMemory(g_vk.device, g_shot.memory, nullptr); }
  g_shot = Shot();
}

bool ensure_shot_buffer(uint32_t w, uint32_t h) {
  VkDeviceSize size = (VkDeviceSize)w * h * 4;
  if (g_shot.buffer && g_shot.size >= size) return true;
  drop_shot_buffer();
  VkBufferCreateInfo bi = vk_struct<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
  bi.size = size; bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  if (vkCreateBuffer(g_vk.device, &bi, nullptr, &g_shot.buffer) != VK_SUCCESS) return false;
  VkMemoryRequirements req;
  vkGetBufferMemoryRequirements(g_vk.device, g_shot.buffer, &req);
  VkPhysicalDeviceMemoryProperties mem;
  vkGetPhysicalDeviceMemoryProperties(g_vk.physical_device, &mem);
  uint32_t type = UINT32_MAX;
  const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  for (uint32_t i = 0; i < mem.memoryTypeCount && type == UINT32_MAX; i++)
    if ((req.memoryTypeBits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & want) == want) type = i;
  VkMemoryAllocateInfo ai = vk_struct<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
  ai.allocationSize = req.size; ai.memoryTypeIndex = type;
  if (type == UINT32_MAX || vkAllocateMemory(g_vk.device, &ai, nullptr, &g_shot.memory) != VK_SUCCESS ||
      vkBindBufferMemory(g_vk.device, g_shot.buffer, g_shot.memory, 0) != VK_SUCCESS ||
      vkMapMemory(g_vk.device, g_shot.memory, 0, VK_WHOLE_SIZE, 0, &g_shot.map) != VK_SUCCESS) {
    vkDestroyBuffer(g_vk.device, g_shot.buffer, nullptr);
    g_shot = Shot();
    return false;
  }
  g_shot.size = size;
  return true;
}

// Copy the image (now in `layout`) into the shot buffer; the file is written at the next present.
void record_shot(VkCommandBuffer cmd, VkImage image, VkFormat format, uint32_t w, uint32_t h, VkImageLayout layout,
                 const std::string &path) {
  if (!ensure_shot_buffer(w, h)) return;
  VkBufferImageCopy region = {};
  region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
  region.imageExtent = {w, h, 1};
  vkCmdCopyImageToBuffer(cmd, image, layout, g_shot.buffer, 1, &region);
  VkBufferMemoryBarrier hb = vk_struct<VkBufferMemoryBarrier>(VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER);   // transfer -> host read
  hb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  hb.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
  hb.srcQueueFamilyIndex = hb.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  hb.buffer = g_shot.buffer;
  hb.size = VK_WHOLE_SIZE;
  vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &hb, 0, nullptr);
  g_shot.w = w; g_shot.h = h; g_shot.path = path; g_shot.pending = true;
  g_shot.rgba = format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R8G8B8A8_SRGB;
}

}  // namespace

extern "C" void overlay_present_vulkan(const OverlayVulkan *vk, VkCommandBuffer cmd, VkImage image, VkFormat format,
                                       uint32_t width, uint32_t height, VkImageUsageFlags usage, VkImageLayout layout) {
  if (g_failed) return;
  write_pending_shot();                                    // the last frame is done: its shot can be written
  ov::drain(ov::core_now_ms());
  std::string path;
  bool want_shot = ov::take_shot(path) && (usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
  bool open = ov::core().open && (usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
  if (!open && !want_shot) return;

  if (!g_loaded) {
    g_vk = *vk;
    if (!load_functions() || !ov::imgui_draw_init()) {
      std::fprintf(stderr, "[overlay] could not start the Vulkan backend; the menu is off\n");
      g_failed = true;
      return;
    }
    g_loaded = true;
  }
  VkImageLayout now = layout;
  if (open && ensure_backend(format)) {
    const Target *t = target_for(image, width, height, format);
    if (t) {
      barrier(cmd, image, now, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
      ImGui_ImplVulkan_NewFrame();
      ov::Draw &draw = ov::imgui_draw_begin((float)width, (float)height);
      ov::draw_menu(draw, (float)width, (float)height);
      ImDrawData *data = (ImDrawData *)ov::imgui_draw_end();
      VkRenderPassBeginInfo bi = vk_struct<VkRenderPassBeginInfo>(VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO);
      bi.renderPass = g_pass; bi.framebuffer = t->fb; bi.renderArea = {{0, 0}, {width, height}};
      vkCmdBeginRenderPass(cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
      ImGui_ImplVulkan_RenderDrawData(data, cmd);
      vkCmdEndRenderPass(cmd);
      now = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
  }
  if (want_shot) {
    barrier(cmd, image, now, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    now = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    record_shot(cmd, image, format, width, height, now, path);
  }
  if (now != layout) barrier(cmd, image, now, layout);     // the renderer finds the image as it left it
}

extern "C" void overlay_vulkan_swapchain_gone(void) {
  if (!g_loaded) return;
  write_pending_shot();
  drop_targets();
}
