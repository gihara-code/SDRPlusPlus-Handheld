#include <utils/flog.h>
#include <module.h>
#include <gui/gui.h>
#include <signal_path/signal_path.h>
#include <core.h>
#include <gui/style.h>
#include <config.h>
#include <utils/thread_name.h>
#include <gui/smgui.h>
#include <rtl-sdr.h>
#include "async_reader.h"
#include "capture_tag.h"
#include "gain.h"
#include <interfaces/source_control.h>
#include <limits>

#ifdef __ANDROID__
#include <android_backend.h>
#endif

#define CONCAT(a, b) ((std::string(a) + b).c_str())

SDRPP_MOD_INFO{
    /* Name:            */ "rtl_sdr_source",
    /* Description:     */ "RTL-SDR source module for SDR++",
    /* Author:          */ "Ryzerth",
    /* Version:         */ 0, 1, 0,
    /* Max instances    */ 1
};

ConfigManager config;

const double sampleRates[] = {
    250000,
    1024000,
    1536000,
    1792000,
    1920000,
    2048000,
    2160000,
    2400000,
    2560000,
    2880000,
    3200000
};

const char* sampleRatesTxt[] = {
    "250KHz",
    "1.024MHz",
    "1.536MHz",
    "1.792MHz",
    "1.92MHz",
    "2.048MHz",
    "2.16MHz",
    "2.4MHz",
    "2.56MHz",
    "2.88MHz",
    "3.2MHz"
};

const char* directSamplingModesTxt = "Disabled\0I branch\0Q branch\0";

class RTLSDRSourceModule : public ModuleManager::Instance {
public:
    RTLSDRSourceModule(std::string name) {
        this->name = name;

        serverMode = (bool)core::args["server"];

        sampleRate = sampleRates[0];

        handler.ctx = this;
        handler.selectHandler = menuSelected;
        handler.deselectHandler = menuDeselected;
        handler.menuHandler = menuHandler;
        handler.startHandler = start;
        handler.stopHandler = stop;
        handler.tuneHandler = tune;
        handler.errorHandler = sourceError;
        handler.warningHandler = takeWarning;
        handler.stream = &stream;

        strcpy(dbTxt, "--");

        for (int i = 0; i < 11; i++) {
            sampleRateListTxt += sampleRatesTxt[i];
            sampleRateListTxt += '\0';
        }

        refresh();

        config.acquire();
        if (!config.conf["device"].is_string()) {
            selectedDevName = "";
            config.conf["device"] = "";
        }
        else {
            selectedDevName = config.conf["device"];
        }
        config.release(true);
        selectByName(selectedDevName);

        sigpath::sourceManager.registerSource("RTL-SDR", &handler, tuneCapture);
        core::modComManager.registerInterface("rtl_sdr_source", name, moduleInterfaceHandler, this);
    }

    ~RTLSDRSourceModule() {
        core::modComManager.unregisterInterface(name);
        stop(this);
        sigpath::sourceManager.unregisterSource("RTL-SDR");
    }

    void postInit() {}

    void enable() {
        enabled = true;
    }

    void disable() {
        enabled = false;
    }

    bool isEnabled() {
        return enabled;
    }

    void refresh() {
        devNames.clear();
        devListTxt = "";

#ifndef __ANDROID__
        devCount = rtlsdr_get_device_count();
        char buf[1024];
        char snBuf[1024];
        for (int i = 0; i < devCount; i++) {
            // Gather device info
            const char* devName = rtlsdr_get_device_name(i);
            int snErr = rtlsdr_get_device_usb_strings(i, NULL, NULL, snBuf);

            // Build name
            sprintf(buf, "[%s] %s##%d", (!snErr && snBuf[0]) ? snBuf : "No Serial", devName, i);
            devNames.push_back(buf);
            devListTxt += buf;
            devListTxt += '\0';
        }
#else
        // Check for device connection
        devCount = 0;
        int vid, pid;
        devFd = backend::getDeviceFD(vid, pid, backend::RTL_SDR_VIDPIDS);
        if (devFd < 0) { return; }

        // Generate fake device info
        devCount = 1;
        std::string fakeName = "RTL-SDR Dongle USB";
        devNames.push_back(fakeName);
        devListTxt += fakeName;
        devListTxt += '\0';
#endif
    }

