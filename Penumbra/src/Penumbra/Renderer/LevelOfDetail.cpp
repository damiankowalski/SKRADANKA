#include "pnpch.h"
#include "Penumbra/Renderer/LevelOfDetail.h"

namespace Penumbra {

	float ScreenHeightShare(const BoundingBox& bounds, const glm::mat4& world, const glm::vec3& eye, const glm::mat4& projection)
	{
		if (!bounds.IsValid())
			return 1.0f;
		const glm::vec3 center = glm::vec3(world * glm::vec4(bounds.GetCenter(), 1.0f));
		const float scale = std::max({ glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2])) });
		const float radius = glm::length(bounds.GetExtents()) * scale;
		// projection[1][1] is cot(fov / 2) for a perspective view and 2 / height for an orthographic one.
		const float focal = std::abs(projection[1][1]);
		if (projection[3][3] == 1.0f) // orthographic: the same size at any distance
			return radius * focal;
		const float distance = glm::distance(center, eye);
		if (distance <= radius)
			return 1.0f;
		return radius * focal / distance;
	}

	int SelectLevelOfDetail(float screenShare, const LodThresholds& thresholds)
	{
		if (!(screenShare >= thresholds.Cull)) // NaN too: not drawn
			return -1;
		if (screenShare < thresholds.Lod2)
			return 2;
		if (screenShare < thresholds.Lod1)
			return 1;
		return 0;
	}

}
