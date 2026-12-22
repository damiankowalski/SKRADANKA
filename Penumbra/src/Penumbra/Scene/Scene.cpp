#include "pnpch.h"
#include "Penumbra/Scene/Scene.h"

#include "Penumbra/AI/PerceptionModel.h"
#include "Penumbra/Math/Math.h"
#include "Penumbra/AI/FogOfWarSystem.h"
#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Animation/AnimationSystem.h"
#include "Penumbra/Animation/PoseCache.h"
#include "Penumbra/Animation/RagdollSystem.h"
#include "Penumbra/Audio/AudioScene.h"
#include "Penumbra/Navigation/NavigationSystem.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Scene/BounceLight.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scripting/ScriptEngine.h"
#include "Penumbra/Stim/StimSystem.h"
#include "Penumbra/UI/Overlay.h"

namespace Penumbra {

	namespace {
		template<typename... Component>
		void CopyComponents(ComponentGroup<Component...>, entt::registry& source, entt::entity sourceEntity, entt::registry& destination,
			entt::entity destinationEntity)
		{
			(
				[&]() {
					if (const Component* component = source.try_get<Component>(sourceEntity))
						destination.emplace_or_replace<Component>(destinationEntity, *component);
				}(),
				...);
		}
	}

	Scene::Scene()
		: m_Overlay(CreateScope<OverlayList>()), m_PoseCache(CreateScope<PoseCache>())
	{
	}

	Scene::~Scene()
	{
		if (m_IsRunning)
			OnRuntimeStop();
	}

	Ref<Scene> Scene::Copy(const Ref<Scene>& other)
	{
		Ref<Scene> scene = CreateRef<Scene>();
		scene->m_ViewportWidth = other->m_ViewportWidth;
		scene->m_ViewportHeight = other->m_ViewportHeight;
		scene->m_PointerScale = other->m_PointerScale;
		scene->m_FilePath = other->m_FilePath;
		scene->m_AudioDeviceEnabled = other->m_AudioDeviceEnabled;

		// Preserve the source's creation order so iteration order is stable.
		std::vector<entt::entity> sourceEntities;
		for (entt::entity entity : other->m_Registry.view<IDComponent>())
			sourceEntities.push_back(entity);
		std::reverse(sourceEntities.begin(), sourceEntities.end());

		for (entt::entity sourceEntity : sourceEntities)
		{
			const UUID uuid = other->m_Registry.get<IDComponent>(sourceEntity).ID;
			const std::string& name = other->m_Registry.get<TagComponent>(sourceEntity).Tag;
			Entity copy = scene->CreateEntityWithUUID(uuid, name);
			CopyComponents(AllComponents{}, other->m_Registry, sourceEntity, scene->m_Registry, copy.GetHandle());
		}
		return scene;
	}

	Entity Scene::CreateEntity(const std::string& name)
	{
		return CreateEntityWithUUID(UUID(), name);
	}

	Entity Scene::CreateEntityWithUUID(UUID uuid, const std::string& name)
	{
		PN_CORE_ASSERT(uuid.IsValid(), "Entity UUID must be valid");
		PN_CORE_ASSERT(!m_EntityMap.contains(uuid), "Duplicate entity UUID");

		Entity entity(m_Registry.create(), this);
		entity.AddComponent<IDComponent>(uuid);
		entity.AddComponent<TagComponent>(name.empty() ? std::string("Entity") : name);
		entity.AddComponent<TransformComponent>();
		entity.AddComponent<RelationshipComponent>();
		m_EntityMap[uuid] = entity.GetHandle();
		return entity;
	}

	void Scene::DestroyEntity(Entity entity)
	{
		if (!entity.IsValid())
			return;
		if (m_IsRunning)
		{
			const UUID uuid = entity.GetUUID();
			if (std::find(m_PendingDestroy.begin(), m_PendingDestroy.end(), uuid) == m_PendingDestroy.end())
				m_PendingDestroy.push_back(uuid);
			// Outside of a frame (e.g. automation commands) destroy right away.
			if (!m_IsUpdating)
				FlushPendingDestroys();
			return;
		}
		DestroyEntityImmediate(entity);
	}

