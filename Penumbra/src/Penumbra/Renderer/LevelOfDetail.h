#pragma once

#include "Penumbra/Asset/MeshData.h"
#include "Penumbra/Core/Base.h"

#include <glm/glm.hpp>

namespace Penumbra {

	// Levels of detail and draw distance. A model's lighter levels sit next to it as <name>_lod1 and <name>_lod2
	// (PropGen writes them: LOD1 a side as one slab, LOD2 the silhouette; AssetManager::GetMeshLevel). Which one is
	// drawn, or none, follows how tall the model stands on screen: its bounding sphere's diameter over the view's
	// height. A size class needs no table: a cup falls below the thresholds much nearer than a bed does.
	struct LodThresholds
	{
		float Lod1 = 0.08f;  // below this share of the screen's height: LOD1 (at a 60-degree view: a table about 20 m away)
		float Lod2 = 0.03f;  // LOD2 (the table about 55 m away)
		float Cull = 0.004f; // not drawn at all, nor its shadow (under 4 pixels in 900: a cup about 30 m away, a barrel 240 m)
	};

	// The share of the view's height the box (in the model's space, placed by world) covers seen from eye through
	// projection: its bounding sphere's diameter over the height of the view at the sphere's distance. 1 or more when
	// the eye is inside the sphere.
	float ScreenHeightShare(const BoundingBox& bounds, const glm::mat4& world, const glm::vec3& eye, const glm::mat4& projection);

	// 0, 1 or 2: the level to draw at that share; -1: too small to draw.
	int SelectLevelOfDetail(float screenShare, const LodThresholds& thresholds = {});

}
