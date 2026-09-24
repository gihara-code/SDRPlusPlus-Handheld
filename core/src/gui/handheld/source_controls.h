#pragma once

#include <string>

namespace handheld {

class SourceControls {
public:
    void refresh();
    bool available() const { return !interfaceName.empty(); }
    bool agc() const;
    void setAgc(bool enabled) const;
    bool gainAvailable() const;
    float gainDb() const;
    void changeGain(int direction) const;
    double sampleRate() const;
    void changeSampleRate(int direction) const;
    // RTL-SDR direct sampling: 0 off, 1 I branch, 2 Q branch.
    int directSampling() const;
    void setDirectSampling(int mode) const;

private:
    std::string interfaceName;
};

}
