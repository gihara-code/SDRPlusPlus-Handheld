#pragma once

#include <interfaces/radio.h>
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

    // De-emphasis in microseconds: 0 (off), 22, 50 or 75.
    int deemphasis() const;
    void setDeemphasis(int micros) const;
    // WFM only.
    bool stereo() const;
    void setStereo(bool enabled) const;
    // WFM only: RDS decoding and what it received so far.
    bool rds() const;
    void setRds(bool enabled) const;
    RadioRdsInfo rdsInfo() const;
    void resetRds() const;
    void setRdsOverlay(bool enabled) const;

private:
    std::string interfaceName;
};

}
