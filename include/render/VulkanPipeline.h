#pragma once

#include "DescriptorManager.h"
#include <vector>
#include <vulkan/vulkan.h>

class VulkanPipeline {
public:
  VulkanPipeline() = default;
  ~VulkanPipeline() = default;

  VulkanPipeline(const VulkanPipeline &) = delete;
  VulkanPipeline &operator=(const VulkanPipeline &) = delete;

  // gBufferPass    : geometry pass (shader.vert + shader.frag → 3 MRT outputs)
  // litPass        : single-subpass PBR + IBL + FXAA + fog → litBuffer
  // compositionPass: 2-subpass pass: (0) SSR composite → colorBuffer, (1) ACES → swapchain
  // shadowPass     : depth-only (unchanged)
  void createPipelines(VkDevice device, VkRenderPass gBufferPass,
                       VkRenderPass litPass, VkRenderPass compositionPass,
                       VkRenderPass shadowPass, VkRenderPass ssgiPass,
                       VkExtent2D extent, VkPipelineCache pipelineCache,
                       const DescriptorManager &descriptors);
  void cleanup(VkDevice device);

  VkPipeline getGraphicsPipeline() const { return graphicsPipeline; }
  VkPipelineLayout getGraphicsLayout() const { return pipelineLayout; }
  VkPipeline getInstancedPipeline() const { return instancedPipeline; }
  VkPipelineLayout getInstancedLayout() const {
    return instancedPipelineLayout;
  }
  VkPipeline getLitPipeline() const { return litPipeline; }
  VkPipelineLayout getLitLayout() const { return litPipelineLayout; }
  VkPipeline getTransparentPipeline() const { return transparentPipeline; }
  VkPipelineLayout getTransparentLayout() const {
    return transparentPipelineLayout;
  }
  VkPipeline getTransparentInstancedPipeline() const {
    return transparentInstancedPipeline;
  }
  VkPipelineLayout getTransparentInstancedLayout() const {
    return transparentInstancedPipelineLayout;
  }
  VkPipeline getSsgiPipeline() const { return ssgiPipeline; }
  VkPipelineLayout getSsgiLayout() const { return ssgiPipelineLayout; }
  // "Deferred" handle now drives the SSR composite stage (composition subpass 0).
  VkPipeline getDeferredPipeline() const { return deferredPipeline; }
  VkPipelineLayout getDeferredLayout() const { return deferredPipelineLayout; }
  VkPipeline getSecondPipeline() const { return secondPipeline; }
  VkPipelineLayout getSecondLayout() const { return secondPipelineLayout; }
  // Shadow casters: cutouts (leaves, railings) test their texture's alpha,
  // solid ones write depth with no fragment shader.
  VkPipeline getShadowPipeline(bool cutout) const {
    return cutout ? shadowPipeline : shadowSolidPipeline;
  }
  // The same layout, for instanced groups (a transform per instance).
  VkPipeline getShadowInstancedPipeline(bool cutout) const {
    return cutout ? shadowInstancedPipeline : shadowInstancedSolidPipeline;
  }
  VkPipelineLayout getShadowLayout() const { return shadowPipelineLayout; }

private:
  VkPipeline graphicsPipeline = VK_NULL_HANDLE;
  VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
  VkPipeline instancedPipeline = VK_NULL_HANDLE;
  VkPipelineLayout instancedPipelineLayout = VK_NULL_HANDLE;
  VkPipeline litPipeline = VK_NULL_HANDLE;
  VkPipelineLayout litPipelineLayout = VK_NULL_HANDLE;
  VkPipeline transparentPipeline = VK_NULL_HANDLE;
  VkPipelineLayout transparentPipelineLayout = VK_NULL_HANDLE;
  VkPipeline transparentInstancedPipeline = VK_NULL_HANDLE;
  VkPipelineLayout transparentInstancedPipelineLayout = VK_NULL_HANDLE;
  VkPipeline ssgiPipeline = VK_NULL_HANDLE;
  VkPipelineLayout ssgiPipelineLayout = VK_NULL_HANDLE;
  VkPipeline deferredPipeline = VK_NULL_HANDLE;
  VkPipelineLayout deferredPipelineLayout = VK_NULL_HANDLE;
  VkPipeline secondPipeline = VK_NULL_HANDLE;
  VkPipelineLayout secondPipelineLayout = VK_NULL_HANDLE;
  VkPipeline shadowPipeline = VK_NULL_HANDLE;
  VkPipeline shadowSolidPipeline = VK_NULL_HANDLE;
  VkPipeline shadowInstancedPipeline = VK_NULL_HANDLE;
  VkPipeline shadowInstancedSolidPipeline = VK_NULL_HANDLE;
  VkPipelineLayout shadowPipelineLayout = VK_NULL_HANDLE;

  VkShaderModule createShaderModule(VkDevice device,
                                    const std::vector<char> &code);
};
