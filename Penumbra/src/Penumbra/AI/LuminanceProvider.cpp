#include "pnpch.h"
#include "Penumbra/AI/LuminanceProvider.h"

#include "Penumbra/AI/PerceptionModel.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/FogUtils.h"
#include "Penumbra/Scene/LightUtils.h"
#include "Penumbra/Scene/VariationUtils.h"
#include "Penumbra/Scene/WetnessUtils.h"

#include <glm/gtc/constants.hpp>

#include <limits>

namespace Penumbra {

	using PerceptionModel::MaxFoliageLayers;
	using PerceptionModel::MinFoliageTransmittance;

	namespace {
		constexpr float ShadowBias = 0.03f;
		constexpr float DirectionalShadowDistance = 200.0f;

		void CollectRelated(Entity entity, std::vector<UUID>& related)
		{
			related.push_back(entity.GetUUID());
			for (Entity parent = entity.GetParent(); parent; parent = parent.GetParent())
				related.push_back(parent.GetUUID());
			std::vector<Entity> stack = entity.GetChildren();
			while (!stack.empty())
			{
				Entity child = stack.back();
				stack.pop_back();
				related.push_back(child.GetUUID());
				for (Entity grandChild : child.GetChildren())
					stack.push_back(grandChild);
			}
		}

		bool Contains(const std::vector<UUID>& list, UUID value) { return std::find(list.begin(), list.end(), value) != list.end(); }
	}

	void AnalyticLuminanceProvider::BeginFrame(float time)
	{
		m_Lights.clear();
		auto& registry = m_Scene.GetRegistry();

		// As the renderer: of the shadow-casting directional lights only the one with the shadow map lights anything.
		const Entity shadowed = m_Scene.GetShadowedDirectionalLight();
		for (auto [handle, light] : registry.view<DirectionalLightComponent>().each())
		{
			if (!light.Enabled)
				continue;
			Entity entity(handle, &m_Scene);
			if (light.CastShadows && entity != shadowed)
				continue;
			LightSample sample;
			sample.Type = LightSample::Kind::Directional;
			sample.Owner = entity.GetUUID();
			sample.Direction = glm::normalize(Math::Forward(m_Scene.GetWorldRotation(entity)));
			sample.Intensity = Math::Luminance(light.Color) * light.Intensity;
			sample.CastsShadows = light.CastShadows;
			sample.RenderShadows = light.CastShadows;
			CollectRelated(entity, sample.Related);
			m_Lights.push_back(std::move(sample));
		}

		m_Rooms = GatherRooms(m_Scene);
		m_Decals = GatherDecals(m_Scene, glm::vec3(0.0f), std::numeric_limits<size_t>::max());
		const std::vector<RoomBox>& rooms = m_Rooms;
		for (auto [handle, light] : registry.view<PointLightComponent>().each())
		{
			if (!light.Enabled)
				continue;
			Entity entity(handle, &m_Scene);
			LightSample sample;
			sample.Type = LightSample::Kind::Point;
			sample.Owner = entity.GetUUID();
			sample.Position = m_Scene.GetWorldPosition(entity);
			sample.Range = light.Range;
			sample.SourceRadius = LightUtils::ClampSourceRadius(light.SourceRadius);
			sample.Intensity = Math::Luminance(light.Color) * light.Intensity * LightUtils::Flicker(time, sample.Owner, light.Flicker);
			// Point lights cast shadows for perception regardless of the render flag: NPCs must
			// never see through walls just because a light is not rendering shadow maps.
			sample.CastsShadows = true;
			sample.RenderShadows = light.CastShadows;
			sample.Room = BoundingRoom(rooms, sample.Position);
			CollectRelated(entity, sample.Related);
			m_Lights.push_back(std::move(sample));
		}

		for (auto [handle, light] : registry.view<SpotLightComponent>().each())
		{
			if (!light.Enabled)
				continue;
			Entity entity(handle, &m_Scene);
			LightSample sample;
			sample.Type = LightSample::Kind::Spot;
			sample.Owner = entity.GetUUID();
			sample.Position = m_Scene.GetWorldPosition(entity);
			sample.Direction = glm::normalize(Math::Forward(m_Scene.GetWorldRotation(entity)));
			sample.Range = light.Range;
			sample.Intensity = Math::Luminance(light.Color) * light.Intensity;
			sample.CosOuter = std::cos(glm::radians(light.OuterAngle));
			sample.CosInner = std::cos(glm::radians(std::min(light.InnerAngle, light.OuterAngle)));
			sample.CastsShadows = true;
			sample.RenderShadows = light.CastShadows;
			sample.Room = BoundingRoom(rooms, sample.Position);
			CollectRelated(entity, sample.Related);
			m_Lights.push_back(std::move(sample));
		}

		m_Ambient = 0.0f;
		m_SkyLuminance = 0.0f;
		m_WetAlbedo = 1.0f;
		if (Entity environment = m_Scene.GetEnvironmentEntity())
		{
			const auto& env = environment.GetComponent<EnvironmentComponent>();
			m_WetAlbedo = WetAlbedo(Math::Finite(env.Wetness, 0.0f));
			const float ambient = Math::Luminance(env.AmbientColor);
			m_Ambient = ambient * glm::pi<float>() * (env.EnvironmentMap.empty() ? 1.0f : env.EnvironmentIntensity);
			m_SkyLuminance = ambient * env.SkyboxIntensity;
		}
	}

