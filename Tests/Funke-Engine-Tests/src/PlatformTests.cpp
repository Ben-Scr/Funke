// Platform layer: the portable SHA-256, SDL -> Funke input translation and the
// shared-library / platform naming helpers.

#include <doctest/doctest.h>

#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Platform.hpp"
#include "Core/PlatformShortcuts.hpp"
#include "Core/Platform/SDLInputMapping.hpp"
#include "Core/Platform/TitlebarRegions.hpp"
#include "Core/Window.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Hash.hpp"
#include "Utils/LocalTime.hpp"
#include "Utils/StringHelper.hpp"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_video.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#if defined(FNK_PLATFORM_WINDOWS)
#include <windows.h>
#elif FNK_PLATFORM_DESKTOP
#include <cstdlib>
#endif

using namespace Funke;

#if FNK_PLATFORM_DESKTOP
// Opt in on a desktop: this test switches the real display's fullscreen state.
TEST_CASE("Fullscreen startup restores resizable windowed bounds" * doctest::skip()) {
	struct VideoScope {
		VideoScope() { Window::Initialize(); }
		~VideoScope() { Window::Shutdown(); }
	} video;
	REQUIRE(Window::IsInitialized());

	WindowSpecification spec(640, 480, "Fullscreen restore test", true, true, true);
	SUBCASE("exclusive") { spec.FullscreenMode = FullscreenMode::Exclusive; }
	SUBCASE("borderless") { spec.FullscreenMode = FullscreenMode::BorderlessWindowed; }
	SUBCASE("maximized") { spec.FullscreenMode = FullscreenMode::Maximized; }
	SUBCASE("legacy maximized") { spec.Windowed = true; }
	SUBCASE("fixed-size borderless") {
		spec.FullscreenMode = FullscreenMode::BorderlessWindowed;
		spec.Resizeable = false;
	}

	Window window(spec);
	struct WindowScope {
		Window& Value;
		~WindowScope() { Value.Destroy(); }
	} cleanup{ window };
	CHECK(window.IsFullScreen());
	for (int cycle = 0; cycle < 2; ++cycle) {
		// Same state transition used by the application's F11 handler.
		window.SetFullScreen(!window.IsFullScreen());
		REQUIRE_FALSE(window.IsFullScreen());
		CHECK_FALSE(window.IsMaximized());
		CHECK(window.IsDecorated());
		CHECK(window.IsResizeable() == spec.Resizeable);
		int width = 0, height = 0;
		REQUIRE(SDL_GetWindowSize(window.GetNativeWindow(), &width, &height));
		CHECK(width == (cycle == 0 ? 640 : 720));
		CHECK(height == (cycle == 0 ? 480 : 540));

		window.SetSize({ 720, 540 });
		SDL_SyncWindow(window.GetNativeWindow());
		window.SetFullScreen(!window.IsFullScreen());
		REQUIRE(window.IsFullScreen());
		if (spec.FullscreenMode == FullscreenMode::BorderlessWindowed) {
			CHECK(SDL_GetWindowFullscreenMode(window.GetNativeWindow()) == nullptr);
		}
	}
}
#endif

#if FNK_PLATFORM_DESKTOP
namespace {
	class ScopedUserDataRoot {
	public:
		ScopedUserDataRoot() {
#if defined(FNK_PLATFORM_WINDOWS)
			SetLastError(ERROR_SUCCESS);
			const DWORD required = GetEnvironmentVariableW(L"FUNKE_USER_DATA_ROOT", nullptr, 0);
			m_WasSet = required > 0 || GetLastError() != ERROR_ENVVAR_NOT_FOUND;
			if (required > 0) {
				m_Previous.resize(required);
				const DWORD copied = GetEnvironmentVariableW(L"FUNKE_USER_DATA_ROOT", m_Previous.data(), required);
				REQUIRE(copied < required);
				m_Previous.resize(copied);
			}
#else
			if (const char* previous = std::getenv("FUNKE_USER_DATA_ROOT")) {
				m_WasSet = true;
				m_Previous = previous;
			}
#endif
		}

