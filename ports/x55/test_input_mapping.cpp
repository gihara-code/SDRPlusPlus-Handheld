// Button mapping: defaults, swaps, remapping, shortcuts, conflicts, saved
// configuration and capture. Simulated button states, no hardware.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <initializer_list>

#include "gui/handheld/input_mapping.h"

using namespace handheld;

static ButtonSet held(std::initializer_list<Button> buttons) {
    ButtonSet set;
    for (Button button : buttons) { set.set((size_t)button); }
    return set;
}

static bool on(const InputMapper::Frame& frame, Function function) { return frame.functions[(size_t)function]; }
static bool fired(const InputMapper::Frame& frame, Shortcut shortcut) { return frame.shortcuts[(size_t)shortcut]; }

static void testDefaults() {
    InputMapper mapper;
    InputMapper::Frame frame = mapper.update(held({ Button::A, Button::Up }), 0.02f);
    assert(on(frame, Function::Confirm) && frame.up && !on(frame, Function::Back));
    frame = mapper.update(held({ Button::L2, Button::R2 }), 0.02f);
    assert(on(frame, Function::MemoryNext) && on(frame, Function::SeekDown));
    frame = mapper.update(held({ Button::Start, Button::R3 }), 0.02f);
    assert(on(frame, Function::Menu) && on(frame, Function::Mouse));
}

static void testSwaps() {
    ControlConfig config;
    config.swapAB = true;
    InputMapper mapper;
    mapper.setConfig(config);
    InputMapper::Frame frame = mapper.update(held({ Button::A }), 0.02f);
    assert(on(frame, Function::Back) && !on(frame, Function::Confirm));
    frame = mapper.update(held({ Button::X }), 0.02f);
    assert(on(frame, Function::Filter));
    config.swapAB = false;
    config.swapXY = true;
    mapper.setConfig(config);
    mapper.update(ButtonSet(), 0.02f);
    frame = mapper.update(held({ Button::X }), 0.02f);
    assert(on(frame, Function::Memories) && !on(frame, Function::Filter));
    frame = mapper.update(held({ Button::A }), 0.02f);
    assert(on(frame, Function::Confirm));
}

static void testBinding() {
    ControlConfig config;
    // Confirm takes B: Back moves to A, nothing is left without a button.
    assert(bindFunction(config, Function::Confirm, Button::B) == Function::Back);
    assert(config.binding(Function::Confirm) == Button::B && config.binding(Function::Back) == Button::A);
    assert(bindFunction(config, Function::Filter, Button::Guide) == Function::Count);
    assert(functionAt(config, Button::X) == Function::Count);
    // The D-pad always navigates.
    assert(bindFunction(config, Function::Confirm, Button::Up) == Function::Count);
    assert(config.binding(Function::Confirm) == Button::B);
}

static void testShortcuts() {
    InputMapper mapper;
    // Default: Select + Y records, without opening memories or muting.
    mapper.update(held({ Button::Select }), 0.02f);
    InputMapper::Frame frame = mapper.update(held({ Button::Select, Button::Y }), 0.02f);
    assert(fired(frame, Shortcut::Record));
    assert(!on(frame, Function::Memories) && frame.chordUsed[(size_t)Function::Mute]);
    frame = mapper.update(held({ Button::Select, Button::Y }), 0.02f);
    assert(!fired(frame, Shortcut::Record) && !on(frame, Function::Memories));
    // Y stays inert until released, even without Select.
    frame = mapper.update(held({ Button::Y }), 0.02f);
    assert(!on(frame, Function::Memories));
    mapper.update(ButtonSet(), 0.02f);
    frame = mapper.update(held({ Button::Y }), 0.02f);
    assert(on(frame, Function::Memories) && !fired(frame, Shortcut::Record));

    ControlConfig config;
    // A single button that already does something is refused.
    assert(!chordProblem(config, { Button::None, Button::A }).empty());
    assert(!setShortcut(config, Shortcut::Scan, { Button::None, Button::A }));
    // A modifier that acts on press would do two things.
    assert(!chordProblem(config, { Button::X, Button::A }).empty());
    assert(!chordProblem(config, { Button::Select, Button::Up }).empty());
    assert(chordProblem(config, { Button::None, Button::Guide }).empty());
    // The same combination cannot run two actions.
    Shortcut replaced;
    assert(setShortcut(config, Shortcut::Scan, { Button::Select, Button::Y }, &replaced));
    assert(replaced == Shortcut::Record && !config.shortcuts[(size_t)Shortcut::Record].assigned());
    // Remapping drops a shortcut whose modifier stopped being quiet.
    bindFunction(config, Function::Confirm, Button::Select);
    assert(!config.shortcuts[(size_t)Shortcut::Scan].assigned());
}

static void testSaved() {
    ControlConfig config;
    config.profile = "custom";
    config.swapAB = true;
    bindFunction(config, Function::Filter, Button::Guide);
    setShortcut(config, Shortcut::Record, { Button::None, Button::L3 });
    std::string problem;
    ControlConfig loaded = fromJson(toJson(config), &problem);
    assert(problem.empty() && loaded.profile == "custom" && loaded.swapAB && !loaded.swapXY);
    assert(loaded.bindings == config.bindings);
    for (int i = 0; i < SHORTCUT_COUNT; ++i) { assert(loaded.shortcuts[i] == config.shortcuts[i]); }

    // Nothing saved yet: defaults, silently.
    loaded = fromJson(nlohmann::json::object(), &problem);
    assert(problem.empty() && loaded.bindings == ControlConfig().bindings);
    // Two functions on one button, unknown names and wrong types fall back.
    loaded = fromJson(nlohmann::json::parse(R"({"bindings":{"confirm":"b","back":"b"},"swapAB":"yes"})"), &problem);
    assert(!problem.empty() && loaded.bindings == ControlConfig().bindings && !loaded.swapAB);
    problem.clear();
    loaded = fromJson(nlohmann::json::parse(R"({"profile":"nope","bindings":{"confirm":"up"},"shortcuts":{"record":["a","zz"]}})"), &problem);
    assert(!problem.empty() && loaded.profile == "auto" && loaded.binding(Function::Confirm) == Button::A);
    assert(!loaded.shortcuts[(size_t)Shortcut::Record].assigned());
}