	float AnalyticLuminanceProvider::Transmittance(const glm::vec3& point, const LightSample& light, const std::vector<UUID>& ignore) const
	{
		const PhysicsWorld* physics = m_Scene.GetPhysicsWorld();
		if (!physics || !light.CastsShadows)
			return 1.0f;

		glm::vec3 direction;
		float distance;
		if (light.Type == LightSample::Kind::Directional)
		{
			direction = -light.Direction;
			distance = DirectionalShadowDistance;
		}
		else
		{
			direction = light.Position - point;
			distance = glm::length(direction);
			if (distance < Math::Epsilon)
				return 1.0f;
			direction /= distance;
		}

		// Walls stop the light; leaves (RigidBodyComponent::SightDensity) let a share of it through, each clump once.
		std::vector<UUID> passed;
		auto stopOf = [&](UUID entity) {
			if (Contains(ignore, entity) || Contains(light.Related, entity) || Contains(passed, entity))
				return 0.0f;
			std::optional<Entity> hit = m_Scene.TryGetEntityByUUID(entity);
			if (!hit)
				return 0.0f;
			const RigidBodyComponent* body = hit->TryGetComponent<RigidBodyComponent>();
			return body ? body->SightStop() : 1.0f;
		};
		auto filter = [&](UUID entity) { return stopOf(entity) > 0.0f; };
		const glm::vec3 start = point + direction * ShadowBias;
		const float length = std::max(distance - ShadowBias * 2.0f, 0.0f);
		float transmittance = 1.0f;
		for (int clump = 0; clump < MaxFoliageLayers; clump++)
		{
			const std::optional<RaycastHit> hit = physics->Raycast(start, direction, length, filter, true);
			if (!hit)
				return transmittance;
			const float stop = stopOf(hit->Entity);
			transmittance *= 1.0f - stop;
			if (transmittance <= MinFoliageTransmittance)
				return 0.0f;
			passed.push_back(hit->Entity);
		}
		return 0.0f;
	}

	float PointLighting::AmbientFacing(const glm::vec3& normal) const
	{
		const glm::vec3 n = BounceToLocal * normal;
		float total = Ambient;
		for (int axis = 0; axis < 3; axis++)
			total += n[axis] * n[axis] * Bounce[static_cast<size_t>(axis * 2 + (n[axis] < 0.0f ? 1 : 0))];
		return std::max(total, 0.0f);
	}

	float PointLighting::AmbientRounded(const glm::vec3& viewDirection) const
	{
		// The mean of AmbientFacing over the half of a sphere the viewer sees (by its area in the view): each axis
		// weighs (1 + v^2) / 4, shared between its two ends by how far each one turns to the viewer.
		const glm::vec3 v = BounceToLocal * viewDirection;
		float total = Ambient;
		for (int axis = 0; axis < 3; axis++)
		{
			const float weight = (1.0f + v[axis] * v[axis]) * 0.25f;
			const float towards = (1.0f + v[axis]) * 0.5f;
			total += weight * (Bounce[static_cast<size_t>(axis * 2)] * towards + Bounce[static_cast<size_t>(axis * 2 + 1)] * (1.0f - towards));
		}
		return std::max(total, 0.0f);
	}

	float PointLighting::Facing(const glm::vec3& normal) const
	{
		float total = AmbientFacing(normal);
		for (const IncomingLight& light : Lights)
			total += light.Illuminance * std::max(glm::dot(normal, light.Direction), 0.0f);
		return total;
	}

	float PointLighting::Rounded(const glm::vec3& viewDirection) const
	{
		float total = AmbientRounded(viewDirection);
		for (const IncomingLight& light : Lights)
			total += light.Illuminance * (1.0f + glm::dot(viewDirection, light.Direction)) * 0.5f;
		return total;
	}

