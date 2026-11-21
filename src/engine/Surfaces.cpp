// VulkanRenderer's texture sets (step F5): a folder of maps (a Megascans
// surface, a Poly Haven texture) turned into a material once and kept, with
// the size of ground its scan covers, for shapes that wear real stone, wood
// or cobbles instead of a flat colour, and their broken pieces.

#include "VulkanRenderer.h"

#include "Megascans.h"

#include <spdlog/spdlog.h>

#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

const VulkanRenderer::Surface *VulkanRenderer::surface(const std::string &folder) {
  if (const auto it = surfaces.find(folder); it != surfaces.end())
    return it->second.ok ? &it->second : nullptr;
  Surface &made = surfaces[folder];
  namespace fs = std::filesystem;
  fs::path dir;
  for (const fs::path candidate : {fs::path(folder), fs::path("..") / folder})
    if (fs::is_directory(candidate)) {
      dir = candidate;
      break;
    }
  if (dir.empty()) {
    spdlog::warn("Texture set {}: no such folder", folder);
    return nullptr;
  }
  std::vector<std::string> names;
  std::string metadata;
  for (const auto &entry : fs::directory_iterator(dir)) {
    names.push_back(entry.path().filename().string());
    if (entry.path().extension() == ".json") {
      std::ifstream in(entry.path());
      std::stringstream text;
      text << in.rdbuf();
      metadata = text.str();
    }
  }
  const MegascansMaps maps = readMegascansFiles(names).maps;
  if (maps.albedo.empty()) {
    spdlog::warn("Texture set {}: no colour map in it", folder);
    return nullptr;
  }
  const auto at = [&](const std::string &name) { return name.empty() ? name : (dir / name).string(); };
  textureManager.setModelDirectory(dir.string());
  made.material = maps.arm.empty()
                      ? textureManager.loadMaterial(at(maps.albedo), at(maps.normal), "",
                                                    at(maps.roughness), at(maps.ao), device,
                                                    descriptorManager)
                      : textureManager.loadMaterial(at(maps.albedo), at(maps.normal), at(maps.arm),
                                                    at(maps.arm), at(maps.arm), device,
                                                    descriptorManager);
  // The ground its scan covers (Megascans' metadata: "scanArea": "2x2 m").
  std::smatch match;
  if (static const std::regex scanArea(R"re("scanArea"[^}]*?"value"\s*:\s*"([0-9.]+))re");
      std::regex_search(metadata, match, scanArea))
    made.metres = std::max(0.05f, std::stof(match[1].str()));
  made.ok = true;
  spdlog::info("Texture set {}: {:.2f} m a repeat", fs::path(folder).filename().string(), made.metres);
  return &made;
}

MeshData VulkanRenderer::wearSurface(MeshData mesh, float metres) {
  // Texture coordinates in metres across each face, the way the broken
  // pieces have them (makePieceMesh), divided by the repeat: the same stone
  // lines up across a wall and its pieces.
  const float m = std::max(metres, 0.01f);
  for (Vertex &v : mesh.vertices) {
    v.tex = glm::vec2(glm::dot(v.pos, v.tangent), glm::dot(v.pos, v.bitangent)) / m;
    v.col = glm::vec3(1.0f);
  }
  return mesh;
}