		~ScopedUserDataRoot() {
#if defined(FNK_PLATFORM_WINDOWS)
			SetEnvironmentVariableW(L"FUNKE_USER_DATA_ROOT", m_WasSet ? m_Previous.c_str() : nullptr);
#else
			if (m_WasSet) setenv("FUNKE_USER_DATA_ROOT", m_Previous.c_str(), 1);
			else unsetenv("FUNKE_USER_DATA_ROOT");
#endif
		}

		void Set(const std::filesystem::path& value) {
#if defined(FNK_PLATFORM_WINDOWS)
			REQUIRE(SetEnvironmentVariableW(L"FUNKE_USER_DATA_ROOT", value.c_str()) != 0);
#else
			REQUIRE(setenv("FUNKE_USER_DATA_ROOT", value.c_str(), 1) == 0);
#endif
		}

	private:
		bool m_WasSet = false;
		std::filesystem::path::string_type m_Previous;
	};
}

TEST_CASE("User data override isolates all app data paths and preserves Unicode") {
	ScopedUserDataRoot environment;
	const auto root = std::filesystem::temp_directory_path() / std::filesystem::path(u8"Funke isoliert \u00c4\u4e2d");
	environment.Set(root / "child" / "..");
	const auto expected = (root / "child" / "..").lexically_normal();
	CHECK(Platform::GetUserDataRoot() == expected);
	CHECK(Path::GetSpecialFolderPath(SpecialFolder::LocalAppData) == Path::ToUtf8(expected));
	CHECK(Path::GetSpecialFolderPath(SpecialFolder::AppDataRoaming) == Path::ToUtf8(expected));
	environment.Set(root / "second");
	CHECK(Platform::GetUserDataRoot() == root / "second");
	CHECK(Path::GetSpecialFolderPath(SpecialFolder::AppDataRoaming) == Path::ToUtf8(root / "second"));
}

TEST_CASE("Invalid user data overrides never fall back to real user directories") {
	ScopedUserDataRoot environment;
	SUBCASE("Relative path") { environment.Set("relative-user-data"); }
	SUBCASE("Empty path") { environment.Set(std::filesystem::path{}); }
#if defined(FNK_PLATFORM_WINDOWS)
	SUBCASE("Drive-relative path") { environment.Set("C:relative-user-data"); }
	SUBCASE("Root-relative path") { environment.Set("\\relative-user-data"); }
#endif
	CHECK_THROWS_AS(Platform::GetUserDataRoot(), std::invalid_argument);
	CHECK_THROWS_AS(Path::GetSpecialFolderPath(SpecialFolder::LocalAppData), std::invalid_argument);
	CHECK_THROWS_AS(Path::GetSpecialFolderPath(SpecialFolder::AppDataRoaming), std::invalid_argument);
}
#endif

TEST_CASE("Platform shortcuts require their exact modifiers and stay distinct") {
	using namespace PlatformShortcuts;
	const Binding bindings[] = { k_Minimize, k_Fullscreen, k_Stats, k_Logs, k_PhysicsDebug, k_DevConsole, k_Profiler };
	for (size_t i = 0; i < std::size(bindings); ++i) {
		for (int mask = 0; mask < 16; ++mask) {
			const auto modifiers = static_cast<Modifiers>(mask);
			CHECK(Matches(bindings[i], bindings[i].Key, modifiers) == (modifiers == bindings[i].RequiredModifiers));
		}
		CHECK_FALSE(Matches(bindings[i], KeyCode::Esc, bindings[i].RequiredModifiers));
		for (size_t j = i + 1; j < std::size(bindings); ++j) {
			CHECK_FALSE(Matches(bindings[i], bindings[j].Key, bindings[j].RequiredModifiers));
		}
	}
}

