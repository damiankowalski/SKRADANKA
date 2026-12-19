#pragma once

#include "Penumbra/Core/Base.h"

#include <algorithm>

// A scene wet after rain (EnvironmentComponent::Wetness): every static surface darkens as water fills its pores, and
// glistens. The darkening is the same for the picture (shaders/ViewBindings.hlsli, ApplyWetness) and for the guards'
// eyes (perception reads a wall's colour through it), so a thief against wet stone is judged against the stone as
// drawn. The gloss and the puddles are the picture's only: perception lights surfaces as matte. Change both or neither.

namespace Penumbra {

	// The darkest a soaked surface gets: its albedo times this at Wetness 1.
	constexpr float WetAlbedoFloor = 0.6f;

	// The share of a static surface's albedo left at `wetness` (0 dry .. 1 soaked). Characters are not wetted.
	inline float WetAlbedo(float wetness)
	{
		const float w = std::clamp(wetness, 0.0f, 1.0f);
		return 1.0f - (1.0f - WetAlbedoFloor) * w;
	}

}
