#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <vulkan/vulkan.h>
#include "Material.h"
#include "Utilities.h"

class VulkanDevice;
class DescriptorManager;

class TextureManager {
public:
  TextureManager() = default;
  ~TextureManager() = default;

  TextureManager(const TextureManager &) = delete;
  TextureManager &operator=(const TextureManager &) = delete;

  void init(const VulkanDevice &device, VkPipelineCache pipelineCache);
  void cleanup(VkDevice logicalDevice, VmaAllocator allocator);

  // Loads one albedo texture as a material and returns its texture index.
  int loadTexture(const std::string &filename, const VulkanDevice &device,
                  DescriptorManager &descriptorManager);

  Material loadMaterial(const std::string &albedoFilename,
                        const std::string &normalFilename,
                        const std::string &metallicFilename,
                        const std::string &roughnessFilename,
                        const std::string &aoFilename,
                        const VulkanDevice &device,
                        DescriptorManager &descriptorManager);

  // The same, its albedo's alpha taken from a separate grey opacity image:
  // foliage cut out the way Megascans ships it (step F5). The merged image
  // is cached under both names, so the next plant using the pair reuses it.
  Material loadMaterialWithOpacity(const std::string &albedoFilename,
                                   const std::string &opacityFilename,
                                   const std::string &normalFilename,
                                   const std::string &metallicFilename,
                                   const std::string &roughnessFilename,
                                   const std::string &aoFilename,
                                   const VulkanDevice &device,
                                   DescriptorManager &descriptorManager);

  // A material whose albedo is an image file's bytes in memory (a texture
  // embedded in a model file: PNG or JPEG), cached under key; the other maps
  // are the flat defaults. Without usable bytes the albedo is plain white.
  Material loadMaterialFromMemory(const std::string &key,
                                  const std::vector<unsigned char> &bytes,
                                  const VulkanDevice &device,
                                  DescriptorManager &descriptorManager);

  int loadSkybox(const std::string &filename, const VulkanDevice &device,
                 DescriptorManager &descriptorManager);

  void setModelDirectory(const std::string &dir) { modelBaseDirectory = dir; }

  // IBL: generates irradiance + prefiltered env maps from the loaded skybox cubemap.
  // Must be called after loadSkybox(). Returns the raw image index in textureImages[].
  int createIrradianceMap(int skyboxImageIndex, const VulkanDevice &device);
  int createPrefilteredEnvMap(int skyboxImageIndex, const VulkanDevice &device);
  int loadBrdfLut(const VulkanDevice &device);
  int createSsaoNoiseTexture(const VulkanDevice &device);

  VkImageView getImageView(int index) const { return textureImageViews[index].get(); }
  VkSampler   getTextureSampler() const { return textureSampler; }
  VkSampler   getSkyboxSampler()  const { return skyboxSampler; }

  // Whether a texture's alpha cuts holes (more than 0.5% of texels under
  // half): a model format without an alpha mode (FBX, OBJ) uses it as masked.
  bool cutsHoles(int textureId) const { return cutoutTextures.contains(textureId); }

private:
  std::unordered_set<int> cutoutTextures;
  VkSampler textureSampler = VK_NULL_HANDLE;
  VkSampler skyboxSampler  = VK_NULL_HANDLE;

  std::vector<AllocatedImage>  textureImages;
  std::vector<ImageViewHandle> textureImageViews;

  std::unordered_map<std::string, int> textureMap;
  // Materials whose textures are already registered in the bindless array.
  std::unordered_set<std::string> registeredMaterials;
  std::unordered_map<std::string, int> skyboxMap;

  void createTextureSampler(VkDevice logicalDevice, VkPhysicalDevice physicalDevice);
  void createSkyboxSampler(VkDevice logicalDevice, VkPhysicalDevice physicalDevice);

  int  getOrCreateTexture(const std::string &filename, const VulkanDevice &device);
  int  getOrCreateFlatTexture(const std::string &cacheKey, uint8_t r, uint8_t g, uint8_t b, uint8_t a, const VulkanDevice &device);
  int  createTextureImage(const std::string &filename,
                          const std::string &cacheKey,
                          const VulkanDevice &device);
  // shareWithCompute: CONCURRENT graphics+compute sharing for textures the
  // dedicated compute queue samples (e.g. SSAO noise).
  int  createTextureImageFromPixels(const std::string &cacheKey,
                                    const unsigned char *pixels, int width,
                                    int height, const VulkanDevice &device,
                                    bool shareWithCompute = false);
  unsigned char *loadTextureFile(const std::string &filename, int *width,
                                 int *height, VkDeviceSize *imageSize);
  std::string resolveTexturePath(const std::string &filename) const;
  std::string normalizeTextureKey(const std::string &filename) const;
  int createHdrCubemap(const std::string &filename, const VulkanDevice &device,
                       uint32_t faceSize);

  std::string modelBaseDirectory;  // set before loading each model's materials

  // GPU compute IBL precomputation
  VkPipeline            irradiancePipeline = VK_NULL_HANDLE;
  VkPipeline            prefilterPipeline  = VK_NULL_HANDLE;
  VkPipelineLayout      computeLayout      = VK_NULL_HANDLE;
  VkDescriptorSetLayout computeSetLayout   = VK_NULL_HANDLE;
  VkDescriptorPool      computePool        = VK_NULL_HANDLE;

  void createComputePipelines(const VulkanDevice &device,
                              VkPipelineCache pipelineCache);
  void destroyComputePipelines(VkDevice device);
  int  dispatchIrradianceCompute(int srcImageIndex, const VulkanDevice &device);
  int  dispatchPrefilterCompute(int srcImageIndex, const VulkanDevice &device);
};
