#include "Model.h"
#include <assimp/GltfMaterial.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <glm/glm.hpp>
#include <iterator>
#include <meshoptimizer.h>
#include <spdlog/spdlog.h>
#include <stdexcept>

// =============================================================================
// Mesh Implementation
// =============================================================================

Mesh::Mesh()
    : allocator(VK_NULL_HANDLE), device(VK_NULL_HANDLE), vertexCount(0),
      indexCount(0) {}

Mesh::Mesh(VmaAllocator newAllocator, VkDevice newDevice, VkQueue transferQueue,
           VkCommandPool transferCommandPool, std::vector<Vertex> *vertices,
           std::vector<uint32_t> *indices, Material newMaterial) {
  vertexCount = vertices->size();
  indexCount = indices->size();
  cpuVertices = *vertices;
  cpuIndices = *indices;
  allocator = newAllocator;
  device = newDevice;
  material = newMaterial;

  if (!vertices->empty()) {
    glm::vec3 center(0.0f);
    for (const Vertex &v : *vertices)
      center += v.pos;
    center /= static_cast<float>(vertices->size());
    float radius = 0.0f;
    for (const Vertex &v : *vertices)
      radius = glm::max(radius, glm::length(v.pos - center));
    boundingCenter = center;
    boundingRadius = radius;
  }

  createVertexBuffer(transferQueue, transferCommandPool, vertices);
  createIndexBuffer(transferQueue, transferCommandPool, indices);
}

void MeshModel::setBoundingSphere(glm::vec3 center, float radius) {
  boundingCenter = center;
  boundingRadius = radius;
  for (Mesh &mesh : meshList) {
    mesh.boundingCenter = center;
    mesh.boundingRadius = radius;
  }
}

bool MeshModel::updateMeshVertices(size_t meshIndex, const std::vector<Vertex> &vertices) {
  return meshIndex < meshList.size() && meshList[meshIndex].updateVertices(vertices);
}

bool Mesh::updateVertices(const std::vector<Vertex> &vertices) {
  if (!gUploadBatch || vertices.size() != cpuVertices.size() || vertices.empty())
    return false;
  cpuVertices = vertices;
  const VkDeviceSize size = sizeof(Vertex) * vertices.size();
  AllocatedBuffer staging;
  createBuffer(allocator, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VMA_MEMORY_USAGE_AUTO,
               VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT, &staging);
  uploadToAllocation(allocator, staging.getAllocation(), vertices.data(), size);
  gUploadBatch->copy(std::move(staging), vertexBuffer.get(), size);
  return true;
}

void Mesh::generateLods(VkQueue transferQueue,
                        VkCommandPool transferCommandPool) {
  if (cpuIndices.size() < 12)
    return;
  const float *positions = &cpuVertices[0].pos.x;
  auto simplify = [&](size_t targetCount, float maxError) {
    std::vector<uint32_t> lod(cpuIndices.size());
    lod.resize(meshopt_simplify(lod.data(), cpuIndices.data(),
                                cpuIndices.size(), positions,
                                cpuVertices.size(), sizeof(Vertex),
                                targetCount, maxError));
    return lod;
  };
  std::vector<uint32_t> lod1 = simplify(cpuIndices.size() / 2, 0.05f);
  std::vector<uint32_t> lod2 = simplify(cpuIndices.size() / 8, 0.15f);
  addLod(allocator, device, transferQueue, transferCommandPool, &lod1);
  addLod(allocator, device, transferQueue, transferCommandPool, &lod2);
}

const Material &Mesh::getMaterial() const { return material; }
int Mesh::getVertexCount() const { return vertexCount; }
VkBuffer Mesh::getVertexBuffer() const { return vertexBuffer.get(); }

int Mesh::getIndexCount(int lod) const {
  if (lod <= 0 || extraLodIndexCounts.empty())
    return indexCount;
  int i = lod - 1;
  return (i < static_cast<int>(extraLodIndexCounts.size()))
             ? extraLodIndexCounts[i]
             : indexCount;
}

VkBuffer Mesh::getIndexBuffer(int lod) const {
  if (lod <= 0 || extraLodIndexBuffers.empty())
    return indexBuffer.get();
  int i = lod - 1;
  return (i < static_cast<int>(extraLodIndexBuffers.size()))
             ? extraLodIndexBuffers[i].get()
             : indexBuffer.get();
}

const std::vector<uint32_t> &Mesh::getCpuIndices(int lod) const {
  if (lod <= 0 || extraLodCpuIndices.empty())
    return cpuIndices;
  int i = lod - 1;
  return (i < static_cast<int>(extraLodCpuIndices.size()))
             ? extraLodCpuIndices[i]
             : cpuIndices;
}

