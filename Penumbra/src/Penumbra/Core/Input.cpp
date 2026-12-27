#include "pnpch.h"
#include "Penumbra/Core/Input.h"

namespace Penumbra {

	namespace {
		struct InputState
		{
			std::array<bool, Key::MaxKey> KeysDown{};
			std::array<bool, Mouse::MaxButton> ButtonsDown{};
			// Edges latched as they arrive: a tap that goes down and up between two frames (a trackpad's
			// tap-to-click, a quick key) still counts as pressed (and released) on the next frame.
			std::array<bool, Key::MaxKey> KeysPressed{};
			std::array<bool, Key::MaxKey> KeysReleased{};
			std::array<bool, Mouse::MaxButton> ButtonsPressed{};
			glm::vec2 MousePosition{ 0.0f };
			glm::vec2 MousePositionPrevious{ 0.0f };
			glm::vec2 MouseMotion{ 0.0f };
			bool MouseMotionRaw = false;
			bool HasMousePosition = false;
			float Scroll = 0.0f;
			bool Blocked = false;
		};

		InputState s_State;
	}

	bool Input::IsKeyDown(KeyCode key) { return !s_State.Blocked && key < Key::MaxKey && s_State.KeysDown[key]; }

	bool Input::IsKeyPressed(KeyCode key)
	{
		return !s_State.Blocked && key < Key::MaxKey && s_State.KeysPressed[key];
	}

	bool Input::IsKeyReleased(KeyCode key)
	{
		return !s_State.Blocked && key < Key::MaxKey && s_State.KeysReleased[key];
	}

	bool Input::IsMouseButtonDown(MouseCode button) { return !s_State.Blocked && button < Mouse::MaxButton && s_State.ButtonsDown[button]; }

	bool Input::IsMouseButtonPressed(MouseCode button)
	{
		return !s_State.Blocked && button < Mouse::MaxButton && s_State.ButtonsPressed[button];
	}

	glm::vec2 Input::GetMousePosition() { return s_State.MousePosition; }

	glm::vec2 Input::GetMouseDelta()
	{
		return s_State.Blocked ? glm::vec2(0.0f) : s_State.MousePosition - s_State.MousePositionPrevious;
	}

	glm::vec2 Input::GetMouseMotion() { return s_State.Blocked ? glm::vec2(0.0f) : s_State.MouseMotion; }
	bool Input::IsMouseMotionRaw() { return s_State.MouseMotionRaw; }

	float Input::GetScrollDelta() { return s_State.Blocked ? 0.0f : s_State.Scroll; }

	void Input::SetGameInputBlocked(bool blocked) { s_State.Blocked = blocked; }
	bool Input::IsGameInputBlocked() { return s_State.Blocked; }

	void Input::SetKeyState(KeyCode key, bool down)
	{
		if (key >= Key::MaxKey)
			return;
		if (down && !s_State.KeysDown[key])
			s_State.KeysPressed[key] = true;
		if (!down && s_State.KeysDown[key])
			s_State.KeysReleased[key] = true;
		s_State.KeysDown[key] = down;
	}

	void Input::SetMouseButtonState(MouseCode button, bool down)
	{
		if (button >= Mouse::MaxButton)
			return;
		if (down && !s_State.ButtonsDown[button])
			s_State.ButtonsPressed[button] = true;
		s_State.ButtonsDown[button] = down;
	}

	void Input::SetMousePosition(const glm::vec2& position)
	{
		if (!s_State.HasMousePosition)
		{
			s_State.MousePositionPrevious = position;
			s_State.HasMousePosition = true;
		}
		s_State.MousePosition = position;
	}

	void Input::AddMouseMotion(const glm::vec2& motion) { s_State.MouseMotion += motion; }
	void Input::SetMouseMotionRaw(bool raw) { s_State.MouseMotionRaw = raw; }

	void Input::MoveMouse(const glm::vec2& position)
	{
		if (s_State.HasMousePosition)
			AddMouseMotion(position - s_State.MousePosition);
		SetMousePosition(position);
	}

	void Input::AddScroll(float delta) { s_State.Scroll += delta; }

	void Input::EndFrame()
	{
		s_State.KeysPressed.fill(false);
		s_State.KeysReleased.fill(false);
		s_State.ButtonsPressed.fill(false);
		s_State.MousePositionPrevious = s_State.MousePosition;
		s_State.MouseMotion = glm::vec2(0.0f);
		s_State.Scroll = 0.0f;
	}

	void Input::Reset() { s_State = InputState{}; }

}
