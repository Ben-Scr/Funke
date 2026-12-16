// Run against the AuthoredMenu player with the process ID as the only argument.
#define NOMINMAX
#include <windows.h>
#include <oleacc.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

static VARIANT Find(IAccessible& window, const wchar_t* expected) {
	long count = 0;
	window.get_accChildCount(&count);
	for (long i = 1; i <= count; ++i) {
		VARIANT child{};
		child.vt = VT_I4;
		child.lVal = i;
		BSTR name = nullptr;
		window.get_accName(child, &name);
		const bool matches = name && !std::wcscmp(name, expected);
		SysFreeString(name);
		if (matches) return child;
	}
	return {};
}

static long State(IAccessible& window, VARIANT child) {
	VARIANT state{};
	assert(window.get_accState(child, &state) == S_OK);
	return state.lVal;
}

static BOOL CALLBACK Probe(HWND hwnd, LPARAM pid) {
	DWORD process = 0;
	GetWindowThreadProcessId(hwnd, &process);
	if (process != DWORD(pid)) return TRUE;
	IAccessible* object = nullptr;
	if (FAILED(AccessibleObjectFromWindow(hwnd, DWORD(OBJID_CLIENT), IID_IAccessible, reinterpret_cast<void**>(&object)))) return TRUE;
	VARIANT screen = Find(*object, L"Biography"), world = Find(*object, L"World toggle");
	if (!screen.lVal || !world.lVal) { object->Release(); return TRUE; }
	assert(screen.lVal != world.lVal);
	long x, y, w, h;
	assert(object->accLocation(&x, &y, &w, &h, world) == S_OK && w > 0 && h > 0);
	VARIANT hit{};
	assert(object->accHitTest(x + w/2, y + h/2, &hit) == S_OK && hit.lVal == world.lVal);
	assert(object->accDoDefaultAction(screen) == S_OK);
	for (int i = 0; i < 50 && !(State(*object, screen) & STATE_SYSTEM_FOCUSED); ++i) Sleep(20);
	assert(State(*object, screen) & STATE_SYSTEM_FOCUSED);
	const auto previous = State(*object, world);
	assert(object->accDoDefaultAction(world) == S_OK);
	for (int i = 0; i < 50 && !((State(*object, world) ^ previous) & STATE_SYSTEM_CHECKED); ++i) Sleep(20);
	assert((State(*object, world) ^ previous) & STATE_SYSTEM_CHECKED);
	assert(State(*object, world) & STATE_SYSTEM_FOCUSED);
	assert(!(State(*object, screen) & STATE_SYSTEM_FOCUSED));
	POINT origin{};
	ClientToScreen(hwnd, &origin);
	RECT rect{};
	GetClientRect(hwnd, &rect);
	assert(x >= origin.x && y >= origin.y && x + w <= origin.x + rect.right && y + h <= origin.y + rect.bottom);
	std::printf("Screen child %ld, world child %ld, world bounds %ld %ld %ld %ld. Hit, toggle and focus passed.\n",
		screen.lVal, world.lVal, x-origin.x, y-origin.y, w, h);
	object->Release();
	return FALSE;
}

int main(int argc, char** argv) {
	if (argc != 2 || !std::atoi(argv[1])) return 2;
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
	assert(SUCCEEDED(CoInitialize(nullptr)));
	const bool found = !EnumWindows(Probe, std::atoi(argv[1]));
	CoUninitialize();
	return found ? 0 : 1;
}
