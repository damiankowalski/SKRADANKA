#pragma once

#include "Penumbra/Animation/AnimationData.h"

#include <glm/glm.hpp>

#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Penumbra {

	struct Vertex
	{
		glm::vec3 Position{ 0.0f };
		glm::vec3 Normal{ 0.0f, 1.0f, 0.0f };
		glm::vec4 Tangent{ 1.0f, 0.0f, 0.0f, 1.0f }; // xyz tangent, w handedness
		glm::vec2 TexCoord{ 0.0f };
	};

	enum class TextureFormat : uint8_t
	{
		RGBA8 = 0,  // 8-bit per channel, sRGB or linear depending on usage
		RGBA32F     // HDR environment maps
	};

	struct TextureData
	{
		uint32_t Width = 0;
		uint32_t Height = 0;
		TextureFormat Format = TextureFormat::RGBA8;
		std::vector<uint8_t> Pixels;
		// The image's average linear colour (sRGB decoded, weighted by alpha): what a surface wearing it averages to
		// from afar (perception weighs a wall or a figure by it). Set by TextureImporter.
		glm::vec3 MeanColor{ 1.0f };

		bool IsValid() const { return Width > 0 && Height > 0 && !Pixels.empty(); }
		size_t GetBytesPerPixel() const { return Format == TextureFormat::RGBA8 ? 4 : 16; }
	};

	// Index into MeshData::Textures, or -1 for none.
	using TextureIndex = int32_t;

	struct MaterialData
	{
		std::string Name;
		glm::vec4 BaseColor{ 1.0f };
		float Metallic = 0.0f;
		float Roughness = 0.6f;
		glm::vec3 Emissive{ 0.0f };
		bool AlphaBlend = false;
		// Above 0, alpha tested (glTF alphaMode MASK): pixels whose albedo alpha is below it are cut out, in every pass
		// and every shadow (leaves, grates). 0: opaque.
		float AlphaCutoff = 0.0f;
		bool DoubleSided = false; // drawn from both sides (glTF doubleSided): a leaf card, a grate
		TextureIndex AlbedoTexture = -1;
		TextureIndex NormalTexture = -1;
		TextureIndex MetallicRoughnessTexture = -1;
		TextureIndex EmissiveTexture = -1;
	};

	struct Submesh
	{
		uint32_t IndexOffset = 0;
		uint32_t IndexCount = 0;
		uint32_t MaterialIndex = 0;
		// Its material in each of the mesh's variants (MeshData::Variants, same order); empty when the file has none.
		std::vector<uint32_t> VariantMaterials;
		std::string Node; // name of the source node, so parts can be hidden (MeshComponent::HiddenNodes)
	};

	// A named shape (glTF morph target, a Blender shape key): offsets from the base shape for the vertices it moves.
	// Shapes with the same name in several parts of a file are one shape (a wider jaw moves the face and the beard).
	struct MorphTarget
	{
		std::string Name;
		std::vector<uint32_t> Vertices;         // into MeshData::Vertices
		std::vector<glm::vec3> PositionOffsets; // parallel to Vertices, at weight 1
		std::vector<glm::vec3> NormalOffsets;
	};

	struct BoundingBox
	{
		glm::vec3 Min{ std::numeric_limits<float>::max() };
		glm::vec3 Max{ std::numeric_limits<float>::lowest() };

		void Expand(const glm::vec3& point)
		{
			Min = glm::min(Min, point);
			Max = glm::max(Max, point);
		}
		bool IsValid() const { return Min.x <= Max.x && Min.y <= Max.y && Min.z <= Max.z; }
		glm::vec3 GetCenter() const { return (Min + Max) * 0.5f; }
		glm::vec3 GetExtents() const { return (Max - Min) * 0.5f; }
	};

	// CPU-side mesh: node transforms of the source file are baked into the vertices,
	// so one MeshData is a single object made of material-separated submeshes.
	// Files with skins or animations also carry a skeleton: every vertex is then bound to
	// palette joints (rigid nodes to their own node) and the clips animate the skeleton.
	struct MeshData
	{
		std::string Name;
		std::vector<Vertex> Vertices;
		std::vector<uint32_t> Indices;
		std::vector<Submesh> Submeshes;
		std::vector<MaterialData> Materials;
		// Named material sets of the file (glTF KHR_materials_variants): MeshComponent::Variant picks one.
		std::vector<std::string> Variants;
		// Shared: an image file outside the mesh is loaded once and shared by every mesh using it (AssetManager).
		std::vector<std::shared_ptr<const TextureData>> Textures;
		BoundingBox Bounds; // bind pose

		// Skeletal data (empty for static meshes).
		Penumbra::Skeleton Skeleton;
		std::vector<SkinJoint> Joints;     // skinning palette
		std::vector<SkinVertex> SkinVertices; // parallel to Vertices when skinned
		std::vector<AnimationClip> Animations;
		std::vector<MorphTarget> Morphs; // shapes (MeshComponent::Shapes blends them in)
		// Collision proxies (a static file's nodes named `<name>_col`, never drawn): each node's points, in the mesh's
		// space, whose convex hull is one piece of the collision a MeshCollider builds instead of the drawn triangles.
		std::vector<std::vector<glm::vec3>> CollisionHulls;

		bool IsSkinned() const { return !Joints.empty() && SkinVertices.size() == Vertices.size(); }
		// Returns nullptr when there is no clip with that name.
		const AnimationClip* FindAnimation(std::string_view name) const;
		// Index of the variant with that name, or -1 (also for an empty name: the file's default materials).
		int FindVariant(std::string_view name) const;
		// The material a submesh draws with in a variant (-1: the default).
		uint32_t MaterialOf(const Submesh& submesh, int variant) const;
		// Index of the shape with that name, or -1.
		int FindMorph(std::string_view name) const;
		// The mean albedo (luminance of base colour x the albedo texture's mean colour) of the parts drawn, weighted by
		// their surface area: how bright the model's clothes or walls are on average, as perception weighs them.
		// nullopt when nothing is drawn.
		std::optional<float> MeanAlbedo(const std::vector<std::string>& hiddenNodes, int variant) const;
		// The same mean as a linear colour: what the light bouncing off it is tinted by (Scene/BounceLight.h).
		std::optional<glm::vec3> MeanColor(const std::vector<std::string>& hiddenNodes, int variant) const;
		// The vertices with shapes blended in: (index into Morphs, weight) pairs; normals renormalised.
		std::vector<Vertex> ApplyMorphs(const std::vector<std::pair<uint32_t, float>>& weights) const;

		void ComputeBounds();
		// Generates per-vertex tangents (MikkTSpace-style accumulation) from UVs.
		void ComputeTangents();
	};

}