TEST_CASE("Platform shortcuts select native desktop defaults at compile time") {
	using namespace PlatformShortcuts;
#if defined(FNK_PLATFORM_MACOS)
	CHECK(k_PrimaryLeft == KeyCode::LeftSuper);
	CHECK(k_PrimaryRight == KeyCode::RightSuper);
	CHECK(Matches(k_Minimize, KeyCode::M, Modifiers::Super));
	CHECK(Matches(k_Fullscreen, KeyCode::F, Modifiers::Control | Modifiers::Super));
	CHECK(Matches(k_Stats, KeyCode::Alpha6, Modifiers::Super | Modifiers::Shift));
	CHECK(Matches(k_Logs, KeyCode::Alpha7, Modifiers::Super | Modifiers::Shift));
	CHECK(Matches(k_PhysicsDebug, KeyCode::Alpha8, Modifiers::Super | Modifiers::Shift));
	CHECK(Matches(k_DevConsole, KeyCode::Alpha9, Modifiers::Super | Modifiers::Shift));
	CHECK(Matches(k_Profiler, KeyCode::P, Modifiers::Super | Modifiers::Shift));
#else
	CHECK(k_PrimaryLeft == KeyCode::LeftControl);
	CHECK(k_PrimaryRight == KeyCode::RightControl);
	CHECK(Matches(k_Minimize, KeyCode::M, Modifiers::Control));
	CHECK(Matches(k_Fullscreen, KeyCode::F11, Modifiers::None));
	CHECK(Matches(k_Stats, KeyCode::F6, Modifiers::None));
	CHECK(Matches(k_Logs, KeyCode::F7, Modifiers::None));
	CHECK(Matches(k_PhysicsDebug, KeyCode::F8, Modifiers::None));
	CHECK(Matches(k_DevConsole, KeyCode::F9, Modifiers::None));
	CHECK(Matches(k_Profiler, KeyCode::F6, Modifiers::Control));
#endif
}

TEST_CASE("Process memory parses /proc/self/status the way Linux and Android write it") {
	// Excerpt of a Pixel 9a status file (Android 17), tabs and padding included.
	const std::string_view status =
		"Name:\tfunkesmoke.androidsmoke\nVmPeak:\t  1234567 kB\nVmRSS:\t  331412 kB\n"
		"RssAnon:\t  201000 kB\nRssFile:\t  120000 kB\nRssShmem:\t   10412 kB\nVmSwap:\t   12000 kB\n";
	const Platform::ProcessMemory memory = Platform::ParseProcStatusMemory(status);
	CHECK(memory.ResidentBytes == 331412ull * 1024);
	CHECK(memory.PrivateBytes == (201000ull + 12000ull) * 1024);

	// Kernels before 4.5 have no RssAnon: no private figure rather than a guess. VmRSSX must not match VmRSS.
	const Platform::ProcessMemory old = Platform::ParseProcStatusMemory("VmRSSX:\t 1 kB\nVmRSS:\t 2048 kB\nVmSwap:\t 5 kB");
	CHECK(old.ResidentBytes == 2048ull * 1024);
	CHECK(old.PrivateBytes == 0);
	CHECK(Platform::ParseProcStatusMemory("").ResidentBytes == 0);
	CHECK(Platform::ParseProcStatusMemory("VmRSS:\t kB\n").ResidentBytes == 0);
}

TEST_CASE("Process memory of the test process is reported on desktop") {
#if FNK_PLATFORM_DESKTOP
	const Platform::ProcessMemory memory = Platform::QueryProcessMemory();
	CHECK(memory.ResidentBytes > 1024ull * 1024);
	CHECK(memory.PrivateBytes > 1024ull * 1024);
	CHECK(Platform::GetProcessMemoryMiB() > 1.0f);
#endif
}

