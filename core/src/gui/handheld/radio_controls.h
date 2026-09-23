#pragma once

#include <string>
#include <vector>

namespace handheld {

class RadioControls {
public:
    void setInterfaceName(const std::string& name) { interfaceName = name; }
    bool available() const;

    int mode() const;
    void setMode(int mode) const;
    std::string modeName() const;

    float bandwidth() const;
    void setBandwidth(float bandwidth) const;
    std::vector<float> bandwidthPresets() const;

    int tuningStep() const;
    void setTuningStep(int step) const;

    bool squelchEnabled() const;
    void setSquelchEnabled(bool enabled) const;
    float squelchLevel() const;
    void setSquelchLevel(float level) const;

private:
    std::string interfaceName;
};

}