    void selectFirst() {
        if (devCount > 0) {
            selectById(0);
        }
    }

    void selectByName(std::string name) {
        for (int i = 0; i < devCount; i++) {
            if (name == devNames[i]) {
                selectById(i);
                return;
            }
        }
        selectFirst();
    }

    void selectById(int id) {
        // start() opens devId: keep it in step with the name, also when the
        // saved device is restored at startup.
        devId = id;
        selectedDevName = devNames[id];

#ifndef __ANDROID__
        int oret = rtlsdr_open(&openDev, id);
#else
        int oret = rtlsdr_open_sys_dev(&openDev, devFd);
#endif
        
        if (oret < 0) {
            selectedDevName = "";
            flog::error("Could not open RTL-SDR: {0}", oret);
            return;
        }

        readGains();

        bool created = false;
        config.acquire();
        if (!config.conf["devices"].contains(selectedDevName)) {
            created = true;
            // A port can lower the rate for new dongles on a slow CPU.
            double defaultRate = 2400000.0;
            if (config.conf.contains("defaultSampleRate") && config.conf["defaultSampleRate"].is_number()) {
                defaultRate = config.conf["defaultSampleRate"];
            }
            config.conf["devices"][selectedDevName]["sampleRate"] = defaultRate;
            config.conf["devices"][selectedDevName]["directSampling"] = directSamplingMode;
            config.conf["devices"][selectedDevName]["ppm"] = 0;
            config.conf["devices"][selectedDevName]["biasT"] = biasT;
            config.conf["devices"][selectedDevName]["offsetTuning"] = offsetTuning;
            config.conf["devices"][selectedDevName]["rtlAgc"] = rtlAgc;
            config.conf["devices"][selectedDevName]["tunerAgc"] = tunerAgc;
            config.conf["devices"][selectedDevName]["gain"] = gainId;
        }

        // Load config
        if (config.conf["devices"][selectedDevName].contains("sampleRate")) {
            int selectedSr = config.conf["devices"][selectedDevName]["sampleRate"];
            for (int i = 0; i < 11; i++) {
                if (sampleRates[i] == selectedSr) {
                    srId = i;
                    sampleRate = selectedSr;
                    break;
                }
            }
        }

        if (config.conf["devices"][selectedDevName].contains("directSampling")) {
            directSamplingMode = config.conf["devices"][selectedDevName]["directSampling"];
        }

        if (config.conf["devices"][selectedDevName].contains("ppm")) {
            ppm = config.conf["devices"][selectedDevName]["ppm"];
        }

        if (config.conf["devices"][selectedDevName].contains("biasT")) {
            biasT = config.conf["devices"][selectedDevName]["biasT"];
        }

        if (config.conf["devices"][selectedDevName].contains("offsetTuning")) {
            offsetTuning = config.conf["devices"][selectedDevName]["offsetTuning"];
        }

        if (config.conf["devices"][selectedDevName].contains("rtlAgc")) {
            rtlAgc = config.conf["devices"][selectedDevName]["rtlAgc"];
        }

        if (config.conf["devices"][selectedDevName].contains("tunerAgc")) {
            tunerAgc = config.conf["devices"][selectedDevName]["tunerAgc"];
        }

        if (config.conf["devices"][selectedDevName].contains("gain")) {
            gainId = config.conf["devices"][selectedDevName]["gain"];
        }
        // Only now: the saved value may come from another tuner.
        gainId = clampGainIndex(gainId, gainList.size());
        updateGainTxt();

        config.release(created);

        rtlsdr_close(openDev);
    }

private:
    static void moduleInterfaceHandler(int code, void* in, void* out, void* ctx) {
        RTLSDRSourceModule* self = (RTLSDRSourceModule*)ctx;
        if (code == SOURCE_CONTROL_IFACE_GET_AGC && out) {
            *(bool*)out = self->tunerAgc;
        }
        else if (code == SOURCE_CONTROL_IFACE_SET_AGC && in) {
            self->tunerAgc = *(bool*)in;
            if (self->running) {
                rtlsdr_set_tuner_gain_mode(self->openDev, self->tunerAgc ? 0 : 1);
                if (!self->tunerAgc && !self->gainList.empty()) {
                    rtlsdr_set_tuner_gain(self->openDev, self->gainList[self->gainId]);
                }
            }
            if (!self->selectedDevName.empty()) {
                config.acquire();
                config.conf["devices"][self->selectedDevName]["tunerAgc"] = self->tunerAgc;
                config.release(true);
            }
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_GAIN && out) {
            SourceControlGain* gain = (SourceControlGain*)out;
            gain->available = !self->gainList.empty();
            gain->count = self->gainList.size();
            gain->index = gain->available ? std::clamp(self->gainId, 0, gain->count - 1) : 0;
            gain->decibels = gain->available ? self->gainList[gain->index] / 10.0f : 0.0f;
        }
        else if (code == SOURCE_CONTROL_IFACE_SET_GAIN && in && !self->gainList.empty()) {
            self->gainId = std::clamp(*(int*)in, 0, (int)self->gainList.size() - 1);
            self->updateGainTxt();
            if (self->running && !self->tunerAgc) {
                rtlsdr_set_tuner_gain(self->openDev, self->gainList[self->gainId]);
            }
            if (!self->selectedDevName.empty()) {
                config.acquire();
                config.conf["devices"][self->selectedDevName]["gain"] = self->gainId;
                config.release(true);
            }
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_HARDWARE && out) {
            SourceControlHardware* hardware = (SourceControlHardware*)out;
            *hardware = SourceControlHardware();
            hardware->rtlAgc = self->rtlAgc;
            hardware->offsetTuning = self->offsetTuning;
            if (self->running && self->hardwareCache.tuner.empty() && self->hardwareCache.product.empty()) {
                static const char* TUNERS[] = { "", "Elonics E4000", "Fitipower FC0012", "Fitipower FC0013", "FCI FC2580",
                    "Rafael Micro R820T", "Rafael Micro R828D" };
                int tuner = (int)rtlsdr_get_tuner_type(self->openDev);
                if (tuner > 0 && tuner < 7) { self->hardwareCache.tuner = TUNERS[tuner]; }
                char manufacturer[256] = {};
                char product[256] = {};
                char serial[256] = {};
                if (!rtlsdr_get_usb_strings(self->openDev, manufacturer, product, serial)) {
                    self->hardwareCache.manufacturer = manufacturer;
                    self->hardwareCache.product = product;
                    self->hardwareCache.serial = serial;
                }
            }
            if (self->running) {
                // Read once per start: these are USB transfers.
                hardware->tuner = self->hardwareCache.tuner;
                hardware->manufacturer = self->hardwareCache.manufacturer;
                hardware->product = self->hardwareCache.product;
                hardware->serial = self->hardwareCache.serial;
            }
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_SAMPLE_RATE && out) {
            *(double*)out = self->sampleRate;
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_SAMPLE_RATES && out) {
            auto* rates = (std::vector<double>*)out;
            rates->assign(sampleRates, sampleRates + 11);
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_DIRECT_SAMPLING && out) {
            *(int*)out = self->directSamplingMode;
        }
        else if (code == SOURCE_CONTROL_IFACE_SET_DIRECT_SAMPLING && in) {
            self->directSamplingMode = std::clamp(*(int*)in, 0, 2);
            self->applyDirectSampling();
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_PPM && out) {
            *(int*)out = self->ppm;
        }
        else if (code == SOURCE_CONTROL_IFACE_SET_PPM && in) {
            self->ppm = std::clamp<int>(*(int*)in, -1000000, 1000000);
            if (self->running) { rtlsdr_set_freq_correction(self->openDev, self->ppm); }
            if (!self->selectedDevName.empty()) {
                config.acquire();
                config.conf["devices"][self->selectedDevName]["ppm"] = self->ppm;
                config.release(true);
            }
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_BIAS_T && out) {
            *(bool*)out = self->biasT;
        }
        else if (code == SOURCE_CONTROL_IFACE_SET_BIAS_T && in) {
            self->biasT = *(bool*)in;
            if (self->running) { rtlsdr_set_bias_tee(self->openDev, self->biasT); }
            if (!self->selectedDevName.empty()) {
                config.acquire();
                config.conf["devices"][self->selectedDevName]["biasT"] = self->biasT;
                config.release(true);
            }
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_DEVICES && out) {
            // Rescanning is only safe while no device is open.
            if (!self->running) {
                std::string selected = self->selectedDevName;
                self->refresh();
                self->devId = -1;
                for (int i = 0; i < self->devCount; i++) {
                    if (self->devNames[i] == selected) { self->devId = i; }
                }
            }
            auto* names = (std::vector<std::string>*)out;
            names->clear();
            for (const std::string& name : self->devNames) {
                // Drop the ImGui ID suffix ("##0").
                names->push_back(name.substr(0, name.find("##")));
            }
        }
        else if (code == SOURCE_CONTROL_IFACE_GET_DEVICE && out) {
            *(int*)out = self->selectedDevName.empty() ? -1 : self->devId;
        }
        else if (code == SOURCE_CONTROL_IFACE_SET_DEVICE && in && !self->running) {
            int id = *(int*)in;
            if (id < 0 || id >= self->devCount) { return; }
            self->selectById(id);
            core::setInputSampleRate(self->sampleRate);
            if (!self->selectedDevName.empty()) {
                config.acquire();
                config.conf["device"] = self->selectedDevName;
                config.release(true);
            }
        }
        else if (code == SOURCE_CONTROL_IFACE_SET_SAMPLE_RATE && in && !self->running) {
            double requested = *(double*)in;
            int closest = 0;
            for (int i = 1; i < 11; ++i) {
                if (std::abs(sampleRates[i] - requested) < std::abs(sampleRates[closest] - requested)) { closest = i; }
            }
            self->srId = closest;
            self->sampleRate = sampleRates[closest];
            core::setInputSampleRate(self->sampleRate);
            if (!self->selectedDevName.empty()) {
                config.acquire();
                config.conf["devices"][self->selectedDevName]["sampleRate"] = self->sampleRate;
                config.release(true);
            }
        }
    }