	bool Scene::IsEntityPendingDestroy(Entity entity) const
	{
		if (!entity.IsValid())
			return true;
		const UUID uuid = m_Registry.get<IDComponent>(entity.GetHandle()).ID;
		return std::find(m_PendingDestroy.begin(), m_PendingDestroy.end(), uuid) != m_PendingDestroy.end();
	}

	void Scene::FlushPendingDestroys()
	{
		// Destroying can queue more destroys (scripts' on_destroy), so loop until stable.
		while (!m_PendingDestroy.empty())
		{
			std::vector<UUID> pending = std::move(m_PendingDestroy);
			m_PendingDestroy.clear();
			for (UUID uuid : pending)
			{
				if (std::optional<Entity> entity = TryGetEntityByUUID(uuid))
					DestroyEntityImmediate(*entity);
			}
		}
	}

	void Scene::DestroyEntityImmediate(Entity entity)
	{
		if (!entity.IsValid())
			return;

		// Children first (copy the list: destroying mutates relationships).
		for (Entity child : entity.GetChildren())
			DestroyEntityImmediate(child);

		if (m_IsRunning)
		{
			if (m_ScriptEngine)
				m_ScriptEngine->OnEntityDestroyed(entity);
			if (m_NavigationSystem)
				m_NavigationSystem->OnEntityDestroyed(entity);
			if (m_PhysicsWorld)
				m_PhysicsWorld->OnEntityDestroyed(entity);
			if (m_AudioScene)
				m_AudioScene->OnEntityDestroyed(entity);
		}

		if (Entity parent = entity.GetParent())
		{
			auto& siblings = parent.GetComponent<RelationshipComponent>().Children;
			std::erase(siblings, entity.GetUUID());
		}

		m_EntityMap.erase(entity.GetUUID());
		m_PoseCache->Forget(entity.GetHandle());
		m_Registry.destroy(entity.GetHandle());
	}

	Entity Scene::DuplicateEntity(Entity entity)
	{
		Entity duplicate = CreateEntity(entity.GetName());
		CopyComponents(AllComponents{}, m_Registry, entity.GetHandle(), m_Registry, duplicate.GetHandle());

		// The copy shares the parent but gets fresh copies of the children.
		auto& relationship = duplicate.GetComponent<RelationshipComponent>();
		relationship.Children.clear();
		if (Entity parent = duplicate.GetParent())
			parent.GetComponent<RelationshipComponent>().Children.push_back(duplicate.GetUUID());

		for (Entity child : entity.GetChildren())
		{
			Entity childCopy = DuplicateEntity(child);
			SetParent(childCopy, duplicate, false);
		}
		return duplicate;
	}

	Entity Scene::GetEntityByUUID(UUID uuid)
	{
		const auto it = m_EntityMap.find(uuid);
		PN_CORE_ASSERT(it != m_EntityMap.end(), "Entity UUID not found");
		return Entity(it->second, this);
	}

	std::optional<Entity> Scene::TryGetEntityByUUID(UUID uuid)
	{
		const auto it = m_EntityMap.find(uuid);
		if (it == m_EntityMap.end())
			return std::nullopt;
		return Entity(it->second, this);
	}

	Entity Scene::FindEntityByName(std::string_view name)
	{
		for (auto [entity, tag] : m_Registry.view<TagComponent>().each())
		{
			if (tag.Tag == name)
				return Entity(entity, this);
		}
		return {};
	}

	std::vector<Entity> Scene::GetAllEntities()
	{
		std::vector<Entity> entities;
		auto view = m_Registry.view<IDComponent>();
		entities.reserve(view.size());
		for (entt::entity entity : view)
			entities.emplace_back(entity, this);
		std::reverse(entities.begin(), entities.end());
		return entities;
	}

	std::vector<Entity> Scene::GetRootEntities()
	{
		std::vector<Entity> roots;
		for (Entity entity : GetAllEntities())
		{
			if (!entity.GetComponent<RelationshipComponent>().Parent.IsValid())
				roots.push_back(entity);
		}
		return roots;
	}

	bool Scene::IsAncestor(Entity ancestor, Entity entity)
	{
		Entity current = entity.GetParent();
		while (current)
		{
			if (current == ancestor)
				return true;
			current = current.GetParent();
		}
		return false;
	}

