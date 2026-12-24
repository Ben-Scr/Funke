#include "Gui/X11FileDrag.hpp"

#ifdef FNK_PLATFORM_LINUX

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <poll.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <utility>

namespace Funke::X11FileDrag {
	namespace {
		using Clock = std::chrono::steady_clock;
		using namespace std::chrono_literals;

		// Loaded at run time like SDL does it: a Wayland-only system need not have libX11.
#define FNK_X11_FUNCTIONS(X) X(XOpenDisplay) X(XCloseDisplay) X(XInternAtom) X(XSetErrorHandler) X(XQueryPointer) \
	X(XGetWindowProperty) X(XFree) X(XCreateSimpleWindow) X(XSelectInput) X(XChangeProperty) X(XSetSelectionOwner) \
	X(XGetSelectionOwner) X(XSendEvent) X(XFlush) X(XPending) X(XNextEvent) X(XWindowEvent) X(XQueryKeymap) \
	X(XKeysymToKeycode) X(XMaxRequestSize) X(XExtendedMaxRequestSize)
		struct Library {
#define FNK_X11_MEMBER(name) decltype(&::name) name = nullptr;
			FNK_X11_FUNCTIONS(FNK_X11_MEMBER)
#undef FNK_X11_MEMBER
			bool Loaded = false;

			Library() {
				void* handle = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
				if (!handle) return;
				Loaded = true;
#define FNK_X11_LOAD(name) name = reinterpret_cast<decltype(&::name)>(dlsym(handle, #name)); Loaded = Loaded && name;
				FNK_X11_FUNCTIONS(FNK_X11_LOAD)
#undef FNK_X11_LOAD
			}
		};
		const Library& X() {
			static const Library s_Library;
			return s_Library;
		}

		// A receiver can close its window at any moment, and Xlib ends the process on an unhandled BadWindow.
		std::atomic<Display*> s_DragDisplay = nullptr;
		Display* s_QueryDisplay = nullptr;
		XErrorHandler s_PreviousHandler = nullptr;
		int HandleError(Display* display, XErrorEvent* event) {
			if (display == s_DragDisplay.load() || display == s_QueryDisplay) return 0;
			return s_PreviousHandler ? s_PreviousHandler(display, event) : 0;
		}

		std::unique_ptr<unsigned long[]> ReadProperty(Display* display, Window window, Atom property, Atom type, unsigned long& outCount) {
			Atom actual = None;
			int format = 0;
			unsigned long remaining = 0;
			unsigned char* data = nullptr;
			outCount = 0;
			std::unique_ptr<unsigned long[]> result;
			if (X().XGetWindowProperty(display, window, property, 0, 16, False, type, &actual, &format, &outCount, &remaining, &data) != Success) return result;
			// Format 32 arrives as an array of long, whatever its size.
			if (data && actual == type && format == 32 && outCount > 0) {
				result = std::make_unique<unsigned long[]>(outCount);
				for (unsigned long i = 0; i < outCount; ++i) result[i] = reinterpret_cast<unsigned long*>(data)[i];
			}
			else outCount = 0;
			if (data) X().XFree(data);
			return result;
		}

		struct Target {
			Window Id = None;    // names the receiver in the messages
			Window Proxy = None; // gets the messages
			int Version = 0;
			bool Own = false;
		};
		struct Cursor {
			int X = 0, Y = 0;
			bool Held = false;
			Target Under;
		};

		// Walks from the root to the innermost window: window managers put their frame around a client.
		Cursor ReadCursor(Display* display, Atom aware, Atom proxy, Atom processId) {
			Cursor cursor;
			Window window = DefaultRootWindow(display);
			for (int depth = 0; window != None && depth < 64; ++depth) {
				Window root = None, child = None;
				int x = 0, y = 0;
				unsigned int buttons = 0;
				if (!X().XQueryPointer(display, window, &root, &child, &cursor.X, &cursor.Y, &x, &y, &buttons)) break;
				cursor.Held = (buttons & Button1Mask) != 0;
				if (depth > 0) {
					unsigned long count = 0;
					if (const auto pid = ReadProperty(display, window, processId, XA_CARDINAL, count); pid && pid[0] == static_cast<unsigned long>(getpid())) {
						cursor.Under = {};
						cursor.Under.Own = true;
						return cursor;
					}
					Window receiver = window;
					if (const auto other = ReadProperty(display, window, proxy, XA_WINDOW, count)) receiver = other[0];
					if (const auto version = ReadProperty(display, receiver, aware, XA_ATOM, count); version && cursor.Under.Id == None)
						cursor.Under = { window, receiver, static_cast<int>(version[0]), false };
				}
				window = child;
			}
			return cursor;
		}

