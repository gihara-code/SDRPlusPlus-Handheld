#include <imgui.h>
#include <module.h>
#include <gui/gui.h>
#include <signal_path/signal_path.h>
#include <signal_path/sink.h>
#include <dsp/buffer/packer.h>
#include <dsp/convert/stereo_to_mono.h>
#include <utils/flog.h>
#include <RtAudio.h>
#include <config.h>
#include <utils/thread_name.h>
#include <core.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <thread>
#include "jitter_fifo.h"
#include <interfaces/audio_output.h>
#include <vector>

#define CONCAT(a, b) ((std::string(a) + b).c_str())

SDRPP_MOD_INFO{
    /* Name:            */ "audio_sink",
    /* Description:     */ "Audio sink module for SDR++",
    /* Author:          */ "Ryzerth",
    /* Version:         */ 0, 1, 0,
    /* Max instances    */ 1
};

ConfigManager config;

class AudioSink;
// Live sinks, for the module interface (UI thread only).
std::vector<AudioSink*> audioSinks;

class AudioSink : SinkManager::Sink {
public:
    AudioSink(SinkManager::Stream* stream, std::string streamName) {
        _stream = stream;
        _streamName = streamName;
        s2m.init(_stream->sinkOut);
        monoPacker.init(&s2m.out, 512);
        stereoPacker.init(_stream->sinkOut, 512);

        bool created = false;
        std::string device = "";
        config.acquire();
        if (!config.conf.contains(_streamName)) {
            created = true;
            config.conf[_streamName]["device"] = "";
            config.conf[_streamName]["devices"] = json({});
        }
        device = config.conf[_streamName]["device"];
        config.release(created);

        RtAudio::DeviceInfo info;
#if defined(RTAUDIO_VERSION_MAJOR) && RTAUDIO_VERSION_MAJOR >= 6
        for (unsigned int i : audio.getDeviceIds()) {
#else
        int count = audio.getDeviceCount();
        for (int i = 0; i < count; i++) {
#endif
            try {
                info = audio.getDeviceInfo(i);
#if !defined(RTAUDIO_VERSION_MAJOR) || RTAUDIO_VERSION_MAJOR < 6
                if (!info.probed) { continue; }
#endif
                if (info.outputChannels == 0) { continue; }
                if (info.isDefaultOutput) { defaultDevId = devList.size(); }
                devList.push_back(info);
                deviceIds.push_back(i);
                txtDevList += info.name;
                txtDevList += '\0';
            }
            catch (const std::exception& e) {
                flog::error("AudioSinkModule Error getting audio device info: {0}", e.what());
            }
        }
        selectByName(device);
        audioSinks.push_back(this);
    }

    ~AudioSink() {
        audioSinks.erase(std::remove(audioSinks.begin(), audioSinks.end(), this), audioSinks.end());
        stop();
    }

    std::vector<std::string> deviceNames() const {
        std::vector<std::string> names;
        for (const auto& info : devList) { names.push_back(info.name); }
        return names;
    }

    int deviceIndex() const { return devList.empty() ? -1 : devId; }

    // Same as choosing the device in the menu.
    void chooseDevice(int id) {
        if (id < 0 || id >= (int)devList.size()) { return; }
        selectById(id);
        config.acquire();
        config.conf[_streamName]["device"] = devList[id].name;
        config.release(true);
    }

    void start() {
        if (running) { return; }
        running = doStart();
    }

    void stop() {
        if (!running) { return; }
        doStop();
        running = false;
    }

    void selectFirst() {
        if (devList.empty()) {
            flog::warn("No audio output device available");
            return;
        }
        selectById(defaultDevId);
    }

    void selectByName(std::string name) {
        for (int i = 0; i < devList.size(); i++) {
            if (devList[i].name == name) {
                selectById(i);
                return;
            }
        }
        selectFirst();
    }

    void selectById(int id) {
        if (id < 0 || id >= (int)devList.size()) { return; }
        devId = id;
        bool created = false;
        config.acquire();
        if (!config.conf[_streamName]["devices"].contains(devList[id].name)) {
            created = true;
            config.conf[_streamName]["devices"][devList[id].name] = devList[id].preferredSampleRate;
        }
        sampleRate = config.conf[_streamName]["devices"][devList[id].name];
        config.release(created);

        sampleRates = devList[id].sampleRates;
        sampleRatesTxt = "";
        char buf[256];
        bool found = false;
        unsigned int defaultId = 0;
        unsigned int defaultSr = devList[id].preferredSampleRate;
        for (int i = 0; i < sampleRates.size(); i++) {
            if (sampleRates[i] == sampleRate) {
                found = true;
                srId = i;
            }
            if (sampleRates[i] == defaultSr) {
                defaultId = i;
            }
            sprintf(buf, "%d", sampleRates[i]);
            sampleRatesTxt += buf;
            sampleRatesTxt += '\0';
        }
        if (!found) {
            sampleRate = defaultSr;
            srId = defaultId;
        }

        _stream->setSampleRate(sampleRate);

        if (running) {
            doStop();
            running = doStart();
        }
    }

    void menuHandler() {
        if (devList.empty()) {
            ImGui::TextUnformatted("No audio output device available");
            return;
        }
        float menuWidth = ImGui::GetContentRegionAvail().x;

        ImGui::SetNextItemWidth(menuWidth);
        if (ImGui::Combo(("##_audio_sink_dev_" + _streamName).c_str(), &devId, txtDevList.c_str())) {
            selectById(devId);
            config.acquire();
            config.conf[_streamName]["device"] = devList[devId].name;
            config.release(true);
        }

        ImGui::SetNextItemWidth(menuWidth);
        if (ImGui::Combo(("##_audio_sink_sr_" + _streamName).c_str(), &srId, sampleRatesTxt.c_str())) {
            sampleRate = sampleRates[srId];
            _stream->setSampleRate(sampleRate);
            if (running) {
                doStop();
                running = doStart();
            }
            config.acquire();
            config.conf[_streamName]["devices"][devList[devId].name] = sampleRate;
            config.release(true);
        }
    }

private:
    bool doStart() {
        if (devId < 0 || devId >= (int)deviceIds.size()) {
            flog::error("Cannot start audio: no output device available");
            return false;
        }
        RtAudio::StreamParameters parameters;
        parameters.deviceId = deviceIds[devId];
        parameters.nChannels = 2;
        unsigned int bufferFrames = sampleRate / 60;
        RtAudio::StreamOptions opts;
        opts.flags = RTAUDIO_MINIMIZE_LATENCY;
        opts.streamName = _streamName;

        // Small Linux devices can need more headroom than RtAudio's minimum
        // latency mode provides.  Ports may opt into a larger ALSA period at
        // runtime without changing the desktop default.
        const char* bufferMsText = std::getenv("SDRPP_AUDIO_BUFFER_MS");
        if (bufferMsText && bufferMsText[0]) {
            char* end = NULL;
            unsigned long bufferMs = std::strtoul(bufferMsText, &end, 10);
            if (end != bufferMsText && *end == '\0' && bufferMs >= 10 && bufferMs <= 250) {
                bufferFrames = (unsigned int)(((unsigned long long)sampleRate * bufferMs) / 1000);
                opts.flags = 0;
                opts.numberOfBuffers = 4;
                nonBlockingAudio = true;
            }
            else {
                flog::warn("Ignoring invalid SDRPP_AUDIO_BUFFER_MS value: {0}", bufferMsText);
            }
        }
        // With a non-blocking callback, a FIFO of this many ms absorbs the
        // DSP's jitter (SDRPP_AUDIO_FIFO_MS, default 150).
        unsigned long fifoMs = 150;
        const char* fifoMsText = std::getenv("SDRPP_AUDIO_FIFO_MS");
        if (nonBlockingAudio && fifoMsText && fifoMsText[0]) {
            char* end = NULL;
            unsigned long value = std::strtoul(fifoMsText, &end, 10);
            if (end != fifoMsText && *end == '\0' && value >= 20 && value <= 1000) { fifoMs = value; }
            else { flog::warn("Ignoring invalid SDRPP_AUDIO_FIFO_MS value: {0}", fifoMsText); }
        }

        try {
#if defined(RTAUDIO_VERSION_MAJOR) && RTAUDIO_VERSION_MAJOR >= 6
            if (audio.openStream(&parameters, NULL, RTAUDIO_FLOAT32, sampleRate, &bufferFrames, &callback, this, &opts) != RTAUDIO_NO_ERROR) {
                flog::error("Could not open audio device");
                return false;
            }
#else
            audio.openStream(&parameters, NULL, RTAUDIO_FLOAT32, sampleRate, &bufferFrames, &callback, this, &opts);
#endif
            if (nonBlockingAudio) {
                // Small blocks keep the FIFO topped up evenly.
                stereoPacker.setSampleCount(std::max(1u, sampleRate / 100));
                size_t target = (size_t)sampleRate * fifoMs / 1000;
                fifo.configure(target, target * 3 + bufferFrames);
                flog::info("Audio buffer: {0} frames, {1} periods; non-blocking callback, {2} ms FIFO", bufferFrames, opts.numberOfBuffers, (int)fifoMs);
            }
            else {
                stereoPacker.setSampleCount(bufferFrames);
            }
#if defined(RTAUDIO_VERSION_MAJOR) && RTAUDIO_VERSION_MAJOR >= 6
            if (audio.startStream() != RTAUDIO_NO_ERROR) {
                audio.closeStream();
                flog::error("Could not start audio stream");
                return false;
            }
#else
            audio.startStream();
#endif
            // Started only once nothing can fail, so doStop() always joins it.
            if (nonBlockingAudio) { fifoWorker = std::thread(&AudioSink::fifoWorkerLoop, this); }
            stereoPacker.start();
        }
        catch (const std::exception& e) {
            if (audio.isStreamOpen()) { audio.closeStream(); }
            flog::error("Could not open audio device: {0}", e.what());
            return false;
        }

        flog::info("RtAudio stream open");
        return true;
    }

    void doStop() {
        s2m.stop();
        monoPacker.stop();
        stereoPacker.stop();
        monoPacker.out.stopReader();
        stereoPacker.out.stopReader();
        if (fifoWorker.joinable()) { fifoWorker.join(); }
        audio.stopStream();
        audio.closeStream();
        monoPacker.out.clearReadStop();
        stereoPacker.out.clearReadStop();
    }

    static int callback(void* outputBuffer, void* inputBuffer, unsigned int nBufferFrames, double streamTime, RtAudioStreamStatus status, void* userData) {
        AudioSink* _this = (AudioSink*)userData;
        // A thread e criada pelo RtAudio: o nome so pode ser dado de dentro do callback
        static thread_local bool named = false;
        if (!named) { utils::setThreadName("audio-cb"); named = true; }
        if (_this->nonBlockingAudio) {
            // ALSA invokes this on its real-time thread.  Waiting for the DSP
            // here causes an xrun cascade when a block arrives late.  Keep the
            // device clock moving and substitute silence for only that block.
            // The FIFO holds enough to cover a late block.
            _this->fifo.pop((dsp::stereo_t*)outputBuffer, nBufferFrames);
            return 0;
        }

        int count = _this->stereoPacker.out.read();
        if (count < 0) { return 0; }

        // For debug purposes only...
        // if (nBufferFrames != count) { flog::warn("Buffer size mismatch, wanted {0}, was asked for {1}", count, nBufferFrames); }
        // for (int i = 0; i < count; i++) {
        //     if (_this->stereoPacker.out.readBuf[i].l == NAN || _this->stereoPacker.out.readBuf[i].r == NAN) { flog::error("NAN in audio data"); }
        //     if (_this->stereoPacker.out.readBuf[i].l == INFINITY || _this->stereoPacker.out.readBuf[i].r == INFINITY) { flog::error("INFINITY in audio data"); }
        //     if (_this->stereoPacker.out.readBuf[i].l == -INFINITY || _this->stereoPacker.out.readBuf[i].r == -INFINITY) { flog::error("-INFINITY in audio data"); }
        // }

        memcpy(outputBuffer, _this->stereoPacker.out.readBuf, nBufferFrames * sizeof(dsp::stereo_t));
        _this->stereoPacker.out.flush();
        return 0;
    }

    // Moves DSP blocks into the FIFO; ends when the packer's reader stops.
    void fifoWorkerLoop() {
        utils::setThreadName("audio-fifo");
        fifo.clear();
        auto lastReport = std::chrono::steady_clock::now();
        JitterFifo<dsp::stereo_t>::Stats reported;
        while (true) {
            int count = stereoPacker.out.read();
            if (count < 0) { break; }
            fifo.push(stereoPacker.out.readBuf, count);
            stereoPacker.out.flush();

            // Dropouts are counted in the callback and reported here, off
            // the real-time thread, at most once a minute.
            auto now = std::chrono::steady_clock::now();
            if (now - lastReport < std::chrono::seconds(60)) { continue; }
            lastReport = now;
            JitterFifo<dsp::stereo_t>::Stats stats = fifo.stats();
            if (stats.underruns != reported.underruns || stats.overflows != reported.overflows) {
                flog::warn("Audio FIFO: {0} underruns, {1} overflows in the last minute, {2} ms queued",
                    (int)(stats.underruns - reported.underruns), (int)(stats.overflows - reported.overflows),
                    (int)(stats.fill * 1000 / std::max(1u, sampleRate)));
            }
            reported = stats;
        }
    }

    SinkManager::Stream* _stream;
    JitterFifo<dsp::stereo_t> fifo;
    std::thread fifoWorker;
    dsp::convert::StereoToMono s2m;
    dsp::buffer::Packer<float> monoPacker;
    dsp::buffer::Packer<dsp::stereo_t> stereoPacker;

    std::string _streamName;

    int srId = 0;
    int devCount;
    int devId = 0;
    bool running = false;
    bool nonBlockingAudio = false;

    unsigned int defaultDevId = 0;

    std::vector<RtAudio::DeviceInfo> devList;
    std::vector<unsigned int> deviceIds;
    std::string txtDevList;

    std::vector<unsigned int> sampleRates;
    std::string sampleRatesTxt;
    unsigned int sampleRate = 48000;

    RtAudio audio;
};

class AudioSinkModule : public ModuleManager::Instance {
public:
    AudioSinkModule(std::string name) {
        this->name = name;
        provider.create = create_sink;
        provider.ctx = this;

        sigpath::sinkManager.registerSinkProvider("Audio", provider);
        core::modComManager.registerInterface("audio_sink", name, moduleInterfaceHandler, this);
    }

