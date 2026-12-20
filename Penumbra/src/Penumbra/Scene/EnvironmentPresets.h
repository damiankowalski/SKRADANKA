#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Scene/Entity.h"

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace Penumbra {

	// A named starting point for a place's look (fog, wetness, colour grading, ambient occlusion...): the
	// EnvironmentComponent fields it sets, from Penumbra/presets/EnvironmentPresets.json (also read by
	// Tools/BuildDemoProject.py, so the demo's street and tavern are their presets).
	struct EnvironmentPreset
	{
		std::string Name;
		std::string Description; // what it is for and what goes with it (the moon, the rooms' settings)
		nlohmann::json Environment; // EnvironmentComponent fields; the rest keep their defaults
	};

	namespace EnvironmentPresets {

		// Every preset, in the file's order (built in: every project has them).
		const std::vector<EnvironmentPreset>& GetAll();
		const EnvironmentPreset* Find(std::string_view name);

		// Gives the entity's EnvironmentComponent (added when missing) the preset's values and every other field its
		// default, except the sky map (EnvironmentMap: the project's own picture). False with `error` for an unknown
		// name or a value the component refuses.
		bool Apply(Entity entity, std::string_view name, std::string& error);

	}

}