TEST_CASE("SHA-256 matches the FIPS 180-4 test vectors") {
	CHECK(Hash::Sha256OfBytes("", 0) ==
		"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
	CHECK(Hash::Sha256OfBytes("abc", 3) ==
		"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	const std::string twoBlocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
	CHECK(Hash::Sha256OfBytes(twoBlocks.data(), twoBlocks.size()) ==
		"248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
	const std::string million(1000000, 'a');
	CHECK(Hash::Sha256OfBytes(million.data(), million.size()) ==
		"cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("LocalTime formats the same wall clock std::localtime reports") {
	const std::time_t now = std::time(nullptr);
	std::tm local{};
	REQUIRE(LocalTime::TryConvert(now, local));
	char expected[32];
	std::strftime(expected, sizeof(expected), "%Y-%m-%dT%H:%M:%S", &local);
	CHECK(LocalTime::Format(now, "%Y-%m-%dT%H:%M:%S") == expected);

	const std::string iso = LocalTime::NowIso8601();
	REQUIRE(iso.size() == 19);
	CHECK(iso[4] == '-');
	CHECK(iso[10] == 'T');
	CHECK(iso[16] == ':');
}

TEST_CASE("Hash::IsSha256Hex accepts exactly 64 hex digits in either case") {
	const std::string digest = Hash::Sha256OfBytes("abc", 3);
	CHECK(Hash::IsSha256Hex(digest));
	CHECK(Hash::IsSha256Hex(StringHelper::ToUpper(digest)));
	CHECK_FALSE(Hash::IsSha256Hex(digest.substr(1)));
	CHECK_FALSE(Hash::IsSha256Hex(digest + "0"));
	CHECK_FALSE(Hash::IsSha256Hex(std::string(63, 'a') + "g"));
	CHECK_FALSE(Hash::IsSha256Hex(""));
}

TEST_CASE("SHA-256 of a file matches the in-memory digest") {
	const std::filesystem::path file = std::filesystem::temp_directory_path() / "funke-sha256-test.bin";
	std::string payload;
	for (int i = 0; i < 200000; ++i) payload.push_back(static_cast<char>(i * 31));
	{
		std::ofstream out(file, std::ios::binary);
		out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
	}
	std::string hex, error;
	REQUIRE(Hash::Sha256OfFile(file, hex, error));
	CHECK(hex == "e549418eeef3da47ab5767c03c69bbc1766704860f400b13f9f90bc22942fe80");
	CHECK(hex == Hash::Sha256OfBytes(payload.data(), payload.size()));
	std::filesystem::remove(file);

	CHECK_FALSE(Hash::Sha256OfFile(file, hex, error));
	CHECK_FALSE(error.empty());
}

TEST_CASE("File hashing reports every byte and stops when asked") {
	const auto file = std::filesystem::temp_directory_path() / "funke-hash-progress-test.bin";
	const std::string content(200 * 1024 + 7, 'x');
	std::ofstream(file, std::ios::binary) << content;
	std::string hex, error;
	size_t bytes = 0;
	CHECK(Hash::Sha256OfFile(file, hex, error, [&](size_t chunk) { bytes += chunk; return true; }));
	CHECK(bytes == content.size());
	CHECK(hex == Hash::Sha256OfBytes(content.data(), content.size()));
	CHECK_FALSE(Hash::Sha256OfFile(file, hex, error, [](size_t) { return false; }));
	CHECK(error == "canceled");
	std::filesystem::remove(file);
}

TEST_CASE("SDL scancodes map onto the stable KeyCode values") {
	using SDLInputMapping::KeyCodeFromScancode;
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_A) == static_cast<int>(KeyCode::A));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_Z) == static_cast<int>(KeyCode::Z));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_0) == static_cast<int>(KeyCode::Alpha0));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_9) == static_cast<int>(KeyCode::Alpha9));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_ESCAPE) == static_cast<int>(KeyCode::Esc));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_DOWN) == static_cast<int>(KeyCode::Bottom));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_F24) == static_cast<int>(KeyCode::F24));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_KP_ENTER) == static_cast<int>(KeyCode::KpEnter));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_RGUI) == static_cast<int>(KeyCode::RightSuper));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_APPLICATION) == static_cast<int>(KeyCode::Menu));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_AC_BACK) == static_cast<int>(KeyCode::Esc));
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_UNKNOWN) == -1);
	CHECK(KeyCodeFromScancode(-5) == -1);
	CHECK(KeyCodeFromScancode(SDL_SCANCODE_COUNT) == -1);

	// Reverse lookup prefers the primary key (Escape), not the Android back alias.
	CHECK(SDLInputMapping::ScancodeFromKeyCode(static_cast<int>(KeyCode::Esc)) == SDL_SCANCODE_ESCAPE);
	CHECK(SDLInputMapping::ScancodeFromKeyCode(static_cast<int>(KeyCode::Space)) == SDL_SCANCODE_SPACE);
}

