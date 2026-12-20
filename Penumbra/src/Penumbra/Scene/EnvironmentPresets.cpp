#include "pnpch.h"
#include "Penumbra/Scene/EnvironmentPresets.h"

#include "Penumbra/Generated/EnvironmentPresetsData.h"
#include "Penumbra/Scene/ComponentRegistry.h"
#include "Penumbra/Scene/Components.h"

namespace Penumbra::EnvironmentPresets {

	namespace {

		std::vector<EnvironmentPreset> Load()
		{
			std::vector<EnvironmentPreset> presets;
			// Ordered: the presets keep the file's order (the editor's menu, environment.presets).
			const nlohmann::ordered_json document = nlohmann::ordered_json::parse(Generated::EnvironmentPresetsJson, nullptr, false);
			if (!document.is_object())
			{
				PN_CORE_ERROR("Environment presets: EnvironmentPresets.json is not a JSON object");
				return presets;
			}
			for (const auto& [name, entry] : document.items())
			{
				if (!entry.is_object() || !entry.contains("Environment") || !entry["Environment"].is_object())
				{
					PN_CORE_ERROR("Environment presets: '{}' has no Environment object", name);
					continue;
				}
				presets.push_back({ name, entry.value("Description", std::string()), nlohmann::json::parse(entry["Environment"].dump()) });
			}
			return presets;
		}

	}

	const std::vector<EnvironmentPreset>& GetAll()
	{
		static const std::vector<EnvironmentPreset> s_Presets = Load();
		return s_Presets;
	}

	const EnvironmentPreset* Find(std::string_view name)
	{
		for (const EnvironmentPreset& preset : GetAll())
		{
			if (preset.Name == name)
				return &preset;
		}
		return nullptr;
	}

	bool Apply(Entity entity, std::string_view name, std::string& error)
	{
		const EnvironmentPreset* preset = Find(name);
		if (!preset)
		{
			error = std::format("no environment preset '{}'", name);
			return false;
		}
		const ComponentInfo* info = ComponentRegistry::Find("Environment");
		PN_CORE_ASSERT(info, "the Environment component is registered");
		if (!entity)
		{
			error = "no entity to apply the environment preset to";
			return false;
		}
		const std::string map = entity.HasComponent<EnvironmentComponent>() ? entity.GetComponent<EnvironmentComponent>().EnvironmentMap : std::string();
		nlohmann::json values = info->Defaults();
		values.merge_patch(preset->Environment);
		values["EnvironmentMap"] = map;
		// Checked on a copy first: a preset value the component refuses leaves the entity as it was.
		EnvironmentComponent before = entity.HasComponent<EnvironmentComponent>() ? entity.GetComponent<EnvironmentComponent>() : EnvironmentComponent{};
		const bool had = entity.HasComponent<EnvironmentComponent>();
		if (!had)
			entity.AddComponent<EnvironmentComponent>();
		if (!info->Deserialize(entity, values, error))
		{
			error = std::format("environment preset '{}': {}", name, error);
			if (had)
				entity.GetComponent<EnvironmentComponent>() = before;
			else
				entity.RemoveComponent<EnvironmentComponent>();
			return false;
		}
		return true;
	}

}
