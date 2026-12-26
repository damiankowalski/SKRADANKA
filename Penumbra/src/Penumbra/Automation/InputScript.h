#pragma once

#include "Penumbra/Core/Base.h"

#include <glm/glm.hpp>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Penumbra {

	class Scene;

	// Plays a game the way a person does, for tests an agent runs before handing an interactive scene to the owner
	// (PenumbraRuntime --drive <file.jsonl>, docs/Automation.md "Driving the runtime"): keys pressed and held, the
	// mouse moved and clicked in window units (what the operating system reports, so the whole path from the window
	// to the scripts is exercised), widgets clicked by the name their script marks them with (ui.mark), Lua checks
	// and screenshots. One JSON object per line ('#' lines are comments):
	//
	//   {"wait": 0.5}                      seconds of game time        {"frames": 3}
	//   {"press": "Tab"}                   down one frame, then up     {"hold": "W", "seconds": 1.0}
	//   {"move": [960, 540]}               the mouse, in the HUD's logical pixels (converted to window units)
	//   {"click": [960, 540]}              move, left button down, up  {"click_ui": "Effects"}  (a marked widget)
	//   {"expect": "return lab.open", "message": "the panel opens"}   Lua that must return true
	//   {"until": "return lab.ready", "seconds": 20, "message": "..."}  waits until the Lua is true, that long at most
	//                                      (what another process does, the network, takes a time nobody can write down)
	//   {"screenshot": "out/panel.png"}    the window, HUD included (the 3D picture when headless)
	//   {"budget": {"frame_ms": 14, "gpu_ms": 13, "draws": 900}, "seconds": 3, "message": "the street's budget"}
	//                                      the medians over the next seconds within the scene's budget: draws always,
	//                                      the times only on a real GPU in a window (a headless or software run's times
	//                                      say nothing about the game's). By quality level:
	//                                      {"budget": {"medium": {...}, "high": {...}}} (a level without one: not judged)
	//
	// A failed expectation or an unknown widget counts as a failure and the run goes on; the report lists each.
	// A budget's limits (each optional): the median frame and GPU times in milliseconds, the median draw calls.
	struct InputScriptBudget
	{
		std::optional<float> MaxFrameMs;
		std::optional<float> MaxGpuMs;
		std::optional<float> MaxDraws;
	};

	struct InputScriptStep
	{
		enum class Kind { Wait, Frames, Press, Hold, Move, Click, ClickUI, Expect, Until, Screenshot, Budget };
		Kind Type = Kind::Wait;
		std::string Text;        // key, widget name, Lua, path
		std::string Message;     // what an expectation means
		float Seconds = 0.0f;
		int Count = 0;           // frames
		glm::vec2 Point{ 0.0f }; // logical HUD pixels
		// A budget's limits by quality level ("" for every level): each optional.
		std::vector<std::pair<std::string, InputScriptBudget>> Budgets;
		int Line = 0;
	};

	// The frame before this one, as the runtime measured it (for budgets).
	struct InputScriptFrame
	{
		float FrameMs = 0.0f;       // wall time
		std::optional<float> GpuMs; // when the device has a timer
		uint32_t DrawCalls = 0;
		bool Timed = false;         // a window on a real GPU: the times mean something
	};

	// How HUD pixels map to the window's units (the mouse's): the runtime knows its window.
	struct InputScriptView
	{
		float WindowUnitsPerLogicalPixel = 1.0f;
		std::function<void(const std::filesystem::path&)> Screenshot;
		std::function<std::optional<InputScriptFrame>()> LastFrame; // empty or nullopt: nothing rendered
		std::string Quality; // the picture's quality level ("medium", "high"...): picks a budget's limits by level
	};

	class InputScript
	{
	public:
		// Untimed frames judge only the draws: a budget step ends after this many of them.
		static constexpr size_t UntimedBudgetFrames = 10;

		static std::optional<InputScript> Parse(const std::string& text, std::string& error);
		static std::optional<InputScript> Load(const std::filesystem::path& path, std::string& error);

		// Once per frame, before the scene updates: sets this frame's input and runs the steps that are due.
		void Update(float dt, Scene& scene, const InputScriptView& view);

		bool IsDone() const { return m_Index >= m_Steps.size(); }
		int GetFailures() const { return m_Failures; }
		const std::vector<std::string>& GetReport() const { return m_Report; }
		const std::vector<InputScriptStep>& GetSteps() const { return m_Steps; }

	private:
		void Next();
		void Record(const InputScriptStep& step, bool passed, const std::string& detail);
		void ReleaseHeld();
		void CheckBudget(const InputScriptStep& step, const std::string& quality);

	private:
		std::vector<InputScriptStep> m_Steps;
		size_t m_Index = 0;
		int m_Phase = 0;        // frames spent on the current step
		float m_Elapsed = 0.0f; // seconds spent on the current step
		std::string m_Release; // keys of the hold that just ended, released at the next update
		std::vector<InputScriptFrame> m_Frames; // the current budget's frames
		int m_Failures = 0;
		std::vector<std::string> m_Report;
	};

}
