#pragma once

#include "Model.h"
#include "PhysicsWorld.h"
#include "PrimitiveMesh.h"
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class VulkanDevice;
class TextureManager;
class DescriptorManager;

class ModelManager {
public:
  ModelManager() = default;
  ~ModelManager() = default;

  // Non-copyable
  ModelManager(const ModelManager &) = delete;
  ModelManager &operator=(const ModelManager &) = delete;

  // Loads a model file and returns its unique ID. Returns cached ID if already
  // loaded. A folder is a Megascans asset (Megascans.h), "folder#B" its
  // second variant: its LOD files stacked into one mesh, each LOD a range of
  // its vertices, its material from the folder's maps.
  int loadModel(const std::string &modelFile, const VulkanDevice &device,
                TextureManager &textureManager,
                DescriptorManager &descriptorManager);

  // A model from a generated mesh (PrimitiveMesh.h) with the default
  // material, plus the world grid if asked. key names the shape, size,
  // colour and grid; check findModel(key) first so the mesh isn't generated
  // again for a shape that's cached.
  int createModel(const std::string &key, MeshData mesh, bool withLods,
                  bool worldGrid, const VulkanDevice &device,
                  TextureManager &textureManager,
                  DescriptorManager &descriptorManager);
  // A model of several meshes, each with its own material, no LODs (a
  // skinned character, one mesh per material).
  int createModel(const std::string &key, std::vector<MeshData> meshes,
                  const std::vector<Material> &materials, const VulkanDevice &device);
  // -1 if nothing has been loaded or created under this key.
  int findModel(const std::string &key) const;

  void cleanup();

  MeshModel *getModel(int modelId);
  // A generated model's mesh rewritten in place, the same vertex count, in
  // the open upload batch (Mesh::updateVertices). Its cached collision
  // parts and bounds are dropped.
  bool updateModelVertices(int modelId, const std::vector<Vertex> &vertices);

  // The model's vertex positions and triangles, one part per mesh, for a
  // physics collider. Built the first time it's asked for, then shared.
  std::shared_ptr<const PhysicsMeshParts> collisionParts(int modelId);

  // The box around all of the model's vertices, in model space, for the
  // editor's selection outline. Built the first time it's asked for.
  struct Bounds {
    glm::vec3 min;
    glm::vec3 max;
  };
  std::optional<Bounds> localBounds(int modelId);

private:
  int loadMegascans(const std::string &key, const std::filesystem::path &folder, int variant,
                    const VulkanDevice &device, TextureManager &textureManager,
                    DescriptorManager &descriptorManager);
  std::vector<MeshModel> models;
  std::unordered_map<std::string, int> modelMap;
  std::vector<std::shared_ptr<const PhysicsMeshParts>> collisionCache;
  std::vector<std::optional<Bounds>> boundsCache;
};