int Mesh::getLodCount() const {
  return 1 + static_cast<int>(extraLodIndexBuffers.size());
}

void Mesh::addLod(VmaAllocator newAllocator, VkDevice newDevice,
                  VkQueue transferQueue, VkCommandPool transferCommandPool,
                  std::vector<uint32_t> *indices) {
  if (indices->empty())
    return;

  VkDeviceSize bufferSize = sizeof(uint32_t) * indices->size();
  AllocatedBuffer stagingBuffer;
  createBuffer(newAllocator, bufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
               VMA_MEMORY_USAGE_AUTO,
               VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
               &stagingBuffer);

  uploadToAllocation(newAllocator, stagingBuffer.getAllocation(),
                     indices->data(), bufferSize);

  AllocatedBuffer lodBuf;
  createBuffer(newAllocator, bufferSize,
               VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                   VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
               VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, &lodBuf);
  copyBuffer(newDevice, transferQueue, transferCommandPool, stagingBuffer.get(),
             lodBuf.get(), bufferSize);

  extraLodIndexBuffers.push_back(std::move(lodBuf));
  extraLodIndexCounts.push_back(static_cast<int>(indices->size()));
  extraLodCpuIndices.push_back(*indices);
}

void Mesh::destroyBuffers() {
  vertexBuffer.reset();
  indexBuffer.reset();
  for (auto &b : extraLodIndexBuffers)
    b.reset();
  extraLodIndexBuffers.clear();
  extraLodIndexCounts.clear();
  extraLodCpuIndices.clear();
}

Mesh::~Mesh() {}

void Mesh::createVertexBuffer(VkQueue transferQueue,
                              VkCommandPool transferCommandPool,
                              std::vector<Vertex> *vertices) {
  VkDeviceSize bufferSize = sizeof(Vertex) * vertices->size();

  AllocatedBuffer stagingBuffer;
  createBuffer(allocator, bufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
               VMA_MEMORY_USAGE_AUTO,
               VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
               &stagingBuffer);

  uploadToAllocation(allocator, stagingBuffer.getAllocation(),
                     vertices->data(), bufferSize);

  // Storage too, so the skinning pass can write a skinned mesh's vertices
  // over it every frame.
  createBuffer(allocator, bufferSize,
               VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                   VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
                   VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
               VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, &vertexBuffer);

  if (gUploadBatch)
    gUploadBatch->copy(std::move(stagingBuffer), vertexBuffer.get(), bufferSize);
  else
    copyBuffer(device, transferQueue, transferCommandPool, stagingBuffer.get(),
               vertexBuffer.get(), bufferSize);
}

void Mesh::createIndexBuffer(VkQueue transferQueue,
                             VkCommandPool transferCommandPool,
                             std::vector<uint32_t> *indices) {
  VkDeviceSize bufferSize = sizeof(uint32_t) * indices->size();

  AllocatedBuffer stagingBuffer;
  createBuffer(allocator, bufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
               VMA_MEMORY_USAGE_AUTO,
               VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
               &stagingBuffer);

  uploadToAllocation(allocator, stagingBuffer.getAllocation(),
                     indices->data(), bufferSize);

  createBuffer(allocator, bufferSize,
               VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                   VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
               VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, 0, &indexBuffer);

  if (gUploadBatch)
    gUploadBatch->copy(std::move(stagingBuffer), indexBuffer.get(), bufferSize);
  else
    copyBuffer(device, transferQueue, transferCommandPool, stagingBuffer.get(),
               indexBuffer.get(), bufferSize);
}

// =============================================================================
// MeshModel Implementation
// =============================================================================

MeshModel::MeshModel() {}

MeshModel::MeshModel(std::vector<Mesh> newMeshList) {
  meshList = std::move(newMeshList);

  if (!meshList.empty()) {
    glm::vec3 center(0.0f);
    for (const Mesh &m : meshList)
      center += m.boundingCenter;
    center /= static_cast<float>(meshList.size());
    float radius = 0.0f;
    for (const Mesh &m : meshList)
      radius = glm::max(radius, glm::length(m.boundingCenter - center) +
                                    m.boundingRadius);
    boundingCenter = center;
    boundingRadius = radius;
  }
}

size_t MeshModel::getMeshCount() const { return meshList.size(); }

const Mesh *MeshModel::getMesh(size_t index) const {
  if (index >= meshList.size()) {
    throw std::runtime_error("Mesh index out of range");
  }
  return &meshList[index];
}