    // Shared by the menu and the module interface.
    void applyDirectSampling() {
        if (running) {
            rtlsdr_set_direct_sampling(openDev, directSamplingMode);

            // Update gains (fix for librtlsdr bug)
            if (directSamplingMode == false) {
                rtlsdr_set_agc_mode(openDev, rtlAgc);
                if (tunerAgc) {
                    rtlsdr_set_tuner_gain_mode(openDev, 0);
                }
                else if (!gainList.empty()) {
                    rtlsdr_set_tuner_gain_mode(openDev, 1);
                    rtlsdr_set_tuner_gain(openDev, gainList[gainId]);
                }
            }
        }
        if (selectedDevName != "") {
            config.acquire();
            config.conf["devices"][selectedDevName]["directSampling"] = directSamplingMode;
            config.release(true);
        }
    }

    std::string getBandwdithScaled(double bw) {
        char buf[1024];
        if (bw >= 1000000.0) {
            sprintf(buf, "%.1lfMHz", bw / 1000000.0);
        }
        else if (bw >= 1000.0) {
            sprintf(buf, "%.1lfKHz", bw / 1000.0);
        }
        else {
            sprintf(buf, "%.1lfHz", bw);
        }
        return std::string(buf);
    }

    static void menuSelected(void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        core::setInputSampleRate(_this->sampleRate);
        flog::info("RTLSDRSourceModule '{0}': Menu Select!", _this->name);
    }

