#pragma once

#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"
#include "KeyCodes.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct SDL_Gamepad;
struct SDL_Sensor;

namespace Funke {
    class Application;
    class Window;

    // Positional names on the Xbox layout (A = bottom face button); SDL's
    // controller database maps other pad families onto the same positions.
    // Values are stable for C# and serialized input bindings.
    enum class GamepadButton : std::uint8_t {
        A            = 0,
        B            = 1,
        X            = 2,
        Y            = 3,
        LeftBumper   = 4,
        RightBumper  = 5,
        Back         = 6,
        Start        = 7,
        Guide        = 8,
        LeftThumb    = 9,
        RightThumb   = 10,
        DPadUp       = 11,
        DPadRight    = 12,
        DPadDown     = 13,
        DPadLeft     = 14,
    };

    enum class GamepadAxis : std::uint8_t {
        LeftX        = 0,
        LeftY        = 1,
        RightX       = 2,
        RightY       = 3,
        LeftTrigger  = 4,
        RightTrigger = 5,
    };

    // Identity of the controller in one slot. InstanceId is unique for the whole run and never
    // reused, but a replugged controller gets a new one. Guid only names the model (bus, vendor,
    // product, version, name), so identical controllers share it. Serial survives restarts but
    // most drivers (XInput, many Bluetooth pads) leave it empty. Path is driver-specific.
    struct GamepadDeviceInfo {
        uint32_t InstanceId = 0;
        int Slot = -1;
        std::string Name;
        std::string Guid;
        std::string Serial;
        std::string Path;
        uint16_t VendorId = 0;
        uint16_t ProductId = 0;
    };

    // Values are stable for C#.
    enum class TouchPhase : std::uint8_t {
        Began      = 0,
        Moved      = 1,
        Stationary = 2,
        Ended      = 3,
    };

    // One finger on a touchscreen; positions in the same viewport-local pixels as Input::GetMousePosition.
    struct Touch {
        int64_t Id = 0;
        Vec2 Position{ 0.f, 0.f };
        Vec2 StartPosition{ 0.f, 0.f };
        TouchPhase Phase = TouchPhase::Began;
    };

    // Per-frame finger phases from down/move/up events. A finger lifted in the frame it touched down
    // reports Began that frame and Ended the next, so short taps are never lost.
    class FUNKE_API TouchTracker {
    public:
        // Start of a frame, before its events: ended fingers go, the rest settle to Stationary.
        void BeginFrame();
        void OnDown(int64_t id, Vec2 position);
        void OnMove(int64_t id, Vec2 position);
        void OnUp(int64_t id, Vec2 position);
        void OnCancel(int64_t id);
        void Clear() { m_Touches.clear(); }

        int GetCount() const { return static_cast<int>(m_Touches.size()); }
        // Positions as given to the events.
        const Touch* Get(int index) const;

    private:
        struct Entry {
            Touch Data;
            bool EndPending = false;
        };
        Entry* Find(int64_t id);

        std::vector<Entry> m_Touches;
    };

    class FUNKE_API Input {
    public:
        friend class Application;
        friend class Window;
        friend struct InputTestAccess;

        // Keyboard
        static bool GetKey(KeyCode keycode);
        static bool GetKeyDown(KeyCode keycode);
        static bool GetKeyUp(KeyCode keycode);
        static bool GetAnyKey();
        // The UI ignores this key's press for the rest of the frame; scripts still read it.
        static void ConsumeKey(KeyCode keycode);
        // GetKeyDown without consumed presses: what UI navigation and widgets read.
        static bool GetKeyDownForUI(KeyCode keycode);

        // Mouse
        static bool GetMouse(MouseButton keycode);
        static bool GetMouseDown(MouseButton keycode);
        static bool GetMouseUp(MouseButton keycode);

        static constexpr int k_MaxGamepads = 4;
        static bool IsGamepadConnected(int gamepadIndex = 0);
        static bool GetGamepadButton(GamepadButton button, int gamepadIndex = 0);
        static bool GetGamepadButtonDown(GamepadButton button, int gamepadIndex = 0);
        static bool GetGamepadButtonUp(GamepadButton button, int gamepadIndex = 0);
        // Like ConsumeKey, for one controller's button.
        static void ConsumeGamepadButton(GamepadButton button, int gamepadIndex = 0);
        static bool IsGamepadButtonConsumed(GamepadButton button, int gamepadIndex = 0);
        // Returns the raw axis value in [-1, 1]; triggers rest at -1 (C# GetGamepadTrigger remaps to [0, 1]).
        // Apply your own deadzone — Input does no shaping here so the
        // raw values stay available for analog gameplay use.
        static float GetGamepadAxis(GamepadAxis axis, int gamepadIndex = 0);
        // 0 when the slot is empty. A slot keeps its controller until it is removed; slots are not compacted.
        static uint32_t GetGamepadInstanceId(int gamepadIndex);
        static bool GetGamepadDeviceInfo(int gamepadIndex, GamepadDeviceInfo& outInfo);
        // -1 when no slot holds the instance.
        static int FindGamepadSlot(uint32_t instanceId);
        // Called after a controller got a slot and before a removed one gives its slot up (info still readable).
        using GamepadConnectionListener = void (*)(bool connected, uint32_t instanceId, int slot);
        static void SetGamepadConnectionListener(GamepadConnectionListener listener);

