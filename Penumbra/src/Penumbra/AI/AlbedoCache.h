#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Core/UUID.h"

#include <cstddef>
#include <optional>
#include <unordered_map>

namespace Penumbra {

	class Entity;

	// The mean albedo of what an entity shows, as drawn: a Material's base colour times its albedo texture's mean
	// colour (it overrides every part of a mesh, as in the renderer), else its Mesh's parts (hidden nodes left out,
	// in its variant) weighted by area (MeshData::MeanAlbedo). Perception weighs walls and figures by it. Cached
	// per entity and recomputed when the mesh, its parts, variant or the material change.
	class AlbedoCache
	{
	public:
		// nullopt when the entity draws nothing (no Material or Mesh, an unknown mesh, every part hidden).
		std::optional<float> Of(Entity entity);
		// The model a figure wears: the entity itself if it draws something, else its first descendant that does.
		std::optional<float> OfModel(Entity entity);
		void Clear() { m_Entries.clear(); }

	private:
		struct Entry
		{
			size_t Key = 0;
			std::optional<float> Value;
		};
		std::unordered_map<UUID, Entry> m_Entries;
	};

}