void MeshModel::destroyMeshModel() {
  for (auto &mesh : meshList) {
    mesh.destroyBuffers();
  }
}

namespace {
std::string filenameFromAssimpPath(const aiString &path) {
  std::string value(path.C_Str());
  size_t slash = value.find_last_of("\\/");
  if (slash != std::string::npos) {
    return value.substr(slash + 1);
  }
  return value;
}

std::string toLower(std::string value) {
  std::transform(
      value.begin(), value.end(), value.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

bool looksLikeNormalMap(const std::string &filename) {
  std::string lower = toLower(filename);
  return lower.find("_nor") != std::string::npos ||
         lower.find("normal") != std::string::npos ||
         lower.find("_nrm") != std::string::npos;
}

// True if `name` contains any cloth/fabric keyword. Matches material names
// AND texture filenames so any of (named material, named texture) is
// enough to flag the material. Sponza glTF leaves materials unnamed and
// uses GUID texture filenames, so this fires for nothing on that scene —
// the shader-side chroma heuristic still catches its banners.
bool looksLikeCloth(const std::string &name) {
  static const char *kKeywords[] = {
      "fabric", "cloth", "curtain", "banner", "drape", "linen",
      "velvet", "silk",  "wool",    "carpet", "rug",   "tapestry",
  };
  std::string lower = toLower(name);
  for (const char *kw : kKeywords) {
    if (lower.find(kw) != std::string::npos)
      return true;
  }
  return false;
}

void replaceAll(std::string &value, const std::string &from,
                const std::string &to) {
  size_t pos = 0;
  while ((pos = value.find(from, pos)) != std::string::npos) {
    value.replace(pos, from.size(), to);
    pos += to.size();
  }
}

std::string colorMapForNormalNamedDiffuse(std::string filename) {
  replaceAll(filename, "_NOR", "_COL");
  replaceAll(filename, "_nor", "_col");
  replaceAll(filename, "_NRM", "_COL");
  replaceAll(filename, "_nrm", "_col");
  replaceAll(filename, "NormalGL", "Color");
  replaceAll(filename, "NormalDX", "Color");
  replaceAll(filename, "normalgl", "color");
  replaceAll(filename, "normaldx", "color");
  replaceAll(filename, "Normal", "Color");
  replaceAll(filename, "normal", "color");
  return filename;
}
} // namespace

std::vector<MaterialTextureNames>
MeshModel::LoadMaterials(const aiScene *scene) {
  std::vector<MaterialTextureNames> textureList(scene->mNumMaterials);
  for (size_t i = 0; i < scene->mNumMaterials; i++) {
    aiMaterial *mat = scene->mMaterials[i];
    aiString path;

    // Two-sided flag — glTF doubleSided lands here via Assimp.
    int twoSided = 0;
    if (mat->Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS && twoSided)
      textureList[i].doubleSided = true;

    aiString alphaMode;
    if (mat->Get(AI_MATKEY_GLTF_ALPHAMODE, alphaMode) == AI_SUCCESS) {
      const std::string mode = toLower(alphaMode.C_Str());
      if (mode == "mask") {
        textureList[i].alphaMasked = true;
        float cutoff = 0.5f;
        if (mat->Get(AI_MATKEY_GLTF_ALPHACUTOFF, cutoff) == AI_SUCCESS)
          textureList[i].alphaCutoff = std::clamp(cutoff, 0.0f, 1.0f);
      } else if (mode == "blend") {
        textureList[i].alphaBlended = true;
      }
    }

    // Cloth flag — check the material's own name first, since glTF v2
    // exporters often write descriptive names ("RedCurtain", "Banner.001")
    // even when Assimp doesn't surface them as the mesh material slot.
    aiString matName;
    if (mat->Get(AI_MATKEY_NAME, matName) == AI_SUCCESS &&
        looksLikeCloth(matName.C_Str())) {
      textureList[i].isCloth = true;
    }

    // Albedo
    if (mat->GetTextureCount(aiTextureType_DIFFUSE) &&
        mat->GetTexture(aiTextureType_DIFFUSE, 0, &path) == AI_SUCCESS) {
      textureList[i].albedo = filenameFromAssimpPath(path);
      if (looksLikeNormalMap(textureList[i].albedo))
        textureList[i].albedo =
            colorMapForNormalNamedDiffuse(textureList[i].albedo);
    } else if (mat->GetTextureCount(aiTextureType_BASE_COLOR) &&
               mat->GetTexture(aiTextureType_BASE_COLOR, 0, &path) ==
                   AI_SUCCESS) {
      textureList[i].albedo = filenameFromAssimpPath(path);
    }

    // Normal
    if (mat->GetTextureCount(aiTextureType_NORMALS) &&
        mat->GetTexture(aiTextureType_NORMALS, 0, &path) == AI_SUCCESS) {
      textureList[i].normal = filenameFromAssimpPath(path);
    } else if (mat->GetTextureCount(aiTextureType_HEIGHT) &&
               mat->GetTexture(aiTextureType_HEIGHT, 0, &path) == AI_SUCCESS) {
      textureList[i].normal = filenameFromAssimpPath(path);
    } else if (mat->GetTextureCount(aiTextureType_DISPLACEMENT) &&
               mat->GetTexture(aiTextureType_DISPLACEMENT, 0, &path) ==
                   AI_SUCCESS) {
      textureList[i].normal = filenameFromAssimpPath(path);
    }

    // Metallic
    if (mat->GetTextureCount(aiTextureType_METALNESS) &&
        mat->GetTexture(aiTextureType_METALNESS, 0, &path) == AI_SUCCESS) {
      textureList[i].metallic = filenameFromAssimpPath(path);
    } else if (mat->GetTextureCount(aiTextureType_UNKNOWN) &&
               mat->GetTexture(aiTextureType_UNKNOWN, 0, &path) == AI_SUCCESS) {
      // glTF ORM packed texture often lands here
      textureList[i].metallic = filenameFromAssimpPath(path);
    }

    // Roughness. glTF 2.0 packs metalness+roughness into one texture; Assimp
    // may surface it under DIFFUSE_ROUGHNESS, UNKNOWN, or only under METALNESS.
    // Fall through all three, then mirror the metallic path if nothing else
    // matched — the packed texture has both channels.
    if (mat->GetTextureCount(aiTextureType_DIFFUSE_ROUGHNESS) &&
        mat->GetTexture(aiTextureType_DIFFUSE_ROUGHNESS, 0, &path) ==
            AI_SUCCESS) {
      textureList[i].roughness = filenameFromAssimpPath(path);
    } else if (mat->GetTextureCount(aiTextureType_UNKNOWN) &&
               mat->GetTexture(aiTextureType_UNKNOWN, 0, &path) == AI_SUCCESS) {
      textureList[i].roughness = filenameFromAssimpPath(path);
    } else if (!textureList[i].metallic.empty()) {
      textureList[i].roughness = textureList[i].metallic;
    }

    // Metal-rough pipelines that export FBX (Lumberyard's, the ORCA Bistro)
    // put roughness and metalness packed in one map in the specular slot,
    // in the channels glTF packs them in (green, blue): with nothing else
    // for them, it's that. Its red is meant to be occlusion, but the
    // Bistro's is 0 everywhere, which would take away all ambient light, so
    // it isn't used for that.
    if (textureList[i].metallic.empty() && textureList[i].roughness.empty() &&
        mat->GetTextureCount(aiTextureType_SPECULAR) &&
        mat->GetTexture(aiTextureType_SPECULAR, 0, &path) == AI_SUCCESS) {
      textureList[i].metallic = filenameFromAssimpPath(path);
      textureList[i].roughness = textureList[i].metallic;
    }

    // AO
    if (mat->GetTextureCount(aiTextureType_AMBIENT_OCCLUSION) &&
        mat->GetTexture(aiTextureType_AMBIENT_OCCLUSION, 0, &path) ==
            AI_SUCCESS) {
      textureList[i].ao = filenameFromAssimpPath(path);
    } else if (mat->GetTextureCount(aiTextureType_LIGHTMAP) &&
               mat->GetTexture(aiTextureType_LIGHTMAP, 0, &path) ==
                   AI_SUCCESS) {
      textureList[i].ao = filenameFromAssimpPath(path);
    }

    // Final cloth pass: any of the resolved texture filenames carrying a
    // cloth keyword is enough. Covers asset packs that name only their
    // textures (e.g. "red_fabric_BaseColor.png") but not the materials.
    if (!textureList[i].isCloth) {
      textureList[i].isCloth =
          looksLikeCloth(textureList[i].albedo) ||
          looksLikeCloth(textureList[i].normal) ||
          looksLikeCloth(textureList[i].roughness) ||
          looksLikeCloth(textureList[i].metallic);
    }
  }
  return textureList;
}

std::vector<Mesh> MeshModel::LoadNode(VmaAllocator allocator,
                                      VkDevice newDevice, VkQueue transferQueue,
                                      VkCommandPool transferCommandPool,
                                      aiNode *node, const aiScene *scene,
                                      const std::vector<Material> &materials,
                                      const aiMatrix4x4 &parentTransform) {
  // Accumulate the node hierarchy transform and bake it into the vertex
  // data. glTF assets are authored in meters with real node transforms
  // (Sponza's root carries a 0.008 scale, DamagedHelmet a +90° X rotation);
  // dropping them loads assets at arbitrary raw units and orientations.
  const aiMatrix4x4 globalTransform = parentTransform * node->mTransformation;

  std::vector<Mesh> meshList;
  for (size_t i = 0; i < node->mNumMeshes; i++) {
    aiMesh *mesh = scene->mMeshes[node->mMeshes[i]];
    std::vector<Mesh> newMeshes =
        LoadMesh(allocator, newDevice, transferQueue, transferCommandPool, mesh,
                 scene, materials, globalTransform);
    meshList.insert(meshList.end(), std::make_move_iterator(newMeshes.begin()),
                    std::make_move_iterator(newMeshes.end()));
  }

  for (size_t i = 0; i < node->mNumChildren; i++) {
    std::vector<Mesh> newList =
        LoadNode(allocator, newDevice, transferQueue, transferCommandPool,
                 node->mChildren[i], scene, materials, globalTransform);
    meshList.insert(meshList.end(), std::make_move_iterator(newList.begin()),
                    std::make_move_iterator(newList.end()));
  }
  return meshList;
}

std::vector<Mesh> MeshModel::LoadMesh(VmaAllocator allocator,
                                      VkDevice newDevice, VkQueue transferQueue,
                                      VkCommandPool transferCommandPool,
                                      aiMesh *mesh, const aiScene *scene,
                                      const std::vector<Material> &materials,
                                      const aiMatrix4x4 &transform) {
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
  vertices.resize(mesh->mNumVertices);

  // Direction vectors need the inverse-transpose for non-uniform scale;
  // tangent frames transform with the plain linear part.
  aiMatrix3x3 linear(transform);
  aiMatrix3x3 normalMat = linear;
  normalMat.Inverse().Transpose();

  auto safeNormal = [](const aiVector3D &v, const glm::vec3 &fallback) {
    float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (len2 < 1e-12f)
      return fallback;
    float inv = 1.0f / std::sqrt(len2);
    return glm::vec3(v.x * inv, v.y * inv, v.z * inv);
  };

  for (size_t i = 0; i < mesh->mNumVertices; i++) {
    const aiVector3D pos = transform * mesh->mVertices[i];
    vertices[i].pos = {pos.x, pos.y, pos.z};
    if (mesh->mTextureCoords[0]) {
      vertices[i].tex = {mesh->mTextureCoords[0][i].x,
                         mesh->mTextureCoords[0][i].y};
    } else {
      vertices[i].tex = {0.0f, 0.0f};
    }
    vertices[i].col = {1.0f, 1.0f, 1.0f};
    if (mesh->HasNormals()) {
      vertices[i].normal =
          safeNormal(normalMat * mesh->mNormals[i], {0.0f, 1.0f, 0.0f});
    } else {
      vertices[i].normal = {0.0f, 1.0f, 0.0f};
    }
    if (mesh->HasTangentsAndBitangents()) {
      vertices[i].tangent =
          safeNormal(linear * mesh->mTangents[i], {1.0f, 0.0f, 0.0f});
      vertices[i].bitangent =
          safeNormal(linear * mesh->mBitangents[i], {0.0f, 0.0f, 1.0f});
    } else {
      vertices[i].tangent = {1.0f, 0.0f, 0.0f};
      vertices[i].bitangent = {0.0f, 0.0f, 1.0f};
    }
  }

  // Triangles only. The importer already drops lines and points; this is
  // the second guard, since every index buffer is read three at a time.
  size_t skipped = 0;
  for (size_t i = 0; i < mesh->mNumFaces; i++) {
    const aiFace &face = mesh->mFaces[i];
    if (face.mNumIndices != 3) {
      ++skipped;
      continue;
    }
    indices.insert(indices.end(), face.mIndices, face.mIndices + 3);
  }
  if (skipped > 0)
    spdlog::warn("Mesh '{}': skipped {} faces that weren't triangles",
                 mesh->mName.C_Str(), skipped);
  if (indices.empty())
    return {};

  Mesh newMesh = Mesh(allocator, newDevice, transferQueue, transferCommandPool,
                      &vertices, &indices, materials[mesh->mMaterialIndex]);

  newMesh.generateLods(transferQueue, transferCommandPool);

  std::vector<Mesh> meshList;
  meshList.emplace_back(std::move(newMesh));
  return meshList;
}

MeshModel::~MeshModel() {}
