#pragma once

#include <string>
#include <vector>

namespace handheld {

// Output device of the audio sink module (its own menu is desktop-only).
class AudioOutputControls {
public:
    void refresh();
    bool available() const { return !interfaceName.empty(); }
    std::vector<std::string> devices() const;
    // -1 if none.
    int device() const;
    void setDevice(int index) const;

private:
    std::string interfaceName;
};

}