    static void menuDeselected(void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        flog::info("RTLSDRSourceModule '{0}': Menu Deselect!", _this->name);
    }

    static void start(void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        if (_this->running) { return; }
        _this->lastError.clear();
        _this->warning = nullptr;
        if (!_this->openSelected()) {
            // Plugged in or plugged back since the last look?
            _this->refresh();
            config.acquire();
            std::string wanted = config.conf["device"];
            config.release();
            double previousRate = _this->sampleRate;
            _this->selectByName(wanted);
            // Only on a change: it also resets the zoom of the display.
            if (_this->sampleRate != previousRate) { core::setInputSampleRate(_this->sampleRate); }
            if (!_this->openSelected()) {
                _this->lastError = _this->devCount ? "RTL-SDR IS BUSY OR CANNOT BE OPENED" : "NO RTL-SDR FOUND";
                flog::error("Could not start RTL-SDR: {0}", _this->lastError);
                return;
            }
        }

        flog::info("RTL-SDR Sample Rate: {0}", _this->sampleRate);

        // The gain table of the dongle that was actually opened.
        _this->readGains();
        _this->gainId = clampGainIndex(_this->gainId, _this->gainList.size());
        _this->updateGainTxt();

        if (rtlsdr_set_sample_rate(_this->openDev, _this->sampleRate) < 0) {
            _this->lastError = "RTL-SDR REFUSED THE SAMPLE RATE";
            flog::error("Could not start RTL-SDR: {0}", _this->lastError);
            rtlsdr_close(_this->openDev);
            return;
        }
        rtlsdr_set_freq_correction(_this->openDev, _this->ppm);
        rtlsdr_set_tuner_bandwidth(_this->openDev, 0);
        rtlsdr_set_direct_sampling(_this->openDev, _this->directSamplingMode);
        rtlsdr_set_bias_tee(_this->openDev, _this->biasT);
        rtlsdr_set_agc_mode(_this->openDev, _this->rtlAgc);
        if (_this->tunerAgc || _this->gainList.empty()) {
            rtlsdr_set_tuner_gain_mode(_this->openDev, 0);
        }
        else {
            rtlsdr_set_tuner_gain_mode(_this->openDev, 1);
            rtlsdr_set_tuner_gain(_this->openDev, _this->gainList[_this->gainId]);
        }
        rtlsdr_set_offset_tuning(_this->openDev, _this->offsetTuning);
        if (!_this->tuneDevice()) {
            _this->lastError = "RTL-SDR REFUSED THE FREQUENCY";
            rtlsdr_close(_this->openDev);
            return;
        }

        _this->asyncCount = (int)roundf(_this->sampleRate / (200 * 512)) * 512;
        _this->startReading();

        _this->hardwareCache = SourceControlHardware();
        _this->running = true;
        flog::info("RTLSDRSourceModule '{0}': Start!", _this->name);
    }

