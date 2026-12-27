#pragma once

#include "Penumbra/Core/Base.h"

#include <glm/vec2.hpp>

struct __CGEvent; // CGEventRef is a pointer to it

namespace Penumbra {

	// The mouse's own counts on macOS, before the system's pointer speed and acceleration, which GLFW cannot give there
	// (elsewhere GLFW_RAW_MOUSE_MOTION does). While it runs, every move event this application receives adds its counts to
	// Input::AddMouseMotion; the system's settings are not touched. A device whose events carry no counts falls back to the
	// system's movement. Other platforms: Start returns false.
	class RawMouse
	{
	public:
		static bool Start();
		static void Stop();
		static bool IsRunning();

#ifdef __APPLE__
		// What one event moved: the counts, or the system's movement when no event has carried counts yet.
		static glm::vec2 Read(__CGEvent* event);
#endif
	};

}
