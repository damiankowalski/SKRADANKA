#pragma once

#include "Penumbra/Animation/AnimationData.h"
#include "Penumbra/Core/Base.h"

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Penumbra {

	class Entity;
	struct MeshData;
	struct AnimatorComponent;

	// The posed skeleton of every entity with a Mesh, evaluated once per animator state and shared by everyone who
	// asks in between: the renderer's skinning and every world transform of an entity attached to a bone
	// (BoneAttachmentComponent, Scene::GetWorldTransform). An entry is reused only while the mesh and everything
	// the pose depends on (clips, times, crossfade, a ragdoll's pose) are unchanged, so a hit is always right; the
	// editor, where nothing is updated, gets the same answers as play mode.
	class PoseCache
	{
	public:
		// Model-space transforms of the nodes of the entity's mesh, indexed like its Skeleton (rest pose without an
		// Animator). Null without a Mesh or with a mesh that has no nodes. The pointer is valid until the next call.
		const std::vector<glm::mat4>* GetGlobals(Entity entity);

		// Model-space transform of one node, scale removed (what is attached to it keeps its own size). Nullopt when
		// the entity's mesh has no node of that name.
		std::optional<glm::mat4> GetNodeFrame(Entity entity, std::string_view node);

		void Forget(entt::entity entity) { m_Entries.erase(entity); }
		void Clear() { m_Entries.clear(); }

	private:
		// What the pose depends on. The ragdoll's pose is held, so its address cannot be reused while it is a key.
		struct Key
		{
			std::shared_ptr<const MeshData> Mesh;
			bool HasAnimator = false;
			bool FadePlanted = false;
			std::string Clip, RuntimeClip, PreviousClip;
			float Time = 0.0f, PreviousTime = 0.0f, Blend = 1.0f;
			std::string LayerClip, LayerBone;
			float LayerTime = 0.0f, LayerWeight = 0.0f;
			std::shared_ptr<const Pose> PreviousPose, Override;
			float Stride = 1.0f;
			glm::vec2 Lean{ 0.0f };
			std::array<glm::vec3, 2> Feet{ glm::vec3(0.0f), glm::vec3(0.0f) };

			bool operator==(const Key& other) const = default;
		};

		struct Entry
		{
			Key State;
			std::vector<glm::mat4> Globals;
			std::unordered_map<std::string, int32_t> Nodes; // node name -> index, looked up once
		};

		static Key MakeKey(std::shared_ptr<const MeshData> mesh, const AnimatorComponent* animator);
		Entry* Evaluate(Entity entity);

		std::unordered_map<entt::entity, Entry> m_Entries;
	};

}
