#include "BrdfLut.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr uint32_t kSamples = 256;

// Spreads sample numbers evenly over 0..1 (Van der Corput).
float bitReversed(uint32_t bits) {
  bits = (bits << 16u) | (bits >> 16u);
  bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
  bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
  bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
  bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
  return static_cast<float>(bits) * 2.3283064365386963e-10f;
}

uint8_t toByte(float v) {
  return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

} // namespace

glm::vec2 integrateBrdf(float nDotV, float roughness) {
  const float a2 = std::pow(roughness, 4.0f);
  const glm::vec3 view(std::sqrt(1.0f - nDotV * nDotV), 0.0f, nDotV);
  glm::vec2 sum(0.0f);
  for (uint32_t i = 0; i < kSamples; ++i) {
    // A half vector picked where GGX puts the most light.
    const float phi = 6.28318530718f * (i + 0.5f) / kSamples;
    const float y = bitReversed(i);
    const float nDotH = std::sqrt((1.0f - y) / (1.0f + (a2 - 1.0f) * y));
    const float sinH = std::sqrt(1.0f - nDotH * nDotH);
    const glm::vec3 half(sinH * std::cos(phi), sinH * std::sin(phi), nDotH);
    const float vDotH = glm::dot(view, half);
    const float nDotL = 2.0f * vDotH * half.z - view.z;
    if (nDotL <= 0.0f || vDotH <= 0.0f)
      continue;
    // The same height-correlated visibility as V_SmithGGXCorrelated in lit.frag.
    const float visibility =
        0.5f / (nDotL * std::sqrt(nDotV * nDotV * (1.0f - a2) + a2) +
                nDotV * std::sqrt(nDotL * nDotL * (1.0f - a2) + a2));
    const float weight = 4.0f * visibility * nDotL * vDotH / nDotH;
    const float fresnel = std::pow(1.0f - vDotH, 5.0f);
    sum += glm::vec2(1.0f - fresnel, fresnel) * weight;
  }
  return sum / static_cast<float>(kSamples);
}

std::vector<uint8_t> bakeBrdfLut(uint32_t size) {
  std::vector<uint8_t> pixels(size_t(size) * size * 4);
  uint8_t *out = pixels.data();
  for (uint32_t row = 0; row < size; ++row)
    for (uint32_t column = 0; column < size; ++column, out += 4) {
      const glm::vec2 v =
          integrateBrdf((column + 0.5f) / size, (row + 0.5f) / size);
      out[0] = toByte(v.x);
      out[1] = toByte(v.y);
      out[2] = 0;
      out[3] = 255;
    }
  return pixels;
}
