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

    std::puts("PASS: SDL mappings for GLFW (CRC GUIDs, name fallback, platforms)");
    return 0;
}