    ~AudioSinkModule() {
        core::modComManager.unregisterInterface(name);
        // Unregister sink, this will automatically stop and delete all instances of the audio sink
        sigpath::sinkManager.unregisterSinkProvider("Audio");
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

private:
    // Acts on the first sink: SDR++ has one audio stream (the radio).
    static void moduleInterfaceHandler(int code, void* in, void* out, void* ctx) {
        if (audioSinks.empty()) { return; }
        AudioSink* sink = audioSinks.front();
        if (code == AUDIO_OUTPUT_IFACE_GET_DEVICES && out) { *(std::vector<std::string>*)out = sink->deviceNames(); }
        else if (code == AUDIO_OUTPUT_IFACE_GET_DEVICE && out) { *(int*)out = sink->deviceIndex(); }
        else if (code == AUDIO_OUTPUT_IFACE_SET_DEVICE && in) { sink->chooseDevice(*(int*)in); }
    }

    static SinkManager::Sink* create_sink(SinkManager::Stream* stream, std::string streamName, void* ctx) {
        return (SinkManager::Sink*)(new AudioSink(stream, streamName));
    }

    std::string name;
    bool enabled = true;
    SinkManager::SinkProvider provider;
};

MOD_EXPORT void _INIT_() {
    json def = json({});
    config.setPath(core::args["root"].s() + "/audio_sink_config.json");
    config.load(def);
    config.enableAutoSave();
}

MOD_EXPORT void* _CREATE_INSTANCE_(std::string name) {
    AudioSinkModule* instance = new AudioSinkModule(name);
    return instance;
}

MOD_EXPORT void _DELETE_INSTANCE_(void* instance) {
    delete (AudioSinkModule*)instance;
}

MOD_EXPORT void _END_() {
    config.disableAutoSave();
    config.save();
}