TEST_CASE("SDL mouse buttons map onto MouseButton") {
	using SDLInputMapping::MouseButtonFromSDL;
	CHECK(MouseButtonFromSDL(SDL_BUTTON_LEFT) == static_cast<int>(MouseButton::Left));
	CHECK(MouseButtonFromSDL(SDL_BUTTON_RIGHT) == static_cast<int>(MouseButton::Right));
	CHECK(MouseButtonFromSDL(SDL_BUTTON_MIDDLE) == static_cast<int>(MouseButton::Middle));
	CHECK(MouseButtonFromSDL(SDL_BUTTON_X1) == static_cast<int>(MouseButton::Back));
	CHECK(MouseButtonFromSDL(SDL_BUTTON_X2) == static_cast<int>(MouseButton::Revert));
	CHECK(MouseButtonFromSDL(0) == -1);
	CHECK(MouseButtonFromSDL(9) == -1);
}

TEST_CASE("Gamepad buttons keep the Xbox-positional layout") {
	using SDLInputMapping::SDLGamepadButtonFromIndex;
	CHECK(SDLGamepadButtonFromIndex(static_cast<int>(GamepadButton::A)) == SDL_GAMEPAD_BUTTON_SOUTH);
	CHECK(SDLGamepadButtonFromIndex(static_cast<int>(GamepadButton::Y)) == SDL_GAMEPAD_BUTTON_NORTH);
	CHECK(SDLGamepadButtonFromIndex(static_cast<int>(GamepadButton::LeftBumper)) == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
	CHECK(SDLGamepadButtonFromIndex(static_cast<int>(GamepadButton::Guide)) == SDL_GAMEPAD_BUTTON_GUIDE);
	CHECK(SDLGamepadButtonFromIndex(static_cast<int>(GamepadButton::DPadRight)) == SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
	CHECK(SDLGamepadButtonFromIndex(static_cast<int>(GamepadButton::DPadLeft)) == SDL_GAMEPAD_BUTTON_DPAD_LEFT);
	CHECK(SDLGamepadButtonFromIndex(15) == -1);
	// GamepadAxis is read by index straight into SDL_GetGamepadAxis.
	CHECK(static_cast<int>(GamepadAxis::LeftTrigger) == SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
	CHECK(static_cast<int>(GamepadAxis::RightY) == SDL_GAMEPAD_AXIS_RIGHTY);
}

TEST_CASE("Custom titlebar hit test") {
	using TitlebarRegions::Hit;
	TitlebarRegions::SetCaptionRect(0, 0, 800, 32);
	TitlebarRegions::ResetNonClientRects();
	TitlebarRegions::AddNonClientRect(700, 0, 100, 32);

	CHECK(TitlebarRegions::HitTest(400, 16, 800, 600, 8, true, false) == Hit::Caption);
	CHECK(TitlebarRegions::HitTest(750, 16, 800, 600, 8, true, false) == Hit::Client);
	CHECK(TitlebarRegions::HitTest(400, 300, 800, 600, 8, true, false) == Hit::Client);
	CHECK(TitlebarRegions::HitTest(2, 2, 800, 600, 8, true, false) == Hit::ResizeTopLeft);
	CHECK(TitlebarRegions::HitTest(799, 300, 800, 600, 8, true, false) == Hit::ResizeRight);
	CHECK(TitlebarRegions::HitTest(400, 599, 800, 600, 8, true, false) == Hit::ResizeBottom);
	// Maximized and fixed-size windows have no resize border; the caption reaches the edge.
	CHECK(TitlebarRegions::HitTest(2, 2, 800, 600, 8, true, true) == Hit::Caption);
	CHECK(TitlebarRegions::HitTest(2, 2, 800, 600, 8, false, false) == Hit::Caption);

	TitlebarRegions::SetCaptionRect(0, 0, 0, 0);
	TitlebarRegions::ResetNonClientRects();
}

TEST_CASE("Shared library and platform naming") {
#if defined(FNK_PLATFORM_WINDOWS)
	CHECK(Platform::SharedLibraryFileName("Pkg.Foo.Native") == "Pkg.Foo.Native.dll");
#elif defined(FNK_PLATFORM_MACOS)
	CHECK(Platform::SharedLibraryFileName("Pkg.Foo.Native") == "libPkg.Foo.Native.dylib");
#else
	CHECK(Platform::SharedLibraryFileName("Pkg.Foo.Native") == "libPkg.Foo.Native.so");
#endif
	CHECK_FALSE(std::string(FNK_PLATFORM_NAME).empty());
	CHECK(Platform::GetLogicalCpuCount() >= 1);
	CHECK(std::filesystem::exists(Platform::GetExecutablePath()));
	CHECK(std::filesystem::is_directory(Platform::GetExecutableDirectory()));
	// SDL_GetBasePath ends with a separator, so its parent_path() is the directory itself.
	CHECK(std::filesystem::equivalent(Platform::GetExecutablePath().parent_path(),
		Platform::GetExecutableDirectory().parent_path()));
	CHECK_FALSE(Platform::GetUserDataRoot().empty());
}

TEST_CASE("Loading a missing shared library reports an error") {
	std::string error;
	CHECK(Platform::LoadSharedLibrary("this-library-does-not-exist-12345", &error) == nullptr);
	CHECK_FALSE(error.empty());
	CHECK(Platform::GetSharedLibrarySymbol(nullptr, "x") == nullptr);
	Platform::UnloadSharedLibrary(nullptr);
}

TEST_CASE("Java bridge queues plugin messages in order and fails calls off Android") {
	std::string channel, message;
	while (Platform::PollJavaMessage(channel, message)) {}

	Platform::PushJavaMessage("ads", "{\"event\":\"loaded\"}");
	Platform::PushJavaMessage("billing", std::string("bytes\0kept", 10));
	REQUIRE(Platform::PollJavaMessage(channel, message));
	CHECK(channel == "ads");
	CHECK(message == "{\"event\":\"loaded\"}");
	REQUIRE(Platform::PollJavaMessage(channel, message));
	CHECK(channel == "billing");
	CHECK(message.size() == 10);
	CHECK_FALSE(Platform::PollJavaMessage(channel, message));

	// The queue is bounded; the oldest messages give way.
	for (int i = 0; i < 1100; ++i) Platform::PushJavaMessage("flood", std::to_string(i));
	int count = 0;
	std::string first;
	while (Platform::PollJavaMessage(channel, message)) {
		if (count++ == 0) first = message;
	}
	CHECK(count == 1024);
	CHECK(first == "76");

#if !defined(FNK_PLATFORM_ANDROID)
	std::string result = "stale";
	CHECK_FALSE(Platform::CallJava("dev.funke.ads.FunkeAds", "initialize", "{}", result));
	CHECK(result.empty());
#endif
}
