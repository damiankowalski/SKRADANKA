#include "pnpch.h"
#include "Penumbra/Automation/InputScript.h"

#include "Penumbra/Core/Input.h"
#include "Penumbra/Core/KeyCodes.h"
#include "Penumbra/Scene/Scene.h"
#include "Penumbra/Scripting/ScriptEngine.h"
#include "Penumbra/UI/Overlay.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <sstream>

namespace Penumbra {

	namespace {

		using json = nlohmann::json;

		constexpr int ScreenshotHoldFrames = 4;

		std::optional<glm::vec2> ReadPoint(const json& value)
		{
			if (!value.is_array() || value.size() != 2 || !value[0].is_number() || !value[1].is_number())
				return std::nullopt;
			return glm::vec2(value[0].get<float>(), value[1].get<float>());
		}

		// A key or a mouse button a drive holds: "W", "LeftShift", "MouseRight" (aiming the crossbow).
		struct Control
		{
			bool IsMouse = false;
			uint16_t Code = 0;
		};

		std::optional<Control> ControlFromName(std::string_view name)
		{
			if (name.starts_with("Mouse"))
			{
				if (const std::optional<MouseCode> button = MouseCodeFromName(name.substr(5)))
					return Control{ true, *button };
				return std::nullopt;
			}
			if (const std::optional<KeyCode> key = KeyCodeFromName(name))
				return Control{ false, *key };
			return std::nullopt;
		}

		// The controls of "W" or "LeftShift+W" or "MouseRight+MouseLeft" (held together); empty when a name is not one.
		std::vector<Control> KeysOf(std::string_view text)
		{
			std::vector<Control> keys;
			size_t start = 0;
			while (start <= text.size())
			{
				const size_t end = std::min(text.find('+', start), text.size());
				const std::optional<Control> control = ControlFromName(text.substr(start, end - start));
				if (!control)
					return {};
				keys.push_back(*control);
				start = end + 1;
			}
			return keys;
		}

		void SetKeys(std::string_view text, bool down)
		{
			for (const Control& control : KeysOf(text))
			{
				if (control.IsMouse)
					Input::SetMouseButtonState(control.Code, down);
				else
					Input::SetKeyState(control.Code, down);
			}
		}

