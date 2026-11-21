#include "ModelManager.h"

#include "Megascans.h"

#include "ScenePhysics.h"
#include "TextureManager.h"
#include "VulkanDevice.h"

#include <assimp/Importer.hpp>
#include <assimp/config.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <limits>
#include <spdlog/spdlog.h>
#include <stdexcept>

int ModelManager::loadModel(const std::string &modelFile,
                            const VulkanDevice &device,
                            TextureManager &textureManager,
                            DescriptorManager &descriptorManager) {
  // Check cache
  auto it = modelMap.find(modelFile);
  if (it != modelMap.end()) {
    return it->second;
  }

  Assimp::Importer importer;
  const aiScene *scene = nullptr;

  std::vector<std::string> candidatePaths;
  candidatePaths.push_back(modelFile);

  const std::filesystem::path inputPath(modelFile);
  if (!inputPath.is_absolute()) {
    candidatePaths.push_back(
        (std::filesystem::path("..") / inputPath).string());
  }

  // A Megascans folder, or one of its variants ("folder#B").
  {
    const size_t hash = modelFile.rfind('#');
    const std::string folderName = hash == std::string::npos ? modelFile : modelFile.substr(0, hash);
    const int variant =
        hash == std::string::npos || hash + 1 >= modelFile.size() ? 0 : megascansVariant(modelFile[hash + 1]);
    for (const std::filesystem::path folder :
         {std::filesystem::path(folderName), std::filesystem::path("..") / folderName})
      if (std::filesystem::is_directory(folder))
        return loadMegascans(modelFile, folder, variant, device, textureManager,
                             descriptorManager);
  }

  // Lines and points (wire helpers, OBJ `l` elements) are dropped: every
  // index buffer here is triangles, and meshoptimizer asserts on anything
  // else.
  importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE,
                              aiPrimitiveType_LINE | aiPrimitiveType_POINT);
  for (const std::string &path : candidatePaths) {
    scene = importer.ReadFile(path, aiProcess_Triangulate | aiProcess_FlipUVs |
                                        aiProcess_SortByPType |
                                        aiProcess_JoinIdenticalVertices |
                                        aiProcess_GenSmoothNormals |
                                        aiProcess_CalcTangentSpace);
    if (scene && !(scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) &&
        scene->mRootNode) {
      break;
    }
  }

  if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE ||
      !scene->mRootNode) {
    throw std::runtime_error("Failed to load model: " +
                             std::string(importer.GetErrorString()));
  }

  // Tell TextureManager where this model lives so it can find textures
  // that sit next to the model file (common for glTF)
  for (const std::string &path : candidatePaths) {
    if (std::filesystem::exists(path)) {
      textureManager.setModelDirectory(
          std::filesystem::path(path).parent_path().string());
      break;
    }
  }

  std::string extension = inputPath.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  const bool gltf = extension == ".gltf" || extension == ".glb";

  // get vector of all materials with 1:1 id placement
  std::vector<MaterialTextureNames> textureNames =
      MeshModel::LoadMaterials(scene);

  // conversion from material list id to Material
  std::vector<Material> materials(textureNames.size());

  for (size_t i = 0; i < textureNames.size(); i++) {
    materials[i] = textureManager.loadMaterial(
        textureNames[i].albedo, textureNames[i].normal,
        textureNames[i].metallic, textureNames[i].roughness, textureNames[i].ao,
        device, descriptorManager);
    materials[i].doubleSided = textureNames[i].doubleSided;
    materials[i].isCloth     = textureNames[i].isCloth;
    materials[i].alphaMasked = textureNames[i].alphaMasked;
    materials[i].alphaBlended = textureNames[i].alphaBlended;
    materials[i].alphaCutoff = textureNames[i].alphaCutoff;
    // Formats without glTF's alpha mode: an albedo whose alpha cuts holes
    // is a cutout (leaves, railings), seen from both sides.
    if (!gltf && !materials[i].alphaBlended &&
        textureManager.cutsHoles(materials[i].albedoTextureId)) {
      materials[i].alphaMasked = true;
      materials[i].doubleSided = true;
    }
  }

  std::vector<Mesh> modelMeshes = MeshModel::LoadNode(
      device.getAllocator(), device.getLogicalDevice(),
      device.getGraphicsQueue(), device.getGraphicsCommandPool(),
      scene->mRootNode, scene, materials, aiMatrix4x4());

  MeshModel meshModel = MeshModel(std::move(modelMeshes));
  models.push_back(std::move(meshModel));

  int id = models.size() - 1;
  modelMap[modelFile] = id;
  return id;
}

