#pragma once

#include "Penumbra/Scene/DecalUtils.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/RoomUtils.h"
#include "Penumbra/AI/AlbedoCache.h"
#include "Penumbra/Core/UUID.h"

#include <glm/glm.hpp>

#include <array>
#include <vector>

namespace Penumbra {

	class Scene;

	struct IncomingLight
	{
		glm::vec3 Direction{ 0.0f, 1.0f, 0.0f }; // towards the light
		float Illuminance = 0.0f;                // on a surface facing the light, shadows applied
	};

	// Unshadowed light arriving at a point, independent of any surface orientation, so one
	// gather can be evaluated for any normal or viewing direction.
	struct PointLighting
	{
		float Ambient = 0.0f; // the sky's share and the room's bounce light, averaged over every direction
		// How much more (or less) of the bounce light a surface facing each way along the room's axes takes than that
		// average (+x, -x, +y, -y, +z, -z; BounceSample), and the world's directions into those axes.
		std::array<float, 6> Bounce{};
		glm::mat3 BounceToLocal{ 1.0f };
		std::vector<IncomingLight> Lights;

		// The ambient light on a flat surface with normal n, and on the visible half of a rounded body.
		float AmbientFacing(const glm::vec3& normal) const;
		float AmbientRounded(const glm::vec3& viewDirection) const;

		// Flat surface with normal n (Lambert).
		float Facing(const glm::vec3& normal) const;
		// Rounded body (a person) seen from viewDirection (unit, from the body towards the viewer):
		// the visible half of a sphere receives on average E * (1 + cos) / 2 from each light, so a
		// side- or back-lit figure is still partly lit, as in reality.
		float Rounded(const glm::vec3& viewDirection) const;
		// Average over all viewing directions: how much light the body is standing in.
		float Average() const;
		// Self-shading of the rounded body seen from viewDirection (unit, from the body towards the viewer): the
		// light reaching its brighter and darker visible half (PerceptionModel::SphereShadingHalves per light; the
		// lights' bright sides add as vectors across the view, so two lamps on opposite sides cancel out). The
		// ambient light lifts both halves alike.
		void Shading(const glm::vec3& viewDirection, float& bright, float& dark) const;
	};

	struct SurfaceSample
	{
		float Albedo = 0.5f;   // luminance of the diffuse colour, its texture's mean included (AlbedoCache)
		float Emissive = 0.0f; // emitted luminance
	};

	// Source of brightness values for perception (spec section 5). The analytic provider
	// below is approach (1); a GPU "NPC eye" provider (approach 3) can implement the same
	// interface without touching the perception system.
	class LuminanceProvider
	{
	public:
		virtual ~LuminanceProvider() = default;

		virtual void BeginFrame(float time) = 0;
		// Illuminance arriving at a point. With a zero normal the point is treated as
		// omnidirectional (used for "how bright is it where I stand").
		virtual float Illuminance(const glm::vec3& point, const glm::vec3& normal, const std::vector<UUID>& ignore) const = 0;
		// All unshadowed light reaching a point (ambient plus each light's direction and strength).
		virtual PointLighting GatherLighting(const glm::vec3& point, const std::vector<UUID>& ignore) const = 0;
		virtual SurfaceSample GetSurface(UUID entity) const = 0;
		// The share of a surface's colour a room's grime leaves at a point (RoomUtils.h, GrimeAt; 1 clean).
		virtual float GrimeAt(const glm::vec3& /*point*/) const { return 1.0f; }
		// A surface's colour at a point as drawn: its room's grime, the rain's wetness (WetnessUtils.h), then the decals
		// over it (DecalUtils.h); characters take neither wetness nor decals, as the renderer draws them.
		virtual float MarkedAlbedo(UUID /*entity*/, const glm::vec3& /*point*/, float albedo) const { return albedo; }
		// Luminance of the sky seen when a sight line escapes the level.
		virtual float SkyLuminance() const = 0;
		// The lamps' light a speck of fog at the point sends towards the eye (towardEye: unit, from the point
		// to the eye), before FogScattering: each lamp's strength and falloff, its Henyey-Greenstein phase
		// (anisotropy) and its shadow as the renderer casts it (Scene/FogUtils.h, shaders/Fog.hlsl).
		virtual float FogLight(const glm::vec3& point, const glm::vec3& towardEye, float anisotropy) const = 0;
		// What one point lamp alone brings to a point when it burns at rest, whether it does now or not: its own light past
		// the walls, and what it sends back in an open room (RoomComponent::Open). Illuminance, as with a zero normal.
		virtual float LampLight(Entity /*lamp*/, const glm::vec3& /*point*/) const { return 0.0f; }
	};

	// Approach (1): sums the contributions of the scene's lights with physics shadow rays.
	class AnalyticLuminanceProvider final : public LuminanceProvider
	{
	public:
		explicit AnalyticLuminanceProvider(Scene& scene) : m_Scene(scene) {}

		void BeginFrame(float time) override;
		float Illuminance(const glm::vec3& point, const glm::vec3& normal, const std::vector<UUID>& ignore) const override;
		PointLighting GatherLighting(const glm::vec3& point, const std::vector<UUID>& ignore) const override;
		SurfaceSample GetSurface(UUID entity) const override;
		float GrimeAt(const glm::vec3& point) const override;
		float MarkedAlbedo(UUID entity, const glm::vec3& point, float albedo) const override;
		float SkyLuminance() const override { return m_SkyLuminance; }
		float FogLight(const glm::vec3& point, const glm::vec3& towardEye, float anisotropy) const override;
		float LampLight(Entity lamp, const glm::vec3& point) const override;

	private:
		struct LightSample
		{
			enum class Kind : uint8_t
			{
				Directional,
				Point,
				Spot
			};

			Kind Type = Kind::Point;
			UUID Owner = UUID::Invalid;
			std::vector<UUID> Related; // the light, its ancestors and descendants (the torch body itself)
			glm::vec3 Position{ 0.0f };
			glm::vec3 Direction{ 0.0f, -1.0f, 0.0f };
			float Intensity = 0.0f; // luminance of colour * intensity
			float Range = 0.0f;
			float SourceRadius = 1.0f; // PointLightComponent::SourceRadius
			float CosOuter = 0.0f;
			float CosInner = 1.0f;
			bool CastsShadows = true;
			bool RenderShadows = false; // the renderer gives it a shadow map (CastShadows): it shadows the fog
			std::optional<RoomBox> Room; // a lamp in a room lights only inside it (Scene/RoomUtils.h, as the renderer)
		};

		// The share of the light that reaches the point: 0 behind a wall, (1 - SightDensity) per clump of leaves.
		float Transmittance(const glm::vec3& point, const LightSample& light, const std::vector<UUID>& ignore) const;

	private:
		Scene& m_Scene;
		mutable AlbedoCache m_Albedo; // what surfaces look like on average, as drawn
		std::vector<LightSample> m_Lights;
		std::vector<RoomBox> m_Rooms; // this frame's (they bound the lamps and dim the sky's ambient light)
		std::vector<DecalBox> m_Decals; // this frame's, all of them
		float m_Ambient = 0.0f;
		float m_SkyLuminance = 0.0f;
		float m_WetAlbedo = 1.0f; // WetAlbedo(EnvironmentComponent::Wetness): the share of a static surface's colour
	};

}
