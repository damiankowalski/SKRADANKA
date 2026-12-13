#pragma once

#include "Penumbra/Asset/MeshData.h"

#include <filesystem>
#include <memory>
#include <string>

namespace Penumbra {

	// Caches CPU-side assets by their project-relative path. Thread-safe.
	// Missing or broken assets are logged once and return nullptr; callers fall back gracefully.
	class AssetManager
	{
	public:
		// "builtin:*" names return the shared primitive meshes.
		static std::shared_ptr<const MeshData> GetMesh(const std::string& path);
		static std::shared_ptr<const TextureData> GetTexture(const std::string& path);
		// A lighter level of detail of a mesh: level 1 or 2 is the file next to it named <name>_lod1 / <name>_lod2 with
		// its extension (Renderer/LevelOfDetail.h); level 0 is the mesh itself. nullptr, quietly, when there is no such
		// file (built-in meshes have none).
		static std::shared_ptr<const MeshData> GetMeshLevel(const std::string& path, uint32_t level);
		// The path GetMeshLevel loads for that level ("Props/barrel/barrel_keg_lod1.glb"); empty for built-in meshes.
		static std::string MeshLevelPath(const std::string& path, uint32_t level);

		// Drops cached entries whose files changed on disk (hot reload). Returns the number reloaded.
		static size_t ReloadModified();
		static void Clear();

		// Monotonic counter bumped whenever cached content changes, so GPU caches know to refresh.
		static uint64_t GetGeneration();
	};

}
