#define NOMINMAX
#include <windows.h>
#include <oleacc.h>
#include <SDL3/SDL.h>
#include "Core/Platform/Accessibility.hpp"
#include <cassert>
#include <cstdio>

using namespace Funke::Platform;

int main() {
	assert(SUCCEEDED(CoInitialize(nullptr)));
	assert(SDL_Init(SDL_INIT_VIDEO));
	auto* window = SDL_CreateWindow("Funke.UI test", 320, 200, SDL_WINDOW_HIDDEN);
	assert(window);
	auto hwnd = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
	std::vector<AccessibleItem> items{
		{ 0x100000001ull, 3, 2, 3, 10, 20, 120, 40, 0, "Start", "" },
		{ 2, 4, 9, 0, 10, 80, 120, 40, 1, "Sound", "" }
	};
	assert(PublishAccessibility(&items, window, items));
	IAccessible* object = nullptr;
	assert(SUCCEEDED(AccessibleObjectFromWindow(hwnd, DWORD(OBJID_CLIENT), IID_IAccessible, reinterpret_cast<void**>(&object))));
	long count = 0;
	assert(object->get_accChildCount(&count) == S_OK && count == 2);
	VARIANT child{}, value{};
	assert(object->get_accFocus(&child) == S_OK && child.lVal == 1);
	assert(object->get_accRole(child, &value) == S_OK && value.lVal == ROLE_SYSTEM_PUSHBUTTON);
	BSTR name = nullptr;
	assert(object->get_accName(child, &name) == S_OK && std::wstring(name) == L"Start");
	SysFreeString(name);
	long x, y, width, height;
	assert(object->accLocation(&x, &y, &width, &height, child) == S_OK && width == 120 && height == 40);
	assert(object->accHitTest(x+2, y+2, &value) == S_OK && value.lVal == 1);
	assert(object->accDoDefaultAction(child) == S_OK);
	AccessibleAction action;
	assert(!PollAccessibility(window, action));
	assert(PollAccessibility(&items, action) && action.Id == items[0].Id && action.Action == 2);
	child.lVal = 2;
	assert(object->get_accState(child, &value) == S_OK && (value.lVal & STATE_SYSTEM_CHECKED));
	assert(object->accDoDefaultAction(child) == S_FALSE);
	items[1].State = 0;
	items[1].Actions = 3;
	assert(PublishAccessibility(&items, window, items));
	assert(object->accSelect(SELFLAG_TAKEFOCUS, child) == S_OK);
	// A link inside rich text is a link whose default action activates it.
	items.push_back({ 3, 11, 0, 7, 10, 130, 60, 20, 0, "docs", "" });
	assert(PublishAccessibility(&items, window, items));
	child.lVal = 3;
	assert(object->get_accRole(child, &value) == S_OK && value.lVal == ROLE_SYSTEM_LINK);
	assert(object->accDoDefaultAction(child) == S_OK);
	assert(PollAccessibility(&items, action) && action.Id == 2 && action.Action == 1);
	assert(PollAccessibility(&items, action) && action.Id == 3 && action.Action == 2);
	ClearAccessibility(&items);
	assert(!PollAccessibility(&items, action));
	assert(object->get_accChildCount(&count) == S_OK && count == 0);
	assert(object->accDoDefaultAction(child) == S_FALSE);
	object->Release();
	SDL_DestroyWindow(window);
	SDL_Quit();
	CoUninitialize();
	std::puts("Windows accessibility tests passed");
}