    // Something that did not stop the reception, reported once.
    static const char* takeWarning(void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        const char* why = _this->warning;
        _this->warning = nullptr;
        return why;
    }

    // nullptr while all is well: why the last start failed, or that the
    // running read ended by itself.
    static const char* sourceError(void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        if (!_this->lastError.empty()) { return _this->lastError.c_str(); }
        return _this->running && _this->reader.ended() ? "RTL-SDR DISCONNECTED" : nullptr;
    }

    bool openSelected() {
        if (selectedDevName == "") { return false; }
#ifndef __ANDROID__
        return rtlsdr_open(&openDev, devId) >= 0;
#else
        return rtlsdr_open_sys_dev(&openDev, devFd) >= 0;
#endif
    }

    void readGains() {
        int gains[256];
        int n = rtlsdr_get_tuner_gains(openDev, gains);
        gainList = std::vector<int>(gains, gains + std::max(n, 0));
        std::sort(gainList.begin(), gainList.end());
    }

    static void stop(void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        if (!_this->running) { return; }
        _this->running = false;
        _this->stopReading();
        rtlsdr_close(_this->openDev);
        flog::info("RTLSDRSourceModule '{0}': Stop!", _this->name);
    }

    static void tune(double freq, void* ctx) {
        tuneCapture(freq, 0, ctx);
    }