	void Scene::SetParent(Entity child, Entity parent, bool keepWorldTransform)
	{
		PN_CORE_ASSERT(child.IsValid() && parent.IsValid(), "Invalid entities");
		if (child == parent || IsAncestor(child, parent))
		{
			PN_CORE_WARN("Cannot parent '{}' to '{}': would create a cycle", child.GetName(), parent.GetName());
			return;
		}

		const glm::mat4 world = GetWorldTransform(child);
		Unparent(child, false);

		child.GetComponent<RelationshipComponent>().Parent = parent.GetUUID();
		parent.GetComponent<RelationshipComponent>().Children.push_back(child.GetUUID());

		if (keepWorldTransform)
			SetWorldTransform(child, world);
	}

	void Scene::Unparent(Entity child, bool keepWorldTransform)
	{
		Entity parent = child.GetParent();
		if (!parent)
		{
			child.GetComponent<RelationshipComponent>().Parent = UUID::Invalid;
			return;
		}
		const glm::mat4 world = GetWorldTransform(child);
		std::erase(parent.GetComponent<RelationshipComponent>().Children, child.GetUUID());
		child.GetComponent<RelationshipComponent>().Parent = UUID::Invalid;
		if (keepWorldTransform)
			child.GetComponent<TransformComponent>().SetTransform(world);
	}

	glm::mat4 Scene::GetParentFrame(Entity entity)
	{
		Entity parent = entity.GetParent();
		if (!parent)
			return glm::mat4(1.0f);
		glm::mat4 frame = GetWorldTransform(parent);
		if (const BoneAttachmentComponent* attachment = entity.TryGetComponent<BoneAttachmentComponent>())
		{
			if (const std::optional<glm::mat4> bone = m_PoseCache->GetNodeFrame(parent, attachment->Bone))
				frame = frame * (attachment->FollowRotation ? *bone : glm::translate(glm::mat4(1.0f), glm::vec3((*bone)[3])));
		}
		return frame;
	}

	glm::quat Scene::GetParentFrameRotation(Entity entity)
	{
		Entity parent = entity.GetParent();
		if (!parent)
			return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		glm::quat rotation = GetWorldRotation(parent);
		if (const BoneAttachmentComponent* attachment = entity.TryGetComponent<BoneAttachmentComponent>())
		{
			const std::optional<glm::mat4> bone = attachment->FollowRotation ? m_PoseCache->GetNodeFrame(parent, attachment->Bone) : std::nullopt;
			if (bone)
				rotation = rotation * glm::quat_cast(glm::mat3(*bone));
		}
		return glm::normalize(rotation);
	}

	std::optional<glm::mat4> Scene::GetBoneWorldTransform(Entity entity, std::string_view bone)
	{
		const std::optional<glm::mat4> frame = m_PoseCache->GetNodeFrame(entity, bone);
		if (!frame)
			return std::nullopt;
		return GetWorldTransform(entity) * *frame;
	}

	glm::mat4 Scene::GetWorldTransform(Entity entity)
	{
		return GetParentFrame(entity) * entity.GetComponent<TransformComponent>().GetTransform();
	}

	glm::vec3 Scene::GetWorldPosition(Entity entity) { return glm::vec3(GetWorldTransform(entity)[3]); }

	glm::quat Scene::GetWorldRotation(Entity entity)
	{
		return glm::normalize(GetParentFrameRotation(entity) * entity.GetComponent<TransformComponent>().Rotation);
	}

	void Scene::SetWorldTransform(Entity entity, const glm::mat4& worldTransform)
	{
		entity.GetComponent<TransformComponent>().SetTransform(glm::inverse(GetParentFrame(entity)) * worldTransform);
	}

	Entity Scene::GetPrimaryCameraEntity()
	{
		Entity fallback;
		for (auto [entity, camera] : m_Registry.view<CameraComponent>().each())
		{
			if (camera.Primary)
				return Entity(entity, this);
			if (!fallback)
				fallback = Entity(entity, this);
		}
		return fallback;
	}

	Entity Scene::GetEnvironmentEntity()
	{
		auto view = m_Registry.view<EnvironmentComponent>();
		if (view.empty())
			return {};
		return Entity(view.front(), this);
	}

