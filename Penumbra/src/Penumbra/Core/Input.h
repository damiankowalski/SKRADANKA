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
		static float GetScrollDelta();

		static void SetKeyState(KeyCode key, bool down);
		static void SetMouseButtonState(MouseCode button, bool down);
		static void SetMousePosition(const glm::vec2& position);
		// The pointer is somewhere else without anybody having moved it (locked, let go, the window in front again): the next
		// position is where it is, not a way it went.
		static void ForgetMousePosition();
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