	float PointLighting::Average() const
	{
		float total = Ambient;
		for (const IncomingLight& light : Lights)
			total += light.Illuminance * 0.5f;
		return total;
	}

	void PointLighting::Shading(const glm::vec3& viewDirection, float& bright, float& dark) const
	{
		float level = AmbientRounded(viewDirection);
		glm::vec3 across(0.0f);
		for (const IncomingLight& light : Lights)
		{
			const float c = glm::dot(light.Direction, viewDirection);
			const PerceptionModel::ShadingHalves halves = PerceptionModel::SphereShadingHalves(c);
			level += light.Illuminance * (halves.Lit + halves.Shade) * 0.5f;
			const glm::vec3 sideways = light.Direction - viewDirection * c;
			const float length = glm::length(sideways);
			if (length > 1e-4f)
				across += sideways / length * (light.Illuminance * (halves.Lit - halves.Shade) * 0.5f);
		}
		const float swing = glm::length(across);
		bright = level + swing;
		dark = std::max(level - swing, 0.0f);
	}

	PointLighting AnalyticLuminanceProvider::GatherLighting(const glm::vec3& point, const std::vector<UUID>& ignore) const
	{
		PointLighting lighting;
		// Inside a room only its share of the sky's ambient light (RoomComponent::SkyLight), as on screen.
		lighting.Ambient = m_Ambient > 0.0f ? m_Ambient * SkyLightAt(m_Rooms, point) : 0.0f;
		// And its bounce light (RoomComponent::Bounce), as on screen (without the screen's ambient occlusion).
		const BounceSample bounce = BounceAt(m_Rooms, point);
		const float mean = Math::Luminance(bounce.Average());
		lighting.Ambient += mean;
		lighting.BounceToLocal = bounce.ToLocal;
		for (size_t face = 0; face < lighting.Bounce.size(); face++)
			lighting.Bounce[face] = Math::Luminance(bounce.Faces[face]) - mean;
		for (const LightSample& light : m_Lights)
		{
			float contribution = 0.0f;
			glm::vec3 toLight;
			if (light.Type == LightSample::Kind::Directional)
			{
				toLight = -light.Direction;
				contribution = light.Intensity;
			}
			else
			{
				toLight = light.Position - point;
				const float distance = glm::length(toLight);
				if (distance >= light.Range || distance < Math::Epsilon || (light.Room && !InsideRoom(*light.Room, point, RoomMargin)))
					continue;
				toLight /= distance;
				contribution = light.Intensity * LightUtils::DistanceAttenuation(distance, light.Range, light.SourceRadius);
				if (light.Type == LightSample::Kind::Spot)
					contribution *= LightUtils::SpotAttenuation(-toLight, light.Direction, light.CosOuter, light.CosInner);
			}
			if (contribution <= 1e-6f)
				continue;
			contribution *= Transmittance(point, light, ignore);
			if (contribution <= 1e-6f)
				continue;
			lighting.Lights.push_back({ toLight, contribution });
		}
		return lighting;
	}

	float AnalyticLuminanceProvider::LampLight(Entity lamp, const glm::vec3& point) const
	{
		const PointLightComponent* light = lamp ? lamp.TryGetComponent<PointLightComponent>() : nullptr;
		if (!light)
			return 0.0f;
		LightSample sample;
		sample.Position = m_Scene.GetWorldPosition(lamp);
		sample.Intensity = Math::Luminance(light->Color) * std::max(light->Intensity, 0.0f);
		CollectRelated(lamp, sample.Related);
		const std::optional<RoomBox> bounds = BoundingRoom(m_Rooms, sample.Position);
		const float distance = glm::length(sample.Position - point);
		float total = 0.0f;
		if (distance < light->Range && distance >= Math::Epsilon && (!bounds || InsideRoom(*bounds, point, RoomMargin)))
			total = sample.Intensity * LightUtils::DistanceAttenuation(distance, light->Range, LightUtils::ClampSourceRadius(light->SourceRadius)) *
					Transmittance(point, sample, {});
		if (const BounceLight* bounce = m_Scene.GetBounceLight())
		{
			if (const std::optional<RoomBox> room = FindRoom(m_Rooms, point))
				total += Math::Luminance(bounce->From(room->Owner, room->ToLocal * (point - room->Center), lamp.GetUUID()) * light->Color) *
						 std::max(light->Intensity, 0.0f) * 4.0f * glm::pi<float>();
		}
		return total;
	}

