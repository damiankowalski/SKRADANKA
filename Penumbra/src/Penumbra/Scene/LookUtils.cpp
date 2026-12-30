#include "pnpch.h"
#include "Penumbra/Scene/LookUtils.h"

#include "Penumbra/Math/Math.h"
#include "Penumbra/Scene/Entity.h"
#include "Penumbra/Scene/Scene.h"

#include <glm/gtc/quaternion.hpp>

#include <algorithm>

namespace Penumbra {

	float LookWeight(const LookVolumeComponent& volume, const glm::vec3& local)
	{
		const glm::vec3 inside = Math::Finite(volume.HalfExtents, glm::vec3(0.0f)) - glm::abs(local);
		const float depth = std::min({ inside.x, inside.y, inside.z });
		if (!(depth > 0.0f))
			return 0.0f;
		const float fade = Math::Finite(volume.EdgeFade, 0.0f);
		const float t = fade > 0.0f ? std::min(depth / fade, 1.0f) : 1.0f;
		return t * t * (3.0f - 2.0f * t);
	}

	EnvironmentComponent LookFrom(Scene& scene, const glm::vec3& eye, EnvironmentComponent environment)
	{
		struct Held
		{
			const LookVolumeComponent* Volume;
			float Weight;
			float Size;
		};
		std::vector<Held> held;
		for (auto [handle, volume] : scene.GetRegistry().view<LookVolumeComponent>().each())
		{
			if (!volume.Enabled)
				continue;
			Entity entity(handle, &scene);
			const glm::quat toLocal = glm::inverse(glm::normalize(scene.GetWorldRotation(entity)));
			const float weight = LookWeight(volume, toLocal * (eye - scene.GetWorldPosition(entity)));
			if (weight > 0.0f)
				held.push_back({ &volume, weight, volume.HalfExtents.x * volume.HalfExtents.y * volume.HalfExtents.z });
		}
		std::stable_sort(held.begin(), held.end(), [](const Held& a, const Held& b) { return a.Size > b.Size; });
		for (const auto& [volume, weight, size] : held)
		{
			auto blend = [weight = weight](float& value, float look) { value += (Math::Finite(look, value) - value) * weight; };
			blend(environment.Contrast, volume->Contrast);
			blend(environment.Saturation, volume->Saturation);
			blend(environment.Vignette, volume->Vignette);
			blend(environment.BloomIntensity, std::max(volume->BloomIntensity, 0.0f));
			blend(environment.SSAOIntensity, volume->SSAOIntensity);
			blend(environment.SSAODirect, volume->SSAODirect);
		}
		return environment;
	}

	bool IsSunless(Scene& scene, const glm::vec3& eye)
	{
		for (auto [handle, volume] : scene.GetRegistry().view<SunlessVolumeComponent>().each())
		{
			if (!volume.Enabled)
				continue;
			Entity entity(handle, &scene);
			const glm::quat toLocal = glm::inverse(glm::normalize(scene.GetWorldRotation(entity)));
			const glm::vec3 local = glm::abs(toLocal * (eye - scene.GetWorldPosition(entity)));
			if (glm::all(glm::lessThan(local, Math::Finite(volume.HalfExtents, glm::vec3(0.0f)))))
				return true;
		}
		return false;
	}

}