    static void tuneCapture(double freq, int capture, void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        if (_this->freq == freq && _this->capture == capture && _this->lastError.empty()) { return; }
        _this->freq = freq;
        _this->capture = capture;
        if (_this->running) {
            // The read goes on: the buffers that may still hold the old
            // frequency are marked unknown instead.
            bool tuned = retuneCapture(_this->captureTag, capture, deviceHz(freq), _this->goodHz,
                [_this](uint32_t hz) { return _this->setFrequency(hz); });
            if (!tuned) {
                _this->warning = "RTL-SDR REFUSED THE FREQUENCY";
                flog::warn("RTL-SDR could not tune {0} Hz", freq);
                return;
            }
        }
        flog::info("RTLSDRSourceModule '{0}': Tune: {1}!", _this->name, freq);
    }

    // 0 for what no tuner can be asked: setFrequency refuses it.
    static uint32_t deviceHz(double hz) {
        if (!std::isfinite(hz) || hz <= 0.0 || hz > std::numeric_limits<uint32_t>::max()) { return 0; }
        return (uint32_t)hz;
    }

    // For the start of a read, where a refused frequency is an error.
    bool tuneDevice() {
        if (!setFrequency(deviceHz(freq))) { return false; }
        goodHz = deviceHz(freq);
        return true;
    }

    bool setFrequency(uint32_t target) {
        if (!target) { return false; }
        for (int attempt = 0; attempt < 10; ++attempt) {
            if (rtlsdr_set_center_freq(openDev, target) == 0 && rtlsdr_get_center_freq(openDev) == target) { return true; }
        }
        return false;
    }

    void startReading() {
        captureTag.reset(capture);
        reader.start([]() { utils::setThreadName("rtlsdr-usb"); }, [this]() {
            if (rtlsdr_reset_buffer(openDev) < 0) {
                flog::error("RTL-SDR: could not reset the buffer");
                return;
            }
            int result = rtlsdr_read_async(openDev, asyncHandler, this, CaptureTag::BUFFERS, asyncCount);
            if (result) { flog::warn("RTL-SDR: the read ended with code {0}", result); }
        });
    }

    void stopReading() {
        reader.stop([this]() { stream.stopWriter(); }, [this]() { rtlsdr_cancel_async(openDev); });
        stream.clearWriteStop();
    }

