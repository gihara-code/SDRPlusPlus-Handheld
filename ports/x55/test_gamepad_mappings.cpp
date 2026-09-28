#include <gui/handheld/evdev_gamepad.h>
#include <gui/handheld/gamepad_mappings.h>

#include <cassert>
#include <cstdio>
#include <string>

int main() {
    // As PortMaster writes /tmp/gamecontrollerdb.txt: comments, CRLF, other
    // platforms, and a device mapping with an SDL 2.26+ CRC GUID appended
    // from EmulationStation.
    const std::string db =
        "# Game Controller DB\r\n"
        "03000000de2800000112000001000000,Steam Controller,a:b0,b:b1,platform:Windows,\r\n"
        "03000000de2800000112000001000000,Steam Controller,a:b0,b:b1,platform:Linux,\r\n"
        "not-a-guid,Broken,a:b0,\n"
        "19000000010000000100000000010000,Old Joypad,a:b0,rightx:a2,platform:Linux,\n"
        "\n"
        "19009b4d4b4800000111000000010000,retrogame_joypad,a:b1,b:b0,rightx:a2,righty:a3,platform:Linux,\n";

    std::string normalized = handheld::normalizeMappingGuids(db);
    assert(normalized ==
        "03000000de2800000112000001000000,Steam Controller,a:b0,b:b1,platform:Linux,\n"
        "19000000010000000100000000010000,Old Joypad,a:b0,rightx:a2,platform:Linux,\n"
        "190000004b4800000111000000010000,retrogame_joypad,a:b1,b:b0,rightx:a2,righty:a3,platform:Linux,\n");
    assert(handheld::normalizeMappingGuids("").empty());

    // The same pad under another GUID gets its mapping by name.
    const std::string guid = "19000000000000000000000000000000";
    std::string mapping = handheld::mappingForName(db, "retrogame_joypad", guid);
    assert(mapping == guid + ",retrogame_joypad,a:b1,b:b0,rightx:a2,righty:a3,platform:Linux,");
    // Case-insensitive only when there is no exact match; Windows lines never count.
    assert(handheld::mappingForName(db, "RETROGAME_JOYPAD", guid) == guid + ",retrogame_joypad,a:b1,b:b0,rightx:a2,righty:a3,platform:Linux,");
    assert(handheld::mappingForName(db, "Steam Controller", guid) == guid + ",Steam Controller,a:b0,b:b1,platform:Linux,");
    // The last of several matches wins.
    std::string twice = db + "03000000000000000000000000000000,retrogame_joypad,a:b0,platform:Linux,\n";
    assert(handheld::mappingForName(twice, "retrogame_joypad", guid) == guid + ",retrogame_joypad,a:b0,platform:Linux,");
    assert(handheld::mappingForName(db, "missing", guid).empty());
    assert(handheld::mappingForName(db, "retrogame_joypad", "short").empty());

    // findMapping: by normalized GUID first (last wins), then by name.
    assert(handheld::findMapping(db, "other name", "190000004b4800000111000000010000") ==
        "19009b4d4b4800000111000000010000,retrogame_joypad,a:b1,b:b0,rightx:a2,righty:a3,platform:Linux,");
    assert(handheld::findMapping(db, "retrogame_joypad", "03000000ffff00000000000000000000") ==
        std::string(32, '0') + ",retrogame_joypad,a:b1,b:b0,rightx:a2,righty:a3,platform:Linux,");
    assert(handheld::findMapping(db, "missing", "03000000ffff00000000000000000000").empty());

    // A mapping GLFW 3.3 drops: output modifiers, half-axis inputs, hats,
    // inversion and digital triggers.
    handheld::GamepadMapping pad;
    assert(handheld::parseMapping(
        "03009b4d4b4800000111000000010000,retrogame_joypad,a:b1,b:b0,x:b2,y:b3,"
        "leftshoulder:b4,rightshoulder:b5,lefttrigger:b6,righttrigger:b7,back:b8,start:b9,"
        "dpup:h0.1,dpdown:h0.4,dpleft:-a4,dpright:+a4,"
        "leftx:a0,lefty:a1~,+rightx:b12,-rightx:b11,righty:a3,hint:!SDL_X:=1,platform:Linux,", pad));
    float axes[5] = { 0.25f, 0.5f, 0.0f, -0.75f, 0.9f };
    unsigned char buttons[13] = { 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    unsigned char hats[1] = { 4 };
    handheld::GamepadState state = handheld::applyMapping(pad, axes, 5, buttons, 13, hats, 1);
    assert(state.buttons[0] == 1 && state.buttons[1] == 0);  // A = b1
    assert(state.buttons[11] == 0 && state.buttons[13] == 1); // hat down
    assert(state.buttons[12] == 1 && state.buttons[14] == 0); // +a4 at 0.9
    assert(state.axes[0] == 0.25f && state.axes[1] == -0.5f); // lefty inverted
    assert(state.axes[2] == 1.0f);                            // +rightx from b12
    assert(state.axes[3] == -0.75f);
    assert(state.axes[4] == -1.0f && state.axes[5] == 1.0f);  // triggers b6 up, b7 down
    buttons[12] = 0;
    buttons[11] = 1;
    state = handheld::applyMapping(pad, axes, 5, buttons, 13, hats, 1);
    assert(state.axes[2] == -1.0f);
    // Short raw arrays read as released, never out of bounds.
    state = handheld::applyMapping(pad, axes, 2, buttons, 1, nullptr, 0);
    assert(state.buttons[0] == 0 && state.axes[3] == 0.0f && state.axes[4] == -1.0f);
    // Unmapped triggers rest at -1; other platforms are refused.
    handheld::GamepadMapping sticks;
    assert(handheld::parseMapping("03000000000000000000000000000000,x,rightx:a2,righty:a3,", sticks));
    state = handheld::applyMapping(sticks, axes, 5, buttons, 13, hats, 1);
    assert(state.axes[4] == -1.0f && state.axes[5] == -1.0f && state.axes[3] == -0.75f);
    assert(!handheld::parseMapping("03000000000000000000000000000000,x,a:b0,platform:Windows,", sticks));
    assert(!handheld::parseMapping("03000000000000000000000000000000,x,hint:foo,", sticks));

    // Pads read from /dev/input get the SDL GUID from their evdev IDs (CRC
    // left 0) and find PortMaster's mapping. IDs of the R35S's r33s_joypad.
    const std::string evdevGuid = handheld::EvdevGamepad::sdlGuid(0x19, 0x0001, 0x0aa2, 0x0100);
    assert(evdevGuid == "1900000001000000a20a000000010000");
    const std::string r35s = "190014b301000000a20a000000010000,r33s_joypad,a:b1,b:b0,platform:Linux,\n";
    assert(handheld::findMapping(r35s, "r33s_joypad", evdevGuid) == "190014b301000000a20a000000010000,r33s_joypad,a:b1,b:b0,platform:Linux,");
    assert(handheld::findMapping(r35s, "other", evdevGuid) == "190014b301000000a20a000000010000,r33s_joypad,a:b1,b:b0,platform:Linux,");

    std::puts("PASS: SDL mappings for GLFW (CRC GUIDs, name fallback, platforms, output modifiers, evdev GUIDs)");
    return 0;
}
