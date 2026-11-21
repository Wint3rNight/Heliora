#include "Megascans.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace {

std::string lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
  return s;
}

bool endsWith(const std::string &s, const std::string &end) {
  return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

} // namespace

int megascansVariant(char letter) {
  const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
  return c >= 'A' && c <= 'Z' ? c - 'A' : 0;
}

MegascansAsset readMegascansFiles(const std::vector<std::string> &fileNames) {
  MegascansAsset asset;
  // variant letter -> LOD -> file
  std::map<char, std::map<int, std::string>> meshes;
  for (const std::string &name : fileNames) {
    const std::string low = lower(name);
    if (endsWith(low, ".fbx")) {
      char variant = 'A';
      int lod = 0;
      if (const size_t v = low.rfind("_var"); v != std::string::npos && v + 4 < low.size()) {
        variant = static_cast<char>(std::toupper(static_cast<unsigned char>(low[v + 4])));
        if (const size_t l = low.find("_lod", v); l != std::string::npos)
          lod = std::atoi(low.c_str() + l + 4);
      }
      meshes[variant][lod] = name;
      continue;
    }
    if (!endsWith(low, ".jpg") && !endsWith(low, ".png"))
      continue;
    std::string stem = low.substr(0, low.rfind('.'));
    // Poly Haven's end in the resolution ("_2k"): dropped, so the kind ends it.
    if (const size_t r = stem.rfind('_'); r != std::string::npos && r + 2 < stem.size() &&
        stem.back() == 'k' && std::isdigit(static_cast<unsigned char>(stem[r + 1])))
      stem = stem.substr(0, r);
    if (endsWith(stem, "_nor_dx"))
      continue; // DirectX normals: the OpenGL ones are used
    MegascansMaps &maps = stem.find("_billboard_") != std::string::npos ? asset.billboard : asset.maps;
    const std::pair<const char *, std::string MegascansMaps::*> kinds[] = {
        {"_basecolor", &MegascansMaps::albedo},     {"_albedo", &MegascansMaps::albedo},
        {"_normal", &MegascansMaps::normal},        {"_roughness", &MegascansMaps::roughness},
        {"_ao", &MegascansMaps::ao},                {"_opacity", &MegascansMaps::opacity},
        {"_translucency", &MegascansMaps::translucency},
        {"_displacement", &MegascansMaps::displacement},
        {"_diff", &MegascansMaps::albedo},          {"_diffuse", &MegascansMaps::albedo},
        {"_nor_gl", &MegascansMaps::normal},        {"_arm", &MegascansMaps::arm},
        {"_rough", &MegascansMaps::roughness}};
    for (const auto &[suffix, member] : kinds)
      if (endsWith(stem, suffix)) {
        maps.*member = name;
        break;
      }
  }
  for (const auto &[variant, lods] : meshes) {
    std::vector<std::string> files;
    for (const auto &[lod, file] : lods)
      files.push_back(file);
    asset.variants.push_back(std::move(files));
  }
  return asset;
}
