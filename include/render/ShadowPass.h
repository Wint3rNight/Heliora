#pragma once

#include "DescriptorManager.h"
#include "ModelManager.h"
#include "SceneNode.h"
#include "Utilities.h"
#include "VulkanDevice.h"
#include "VulkanPipeline.h"

#include <glm/glm.hpp>
#include <vector>
#include <vulkan/vulkan.h>

// An instanced group that casts a shadow this frame (the forest's trees, the
// grass near the camera): its mesh at the LOD it's drawn at, its instance
// buffer, and the sphere around all of it.
struct ShadowInstancedCaster {
  const Mesh *mesh = nullptr;
  VkBuffer instances = VK_NULL_HANDLE;
  uint32_t count = 0;
  int lod = 0;
  glm::vec3 center{0.0f};
  float radius = 0.0f;
};

class ShadowPass {
public:
  void create(VulkanDevice &device, VkRenderPass renderPass,
              VkFormat depthFormat);
  void cleanup();

  void updateLightSpaceMatrices(SceneUniformBuffer &sceneUbo, float csmFar,
                                float drawDistance);
  void updatePointShadowMatrices(SceneUniformBuffer &sceneUbo);

  // Both draw the frame's opaque meshes (VulkanRenderer::frameMeshes). With
  // cullShadowCasters, each cascade or cube face skips the meshes outside its
  // clip volume.
  // The cascades also take the instanced casters, each where its sphere
  // reaches.
  void recordCsm(VkCommandBuffer cmd, const std::vector<MeshInstance> &meshes,
                 const std::vector<ShadowInstancedCaster> &instanced,
                 const VulkanPipeline &pipeline,
                 const DescriptorManager &descriptorManager,
                 const SceneUniformBuffer &sceneUbo, bool frontFaceCull,
                 bool cullShadowCasters);
  void recordPoint(VkCommandBuffer cmd, const std::vector<MeshInstance> &meshes,
                   const VulkanPipeline &pipeline,
                   const DescriptorManager &descriptorManager,
                   bool frontFaceCull, bool cullShadowCasters);

  VkImageView csmView() const { return csmArrayView.get(); }
  VkImageView pointCubeView() const { return pointShadowCubeView.get(); }
  VkSampler pointSampler() const { return shadowSampler; }
  VkSampler csmSampler() const { return csmShadowSampler; }

private:
  void drawCasters(VkCommandBuffer cmd, const std::vector<MeshInstance> &meshes,
                   const glm::vec4 *planes, const glm::mat4 &lightMatrix,
                   const VulkanPipeline &pipeline, VkCullModeFlags defaultCull);

  VulkanDevice *device = nullptr;
  VkRenderPass renderPass = VK_NULL_HANDLE;
  VkFormat depthFormat = VK_FORMAT_UNDEFINED;

  AllocatedImage csmDepthImage;
  ImageViewHandle csmArrayView;
  std::vector<ImageViewHandle> csmLayerViews;
  std::vector<VkFramebuffer> csmFramebuffers;
  VkSampler shadowSampler = VK_NULL_HANDLE;
  VkSampler csmShadowSampler = VK_NULL_HANDLE;

  AllocatedImage pointShadowDepthImage;
  ImageViewHandle pointShadowCubeView;
  std::vector<ImageViewHandle> pointShadowFaceViews;
  std::vector<VkFramebuffer> pointShadowFramebuffers;
  std::vector<glm::mat4> pointShadowMatrices;
};