    static void menuHandler(void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;

        if (_this->running) { SmGui::BeginDisabled(); }
        SmGui::FillWidth();
        SmGui::ForceSync();
        if (SmGui::Combo(CONCAT("##_rtlsdr_dev_sel_", _this->name), &_this->devId, _this->devListTxt.c_str())) {
            _this->selectById(_this->devId);
            core::setInputSampleRate(_this->sampleRate);
            if (_this->selectedDevName != "") {
                config.acquire();
                config.conf["device"] = _this->selectedDevName;
                config.release(true);
            }
        }

        if (SmGui::Combo(CONCAT("##_rtlsdr_sr_sel_", _this->name), &_this->srId, _this->sampleRateListTxt.c_str())) {
            _this->sampleRate = sampleRates[_this->srId];
            core::setInputSampleRate(_this->sampleRate);
            if (_this->selectedDevName != "") {
                config.acquire();
                config.conf["devices"][_this->selectedDevName]["sampleRate"] = _this->sampleRate;
                config.release(true);
            }
        }

        SmGui::SameLine();
        SmGui::FillWidth();
        SmGui::ForceSync();
        if (SmGui::Button(CONCAT("Refresh##_rtlsdr_refr_", _this->name)/*, ImVec2(refreshBtnWdith, 0)*/)) {
            _this->refresh();
            _this->selectByName(_this->selectedDevName);
            core::setInputSampleRate(_this->sampleRate);
        }

        if (_this->running) { SmGui::EndDisabled(); }

        // Rest of rtlsdr config here
        SmGui::LeftLabel("Direct Sampling");
        SmGui::FillWidth();
        if (SmGui::Combo(CONCAT("##_rtlsdr_ds_", _this->name), &_this->directSamplingMode, directSamplingModesTxt)) {
            _this->applyDirectSampling();
        }

        SmGui::LeftLabel("PPM Correction");
        SmGui::FillWidth();
        if (SmGui::InputInt(CONCAT("##_rtlsdr_ppm_", _this->name), &_this->ppm, 1, 10)) {
            _this->ppm = std::clamp<int>(_this->ppm, -1000000, 1000000);
            if (_this->running) {
                rtlsdr_set_freq_correction(_this->openDev, _this->ppm);
            }
            if (_this->selectedDevName != "") {
                config.acquire();
                config.conf["devices"][_this->selectedDevName]["ppm"] = _this->ppm;
                config.release(true);
            }
        }

        if (_this->tunerAgc || _this->gainList.size() == 0) { SmGui::BeginDisabled(); }

        SmGui::LeftLabel("Gain");
        SmGui::FillWidth();
        SmGui::ForceSync();
        // TODO: FIND ANOTHER WAY
        if (_this->serverMode) {
            if (SmGui::SliderInt(CONCAT("##_rtlsdr_gain_", _this->name), &_this->gainId, 0, _this->gainList.size() - 1, SmGui::FMT_STR_NONE)) {
                _this->updateGainTxt();
                if (_this->running) {
                    rtlsdr_set_tuner_gain(_this->openDev, _this->gainList[_this->gainId]);
                }
                if (_this->selectedDevName != "") {
                    config.acquire();
                    config.conf["devices"][_this->selectedDevName]["gain"] = _this->gainId;
                    config.release(true);
                }
            }
        }
        else {
            if (ImGui::SliderInt(CONCAT("##_rtlsdr_gain_", _this->name), &_this->gainId, 0, _this->gainList.size() - 1, _this->dbTxt)) {
                _this->updateGainTxt();
                if (_this->running) {
                    rtlsdr_set_tuner_gain(_this->openDev, _this->gainList[_this->gainId]);
                }
                if (_this->selectedDevName != "") {
                    config.acquire();
                    config.conf["devices"][_this->selectedDevName]["gain"] = _this->gainId;
                    config.release(true);
                }
            }
        }

        
        if (_this->tunerAgc || _this->gainList.size() == 0) { SmGui::EndDisabled(); }

        if (SmGui::Checkbox(CONCAT("Bias T##_rtlsdr_rtl_biast_", _this->name), &_this->biasT)) {
            if (_this->running) {
                rtlsdr_set_bias_tee(_this->openDev, _this->biasT);
            }
            if (_this->selectedDevName != "") {
                config.acquire();
                config.conf["devices"][_this->selectedDevName]["biasT"] = _this->biasT;
                config.release(true);
            }
        }

        if (SmGui::Checkbox(CONCAT("Offset Tuning##_rtlsdr_rtl_ofs_", _this->name), &_this->offsetTuning)) {
            if (_this->running) {
                rtlsdr_set_offset_tuning(_this->openDev, _this->offsetTuning);
            }
            if (_this->selectedDevName != "") {
                config.acquire();
                config.conf["devices"][_this->selectedDevName]["offsetTuning"] = _this->offsetTuning;
                config.release(true);
            }
        }

        if (SmGui::Checkbox(CONCAT("RTL AGC##_rtlsdr_rtl_agc_", _this->name), &_this->rtlAgc)) {
            if (_this->running) {
                rtlsdr_set_agc_mode(_this->openDev, _this->rtlAgc);
            }
            if (_this->selectedDevName != "") {
                config.acquire();
                config.conf["devices"][_this->selectedDevName]["rtlAgc"] = _this->rtlAgc;
                config.release(true);
            }
        }

        SmGui::ForceSync();
        if (SmGui::Checkbox(CONCAT("Tuner AGC##_rtlsdr_tuner_agc_", _this->name), &_this->tunerAgc)) {
            if (_this->running) {
                if (_this->tunerAgc) {
                    rtlsdr_set_tuner_gain_mode(_this->openDev, 0);
                }
                else {
                    if (!_this->gainList.empty()) {
                        rtlsdr_set_tuner_gain_mode(_this->openDev, 1);
                        rtlsdr_set_tuner_gain(_this->openDev, _this->gainList[_this->gainId]);
                    }
                }
            }
            if (_this->selectedDevName != "") {
                config.acquire();
                config.conf["devices"][_this->selectedDevName]["tunerAgc"] = _this->tunerAgc;
                config.release(true);
            }
        }
    }

