#include "input_mapping.h"

#include <algorithm>
#include <cctype>

namespace handheld {

namespace {

const char* BUTTON_NAMES[BUTTON_COUNT] = { "A", "B", "X", "Y", "L1", "R1", "L2", "R2", "SELECT", "START",
    "FN", "L3", "R3", "UP", "DOWN", "LEFT", "RIGHT" };
// Keys of the saved configuration: stable, never renamed.
const char* BUTTON_KEYS[BUTTON_COUNT] = { "a", "b", "x", "y", "l1", "r1", "l2", "r2", "select", "start",
    "guide", "l3", "r3", "up", "down", "left", "right" };
const char* FUNCTION_NAMES[FUNCTION_COUNT] = { "Confirm", "Back / stop", "Filter", "Memories", "Menu", "Mute / zoom",
    "Memory -", "Memory +", "Seek up", "Seek down", "Mouse" };
const char* FUNCTION_KEYS[FUNCTION_COUNT] = { "confirm", "back", "filter", "memories", "menu", "mute",
    "memoryPrevious", "memoryNext", "seekUp", "seekDown", "mouse" };
const char* SHORTCUT_NAMES[SHORTCUT_COUNT] = { "Record", "Mute", "Scan", "Seek up", "Seek down", "Save memory", "Spectrum view" };
const char* SHORTCUT_KEYS[SHORTCUT_COUNT] = { "record", "mute", "scan", "seekUp", "seekDown", "saveMemory", "spectrumView" };

Button buttonFromKey(const std::string& key) {
    for (int i = 0; i < BUTTON_COUNT; ++i) {
        if (key == BUTTON_KEYS[i]) { return (Button)i; }
    }
    return Button::None;
}

}

ControlConfig::ControlConfig() {
    bindings = { Button::A, Button::B, Button::X, Button::Y, Button::Start, Button::Select,
        Button::L1, Button::L2, Button::R1, Button::R2, Button::R3 };
    // A combination nothing else uses; the built-in ones (B + up/down seek,
    // Select + up/down zoom, hold Start) stay as they are.
    shortcuts[(int)Shortcut::Record] = { Button::Select, Button::Y };
}

const std::array<ProfileInfo, PROFILE_COUNT>& profiles() {
    static const std::array<ProfileInfo, PROFILE_COUNT> list = { {
        { "auto", "Auto detect", false },
        { "rg35xxh", "RG35XX H", false },
        { "r36s", "R36S", false },
        { "x55", "X55", false },
        { "airx", "Mangmi Air X", true },
        { "custom", "Custom", false },
    } };
    return list;
}

std::string detectProfile(const std::string& deviceTree) {
    std::string text = deviceTree;
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return (char)std::tolower(c); });
    auto has = [&](const char* part) { return text.find(part) != std::string::npos; };
    if (has("rg35xx h") || has("rg35xx-h")) { return "rg35xxh"; }
    if (has("x55")) { return "x55"; }
    if (has("air x") || has("airx") || has("air-x") || has("mangmi")) { return "airx"; }
    if (has("r36s") || has("r35s") || has("rg351") || has("odroid-go") || has("rk3326")) { return "r36s"; }
    return "";
}

const ProfileInfo& effectiveProfile(const std::string& configured, const std::string& detected) {
    // A custom mapping is still on the detected device: its labels apply.
    const std::string& id = (configured == "auto" || configured == "custom") && !detected.empty() ? detected : configured;
    for (const ProfileInfo& profile : profiles()) {
        if (id == profile.id) { return profile; }
    }
    return profiles()[0];
}

const char* buttonName(Button button) {
    return button == Button::None ? "-" : BUTTON_NAMES[(int)button];
}

