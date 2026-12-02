#include "pnpch.h"
#include "Penumbra/Asset/MeshData.h"

namespace Penumbra {

	int32_t Skeleton::FindNode(std::string_view name) const
	{
		for (size_t i = 0; i < Nodes.size(); i++)
		{
			if (Nodes[i].Name == name)
				return static_cast<int32_t>(i);
		}
		return -1;
	}

	const AnimationClip* MeshData::FindAnimation(std::string_view name) const
	{
		for (const AnimationClip& clip : Animations)
		{
			if (clip.Name == name)
				return &clip;
		}
		return nullptr;
	}

	int MeshData::FindVariant(std::string_view name) const
	{
		if (name.empty())
			return -1;
		const auto found = std::find(Variants.begin(), Variants.end(), name);
		return found == Variants.end() ? -1 : static_cast<int>(found - Variants.begin());
	}

	int MeshData::FindMorph(std::string_view name) const
	{
		for (size_t i = 0; i < Morphs.size(); i++)
		{
			if (Morphs[i].Name == name)
				return static_cast<int>(i);
		}
		return -1;
	}

	std::vector<Vertex> MeshData::ApplyMorphs(const std::vector<std::pair<uint32_t, float>>& weights) const
	{
		std::vector<Vertex> result = Vertices;
		std::vector<bool> moved;
		for (const auto& [index, weight] : weights)
		{
			if (index >= Morphs.size() || weight == 0.0f)
				continue;
			const MorphTarget& morph = Morphs[index];
			moved.resize(result.size(), false);
			for (size_t i = 0; i < morph.Vertices.size(); i++)
			{
				const uint32_t vertex = morph.Vertices[i];
				if (vertex >= result.size())
					continue;
				result[vertex].Position += morph.PositionOffsets[i] * weight;
				result[vertex].Normal += morph.NormalOffsets[i] * weight;
				moved[vertex] = true;
			}
		}
		for (size_t i = 0; i < moved.size(); i++)
		{
			if (moved[i] && glm::dot(result[i].Normal, result[i].Normal) > 1e-12f)
				result[i].Normal = glm::normalize(result[i].Normal);
		}
		return result;
	}

	uint32_t MeshData::MaterialOf(const Submesh& submesh, int variant) const
	{
		if (variant < 0 || static_cast<size_t>(variant) >= submesh.VariantMaterials.size())
			return submesh.MaterialIndex;
		return submesh.VariantMaterials[static_cast<size_t>(variant)];
	}

	void MeshData::ComputeBounds()
	{
		Bounds = BoundingBox{};
		for (const Vertex& vertex : Vertices)
			Bounds.Expand(vertex.Position);
	}

	void MeshData::ComputeTangents()
	{
		std::vector<glm::vec3> tangents(Vertices.size(), glm::vec3(0.0f));
		std::vector<glm::vec3> bitangents(Vertices.size(), glm::vec3(0.0f));

		for (size_t i = 0; i + 2 < Indices.size(); i += 3)
		{
			const uint32_t i0 = Indices[i], i1 = Indices[i + 1], i2 = Indices[i + 2];
			const Vertex& v0 = Vertices[i0];
			const Vertex& v1 = Vertices[i1];
			const Vertex& v2 = Vertices[i2];

			const glm::vec3 edge1 = v1.Position - v0.Position;
			const glm::vec3 edge2 = v2.Position - v0.Position;
			const glm::vec2 duv1 = v1.TexCoord - v0.TexCoord;
			const glm::vec2 duv2 = v2.TexCoord - v0.TexCoord;
			const float determinant = duv1.x * duv2.y - duv2.x * duv1.y;
			if (std::abs(determinant) < 1e-12f)
				continue;
			const float inverse = 1.0f / determinant;
			const glm::vec3 tangent = (edge1 * duv2.y - edge2 * duv1.y) * inverse;
			const glm::vec3 bitangent = (edge2 * duv1.x - edge1 * duv2.x) * inverse;
			for (uint32_t index : { i0, i1, i2 })
			{
				tangents[index] += tangent;
				bitangents[index] += bitangent;
			}
		}

		for (size_t i = 0; i < Vertices.size(); i++)
		{
			const glm::vec3& normal = Vertices[i].Normal;
			glm::vec3 tangent = tangents[i] - normal * glm::dot(normal, tangents[i]);
			if (glm::dot(tangent, tangent) < 1e-12f)
			{
				// Degenerate UVs: pick any vector perpendicular to the normal.
				tangent = std::abs(normal.x) < 0.9f ? glm::cross(normal, glm::vec3(1.0f, 0.0f, 0.0f)) : glm::cross(normal, glm::vec3(0.0f, 1.0f, 0.0f));
			}
			tangent = glm::normalize(tangent);
			const float handedness = glm::dot(glm::cross(normal, tangent), bitangents[i]) < 0.0f ? -1.0f : 1.0f;
			Vertices[i].Tangent = glm::vec4(tangent, handedness);
		}
	}

}