static void testCapture() {
    InputMapper mapper;
    mapper.update(held({ Button::A }), 0.02f);
    mapper.beginCapture();
    Chord chord;
    // The press that opened the capture is not the answer.
    InputMapper::Frame frame = mapper.update(held({ Button::A }), 0.02f);
    assert(!on(frame, Function::Confirm) && !mapper.captureResult(chord));
    mapper.update(ButtonSet(), 0.02f);
    mapper.update(held({ Button::Select }), 0.02f);
    mapper.update(held({ Button::Select, Button::B }), 0.02f);
    assert(!mapper.captureResult(chord));
    mapper.update(ButtonSet(), 0.02f);
    assert(mapper.captureResult(chord) && chord.modifier == Button::Select && chord.button == Button::B);
    assert(!mapper.capturing() && !mapper.captureResult(chord));
    frame = mapper.update(held({ Button::B }), 0.02f);
    assert(on(frame, Function::Back));
}

static void testReset() {
    ControlConfig config;
    bindFunction(config, Function::Menu, Button::A);
    InputMapper mapper;
    mapper.setConfig(config);
    int requests = 0;
    for (int i = 0; i < 100; ++i) {
        mapper.update(held({ Button::L1, Button::R1 }), 0.05f);
        requests += mapper.resetRequested();
    }
    assert(requests == 1);
}

static void testProfiles() {
    assert(detectProfile("Anbernic RG35XX H anbernic,rg35xx-h allwinner,sun50i-h700") == "rg35xxh");
    assert(detectProfile("Powkiddy x55 powkiddy,x55 rockchip,rk3566") == "x55");
    assert(detectProfile("R36S rockchip,rk3326") == "r36s");
    assert(detectProfile("MANGMI Air X") == "airx");
    assert(detectProfile("Some PC").empty());
    assert(effectiveProfile("auto", "airx").xboxLayout && !effectiveProfile("auto", "rg35xxh").xboxLayout);
    assert(effectiveProfile("custom", "airx").xboxLayout);
    assert(std::string(effectiveProfile("x55", "airx").id) == "x55");
    assert(buttonDescription(Button::A, profiles()[1]) == "A (RIGHT)");
    assert(buttonDescription(Button::A, profiles()[4]) == "A (BOTTOM)");
}

static void testReviewFixes() {
    // Select + Start closes the app and L1 + R1 restores: never shortcuts.
    ControlConfig config;
    assert(!setShortcut(config, Shortcut::Scan, { Button::Select, Button::Start }));
    assert(!setShortcut(config, Shortcut::Scan, { Button::Start, Button::Select }));
    assert(!chordProblem(config, { Button::L1, Button::R1 }).empty());

    // A single button and a combination starting with it replace each other.
    Shortcut replaced = Shortcut::Count;
    assert(setShortcut(config, Shortcut::Scan, { Button::None, Button::L3 }));
    assert(setShortcut(config, Shortcut::Mute, { Button::L3, Button::A }, &replaced));
    assert(replaced == Shortcut::Scan && !config.shortcuts[(int)Shortcut::Scan].assigned());
    assert(setShortcut(config, Shortcut::Scan, { Button::None, Button::L3 }, &replaced));
    assert(replaced == Shortcut::Mute);

    // A combination wins over a single shortcut on its last button, whatever
    // their order.
    assert(setShortcut(config, Shortcut::Record, { Button::None, Button::L3 }));
    assert(setShortcut(config, Shortcut::SpectrumView, { Button::Select, Button::L3 }));
    InputMapper mapper;
    mapper.setConfig(config);
    mapper.update(held({ Button::Select }), 0.02f);
    InputMapper::Frame frame = mapper.update(held({ Button::Select, Button::L3 }), 0.02f);
    assert(fired(frame, Shortcut::SpectrumView) && !fired(frame, Shortcut::Record));
    assert(frame.chordUsed[(int)Function::Mute]);

    // A swap turned on with A held does not turn that press into B.
    InputMapper swapping;
    assert(on(swapping.update(held({ Button::A }), 0.02f), Function::Confirm));
    ControlConfig swapped;
    swapped.swapAB = true;
    swapping.setConfig(swapped);
    frame = swapping.update(held({ Button::A }), 0.02f);
    assert(!on(frame, Function::Confirm) && !on(frame, Function::Back));
    swapping.update(held({}), 0.02f);
    assert(on(swapping.update(held({ Button::A }), 0.02f), Function::Back));

    // Once L1 and R1 are both down they do nothing else.
    InputMapper restoring;
    restoring.update(held({ Button::L1 }), 0.02f);
    frame = restoring.update(held({ Button::L1, Button::R1 }), 0.02f);
    assert(!on(frame, Function::MemoryPrevious) && !on(frame, Function::SeekUp));
    frame = restoring.update(held({ Button::R1 }), 0.02f);
    assert(!on(frame, Function::SeekUp));
}

int main() {
    testReviewFixes();
    testDefaults();
    testSwaps();
    testBinding();
    testShortcuts();
    testSaved();
    testCapture();
    testReset();
    testProfiles();
    std::puts("input mapping: ok");
    return 0;
}