	Entity Scene::GetShadowedDirectionalLight()
	{
		Entity best;
		float bestStrength = -1.0f;
		for (auto [handle, light] : m_Registry.view<DirectionalLightComponent>().each())
		{
			if (!light.Enabled || !light.CastShadows)
				continue;
			Entity entity(handle, this);
			const float strength = Math::Luminance(light.Color) * light.Intensity;
			if (strength > bestStrength || (strength == bestStrength && entity.GetUUID() < best.GetUUID()))
			{
				best = entity;
				bestStrength = strength;
			}
		}
		return best;
	}

	std::optional<bool> Scene::ConsumeCursorLockRequest()
	{
		std::optional<bool> request = m_RequestedCursorLock;
		m_RequestedCursorLock.reset();
		return request;
	}

	void Scene::OnRuntimeStart()
	{
		PN_CORE_ASSERT(!m_IsRunning, "Scene already running");
		m_IsRunning = true;
		m_Time = 0.0f;
		m_FrameCount = 0;
		m_TestReport = {};
		m_RandomState = m_RandomSeed;

		m_PhysicsWorld = CreateScope<PhysicsWorld>(*this);
		m_AudioScene = CreateScope<AudioScene>(*this, m_AudioDeviceEnabled);
		m_PerceptionSystem = CreateScope<PerceptionSystem>(*this);
		m_FogOfWarSystem = CreateScope<FogOfWarSystem>(*this);
		m_StimSystem = CreateScope<StimSystem>(*this);
		m_NavigationSystem = CreateScope<NavigationSystem>(*this);
		m_ScriptEngine = CreateScope<ScriptEngine>(*this);

		m_IsUpdating = true;
		m_PhysicsWorld->Start();
		m_BounceLight = CreateScope<BounceLight>();
		m_BounceLight->Bake(*this);
		// Scenes that declare navmesh settings bake before scripts start (others bake on first use).
		if (!m_Registry.view<NavMeshComponent>().empty())
		{
			std::string error;
			m_NavigationSystem->Bake(error);
		}
		m_AudioScene->Start();
		m_ScriptEngine->Start();
		m_IsUpdating = false;
		FlushPendingDestroys();
	}

	void Scene::OnRuntimeStop()
	{
		if (!m_IsRunning)
			return;

		if (m_ScriptEngine)
			m_ScriptEngine->Stop();
		FlushPendingDestroys();

		m_ScriptEngine.reset();
		m_NavigationSystem.reset();
		m_StimSystem.reset();
		m_PerceptionSystem.reset();
		m_FogOfWarSystem.reset();
		if (m_AudioScene)
			m_AudioScene->Stop();
		m_AudioScene.reset();
		m_BounceLight.reset();
		if (m_PhysicsWorld)
			m_PhysicsWorld->Stop();
		m_PhysicsWorld.reset();
		m_IsRunning = false;
	}

	void Scene::OnUpdateRuntime(Timestep ts)
	{
		if (!m_IsRunning)
			return;
		if (m_IsPaused)
		{
			if (m_StepFrames <= 0)
				return;
			m_StepFrames--;
		}
		RunRuntimeFrame(ts);
	}

	void Scene::RunRuntimeFrame(Timestep ts)
	{
		m_IsUpdating = true;
		m_Overlay->Clear();

		// Each system's share of the frame, for the performance monitor (a clock read per system).
		using Clock = std::chrono::steady_clock;
		Clock::time_point mark = Clock::now();
		auto lap = [&mark](float& milliseconds) {
			const Clock::time_point now = Clock::now();
			milliseconds = std::chrono::duration<float, std::milli>(now - mark).count();
			mark = now;
		};
		SceneFrameProfile& profile = m_FrameProfile;

		m_ScriptEngine->Update(ts);
		lap(profile.Scripts);
		m_NavigationSystem->Update(ts);
		lap(profile.Navigation);
		m_PhysicsWorld->Step(ts);
		lap(profile.Physics);
		for (const ContactEvent& contact : m_PhysicsWorld->ConsumeContactEvents())
		{
			m_ScriptEngine->OnCollision(contact.EntityA, contact.EntityB);
			m_StimSystem->OnContact(contact.EntityA, contact.EntityB, contact.Point, contact.VelocityA, contact.VelocityB);
			EmitImpactNoise(contact.EntityA, contact.EntityB, contact.Point, contact.Speed);
			EmitImpactNoise(contact.EntityB, contact.EntityA, contact.Point, contact.Speed);
		}
		lap(profile.Contacts);
		m_StimSystem->Update(ts);
		lap(profile.Stims);
		m_PerceptionSystem->Update(ts);
		lap(profile.Perception);
		UpdateSmokeVolumes(ts);
		lap(profile.Smoke);
		m_AudioScene->Update(ts);
		lap(profile.Audio);
		RagdollSystem::Update(*this); // limp bodies pose their skeletons before the animation is drawn
		lap(profile.Ragdolls);
		AnimationSystem::Update(*this, ts);
		lap(profile.Animation);
		m_FogOfWarSystem->Update(ts); // what the player sees, once everything has moved
		lap(profile.FogOfWar);

		m_IsUpdating = false;
		FlushPendingDestroys();
		lap(profile.Destruction);

		m_Time += ts;
		m_FrameCount++;
	}