    static void asyncHandler(unsigned char* buf, uint32_t len, void* ctx) {
        RTLSDRSourceModule* _this = (RTLSDRSourceModule*)ctx;
        int sampCount = len / 2;
        for (int i = 0; i < sampCount; i++) {
            _this->stream.writeBuf[i].re = ((float)buf[i * 2] - 127.4) / 128.0f;
            _this->stream.writeBuf[i].im = ((float)buf[(i * 2) + 1] - 127.4) / 128.0f;
        }
        _this->stream.writeFormat = _this->captureTag.next();
        if (!_this->stream.swap(sampCount)) { return; }
    }

    void updateGainTxt() {
        if (gainList.empty()) {
            strcpy(dbTxt, "--");
            return;
        }
        sprintf(dbTxt, "%.1f dB", (float)gainList[gainId] / 10.0f);
    }

    std::string name;
    rtlsdr_dev_t* openDev;
    bool enabled = true;
    dsp::stream<dsp::complex_t> stream;
    double sampleRate;
    SourceManager::SourceHandler handler;
    bool running = false;
    double freq = 100000000.0;
    int capture = 0;
    std::string selectedDevName = "";
    int devId = 0;
    int srId = 0;
    int devCount = 0;
    AsyncReader reader;
    CaptureTag captureTag;
    bool serverMode = false;

#ifdef __ANDROID__
    int devFd = -1;
#endif

    int ppm = 0;

    bool biasT = false;

    int gainId = 0;
    std::vector<int> gainList;
    std::string lastError;
    const char* warning = nullptr;
    uint32_t goodHz = 0;

    bool rtlAgc = false;
    bool tunerAgc = false;
    bool offsetTuning = false;
    SourceControlHardware hardwareCache;

    int directSamplingMode = 0;

    // Handler stuff
    int asyncCount = 0;

    char dbTxt[128];

    std::vector<std::string> devNames;
    std::string devListTxt;
    std::string sampleRateListTxt;
};

MOD_EXPORT void _INIT_() {
    json def = json({});
    def["devices"] = json({});
    def["device"] = 0;
    config.setPath(core::args["root"].s() + "/rtl_sdr_config.json");
    config.load(def);
    config.enableAutoSave();
}

MOD_EXPORT ModuleManager::Instance* _CREATE_INSTANCE_(std::string name) {
    return new RTLSDRSourceModule(name);
}

MOD_EXPORT void _DELETE_INSTANCE_(ModuleManager::Instance* instance) {
    delete (RTLSDRSourceModule*)instance;
}

MOD_EXPORT void _END_() {
    config.disableAutoSave();
    config.save();
}