		class Drag {
		public:
			Drag(Display* display, std::string data) : m_Display(display), m_Data(std::move(data)) {
				const auto atom = [&](const char* name) { return X().XInternAtom(display, name, False); };
				m_Aware = atom("XdndAware");
				m_ProxyAtom = atom("XdndProxy");
				m_ProcessId = atom("_NET_WM_PID");
				m_Selection = atom("XdndSelection");
				m_Enter = atom("XdndEnter");
				m_Position = atom("XdndPosition");
				m_Status = atom("XdndStatus");
				m_Leave = atom("XdndLeave");
				m_Drop = atom("XdndDrop");
				m_Finished = atom("XdndFinished");
				m_Copy = atom("XdndActionCopy");
				m_UriList = atom("text/uri-list");
				m_Targets = atom("TARGETS");
			}

			void Run() {
				m_Window = X().XCreateSimpleWindow(m_Display, DefaultRootWindow(m_Display), -10, -10, 1, 1, 0, 0, 0);
				X().XSelectInput(m_Display, m_Window, PropertyChangeMask);
				// The selection has to be claimed with a server time, and only an event carries one.
				X().XChangeProperty(m_Display, m_Window, m_UriList, XA_INTEGER, 8, PropModeAppend, nullptr, 0);
				XEvent stamp;
				X().XWindowEvent(m_Display, m_Window, PropertyChangeMask, &stamp);
				m_Time = stamp.xproperty.time;
				X().XSetSelectionOwner(m_Display, m_Selection, m_Window, m_Time);
				if (X().XGetSelectionOwner(m_Display, m_Selection) != m_Window) return;

				const KeyCode escape = X().XKeysymToKeycode(m_Display, XK_Escape);
				while (true) {
					Pump(8ms);
					char keys[32]{};
					X().XQueryKeymap(m_Display, keys);
					if (keys[escape / 8] & (1 << (escape % 8))) return LeaveTarget();

					const Cursor cursor = ReadCursor(m_Display, m_Aware, m_ProxyAtom, m_ProcessId);
					Follow(cursor);
					if (!cursor.Held) return Release();
				}
			}

		private:
			void Send(Atom type, long a = 0, long b = 0, long c = 0, long d = 0) {
				if (m_Target.Proxy == None) return;
				XEvent event{};
				event.xclient.type = ClientMessage;
				event.xclient.display = m_Display;
				event.xclient.window = m_Target.Id;
				event.xclient.message_type = type;
				event.xclient.format = 32;
				event.xclient.data.l[0] = static_cast<long>(m_Window);
				event.xclient.data.l[1] = a;
				event.xclient.data.l[2] = b;
				event.xclient.data.l[3] = c;
				event.xclient.data.l[4] = d;
				X().XSendEvent(m_Display, m_Target.Proxy, False, NoEventMask, &event);
				X().XFlush(m_Display);
			}

			void LeaveTarget() {
				Send(m_Leave);
				m_Target = {};
				m_Accepted = m_Waiting = false;
			}

			void Follow(const Cursor& cursor) {
				if (cursor.Under.Id != m_Target.Id) {
					LeaveTarget();
					// Version 3 is the oldest whose messages match these.
					if (cursor.Under.Id != None && cursor.Under.Version >= 3) {
						m_Target = cursor.Under;
						m_X = cursor.X - 1;
						Send(m_Enter, static_cast<long>(m_Target.Version < 5 ? m_Target.Version : 5) << 24, static_cast<long>(m_UriList));
					}
				}
				// One position at a time: the receiver answers each with a status.
				if (m_Target.Id == None || m_Waiting || (cursor.X == m_X && cursor.Y == m_Y)) return;
				m_X = cursor.X;
				m_Y = cursor.Y;
				m_Waiting = true;
				Send(m_Position, 0, (static_cast<long>(m_X) << 16) | (m_Y & 0xffff), static_cast<long>(m_Time), static_cast<long>(m_Copy));
			}

			void Release() {
				if (m_Target.Id == None) return;
				for (const auto limit = Clock::now() + 1s; m_Waiting && Clock::now() < limit;) Pump(8ms);
				if (m_Waiting || !m_Accepted) return LeaveTarget();
				Send(m_Drop, 0, static_cast<long>(m_Time));
				// The receiver reads the list now; it must stay available until it says so.
				for (const auto limit = Clock::now() + 10s; !m_Done && Clock::now() < limit;) Pump(8ms);
			}

