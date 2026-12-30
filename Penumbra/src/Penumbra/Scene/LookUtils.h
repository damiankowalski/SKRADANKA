#pragma once

#include "Penumbra/Scene/Components.h"

#include <glm/glm.hpp>

// Look volumes (LookVolumeComponent): one place's own contrast, vignette, glow and creases. The picture only, chosen by
// where the camera is: the guards' eyes never ask.

namespace Penumbra {

	class Scene;

	// How much of a volume's look a camera at `local` (the volume's own axes, from its centre) gets: 0 outside, 1 from
	// EdgeFade metres inside every side.
	float LookWeight(const LookVolumeComponent& volume, const glm::vec3& local);

	// The environment as a camera at `eye` sees it: the look of every enabled volume holding it laid over, larger
	// volumes first, so the smallest has the last word. Values that are not numbers leave the environment's.
	EnvironmentComponent LookFrom(Scene& scene, const glm::vec3& eye, EnvironmentComponent environment);

	// Whether a camera at `eye` stands in an enabled SunlessVolumeComponent: nothing it sees is lit by the sun or the moon.
	bool IsSunless(Scene& scene, const glm::vec3& eye);

}