		std::optional<InputScriptStep> ParseStep(const json& object, std::string& error)
		{
			InputScriptStep step;
			auto key = [&](const char* name) -> bool {
				if (!object[name].is_string() || KeysOf(object[name].get<std::string>()).empty())
				{
					error = std::format("'{}' needs a key name (A-Z, 0-9, Tab, Space, Escape, LeftShift, F1...), a mouse "
										"button (MouseLeft, MouseRight) or several held together (LeftShift+W)",
						name);
					return false;
				}
				step.Text = object[name].get<std::string>();
				return true;
			};
			if (object.contains("wait") && object["wait"].is_number())
			{
				step.Type = InputScriptStep::Kind::Wait;
				step.Seconds = object["wait"].get<float>();
			}
			else if (object.contains("frames") && object["frames"].is_number_integer())
			{
				step.Type = InputScriptStep::Kind::Frames;
				step.Count = object["frames"].get<int>();
			}
			else if (object.contains("press"))
			{
				step.Type = InputScriptStep::Kind::Press;
				if (!key("press"))
					return std::nullopt;
			}
			else if (object.contains("hold"))
			{
				step.Type = InputScriptStep::Kind::Hold;
				if (!key("hold"))
					return std::nullopt;
				step.Seconds = object.value("seconds", 0.5f);
			}
			else if (object.contains("move") || object.contains("click"))
			{
				const bool click = object.contains("click");
				step.Type = click ? InputScriptStep::Kind::Click : InputScriptStep::Kind::Move;
				const std::optional<glm::vec2> point = ReadPoint(object[click ? "click" : "move"]);
				if (!point)
				{
					error = "a point is [x, y] in the HUD's logical pixels";
					return std::nullopt;
				}
				step.Point = *point;
			}
			else if (object.contains("click_ui") && object["click_ui"].is_string())
			{
				step.Type = InputScriptStep::Kind::ClickUI;
				step.Text = object["click_ui"].get<std::string>();
			}
			else if (object.contains("expect") && object["expect"].is_string())
			{
				step.Type = InputScriptStep::Kind::Expect;
				step.Text = object["expect"].get<std::string>();
				step.Message = object.value("message", step.Text);
			}
			else if (object.contains("until") && object["until"].is_string())
			{
				step.Type = InputScriptStep::Kind::Until;
				step.Text = object["until"].get<std::string>();
				step.Message = object.value("message", step.Text);
				step.Seconds = object.value("seconds", 10.0f);
				if (!(step.Seconds > 0.0f))
				{
					error = "an until's seconds must be positive";
					return std::nullopt;
				}
			}
			else if (object.contains("screenshot") && object["screenshot"].is_string())
			{
				step.Type = InputScriptStep::Kind::Screenshot;
				step.Text = object["screenshot"].get<std::string>();
			}
			else if (object.contains("budget") && object["budget"].is_object())
			{
				step.Type = InputScriptStep::Kind::Budget;
				auto limits = [&](const json& budget, InputScriptBudget& into) -> bool {
					for (const auto& [name, value] : budget.items())
					{
						std::optional<float>* field = name == "frame_ms" ? &into.MaxFrameMs
													  : name == "gpu_ms" ? &into.MaxGpuMs
													  : name == "draws"	 ? &into.MaxDraws
																		 : nullptr;
						if (!field)
						{
							error = std::format("budget: '{}' is not frame_ms, gpu_ms or draws", name);
							return false;
						}
						if (!value.is_number() || !(value.get<float>() > 0.0f))
						{
							error = std::format("budget '{}' must be a positive number", name);
							return false;
						}
						*field = value.get<float>();
					}
					if (!into.MaxFrameMs && !into.MaxGpuMs && !into.MaxDraws)
					{
						error = "a budget needs frame_ms, gpu_ms or draws";
						return false;
					}
					return true;
				};
				const json& budget = object["budget"];
				// By quality level when every key is a level ({"medium": {...}, "high": {...}}), else one for all.
				const bool byLevel = !budget.empty() && std::all_of(budget.items().begin(), budget.items().end(), [](const auto& item) {
					return item.value().is_object();
				});
				if (byLevel)
				{
					for (const auto& [level, limitsOf] : budget.items())
					{
						if (level != "low" && level != "medium" && level != "high" && level != "ultra")
						{
							error = std::format("budget: '{}' is not a quality level (low, medium, high, ultra)", level);
							return std::nullopt;
						}
						InputScriptBudget limitsForLevel;
						if (!limits(limitsOf, limitsForLevel))
							return std::nullopt;
						step.Budgets.emplace_back(level, limitsForLevel);
					}
				}
				else
				{
					InputScriptBudget all;
					if (!limits(budget, all))
						return std::nullopt;
					step.Budgets.emplace_back("", all);
				}
				step.Seconds = object.value("seconds", 2.0f);
				if (!(step.Seconds > 0.0f))
				{
					error = "a budget's seconds must be positive";
					return std::nullopt;
				}
				step.Message = object.value("message", std::string("the frame budget"));
			}
			else
			{
				error = "expected one of wait, frames, press, hold, move, click, click_ui, expect, until, screenshot, budget";
				return std::nullopt;
			}
			return step;
		}

		void SetMouse(glm::vec2 logical, const InputScriptView& view)
		{
			Input::SetMousePosition(logical * view.WindowUnitsPerLogicalPixel);
		}

	}

	std::optional<InputScript> InputScript::Parse(const std::string& text, std::string& error)
	{
		InputScript script;
		std::istringstream stream(text);
		std::string line;
		int number = 0;
		while (std::getline(stream, line))
		{
			number++;
			const size_t first = line.find_first_not_of(" \t\r");
			if (first == std::string::npos || line[first] == '#')
				continue;
			const json object = json::parse(line, nullptr, false);
			if (object.is_discarded() || !object.is_object())
			{
				error = std::format("line {}: not a JSON object", number);
				return std::nullopt;
			}
			std::string stepError;
			std::optional<InputScriptStep> step = ParseStep(object, stepError);
			if (!step)
			{
				error = std::format("line {}: {}", number, stepError);
				return std::nullopt;
			}
			step->Line = number;
			script.m_Steps.push_back(*step);
		}
		return script;
	}

