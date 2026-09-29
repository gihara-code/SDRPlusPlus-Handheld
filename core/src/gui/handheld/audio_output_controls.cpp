#include "audio_output_controls.h"

#include <core.h>
#include <interfaces/audio_output.h>

namespace handheld {

void AudioOutputControls::refresh() {
    if (!interfaceName.empty() && core::modComManager.interfaceExists(interfaceName)) { return; }
    interfaceName.clear();
    auto names = core::modComManager.getInterfacesForModule("audio_sink");
    if (!names.empty()) { interfaceName = names.front(); }
}

std::vector<std::string> AudioOutputControls::devices() const {
    std::vector<std::string> names;
    if (available()) { core::modComManager.callInterface(interfaceName, AUDIO_OUTPUT_IFACE_GET_DEVICES, nullptr, &names); }
    return names;
}

int AudioOutputControls::device() const {
    int value = -1;
    if (available()) { core::modComManager.callInterface(interfaceName, AUDIO_OUTPUT_IFACE_GET_DEVICE, nullptr, &value); }
    return value;
}

void AudioOutputControls::setDevice(int index) const {
    if (available()) { core::modComManager.callInterface(interfaceName, AUDIO_OUTPUT_IFACE_SET_DEVICE, &index, nullptr); }
}

}
