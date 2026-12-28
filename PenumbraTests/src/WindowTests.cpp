#include <doctest/doctest.h>

#include "Penumbra/Core/Input.h"
#include "Penumbra/Core/Window.h"

#include <glm/geometric.hpp>

#include <string>

#ifdef __APPLE__

	#define GLFW_INCLUDE_NONE
	#include <GLFW/glfw3.h>
	#define GLFW_EXPOSE_NATIVE_COCOA
	#include <GLFW/glfw3native.h>

	#include <ApplicationServices/ApplicationServices.h>
	#include <objc/message.h>
	#include <objc/runtime.h>

using namespace Penumbra;

namespace {
	id Send(id object, const char* selector) { return reinterpret_cast<id (*)(id, SEL)>(objc_msgSend)(object, sel_registerName(selector)); }
	void Send(id object, const char* selector, id argument) { reinterpret_cast<void (*)(id, SEL, id)>(objc_msgSend)(object, sel_registerName(selector), argument); }

	// A move given to the window as the system would, but only inside this program: the real pointer does not move.
	void MoveMouse(id view, int x, int y)
	{
		const CGEventRef native = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, CGPointMake(10, 10), kCGMouseButtonLeft);
		CGEventSetIntegerValueField(native, kCGMouseEventDeltaX, x);
		CGEventSetIntegerValueField(native, kCGMouseEventDeltaY, y);
		const id event = reinterpret_cast<id (*)(id, SEL, CGEventRef)>(objc_msgSend)(reinterpret_cast<id>(objc_getClass("NSEvent")), sel_registerName("eventWithCGEvent:"), native);
		Send(view, "mouseMoved:", event);
		CFRelease(native);
	}
}

TEST_SUITE("Core")
{
	// Opens a real window and locks the pointer, so it is left out of the ordinary runs: PenumbraTests -tc="*pointer is locked*" --no-skip
	TEST_CASE("The view does not jump when the pointer is locked, let go or the window comes back to the front" * doctest::skip())
	{
		Input::Reset();
		Window window({ .Title = "Mouse test", .Width = 640, .Height = 400 });
		const id native = reinterpret_cast<id>(glfwGetCocoaWindow(window.GetNativeWindow()));
		const id view = Send(native, "contentView");
		window.PollEvents();
		Input::EndFrame();
		glm::dvec2 before, after;
		auto pointer = [&](glm::dvec2& at) { glfwGetCursorPos(window.GetNativeWindow(), &at.x, &at.y); };
		// What the first move after `change` brings (a count of the hand, which is lost); then the next ones, which count in full.
		auto check = [&](const char* what, auto change) {
			CAPTURE(what);
			Input::EndFrame();
			change();
			pointer(before);
			MoveMouse(view, 1, 0);
			pointer(after);
			MESSAGE(std::string(what) << ": the pointer went " << after.x - before.x - 1.0 << ", " << after.y - before.y << " by itself");
			CHECK(glm::length(Input::GetMouseDelta()) == 0.0f);
			Input::EndFrame();
			if (window.IsCursorLocked())
			{
				MoveMouse(view, 7, -3);
				MoveMouse(view, 5, 1);
				CHECK(Input::GetMouseDelta().x == 12.0f);
				CHECK(Input::GetMouseDelta().y == -2.0f);
			}
		};
		check("locked", [&] { window.SetCursorLocked(true); });
		check("back in front", [&] { Send(Send(native, "delegate"), "windowDidBecomeKey:", nullptr); });
		Input::EndFrame();
		window.SetCursorLocked(true); // a click while it is locked changes nothing: no count is lost
		MoveMouse(view, 7, 0);
		CHECK(Input::GetMouseDelta().x == 7.0f);
		check("let go", [&] { window.SetCursorLocked(false); });
		check("locked again", [&] { window.SetCursorLocked(true); });
		// A script plays here: the real mouse is somebody else's.
		window.SetCursorLocked(false);
		Input::EndFrame();
		window.SetDeviceInput(false);
		window.SetCursorLocked(true);
		CHECK_FALSE(window.IsCursorLocked());
		MoveMouse(view, 50, 0);
		CHECK(Input::GetMouseDelta().x == 0.0f);
		Input::Reset();
	}
}

#endif