std::string buttonDescription(Button button, const ProfileInfo& profile) {
    std::string name = buttonName(button);
    const char* nintendo[4] = { "RIGHT", "BOTTOM", "TOP", "LEFT" };
    const char* xbox[4] = { "BOTTOM", "RIGHT", "LEFT", "TOP" };
    if (button >= Button::A && button <= Button::Y) {
        name += std::string(" (") + (profile.xboxLayout ? xbox : nintendo)[(int)button] + ")";
    }
    return name;
}

const char* functionName(Function function) { return FUNCTION_NAMES[(int)function]; }
const char* shortcutName(Shortcut shortcut) { return SHORTCUT_NAMES[(int)shortcut]; }

std::string chordName(const Chord& chord) {
    if (!chord.assigned()) { return "OFF"; }
    if (chord.modifier == Button::None) { return buttonName(chord.button); }
    return std::string(buttonName(chord.modifier)) + " + " + buttonName(chord.button);
}

ButtonSet applySwaps(const ButtonSet& physical, const ControlConfig& config) {
    ButtonSet result = physical;
    auto swap = [&](Button a, Button b) {
        result[(int)a] = physical[(int)b];
        result[(int)b] = physical[(int)a];
    };
    if (config.swapAB) { swap(Button::A, Button::B); }
    if (config.swapXY) { swap(Button::X, Button::Y); }
    return result;
}

bool isBindable(Button button) {
    return button != Button::None && button < Button::Up;
}

Function functionAt(const ControlConfig& config, Button button) {
    for (int i = 0; i < FUNCTION_COUNT; ++i) {
        if (config.bindings[i] == button) { return (Function)i; }
    }
    return Function::Count;
}

std::string chordProblem(const ControlConfig& config, const Chord& chord) {
    if (!chord.assigned()) { return ""; }
    auto is = [&](Button a, Button b) {
        return (chord.modifier == a && chord.button == b) || (chord.modifier == b && chord.button == a);
    };
    if (is(Button::Select, Button::Start)) { return "SELECT + START CLOSES THE APP"; }
    if (is(Button::L1, Button::R1)) { return "L1 + R1 RESTORES THE CONTROLS"; }
    if (chord.modifier == Button::None) {
        if (!isBindable(chord.button)) { return "THE D-PAD NEEDS A SECOND BUTTON"; }
        Function used = functionAt(config, chord.button);
        if (used != Function::Count) { return std::string(buttonName(chord.button)) + " IS " + functionName(used) + " - USE TWO BUTTONS"; }
        return "";
    }
    if (chord.modifier == chord.button) { return "TWO DIFFERENT BUTTONS"; }
    Function modifier = functionAt(config, chord.modifier);
    bool quiet = modifier == Function::Count || modifier == Function::Mute || modifier == Function::Menu;
    if (!isBindable(chord.modifier) || !quiet) {
        return std::string("HOLD ") + buttonName(config.binding(Function::Mute)) + " OR " +
            buttonName(config.binding(Function::Menu)) + " FIRST";
    }
    if ((chord.button == Button::Up || chord.button == Button::Down) && modifier == Function::Mute) {
        return "THAT COMBINATION ZOOMS";
    }
    return "";
}

static void dropBadShortcuts(ControlConfig& config) {
    for (Chord& chord : config.shortcuts) {
        if (!chordProblem(config, chord).empty()) { chord = Chord(); }
    }
}

Function bindFunction(ControlConfig& config, Function function, Button button) {
    if (!isBindable(button)) { return Function::Count; }
    Button old = config.binding(function);
    if (old == button) { return Function::Count; }
    Function other = functionAt(config, button);
    config.bindings[(int)function] = button;
    if (other != Function::Count) { config.bindings[(int)other] = old; }
    dropBadShortcuts(config);
    return other;
}