			void Pump(std::chrono::milliseconds wait) {
				X().XFlush(m_Display);
				if (!X().XPending(m_Display)) {
					pollfd descriptor{ ConnectionNumber(m_Display), POLLIN, 0 };
					poll(&descriptor, 1, static_cast<int>(wait.count()));
				}
				while (X().XPending(m_Display)) {
					XEvent event;
					X().XNextEvent(m_Display, &event);
					if (event.type == SelectionRequest) Answer(event.xselectionrequest);
					else if (event.type == ClientMessage && static_cast<Window>(event.xclient.data.l[0]) == m_Target.Id) {
						if (event.xclient.message_type == m_Status) {
							m_Waiting = false;
							m_Accepted = (event.xclient.data.l[1] & 1) != 0;
						}
						else if (event.xclient.message_type == m_Finished) m_Done = true;
					}
				}
			}

			void Answer(const XSelectionRequestEvent& request) {
				XEvent reply{};
				reply.xselection.type = SelectionNotify;
				reply.xselection.display = m_Display;
				reply.xselection.requestor = request.requestor;
				reply.xselection.selection = request.selection;
				reply.xselection.target = request.target;
				reply.xselection.time = request.time;
				const Atom property = request.property != None ? request.property : request.target;
				if (request.target == m_Targets) {
					const Atom offered[]{ m_Targets, m_UriList };
					X().XChangeProperty(m_Display, request.requestor, property, XA_ATOM, 32, PropModeReplace,
						reinterpret_cast<const unsigned char*>(offered), 2);
					reply.xselection.property = property;
				}
				else if (request.target == m_UriList) {
					X().XChangeProperty(m_Display, request.requestor, property, m_UriList, 8, PropModeReplace,
						reinterpret_cast<const unsigned char*>(m_Data.data()), static_cast<int>(m_Data.size()));
					reply.xselection.property = property;
				}
				X().XSendEvent(m_Display, request.requestor, False, NoEventMask, &reply);
				X().XFlush(m_Display);
			}

			Display* m_Display;
			std::string m_Data;
			Window m_Window = None;
			Time m_Time = CurrentTime;
			Target m_Target;
			int m_X = -1, m_Y = -1;
			bool m_Waiting = false, m_Accepted = false, m_Done = false;
			Atom m_Aware, m_ProxyAtom, m_ProcessId, m_Selection, m_Enter, m_Position, m_Status, m_Leave, m_Drop, m_Finished, m_Copy, m_UriList, m_Targets;
		};

		bool OpenQueryDisplay() {
			if (s_QueryDisplay) return true;
			if (!X().Loaded) return false;
			Display* display = X().XOpenDisplay(nullptr);
			if (!display) return false;
			s_QueryDisplay = display;
			s_PreviousHandler = X().XSetErrorHandler(HandleError);
			return true;
		}
	}

	bool IsHeldOverOtherWindow() {
		if (!OpenQueryDisplay()) return false;
		static const Atom s_Aware = X().XInternAtom(s_QueryDisplay, "XdndAware", False);
		static const Atom s_Proxy = X().XInternAtom(s_QueryDisplay, "XdndProxy", False);
		static const Atom s_ProcessId = X().XInternAtom(s_QueryDisplay, "_NET_WM_PID", False);
		const Cursor cursor = ReadCursor(s_QueryDisplay, s_Aware, s_Proxy, s_ProcessId);
		return cursor.Held && !cursor.Under.Own;
	}

	bool Begin(std::string uriList) {
		if (uriList.empty() || !OpenQueryDisplay() || s_DragDisplay.load()) return false;
		Display* display = X().XOpenDisplay(nullptr);
		if (!display) return false;
		const long units = X().XExtendedMaxRequestSize(display) ? X().XExtendedMaxRequestSize(display) : X().XMaxRequestSize(display);
		if (static_cast<long>(uriList.size()) > units * 4 - 256) { // one property has to hold the whole list
			X().XCloseDisplay(display);
			return false;
		}
		s_DragDisplay = display;
		std::thread([display, list = std::move(uriList)]() mutable {
			Drag(display, std::move(list)).Run();
			X().XCloseDisplay(display);
			s_DragDisplay = nullptr;
		}).detach();
		return true;
	}

}

#endif