int ModelManager::createModel(const std::string &key, MeshData mesh,
                              bool withLods, bool worldGrid,
                              const VulkanDevice &device,
                              TextureManager &textureManager,
                              DescriptorManager &descriptorManager) {
  if (int id = findModel(key); id >= 0)
    return id;
  // Empty names give the default material: white albedo (the shape's vertex
  // colour tints it), flat normal, roughness 1, metallic 0.
  Material material = textureManager.loadMaterial("", "", "", "", "", device,
                                                  descriptorManager);
  material.worldGrid = worldGrid;
  Mesh newMesh(device.getAllocator(), device.getLogicalDevice(),
               device.getGraphicsQueue(), device.getGraphicsCommandPool(),
               &mesh.vertices, &mesh.indices, material);
  if (withLods)
    newMesh.generateLods(device.getGraphicsQueue(),
                         device.getGraphicsCommandPool());
  std::vector<Mesh> meshes;
  meshes.push_back(std::move(newMesh));
  models.emplace_back(std::move(meshes));

  const int id = static_cast<int>(models.size()) - 1;
  modelMap[key] = id;
  return id;
}

int ModelManager::createModel(const std::string &key, std::vector<MeshData> meshes,
                              const std::vector<Material> &materials,
                              const VulkanDevice &device) {
  if (int id = findModel(key); id >= 0)
    return id;
  if (meshes.empty() || meshes.size() != materials.size())
    throw std::runtime_error("A model needs one material for each of its meshes");
  std::vector<Mesh> built;
  built.reserve(meshes.size());
  for (size_t i = 0; i < meshes.size(); ++i)
    built.emplace_back(device.getAllocator(), device.getLogicalDevice(),
                       device.getGraphicsQueue(), device.getGraphicsCommandPool(),
                       &meshes[i].vertices, &meshes[i].indices, materials[i]);
  models.emplace_back(std::move(built));
  const int id = static_cast<int>(models.size()) - 1;
  modelMap[key] = id;
  return id;
}

std::shared_ptr<const PhysicsMeshParts>
ModelManager::collisionParts(int modelId) {
  const MeshModel *model = getModel(modelId);
  if (!model)
    return nullptr;
  if (collisionCache.size() < models.size())
    collisionCache.resize(models.size());
  std::shared_ptr<const PhysicsMeshParts> &cached = collisionCache[modelId];
  if (cached)
    return cached;
  // From full detail (LOD 0), in model space: loading already baked the
  // node transforms into the vertices. Cut down to 2,000 triangles a part:
  // the 134,000 of the Poly Haven boulder made each physics step take 5 to
  // 6 ms while a rock settled on it (2026-11-04).
  constexpr size_t kMaxCollisionTriangles = 2000;
  auto parts = std::make_shared<PhysicsMeshParts>();
  for (size_t i = 0; i < model->getMeshCount(); ++i) {
    const Mesh *mesh = model->getMesh(i);
    PhysicsMeshPart part;
    part.positions.reserve(mesh->getCpuVertices().size());
    for (const Vertex &vertex : mesh->getCpuVertices())
      part.positions.push_back(vertex.pos);
    part.indices = mesh->getCpuIndices(0);
    parts->parts.push_back(
        simplifiedForCollision(part, kMaxCollisionTriangles));
  }
  cached = parts;
  return cached;
}

std::optional<ModelManager::Bounds> ModelManager::localBounds(int modelId) {
  const MeshModel *model = getModel(modelId);
  if (!model)
    return std::nullopt;
  if (boundsCache.size() < models.size())
    boundsCache.resize(models.size());
  std::optional<Bounds> &cached = boundsCache[modelId];
  if (cached)
    return cached;
  Bounds bounds{glm::vec3(std::numeric_limits<float>::max()),
                glm::vec3(std::numeric_limits<float>::lowest())};
  for (size_t i = 0; i < model->getMeshCount(); ++i)
    for (const Vertex &vertex : model->getMesh(i)->getCpuVertices()) {
      bounds.min = glm::min(bounds.min, vertex.pos);
      bounds.max = glm::max(bounds.max, vertex.pos);
    }
  if (bounds.min.x > bounds.max.x)
    return std::nullopt; // no vertices
  cached = bounds;
  return cached;
}