bool setShortcut(ControlConfig& config, Shortcut shortcut, const Chord& chord, Shortcut* replaced) {
    if (replaced) { *replaced = Shortcut::Count; }
    if (!chordProblem(config, chord).empty()) { return false; }
    for (int i = 0; chord.assigned() && i < SHORTCUT_COUNT; ++i) {
        const Chord& other = config.shortcuts[i];
        // A single button that also starts another combination would fire
        // as soon as that combination is begun.
        bool clash = other == chord || (other.assigned() &&
            ((chord.modifier == Button::None && other.modifier == chord.button) ||
             (other.modifier == Button::None && chord.modifier == other.button)));
        if (i != (int)shortcut && clash) {
            config.shortcuts[i] = Chord();
            if (replaced) { *replaced = (Shortcut)i; }
        }
    }
    config.shortcuts[(int)shortcut] = chord;
    return true;
}

nlohmann::json toJson(const ControlConfig& config) {
    nlohmann::json out;
    out["profile"] = config.profile;
    out["swapAB"] = config.swapAB;
    out["swapXY"] = config.swapXY;
    for (int i = 0; i < FUNCTION_COUNT; ++i) { out["bindings"][FUNCTION_KEYS[i]] = BUTTON_KEYS[(int)config.bindings[i]]; }
    out["shortcuts"] = nlohmann::json::object();
    for (int i = 0; i < SHORTCUT_COUNT; ++i) {
        const Chord& chord = config.shortcuts[i];
        nlohmann::json keys = nlohmann::json::array();
        if (chord.assigned()) {
            if (chord.modifier != Button::None) { keys.push_back(BUTTON_KEYS[(int)chord.modifier]); }
            keys.push_back(BUTTON_KEYS[(int)chord.button]);
        }
        out["shortcuts"][SHORTCUT_KEYS[i]] = keys;
    }
    return out;
}

ControlConfig fromJson(const nlohmann::json& json, std::string* problem) {
    ControlConfig config;
    auto report = [&](const std::string& text) {
        if (problem && problem->empty()) { *problem = text; }
    };
    if (!json.is_object()) { return config; }

    if (json.contains("profile") && json["profile"].is_string()) {
        std::string id = json["profile"];
        bool known = false;
        for (const ProfileInfo& profile : profiles()) { known = known || id == profile.id; }
        if (known) { config.profile = id; }
        else { report("unknown profile " + id); }
    }
    if (json.contains("swapAB") && json["swapAB"].is_boolean()) { config.swapAB = json["swapAB"]; }
    if (json.contains("swapXY") && json["swapXY"].is_boolean()) { config.swapXY = json["swapXY"]; }

    if (json.contains("bindings") && json["bindings"].is_object()) {
        ControlConfig candidate = config;
        bool valid = true;
        for (int i = 0; i < FUNCTION_COUNT; ++i) {
            auto it = json["bindings"].find(FUNCTION_KEYS[i]);
            if (it == json["bindings"].end()) { continue; }
            Button button = it->is_string() ? buttonFromKey(it->get<std::string>()) : Button::None;
            valid = valid && isBindable(button);
            if (isBindable(button)) { candidate.bindings[i] = button; }
        }
        ButtonSet used;
        for (Button button : candidate.bindings) {
            valid = valid && !used[(int)button];
            used[(int)button] = true;
        }
        if (valid) { config.bindings = candidate.bindings; }
        else { report("invalid button bindings"); }
    }
    // The default shortcut may not fit custom bindings.
    dropBadShortcuts(config);

    if (json.contains("shortcuts") && json["shortcuts"].is_object()) {
        for (int i = 0; i < SHORTCUT_COUNT; ++i) {
            auto it = json["shortcuts"].find(SHORTCUT_KEYS[i]);
            if (it == json["shortcuts"].end()) { continue; }
            Chord chord;
            bool valid = it->is_array() && it->size() <= 2;
            std::array<Button, 2> keys = { Button::None, Button::None };
            for (size_t k = 0; valid && k < it->size(); ++k) {
                keys[k] = (*it)[k].is_string() ? buttonFromKey((*it)[k].get<std::string>()) : Button::None;
                valid = keys[k] != Button::None;
            }
            if (valid && it->size() == 1) { chord.button = keys[0]; }
            if (valid && it->size() == 2) { chord = { keys[0], keys[1] }; }
            if (!valid || !setShortcut(config, (Shortcut)i, chord)) {
                config.shortcuts[i] = Chord();
                report(std::string("invalid shortcut ") + SHORTCUT_KEYS[i]);
            }
        }
    }
    return config;
}

