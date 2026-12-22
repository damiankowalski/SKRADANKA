#include "pnpch.h"
#include "Penumbra/AI/AlbedoCache.h"

#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Math/Math.h"
#include "Penumbra/Scene/Components.h"
#include "Penumbra/Scene/Entity.h"

namespace Penumbra {

	namespace {

		void Combine(size_t& seed, size_t value) { seed ^= value + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2); }

	}

	std::optional<float> AlbedoCache::Of(Entity entity)
	{
		const std::optional<glm::vec3> colour = ColorOf(entity);
		return colour ? std::optional<float>(Math::Luminance(*colour)) : std::nullopt;
	}

	std::optional<glm::vec3> AlbedoCache::ColorOf(Entity entity)
	{
		if (!entity)
			return std::nullopt;
		const MaterialComponent* material = entity.TryGetComponent<MaterialComponent>();
		const MeshComponent* meshComponent = entity.TryGetComponent<MeshComponent>();
		if (!material && !meshComponent)
			return std::nullopt;

		// What the value depends on: the material's colour and texture, or the mesh, its hidden parts and variant.
		std::shared_ptr<const TextureData> texture;
		std::shared_ptr<const MeshData> mesh;
		size_t key = 0;
		if (material)
		{
			if (!material->AlbedoTexture.empty())
				texture = AssetManager::GetTexture(material->AlbedoTexture);
			Combine(key, std::hash<const void*>{}(texture.get()));
			for (int i = 0; i < 3; i++)
				Combine(key, std::hash<float>{}(material->BaseColor[i]));
		}
		else
		{
			mesh = AssetManager::GetMesh(meshComponent->Mesh);
			Combine(key, std::hash<const void*>{}(mesh.get()));
			Combine(key, std::hash<std::string>{}(meshComponent->Variant));
			for (const std::string& node : meshComponent->HiddenNodes)
				Combine(key, std::hash<std::string>{}(node));
		}
		Combine(key, 1); // never 0, the empty entry's key

		Entry& entry = m_Entries[entity.GetUUID()];
		if (entry.Key == key)
			return entry.Value;
		entry.Key = key;
		if (material)
		{
			glm::vec3 colour = glm::vec3(material->BaseColor);
			if (texture && texture->IsValid())
				colour *= texture->MeanColor;
			entry.Value = colour;
		}
		else
			entry.Value = mesh ? mesh->MeanColor(meshComponent->HiddenNodes, mesh->FindVariant(meshComponent->Variant)) : std::nullopt;
		return entry.Value;
	}

	std::optional<float> AlbedoCache::OfModel(Entity entity)
	{
		if (!entity)
			return std::nullopt;
		if (std::optional<float> own = Of(entity))
			return own;
		for (Entity child : entity.GetChildren())
			if (std::optional<float> albedo = OfModel(child))
				return albedo;
		return std::nullopt;
	}

}