	std::optional<InputScript> InputScript::Load(const std::filesystem::path& path, std::string& error)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file)
		{
			error = std::format("cannot read {}", path.string());
			return std::nullopt;
		}
		std::stringstream text;
		text << file.rdbuf();
		std::optional<InputScript> script = Parse(text.str(), error);
		if (!script)
			error = std::format("{}: {}", path.string(), error);
		return script;
	}

	void InputScript::Next()
	{
		m_Index++;
		m_Phase = 0;
		m_Elapsed = 0.0f;
		// The script is over: nothing stays held after it.
		if (IsDone())
			ReleaseHeld();
	}

	void InputScript::ReleaseHeld()
	{
		if (m_Release.empty())
			return;
		SetKeys(m_Release, false);
		m_Release.clear();
	}

	void InputScript::Record(const InputScriptStep& step, bool passed, const std::string& detail)
	{
		if (!passed)
			m_Failures++;
		m_Report.push_back(std::format("{} line {}: {}", passed ? "PASS" : "FAIL", step.Line, detail));
	}

	namespace {
		float Median(std::vector<float> values)
		{
			std::sort(values.begin(), values.end());
			const size_t middle = values.size() / 2;
			return values.size() % 2 ? values[middle] : 0.5f * (values[middle - 1] + values[middle]);
		}
	}

	void InputScript::CheckBudget(const InputScriptStep& step, const std::string& quality)
	{
		const InputScriptBudget* budget = nullptr;
		for (const auto& [level, limits] : step.Budgets)
			if (level.empty() || level == quality)
				budget = &limits;
		if (!budget)
		{
			Record(step, true, std::format("{}: no budget for the {} quality level, not judged", step.Message, quality.empty() ? "unknown" : quality));
			return;
		}
		if (m_Frames.empty())
		{
			Record(step, false, std::format("{}: no frame was rendered to measure", step.Message));
			return;
		}
		std::vector<float> frameMs, gpuMs, draws;
		bool timed = true;
		for (const InputScriptFrame& frame : m_Frames)
		{
			frameMs.push_back(frame.FrameMs);
			if (frame.GpuMs)
				gpuMs.push_back(*frame.GpuMs);
			draws.push_back(static_cast<float>(frame.DrawCalls));
			timed = timed && frame.Timed;
		}
		std::vector<std::string> over, measured;
		auto check = [&](const char* name, const std::optional<float>& limit, const std::vector<float>& values, bool counts) {
			if (!limit)
				return;
			if (!counts)
			{
				measured.push_back(std::format("{} not timed here", name));
				return;
			}
			if (values.empty())
			{
				measured.push_back(std::format("{} not measured", name));
				return;
			}
			const float median = Median(values);
			measured.push_back(std::format("{} {:.1f} of {:.1f}", name, median, *limit));
			if (median > *limit)
				over.push_back(name);
		};
		check("frame_ms", budget->MaxFrameMs, frameMs, timed);
		check("gpu_ms", budget->MaxGpuMs, gpuMs, timed);
		check("draws", budget->MaxDraws, draws, true);
		std::string detail;
		for (const std::string& part : measured)
			detail += (detail.empty() ? "" : ", ") + part;
		Record(step, over.empty(), std::format("{} ({}{} frames: {}){}", step.Message, quality.empty() ? "" : quality + ", ", m_Frames.size(), detail,
										   over.empty() ? "" : " over budget"));
	}

	void InputScript::Update(float dt, Scene& scene, const InputScriptView& view)
	{
		// A finished hold kept its keys down through its last frame (the scripts saw them): they go up now.
		ReleaseHeld();
		// Steps that take no time run back to back; a step that spans frames returns until it is done.
		while (!IsDone())
		{
			const InputScriptStep& step = m_Steps[m_Index];
			const int phase = m_Phase++;
			switch (step.Type)
			{
				case InputScriptStep::Kind::Wait:
					m_Elapsed += phase == 0 ? 0.0f : dt;
					if (m_Elapsed < step.Seconds)
						return;
					Next();
					break;
				case InputScriptStep::Kind::Frames:
					if (phase < step.Count)
						return;
					Next();
					break;
				case InputScriptStep::Kind::Press:
					// Down for one frame (key_pressed sees it), up on the next.
					SetKeys(step.Text, phase == 0);
					if (phase == 0)
						return;
					Next();
					return;
				case InputScriptStep::Kind::Hold:
					m_Elapsed += phase == 0 ? 0.0f : dt;
					if (m_Elapsed < step.Seconds)
					{
						SetKeys(step.Text, true);
						return;
					}
					SetKeys(step.Text, true);
					m_Release = step.Text;
					Next();
					return;
				case InputScriptStep::Kind::Move:
					SetMouse(step.Point, view);
					Next();
					return;
				case InputScriptStep::Kind::Click:
				case InputScriptStep::Kind::ClickUI:
				{
					// Frame 0: the pointer arrives; 1: the button goes down and up at once, like a trackpad's tap
					// (the hardest click: the game sees mouse_pressed without the button ever being held).
					glm::vec2 point = step.Point;
					if (step.Type == InputScriptStep::Kind::ClickUI)
					{
						const std::optional<OverlayMark> mark = scene.GetOverlay().FindMark(step.Text);
						if (!mark)
						{
							Record(step, false, std::format("no widget marked '{}' on screen", step.Text));
							Next();
							break;
						}
						point = mark->Position + mark->Size * 0.5f;
					}
					if (phase == 0)
					{
						SetMouse(point, view);
						return;
					}
					Input::SetMouseButtonState(Mouse::ButtonLeft, true);
					Input::SetMouseButtonState(Mouse::ButtonLeft, false);
					if (step.Type == InputScriptStep::Kind::ClickUI)
						Record(step, true, std::format("clicked '{}'", step.Text));
					Next();
					return;
				}
				case InputScriptStep::Kind::Expect:
				{
					std::string output;
					ScriptEngine* engine = scene.GetScriptEngine();
					const bool ran = engine && engine->Execute(step.Text, output);
					Record(step, ran && output == "true",
						   ran ? std::format("{}{}", step.Message, output == "true" ? "" : " (got " + output + ")")
							   : std::format("{} (Lua error: {})", step.Message, output));
					Next();
					break;
				}
				case InputScriptStep::Kind::Until:
				{
					m_Elapsed += phase == 0 ? 0.0f : dt;
					std::string output;
					ScriptEngine* engine = scene.GetScriptEngine();
					const bool ran = engine && engine->Execute(step.Text, output);
					if (ran && output == "true")
						Record(step, true, std::format("{} (after {:.1f} s)", step.Message, m_Elapsed));
					else if (!ran)
						Record(step, false, std::format("{} (Lua error: {})", step.Message, output));
					else if (m_Elapsed < step.Seconds)
						return;
					else
						Record(step, false, std::format("{} (still {} after {:.1f} s)", step.Message, output, m_Elapsed));
					Next();
					break;
				}
				case InputScriptStep::Kind::Budget:
				{
					// Frame 0 reports the frame before the budget began (a screenshot's read-back, a scene's first
					// frame): it is left out.
					if (phase > 0 && view.LastFrame)
					{
						if (std::optional<InputScriptFrame> frame = view.LastFrame())
							m_Frames.push_back(*frame);
					}
					m_Elapsed += phase == 0 ? 0.0f : dt;
					// Untimed frames (headless, a software rasterizer) judge only the draws, which a few frames settle:
					// the rest of the step's time would only make a slow test slower.
					const bool untimed = !m_Frames.empty() && !m_Frames.back().Timed;
					if (m_Elapsed < step.Seconds && !(untimed && m_Frames.size() >= UntimedBudgetFrames))
						return;
					CheckBudget(step, view.Quality);
					m_Frames.clear();
					Next();
					break;
				}
				case InputScriptStep::Kind::Screenshot:
					// The picture is read back after the frame is presented: hold the state still a few frames so the
					// next steps do not show in it.
					if (phase == 0)
					{
						if (view.Screenshot)
							view.Screenshot(step.Text);
						Record(step, true, std::format("screenshot {}", step.Text));
					}
					if (phase < ScreenshotHoldFrames)
						return;
					Next();
					break;
			}
		}
	}

}