	float Scene::NextRandom()
	{
		// splitmix64: every seed (including 0) gives a well mixed sequence.
		uint64_t z = (m_RandomState += 0x9E3779B97F4A7C15ull);
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		z ^= z >> 31;
		return static_cast<float>(z >> 40) / static_cast<float>(1ull << 24);
	}

	void Scene::OnUpdateEditor(Timestep)
	{
		// The editor scene is static; rendering reads it directly.
	}

	void Scene::EmitImpactNoise(UUID object, UUID other, const glm::vec3& point, float speed)
	{
		constexpr float Cooldown = 0.25f; // a bouncing or rolling object does not chatter
		std::optional<Entity> entity = TryGetEntityByUUID(object);
		if (!entity)
			return;
		SurfaceComponent* surface = entity->TryGetComponent<SurfaceComponent>();
		const RigidBodyComponent* body = entity->TryGetComponent<RigidBodyComponent>();
		if (!surface || surface->ImpactLoudness <= 0.0f || !body || body->Type != RigidBodyType::Dynamic)
			return;
		if (surface->RuntimeLastImpactTime >= 0.0f && m_Time - surface->RuntimeLastImpactTime < Cooldown)
			return;

		float modifier = 0.0f;
		if (std::optional<Entity> hit = TryGetEntityByUUID(other))
		{
			if (const SurfaceComponent* hitSurface = hit->TryGetComponent<SurfaceComponent>())
				modifier = hitSurface->NoiseModifier;
		}
		const float loudness = PerceptionModel::ImpactLoudness(surface->ImpactLoudness, speed, modifier);
		if (loudness <= 0.0f)
			return;
		surface->RuntimeLastImpactTime = m_Time;
		m_PerceptionSystem->EmitNoise(point, loudness, object, "Impact." + surface->Material);
		if (!surface->ImpactSound.empty())
			m_AudioScene->PlayOneShot(surface->ImpactSound, point, std::clamp(loudness / 10.0f, 0.1f, 1.0f), 0.0f);
	}

	void Scene::UpdateSmokeVolumes(Timestep ts)
	{
		for (auto [entity, smoke] : m_Registry.view<SmokeVolumeComponent>().each())
		{
			if (smoke.Lifetime <= 0.0f)
				continue;
			smoke.RuntimeAge += ts;
			if (smoke.RuntimeAge >= smoke.Lifetime)
				DestroyEntity(Entity(entity, this));
		}
		// Fog volumes with a lifetime are passing clouds (a gas bolt's): they fade (FogLifetimeFade) and go the same way.
		for (auto [entity, fog] : m_Registry.view<FogVolumeComponent>().each())
		{
			if (fog.Lifetime <= 0.0f)
				continue;
			fog.RuntimeAge += ts;
			if (fog.RuntimeAge >= fog.Lifetime)
				DestroyEntity(Entity(entity, this));
		}
	}

	void Scene::OnViewportResize(uint32_t width, uint32_t height)
	{
		m_ViewportWidth = std::max(width, 1u);
		m_ViewportHeight = std::max(height, 1u);
	}

	float Scene::GetUIScale() const { return OverlayScaleFor(m_ViewportHeight); }

}
