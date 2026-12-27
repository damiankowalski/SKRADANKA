#pragma once

#include "Penumbra/Core/KeyCodes.h"

#include <glm/vec2.hpp>

namespace Penumbra {

	// Input state is fed by the window (or injected by tests / the automation layer)
	// and sampled by gameplay code. Edge queries ("pressed this frame") are valid until EndFrame().
	class Input
	{
	public:
		static bool IsKeyDown(KeyCode key);
		static bool IsKeyPressed(KeyCode key);
		static bool IsKeyReleased(KeyCode key);
		static bool IsMouseButtonDown(MouseCode button);
		static bool IsMouseButtonPressed(MouseCode button);
		static glm::vec2 GetMousePosition();
		static glm::vec2 GetMouseDelta();
		// How far the mouse itself moved this frame, for turning a view: its own counts where the system lets us have them
		// (IsMouseMotionRaw), so the system's pointer speed and acceleration do not come in, and only while the cursor is
		// locked. GetMouseDelta is the pointer's way instead.
		static glm::vec2 GetMouseMotion();
		static bool IsMouseMotionRaw();
		static float GetScrollDelta();

		static void SetKeyState(KeyCode key, bool down);
		static void SetMouseButtonState(MouseCode button, bool down);
		static void SetMousePosition(const glm::vec2& position);
		static void AddMouseMotion(const glm::vec2& motion);
		static void SetMouseMotionRaw(bool raw);
		// Both at once, as a test or a script moves it.
		static void MoveMouse(const glm::vec2& position);
		static void AddScroll(float delta);

		// Called once per frame after gameplay has consumed input.
		static void EndFrame();
		static void Reset();

		// While blocked, the queries above report nothing held, pressed or moved (the state is still
		// tracked): the runtime's debug panel and freelook camera take the keyboard and mouse from
		// the game. A key held across the unblock does not count as pressed again.
		static void SetGameInputBlocked(bool blocked);
		static bool IsGameInputBlocked();
	};

}
