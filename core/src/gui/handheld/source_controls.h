#pragma once

#include <interfaces/source_control.h>

#include <string>
#include <vector>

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
    // The supported rate next to `from` (nearest supported one first).
    double nextSampleRate(double from, int direction) const;
    // Only while the receiver is stopped.
    void setSampleRate(double rate) const;
    // RTL-SDR direct sampling: 0 off, 1 I branch, 2 Q branch.
    int directSampling() const;
    void setDirectSampling(int mode) const;
    int ppm() const;
    void setPpm(int value) const;
    bool biasT() const;
    void setBiasT(bool enabled) const;
    // Connected dongles (rescanned while stopped) and the one in use (-1 if
    // none). Choosing one works only while the receiver is stopped.
    std::vector<std::string> devices() const;
    int device() const;
    void setDevice(int index) const;
    SourceControlHardware hardware() const;

private:
    std::string interfaceName;
};

}
