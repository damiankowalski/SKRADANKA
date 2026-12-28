#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Core/Event.h"

#include <glm/vec2.hpp>

#include <functional>
#include <optional>
#include <string>

struct GLFWwindow;

namespace Penumbra {

	struct WindowSpecification
	{
		std::string Title = "Penumbra";
		uint32_t Width = 1600;
		uint32_t Height = 900;
		bool Resizable = true;
		bool Maximized = false;
		bool Visible = true;
		std::optional<glm::ivec2> Position; // in screen units from the main monitor's top left; default: the system's choice
	};

	class Window
	{
	public:
		using EventCallback = std::function<void(Event&)>;

		explicit Window(const WindowSpecification& specification);
		~Window();

		Window(const Window&) = delete;
		Window& operator=(const Window&) = delete;

		void PollEvents();
		void SetEventCallback(EventCallback callback) { m_EventCallback = std::move(callback); }

		// The framebuffer in pixels. Mouse positions and ImGui use window units, which are bigger on Retina.
		uint32_t GetWidth() const { return m_Width; }
		uint32_t GetHeight() const { return m_Height; }
		// Framebuffer pixels per window unit: 2 on Retina, 1 on Windows (where window units are pixels).
		float GetFramebufferScale() const;
		// How much bigger UI drawn in window units must be to look its size on this monitor: Windows display
		// scaling (1.5 at 150%); 1 on macOS, where the framebuffer scale already covers Retina.
		float GetDpiScale() const;
		bool IsMinimized() const { return m_Width == 0 || m_Height == 0; }

		void SetTitle(const std::string& title);
		void SetCursorLocked(bool locked);
		bool IsCursorLocked() const { return m_CursorLocked; }
		// Off: the real mouse and keyboard do nothing here and the pointer is never locked, so somebody can go on using the
		// computer while a script plays in this window.
		void SetDeviceInput(bool enabled) { m_DeviceInput = enabled; }

		GLFWwindow* GetNativeWindow() const { return m_Window; }

	private:
		void Dispatch(Event& event);

	private:
		GLFWwindow* m_Window = nullptr;
		uint32_t m_Width = 0;
		uint32_t m_Height = 0;
		bool m_CursorLocked = false;
		bool m_DeviceInput = true;
		EventCallback m_EventCallback;
	};

}