		// WASD/arrows; falls back to the first connected gamepad's D-pad or left stick (deadzoned).
		static Vec2 GetAxis();
		// Scales the stick so output starts at 0 at the deadzone edge instead of jumping to its radius.
		static Vec2 ApplyRadialDeadzone(float x, float y, float deadzone);
		static constexpr float k_GamepadAxisDeadzone = 0.2f;
		// Viewport-local pixels; raw window coordinates stay stored so resize remapping remains current.
		static Vec2 GetMousePosition();
        static Vec2 GetMouseDelta();
        static float ScrollValue();

        // Every finger on a touchscreen, in the order they went down. The mouse only follows the first
        // finger (SDL's touch emulation), so two-thumb controls need these.
        static int GetTouchCount();
        static bool GetTouch(int index, Touch& outTouch);

        // Motion sensors (phones, tablets, some 2-in-1s); opened on the first query so idle games don't drain the battery.
        // Axes follow the screen as currently rotated: +X right, +Y up, +Z out of the screen. Zero without the sensor.
        // In g, pointing toward gravity: (0, -1, 0) held upright, (0, 0, -1) lying face up.
        static Vec3 GetAcceleration();
        // Radians per second, counter-clockwise positive around each axis.
        static Vec3 GetGyroscope();
        static bool IsAccelerometerAvailable();
        static bool IsGyroscopeAvailable();
        // Sensor axes stay fixed to the device's natural orientation; this rotates them to follow a screen
        // turned by quarterTurns × 90° (SDL_ORIENTATION_LANDSCAPE relative to portrait = 1).
        static Vec3 DeviceToScreenAxes(const Vec3& device, int quarterTurns);

        // Unicode codepoints typed this frame, in the order they arrived
        // as text-input events. Cleared at the start of every Update.
        // UI input fields read this each frame to append typed characters.
        static const std::vector<uint32_t>& GetCharsThisFrame();

        // Convenience: UTF-8 encoded version of GetCharsThisFrame, ready
        // to append to a std::string. Returns empty when nothing was
        // typed this frame.
        static std::string GetTypedTextUtf8();

    private:
        Input() = default;
        Input(const Input&) = delete;
        Input& operator=(const Input&) = delete;

        static Input* TryGetCurrent();
        static void SetCurrent(Input* input);

        void Reset();
        void Update();
        // Recompute frame-derived state (gamepads, m_Axis) after Window::PollEvents.
        // Called by Application::Run AFTER polling so reads reflect *this*
        // frame's keys, not last frame's.
        void PostPoll();
		void PollGamepads(bool advanceEdges = true);

        void OnKeyDown(int key);
        void OnKeyUp(int key);
        void OnMouseDown(int btn);
        void OnMouseUp(int btn);
        void OnScroll(float delta) { m_ScrollValue += delta; }
        void OnMouseMove(double x, double y);
        // Locked/hidden cursor: the position stays at the lock point, only the motion adds to the delta.
        void OnMouseMoveRelative(Vec2 position, Vec2 delta);
        void OnChar(uint32_t codepoint);
        void OnGamepadAdded(uint32_t joystickId);
        void OnGamepadRemoved(uint32_t joystickId);
        void CloseGamepads();
        void EnsureSensorsOpen();
        void PollSensors();
        void CloseSensors();

        static constexpr int k_KeyCount = static_cast<int>(KeyCode::Menu) + 1;
        static constexpr int k_MouseCount = 8;
        static constexpr int k_GamepadButtonCount = 15;
        static constexpr int k_GamepadAxisCount = 6;

        std::array<bool, k_KeyCount> m_CurrentKeyStates{};
        std::array<bool, k_MouseCount> m_CurrentMouseButtons{};
        // Press/release edges seen during this frame's poll. Diffing held state against last frame loses
        // a press and release that land in one poll (soft-keyboard Backspace, very short taps).
        std::array<bool, k_KeyCount> m_KeysPressedThisFrame{};
        std::array<bool, k_KeyCount> m_KeysReleasedThisFrame{};
        std::array<bool, k_KeyCount> m_ConsumedKeys{};
        std::array<bool, k_MouseCount> m_MousePressedThisFrame{};
        std::array<bool, k_MouseCount> m_MouseReleasedThisFrame{};

        struct GamepadState {
            SDL_Gamepad* Handle = nullptr;
            uint32_t JoystickId = 0;
            bool Connected = false;
            std::array<bool, k_GamepadButtonCount> CurrentButtons{};
            std::array<bool, k_GamepadButtonCount> PreviousButtons{};
            std::array<bool, k_GamepadButtonCount> ConsumedButtons{};
            std::array<float, k_GamepadAxisCount> Axes{};
            GamepadDeviceInfo Info;
        };
        std::array<GamepadState, k_MaxGamepads> m_Gamepads{};
        static GamepadConnectionListener s_GamepadConnectionListener;

        SDL_Sensor* m_Accelerometer = nullptr;
        SDL_Sensor* m_Gyroscope = nullptr;
        bool m_SensorsOpened = false;
        Vec3 m_Acceleration{ 0.f };
        Vec3 m_AngularVelocity{ 0.f };

        float m_ScrollValue = 0.f;
        Vec2 m_MousePosition = { 0, 0 };
        Vec2 m_MouseDelta = { 0, 0 };
        bool m_HasMousePosition = false;
        Vec2 m_Axis = { 0, 0 };

        std::vector<uint32_t> m_CharsThisFrame;

        // Window coordinates, like m_MousePosition; mapped to the viewport when read.
        TouchTracker m_Touches;

        static Input* s_Current;
    };
}
