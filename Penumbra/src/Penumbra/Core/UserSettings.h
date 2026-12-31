#pragma once

#include "Penumbra/Core/Base.h"

#include <array>
#include <filesystem>
#include <string>

namespace Penumbra {

	// The user's own choices for the developer tools, shared by the editor and the runtime and kept outside
	// projects (FileSystem::GetUserDataDirectory()/Settings.json). Never part of a scene or a project.
	struct UserSettings
	{
		static constexpr float MinUiScale = 0.5f;
		static constexpr float MaxUiScale = 2.0f;
		static constexpr float MinRenderScale = 0.25f;
		static constexpr float MaxRenderScale = 1.0f;

		// UI size on top of what the screen needs (DPI in the editor, window height in the runtime).
		float UiScale = 1.0f;
		// The 3D picture's resolution as a part of the window's pixels; 0 = automatic (one 3D pixel per
		// window unit: full resolution on a normal screen, half on Retina, the frame rate of a normal screen).
		float RenderScale = 0.0f;
		// The picture's quality level by name (Renderer/RenderQuality.h: "low", "medium", "high", "ultra"); the runtime
		// reads it, and an unknown name is Medium.
		std::string Quality = "medium";
		// The game's volumes, 0-1: everything, effects, ambience, music, speech (Audio/AudioScene.h, AudioVolumes).
		static constexpr size_t VolumeCount = 5;
		static constexpr std::array<const char*, VolumeCount> VolumeNames = { "Master", "Effects", "Ambience", "Music", "Speech" };
		std::array<float, VolumeCount> Volumes{ 1.0f, 1.0f, 1.0f, 1.0f, 1.0f };

		// Missing file: defaults, true. Unreadable or invalid file: defaults, false and `error`.
		// Values out of range are clamped.
		static bool Load(const std::filesystem::path& path, UserSettings& settings, std::string& error);
		bool Save(const std::filesystem::path& path, std::string& error) const;

		static std::filesystem::path GetDefaultPath();
		// Loads from GetDefaultPath(), logging a problem instead of failing.
		static UserSettings LoadDefault();
		void SaveDefault() const;

		// The render scale in use for a window with `framebufferScale` pixels per window unit.
		float ResolveRenderScale(float framebufferScale) const;
	};

}