	// Keep in step with CSFogScatter in shaders/Fog.hlsl: the same lamps, falloff and phase; a lamp with a shadow
	// map is shadowed (here by a ray), one without lights the fog at FogUnshadowedLight, the sun or moon in full.
	float AnalyticLuminanceProvider::FogLight(const glm::vec3& point, const glm::vec3& towardEye, float anisotropy) const
	{
		float total = 0.0f;
		const std::vector<UUID> none;
		for (const LightSample& light : m_Lights)
		{
			glm::vec3 toLight;
			float strength = light.Intensity;
			if (light.Type == LightSample::Kind::Directional)
				toLight = -light.Direction;
			else
			{
				toLight = light.Position - point;
				const float distance = glm::length(toLight);
				if (distance >= light.Range || distance < Math::Epsilon || (light.Room && !InsideRoom(*light.Room, point, RoomMargin)))
					continue;
				toLight /= distance;
				strength *= LightUtils::DistanceAttenuation(distance, light.Range, light.SourceRadius);
				if (light.Type == LightSample::Kind::Spot)
					strength *= LightUtils::SpotAttenuation(-toLight, light.Direction, light.CosOuter, light.CosInner);
			}
			if (strength <= 1e-7f)
				continue;
			if (light.RenderShadows)
			{
				strength *= Transmittance(point, light, none);
				if (strength <= 1e-7f)
					continue;
			}
			else if (light.Type != LightSample::Kind::Directional)
				strength *= FogUnshadowedLight;
			total += strength * FogPhase(glm::dot(-toLight, towardEye), anisotropy);
		}
		return total;
	}

	float AnalyticLuminanceProvider::Illuminance(const glm::vec3& point, const glm::vec3& normal, const std::vector<UUID>& ignore) const
	{
		const PointLighting lighting = GatherLighting(point, ignore);
		if (glm::dot(normal, normal) < 1e-8f)
		{
			float total = lighting.Ambient;
			for (const IncomingLight& light : lighting.Lights)
				total += light.Illuminance;
			return total;
		}
		return lighting.Facing(glm::normalize(normal));
	}

	float AnalyticLuminanceProvider::GrimeAt(const glm::vec3& point) const
	{
		return Penumbra::GrimeAt(m_Rooms, point);
	}

	float AnalyticLuminanceProvider::MarkedAlbedo(UUID entity, const glm::vec3& point, float albedo) const
	{
		const float grimy = albedo * GrimeAt(point);
		if (m_Decals.empty() && m_WetAlbedo >= 1.0f)
			return grimy;
		const std::optional<Entity> found = m_Scene.TryGetEntityByUUID(entity);
		if (found && found->HasComponent<AnimatorComponent>())
			return grimy; // a character: the renderer leaves skinned bodies out of decals and the rain's wetness
		const float wet = grimy * m_WetAlbedo; // WetnessUtils.h: as drawn (the shader wets before the decals)
		return m_Decals.empty() ? wet : ApplyDecals(m_Decals, point, wet);
	}

	SurfaceSample AnalyticLuminanceProvider::GetSurface(UUID entityID) const
	{
		SurfaceSample sample;
		std::optional<Entity> entity = m_Scene.TryGetEntityByUUID(entityID);
		if (!entity)
			return sample;

		// The colour as drawn: the material's (or the mesh's parts') base colour times the albedo texture's mean.
		if (std::optional<float> albedo = m_Albedo.Of(*entity))
			sample.Albedo = *albedo;
		// This copy's shade (MeshComponent::Variation), as the renderer tints it; skinned bodies are never varied.
		if (const MeshComponent* varied = entity->TryGetComponent<MeshComponent>(); varied && varied->Variation > 0.0f)
		{
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(varied->Mesh);
			if (!mesh || !mesh->IsSkinned())
				sample.Albedo *= VariationAlbedo(VariationAt(m_Scene.GetWorldPosition(*entity), varied->Variation));
		}
		if (const MaterialComponent* material = entity->TryGetComponent<MaterialComponent>())
		{
			sample.Emissive = material->EmissiveEnabled ? Math::Luminance(material->EmissiveColor) * material->EmissiveIntensity : 0.0f;
			return sample;
		}
		if (const MeshComponent* meshComponent = entity->TryGetComponent<MeshComponent>())
		{
			if (std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(meshComponent->Mesh); mesh && !mesh->Materials.empty())
				sample.Emissive = Math::Luminance(mesh->Materials.front().Emissive);
		}
		return sample;
	}

}
