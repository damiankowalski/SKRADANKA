#include <doctest/doctest.h>

#include "Penumbra/Core/Input.h"
#include "Penumbra/Core/RawMouse.h"

#ifdef __APPLE__

	#include <ApplicationServices/ApplicationServices.h>
	#include <objc/message.h>
	#include <objc/runtime.h>

using namespace Penumbra;

namespace {
	// A move event that stays inside this program: nothing is posted to the system, the real pointer does not move.
	CGEventRef MoveEvent(int64_t systemX, int64_t systemY, double countsX, double countsY)
	{
		const CGEventRef event = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, CGPointMake(10, 10), kCGMouseButtonLeft);
		CGEventSetIntegerValueField(event, kCGMouseEventDeltaX, systemX);
		CGEventSetIntegerValueField(event, kCGMouseEventDeltaY, systemY);
		CGEventSetDoubleValueField(event, kCGEventUnacceleratedPointerMovementX, countsX);
		CGEventSetDoubleValueField(event, kCGEventUnacceleratedPointerMovementY, countsY);
		return event;
	}
}

TEST_SUITE("Core")
{
	TEST_CASE("The mouse's own counts are used, not the system's accelerated way; a device without them falls back")
	{
		Input::Reset();
		const CGEventRef without = MoveEvent(5, -2, 0.0, 0.0), with = MoveEvent(30, -12, 10.0, -4.0);
		if (!Input::IsMouseMotionRaw())
		{
			CHECK(RawMouse::Read(without) == glm::vec2(5.0f, -2.0f));
			CHECK_FALSE(Input::IsMouseMotionRaw());
		}
		CHECK(RawMouse::Read(with) == glm::vec2(10.0f, -4.0f));
		CHECK(Input::IsMouseMotionRaw());
		CHECK(RawMouse::Read(without) == glm::vec2(0.0f)); // it does count: this one was nothing

		// The whole way: an application's event, through the monitor, into the input state.
		using Send = id (*)(id, SEL);
		const id application = reinterpret_cast<Send>(objc_msgSend)(reinterpret_cast<id>(objc_getClass("NSApplication")), sel_registerName("sharedApplication"));
		REQUIRE(application);
		REQUIRE(RawMouse::Start());
		const id event = reinterpret_cast<id (*)(id, SEL, CGEventRef)>(objc_msgSend)(reinterpret_cast<id>(objc_getClass("NSEvent")), sel_registerName("eventWithCGEvent:"), with);
		REQUIRE(event);
		reinterpret_cast<void (*)(id, SEL, id)>(objc_msgSend)(application, sel_registerName("sendEvent:"), event);
		CHECK(Input::GetMouseMotion() == glm::vec2(10.0f, -4.0f));
		RawMouse::Stop();
		CHECK_FALSE(RawMouse::IsRunning());
		reinterpret_cast<void (*)(id, SEL, id)>(objc_msgSend)(application, sel_registerName("sendEvent:"), event);
		CHECK(Input::GetMouseMotion() == glm::vec2(10.0f, -4.0f));
		CFRelease(with);
		CFRelease(without);
		Input::Reset();
	}
}

#endif
