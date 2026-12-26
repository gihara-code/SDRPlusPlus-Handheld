#pragma once

#include <json.hpp>

#include <array>
#include <bitset>
#include <string>

// Layer between the physical controls (GLFW gamepad state, evdev, gptokeyb
// keys) and the logical actions of the handheld UI: device profiles, A/B and
// X/Y swaps, per-function button bindings, shortcuts and their validation.
// Pure logic, unit tested in ports/x55/test_input_mapping.cpp.

namespace handheld {

// Physical controls, named after the GLFW gamepad layout, i.e. as the
// device's own SDL mapping reports them. The profile says where each one sits.
enum class Button {
    A,
    B,
    X,
    Y,
    L1,
    R1,
    L2,
    R2,
    Select,
    Start,
    Guide,
    L3,
    R3,
    Up,
    Down,
    Left,
    Right,
    Count,
    None = -1
};

constexpr int BUTTON_COUNT = (int)Button::Count;
using ButtonSet = std::bitset<BUTTON_COUNT>;

// Logical functions that can be moved to another button. The D-pad always
// navigates, so a bad mapping can never lock the menus.
enum class Function {
    Confirm,
    Back,
    Filter,
    Memories,
    Menu,
    Mute,
    MemoryPrevious,
    MemoryNext,
    SeekUp,
    SeekDown,
    Mouse,
    Count
};

constexpr int FUNCTION_COUNT = (int)Function::Count;

// Optional actions on a button or a two-button combination.
enum class Shortcut {
    Record,
    Mute,
    Scan,
    SeekUp,
    SeekDown,
    SaveMemory,
    SpectrumView,
    Count
};

constexpr int SHORTCUT_COUNT = (int)Shortcut::Count;

struct Chord {
    // Button::None: a single button.
    Button modifier = Button::None;
    Button button = Button::None;
    bool assigned() const { return button != Button::None; }
    bool operator==(const Chord& other) const { return modifier == other.modifier && button == other.button; }
};

struct ControlConfig {
    // "auto", one of the device profiles or "custom".
    std::string profile = "auto";
    bool swapAB = false;
    bool swapXY = false;
    std::array<Button, FUNCTION_COUNT> bindings;
    std::array<Chord, SHORTCUT_COUNT> shortcuts;

    ControlConfig();
    Button binding(Function function) const { return bindings[(int)function]; }
};

struct ProfileInfo {
    const char* id;
    const char* name;
    // Face buttons as printed: Nintendo style has A on the right, Xbox style
    // has A at the bottom.
    bool xboxLayout;
};

constexpr int PROFILE_COUNT = 6;
const std::array<ProfileInfo, PROFILE_COUNT>& profiles();
// Profile id for a /proc/device-tree/model + compatible text, "" if unknown.
std::string detectProfile(const std::string& deviceTree);
// The profile in effect: the configured one, or the detected one for "auto".
const ProfileInfo& effectiveProfile(const std::string& configured, const std::string& detected);

const char* buttonName(Button button);
// "A (RIGHT)": the name plus where the button sits on that profile.
std::string buttonDescription(Button button, const ProfileInfo& profile);
const char* functionName(Function function);
const char* shortcutName(Shortcut shortcut);
std::string chordName(const Chord& chord);

// A/B and X/Y swaps, applied to the physical state before any binding.
ButtonSet applySwaps(const ButtonSet& physical, const ControlConfig& config);

// True if the button may carry a function (the D-pad may not).
bool isBindable(Button button);
// Function bound to the button, or Function::Count.
Function functionAt(const ControlConfig& config, Button button);
// Binds the function; the function that held the button takes the old one, so
// no function is ever left without a button. Returns that other function, or
// Function::Count. Shortcuts that no longer fit are cleared.
Function bindFunction(ControlConfig& config, Function function, Button button);

// A combination needs a modifier that does nothing on press (the Mute or Menu
// button, which act on release, or an unused one); a single button must be
// unused. Returns "" if the chord is fine.
std::string chordProblem(const ControlConfig& config, const Chord& chord);
// Assigns it, clearing any other shortcut with the same chord; false (and no
// change) if chordProblem() reports one. *replaced gets the cleared one.
bool setShortcut(ControlConfig& config, Shortcut shortcut, const Chord& chord, Shortcut* replaced = nullptr);

nlohmann::json toJson(const ControlConfig& config);
// Missing keys keep their defaults. An unusable mapping (unknown names, two
// functions on one button, bad shortcut) falls back to the default for that
// part and says so in *problem.
ControlConfig fromJson(const nlohmann::json& json, std::string* problem = nullptr);

// Turns the physical button state of each frame into functions held and
// shortcuts fired. Also the capture used to remap a button on screen.
class InputMapper {
public:
    struct Frame {
        std::array<bool, FUNCTION_COUNT> functions{};
        std::array<bool, SHORTCUT_COUNT> shortcuts{};
        // A button that was used in a combination: its own tap or long press
        // must not fire when it is released.
        std::array<bool, FUNCTION_COUNT> chordUsed{};
        bool up = false;
        bool down = false;
        bool left = false;
        bool right = false;
    };

    void setConfig(const ControlConfig& value);
    const ControlConfig& configuration() const { return config; }

    // physical: before the swaps.
    Frame update(const ButtonSet& physical, float deltaTime);

    // Current state after the swaps, for the test screen.
    const ButtonSet& state() const { return swapped; }

    // Capture: no functions are reported until it ends. It first waits for
    // every button to be released, then collects what is pressed until all
    // are released again.
    void beginCapture();
    void cancelCapture();
    bool capturing() const { return captureActive; }
    // True once; the chord's modifier is the first button pressed.
    bool captureResult(Chord& chord);
    Chord captureProgress() const { return captured; }

    // L1 + R1 held for RESET_SECONDS, whatever the mapping says (Select + Start
    // is the launcher's exit combination).
    bool resetRequested() const { return resetNow; }
    static constexpr float RESET_SECONDS = 3.0f;

private:
    ControlConfig config;
    ButtonSet swapped;
    ButtonSet previous;
    ButtonSet held; // physical state of the last frame
    // Held buttons that must stay inert until released.
    ButtonSet consumed;
    bool captureActive = false;
    bool captureArmed = false;
    bool captureDone = false;
    Chord captured;
    float resetHeld = 0.0f;
    bool resetNow = false;
    bool resetFired = false;
};

}
