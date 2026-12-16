#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

// How much of the surrounding light a surface mirrors, for one view angle and
// roughness: the split-sum table of Karis 2013. A surface with mirror colour
// F0 reflects F0 * x + y, with the Fresnel effect already in both.
// nDotV is 1 facing the camera and 0 seen edge-on.
glm::vec2 integrateBrdf(float nDotV, float roughness);

// The table as RGBA8 pixels, size by size: nDotV grows to the right and
// roughness downwards, the way lit.frag samples it.
std::vector<uint8_t> bakeBrdfLut(uint32_t size);
