#pragma once

#include <glm/glm.hpp>

// The six planes of a view-projection matrix's clip volume, normals pointing
// inwards and normalised, in the order left, right, bottom, top, near, far.
// Depth runs 0 to 1 as in Vulkan (GLM_FORCE_DEPTH_ZERO_TO_ONE), so the near
// and far planes are z >= 0 and z <= w.
void extractFrustumPlanes(const glm::mat4 &viewProj, glm::vec4 planes[6]);

// False only when the sphere is entirely outside one of the planes.
bool sphereInFrustum(const glm::vec4 planes[6], glm::vec3 center, float radius);
