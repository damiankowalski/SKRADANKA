#include "pnpch.h"
#include "Penumbra/Core/RawMouse.h"

#include "Penumbra/Core/Input.h"

#include <glm/common.hpp>

#ifdef __APPLE__
	#include <ApplicationServices/ApplicationServices.h>
	#include <objc/message.h>
	#include <objc/runtime.h>
#endif

namespace Penumbra {

#ifdef __APPLE__

	namespace {
		// AppKit from C++: the few calls needed, so the engine stays free of Objective-C++ files.
		template<typename Result, typename... Arguments>
		Result Send(id object, const char* selector, Arguments... arguments)
		{
			return reinterpret_cast<Result (*)(id, SEL, Arguments...)>(objc_msgSend)(object, sel_registerName(selector), arguments...);
		}
		id ClassNamed(const char* name) { return reinterpret_cast<id>(objc_getClass(name)); }

		// NSEventMaskMouseMoved and the three dragged ones.
		constexpr unsigned long long MoveEvents = (1ull << 5) | (1ull << 6) | (1ull << 7) | (1ull << 27);

		id s_Monitor = nullptr;
		bool s_HadCounts = false; // some event carried counts: from then on they are believed, zeros too
		bool s_Coalescing = true;
		uint64_t s_Events = 0;
		glm::dvec2 s_Counts{ 0.0 }, s_System{ 0.0 }; // the distance travelled, both ways of measuring
	}

	glm::vec2 RawMouse::Read(__CGEvent* event)
	{
		const glm::dvec2 counts(CGEventGetDoubleValueField(event, kCGEventUnacceleratedPointerMovementX),
			CGEventGetDoubleValueField(event, kCGEventUnacceleratedPointerMovementY));
		const glm::dvec2 system(CGEventGetDoubleValueField(event, kCGMouseEventDeltaX), CGEventGetDoubleValueField(event, kCGMouseEventDeltaY));
		s_HadCounts |= counts != glm::dvec2(0.0);
		s_Events++;
		s_Counts += glm::abs(counts);
		s_System += glm::abs(system);
		Input::SetMouseMotionRaw(s_HadCounts);
		return glm::vec2(s_HadCounts ? counts : system);
	}

	bool RawMouse::Start()
	{
		if (s_Monitor)
			return true;
		const id events = ClassNamed("NSEvent");
		if (!events)
			return false;
		s_Events = 0;
		s_Counts = s_System = glm::dvec2(0.0);
		// Moves merged into one event may keep only the last one's counts: ask for each of them.
		s_Coalescing = Send<BOOL>(events, "isMouseCoalescingEnabled");
		Send<void>(events, "setMouseCoalescingEnabled:", static_cast<BOOL>(NO));
		id (^handler)(id) = ^id(id event) {
			if (CGEventRef native = Send<CGEventRef>(event, "CGEvent"))
				Input::AddMouseMotion(Read(native));
			return event;
		};
		s_Monitor = Send<id>(events, "addLocalMonitorForEventsMatchingMask:handler:", MoveEvents, handler);
		if (s_Monitor)
			Send<id>(s_Monitor, "retain");
		return s_Monitor != nullptr;
	}

	void RawMouse::Stop()
	{
		if (!s_Monitor)
			return;
		const id events = ClassNamed("NSEvent");
		Send<void>(events, "removeMonitor:", s_Monitor);
		Send<void>(s_Monitor, "release");
		Send<void>(events, "setMouseCoalescingEnabled:", static_cast<BOOL>(s_Coalescing));
		s_Monitor = nullptr;
		if (s_Events > 0)
			PN_CORE_INFO("Mouse: {} moves, {:.0f} x {:.0f} counts of its own ({:.0f} x {:.0f} by the system's pointer speed), {}", s_Events,
				s_Counts.x, s_Counts.y, s_System.x, s_System.y, s_HadCounts ? "its own used" : "the system's used: it reports none of its own");
	}

	bool RawMouse::IsRunning() { return s_Monitor != nullptr; }

#else

	bool RawMouse::Start() { return false; }
	void RawMouse::Stop() {}
	bool RawMouse::IsRunning() { return false; }

#endif

}
