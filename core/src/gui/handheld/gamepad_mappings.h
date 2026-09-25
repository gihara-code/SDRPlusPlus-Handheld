#pragma once

#include <string>

// SDL gamepad mappings (gamecontrollerdb.txt, as PortMaster provides them)
// adapted for GLFW, which reads the pad natively but ignores SDL's files and
// environment variables. Pure text handling, unit tested in
// ports/x55/test_gamepad_mappings.cpp.

namespace handheld {

// SDL 2.26 and later store a CRC of the device name in bytes 2-3 of the
// GUID, where GLFW 3.3 always has zero. Clearing them lets GLFW match the
// same device. Comments, blank lines and malformed lines are dropped.
std::string normalizeMappingGuids(const std::string& mappings);

// The mapping for a joystick called `name`, rewritten to carry `guid`, or ""
// when no Linux mapping has that name. Used when the GUIDs still differ
// (other driver versions). The last match wins: PortMaster appends the
// mapping generated from EmulationStation's input configuration.
std::string mappingForName(const std::string& mappings, const std::string& name, const std::string& guid);

}