InputMapper::Frame InputMapper::update(const ButtonSet& physical, float deltaTime) {
    Frame frame;
    previous = swapped;
    swapped = applySwaps(physical, config);

    bool resetChord = physical[(int)Button::L1] && physical[(int)Button::R1];
    resetHeld = resetChord ? resetHeld + deltaTime : 0.0f;
    if (!resetChord) { resetFired = false; }
    resetNow = resetChord && !resetFired && resetHeld >= RESET_SECONDS;
    if (resetNow) {
        resetFired = true;
        cancelCapture();
    }

    consumed &= swapped;
    held = physical;

    if (captureActive) {
        if (!captureArmed) {
            captureArmed = swapped.none();
        }
        else if (!captureDone) {
            for (int i = 0; i < BUTTON_COUNT; ++i) {
                if (!swapped[i] || previous[i]) { continue; }
                if (captured.button == Button::None) { captured.button = (Button)i; }
                else if (captured.modifier == Button::None) { captured = { captured.button, (Button)i }; }
            }
            if (captured.assigned() && swapped.none()) { captureDone = true; }
        }
        // Whatever is still held does nothing once the capture ends.
        consumed |= swapped;
        return frame;
    }

    if (resetChord) {
        // The restore gesture does nothing else from the moment both are down.
        for (Button button : { Button::L1, Button::R1 }) {
            consumed[(int)button] = true;
            Function bound = functionAt(config, button);
            if (bound != Function::Count) { frame.chordUsed[(int)bound] = true; }
        }
    }

    ButtonSet edges = swapped & ~previous;
    ButtonSet used;
    // Combinations first: they win over a single button they share.
    for (int pass = 0; pass < 2 * SHORTCUT_COUNT; ++pass) {
        int i = pass % SHORTCUT_COUNT;
        const Chord& chord = config.shortcuts[i];
        if ((chord.modifier != Button::None) != (pass < SHORTCUT_COUNT)) { continue; }
        if (!chord.assigned() || !edges[(int)chord.button] || consumed[(int)chord.button]) { continue; }
        if (chord.modifier != Button::None && !swapped[(int)chord.modifier]) { continue; }
        frame.shortcuts[i] = true;
        consumed[(int)chord.button] = true;
        if (chord.modifier != Button::None) {
            Function held = functionAt(config, chord.modifier);
            if (held != Function::Count) { frame.chordUsed[(int)held] = true; }
            used[(int)chord.modifier] = true;
        }
    }

    ButtonSet active = swapped & ~consumed;
    for (int i = 0; i < FUNCTION_COUNT; ++i) { frame.functions[i] = active[(int)config.bindings[i]]; }
    frame.up = active[(int)Button::Up];
    frame.down = active[(int)Button::Down];
    frame.left = active[(int)Button::Left];
    frame.right = active[(int)Button::Right];
    return frame;
}

void InputMapper::setConfig(const ControlConfig& value) {
    config = value;
    // Whatever is held changed meaning under the finger (the button that just
    // turned a swap on, say): inert until released.
    swapped = applySwaps(held, config);
    consumed |= swapped;
}

void InputMapper::beginCapture() {
    captureActive = true;
    captureArmed = false;
    captureDone = false;
    captured = Chord();
}

void InputMapper::cancelCapture() {
    captureActive = false;
    captureDone = false;
    captured = Chord();
}

bool InputMapper::captureResult(Chord& chord) {
    if (!captureActive || !captureDone) { return false; }
    chord = captured;
    captureActive = false;
    captureDone = false;
    return true;
}

}