int ModelManager::findModel(const std::string &key) const {
  auto it = modelMap.find(key);
  return it == modelMap.end() ? -1 : it->second;
}

void ModelManager::cleanup() {
  for (auto &model : models) {
    model.destroyMeshModel();
  }
  models.clear();
  modelMap.clear();
  collisionCache.clear();
  boundsCache.clear();
}

bool ModelManager::updateModelVertices(int modelId, const std::vector<Vertex> &vertices) {
  MeshModel *model = getModel(modelId);
  if (!model || !model->updateMeshVertices(0, vertices))
    return false;
  if (modelId < static_cast<int>(collisionCache.size()))
    collisionCache[modelId].reset();
  if (modelId < static_cast<int>(boundsCache.size()))
    boundsCache[modelId].reset();
  return true;
}

MeshModel *ModelManager::getModel(int modelId) {
  if (modelId < 0 || modelId >= models.size()) {
    return nullptr;
  }
  return &models[modelId];
}

namespace {

// Every triangle of every mesh in the file, its nodes' transforms baked in,
// appended to vertices and indices (indices offset to where they land).
void appendScene(const aiScene *scene, const aiNode *node, const aiMatrix4x4 &parent,
                 std::vector<Vertex> &vertices, std::vector<uint32_t> &indices) {
  const aiMatrix4x4 transform = parent * node->mTransformation;
  aiMatrix3x3 linear(transform);
  aiMatrix3x3 normalMatrix = linear;
  normalMatrix.Inverse().Transpose();
  const auto unit = [](const aiVector3D &v, glm::vec3 fallback) {
    const float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return l > 1e-6f ? glm::vec3(v.x, v.y, v.z) / l : fallback;
  };
  for (unsigned m = 0; m < node->mNumMeshes; ++m) {
    const aiMesh *mesh = scene->mMeshes[node->mMeshes[m]];
    const uint32_t first = static_cast<uint32_t>(vertices.size());
    for (unsigned i = 0; i < mesh->mNumVertices; ++i) {
      Vertex v{};
      const aiVector3D p = transform * mesh->mVertices[i];
      v.pos = {p.x, p.y, p.z};
      v.col = {1.0f, 1.0f, 1.0f};
      v.tex = mesh->mTextureCoords[0]
                  ? glm::vec2(mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y)
                  : glm::vec2(0.0f);
      v.normal = mesh->HasNormals() ? unit(normalMatrix * mesh->mNormals[i], {0, 1, 0})
                                    : glm::vec3(0, 1, 0);
      v.tangent = mesh->HasTangentsAndBitangents() ? unit(linear * mesh->mTangents[i], {1, 0, 0})
                                                   : glm::vec3(1, 0, 0);
      v.bitangent = mesh->HasTangentsAndBitangents()
                        ? unit(linear * mesh->mBitangents[i], {0, 0, 1})
                        : glm::vec3(0, 0, 1);
      vertices.push_back(v);
    }
    for (unsigned f = 0; f < mesh->mNumFaces; ++f)
      if (mesh->mFaces[f].mNumIndices == 3)
        for (int k = 0; k < 3; ++k)
          indices.push_back(first + mesh->mFaces[f].mIndices[k]);
  }
  for (unsigned c = 0; c < node->mNumChildren; ++c)
    appendScene(scene, node->mChildren[c], transform, vertices, indices);
}

} // namespace

