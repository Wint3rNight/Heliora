#pragma once

#include <string>
#include <vector>

// A Megascans asset as Fab gives it (step F5): a folder holding one FBX (a
// rock, a wall), or a plant's few variants each in LODs ("..._VarB_LOD1.fbx"),
// and its texture maps named by kind ("..._2K_BaseColor.jpg"); a surface is
// the maps alone. Poly Haven's texture folders ("..._diff_2k.jpg",
// "_nor_gl_", "_arm_") read the same way. Read from the file names only, so it's tested like the
// rest of the Vulkan-free layers.

// The maps that matter here, by file name; empty for one it doesn't have.
// Bump, cavity, gloss, specular and fuzz are left out: roughness and the
// normal map cover them.
struct MegascansMaps {
  std::string albedo, normal, roughness, ao, opacity, translucency, displacement;
  std::string arm; // ambient occlusion, roughness and metal in one (Poly Haven's)
};

struct MegascansAsset {
  // Each variant's LOD files, LOD 0 first, variants in letter order.
  std::vector<std::vector<std::string>> variants;
  MegascansMaps maps;      // the asset's own
  MegascansMaps billboard; // a plant's far billboard's, a separate atlas
  // Cut out by an opacity map: grass, ferns, leaves.
  bool foliage() const { return !maps.opacity.empty(); }
};

MegascansAsset readMegascansFiles(const std::vector<std::string> &fileNames);

// Which variant a letter names ('A' or 'a' the first); anything else the first.
int megascansVariant(char letter);