int ModelManager::loadMegascans(const std::string &key, const std::filesystem::path &folder,
                                int variant, const VulkanDevice &device,
                                TextureManager &textureManager,
                                DescriptorManager &descriptorManager) {
  std::vector<std::string> names;
  for (const auto &entry : std::filesystem::directory_iterator(folder))
    if (entry.is_regular_file())
      names.push_back(entry.path().filename().string());
  const MegascansAsset asset = readMegascansFiles(names);
  if (asset.variants.empty())
    throw std::runtime_error("No model in the Megascans folder " + folder.string());
  const std::vector<std::string> &lodFiles =
      asset.variants[static_cast<size_t>(std::clamp(variant, 0, static_cast<int>(asset.variants.size()) - 1))];

  // The material, from the folder's maps (a plant's cut out by its opacity,
  // both sides drawn). Megascans' roughness and AO are grey: the shader
  // reads roughness from green and AO from red, which a grey has too.
  textureManager.setModelDirectory(folder.string());
  const auto at = [&](const std::string &name) { return name.empty() ? name : (folder / name).string(); };
  const MegascansMaps &maps = asset.maps;
  Material material =
      asset.foliage()
          ? textureManager.loadMaterialWithOpacity(at(maps.albedo), at(maps.opacity), at(maps.normal),
                                                   "", at(maps.roughness), at(maps.ao), device,
                                                   descriptorManager)
          : textureManager.loadMaterial(at(maps.albedo), at(maps.normal), "", at(maps.roughness),
                                        at(maps.ao), device, descriptorManager);
  if (asset.foliage()) {
    material.alphaMasked = true;
    material.doubleSided = true;
    material.alphaCutoff = 0.5f; // its opacity stretched to white (loadMaterialWithOpacity)
  }

  // Each LOD file in turn, Megascans' units (centimetres, by the sizes in
  // its own metadata: the castle wall reads 303 x 145 x 72 against 3.03 x
  // 1.45 x 0.72 m) turned to metres. assimp's FBX_CONVERT_TO_M left them as
  // they were.
  // A plant's last LOD is a billboard drawn with a different atlas: left
  // out (anything that far is faded out or past the fog).
  std::vector<Vertex> vertices;
  std::vector<std::vector<uint32_t>> lods;
  for (const std::string &file : lodFiles) {
    Assimp::Importer importer;
    importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE, aiPrimitiveType_LINE | aiPrimitiveType_POINT);
    const aiScene *scene = importer.ReadFile(
        (folder / file).string(), aiProcess_Triangulate | aiProcess_FlipUVs | aiProcess_SortByPType |
                                      aiProcess_JoinIdenticalVertices | aiProcess_GenSmoothNormals |
                                      aiProcess_CalcTangentSpace);
    if (!scene || !scene->mRootNode || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE)) {
      spdlog::warn("Megascans {}: couldn't read {}: {}", folder.string(), file, importer.GetErrorString());
      continue;
    }
    std::vector<uint32_t> indices;
    aiMatrix4x4 toMetres;
    aiMatrix4x4::Scaling(aiVector3D(0.01f), toMetres);
    appendScene(scene, scene->mRootNode, toMetres, vertices, indices);
    if (asset.foliage() && !lods.empty() && indices.size() <= 12 * 3)
      break; // the billboard
    lods.push_back(std::move(indices));
  }
  if (lods.empty() || lods.front().empty())
    throw std::runtime_error("Nothing to draw in the Megascans folder " + folder.string());

  std::vector<uint32_t> base = lods.front();
  Mesh mesh(device.getAllocator(), device.getLogicalDevice(), device.getGraphicsQueue(),
            device.getGraphicsCommandPool(), &vertices, &base, material);
  if (lods.size() == 1) {
    mesh.generateLods(device.getGraphicsQueue(), device.getGraphicsCommandPool());
  } else {
    // Its own LODs; the last one again for the farthest if it has only two.
    for (size_t i = 1; i < 3; ++i) {
      std::vector<uint32_t> lod = lods[std::min(i, lods.size() - 1)];
      mesh.addLod(device.getAllocator(), device.getLogicalDevice(), device.getGraphicsQueue(),
                  device.getGraphicsCommandPool(), &lod);
    }
  }
  glm::vec3 lo(1e30f), hi(-1e30f);
  for (uint32_t i : lods.front()) {
    lo = glm::min(lo, vertices[i].pos);
    hi = glm::max(hi, vertices[i].pos);
  }
  spdlog::info("Megascans {}: {} LODs, {} triangles at the closest, {:.2f} x {:.2f} x {:.2f} m{}",
               folder.filename().string(), lods.size(), lods.front().size() / 3, hi.x - lo.x,
               hi.y - lo.y, hi.z - lo.z, asset.foliage() ? ", cut out" : "");
  std::vector<Mesh> meshes;
  meshes.push_back(std::move(mesh));
  models.emplace_back(std::move(meshes));
  const int id = static_cast<int>(models.size()) - 1;
  modelMap[key] = id;
  return id;
}
