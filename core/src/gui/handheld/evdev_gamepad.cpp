#include "evdev_gamepad.h"

#include <algorithm>
#include <cstdio>

#if defined(__linux__) && !defined(__ANDROID__)
#include <cerrno>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace handheld {

std::string EvdevGamepad::sdlGuid(int bus, int vendor, int product, int version) {
    // Little-endian 16-bit fields: bus, CRC (left 0), vendor, 0, product, 0,
    // version, 0.
    unsigned int fields[8] = { (unsigned int)bus, 0, (unsigned int)vendor, 0, (unsigned int)product, 0, (unsigned int)version, 0 };
    char text[33];
    for (int i = 0; i < 8; ++i) {
        std::snprintf(text + i * 4, 5, "%02x%02x", fields[i] & 0xff, (fields[i] >> 8) & 0xff);
    }
    return text;
}

#if defined(__linux__) && !defined(__ANDROID__)

namespace {

constexpr int LONG_BITS = sizeof(unsigned long) * 8;

bool testBit(const unsigned long* bits, int bit) {
    return (bits[bit / LONG_BITS] >> (bit % LONG_BITS)) & 1;
}

int rawOpen(const char* path) {
    long fd = syscall(SYS_openat, AT_FDCWD, path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    return fd < 0 ? -errno : (int)fd;
}

int rawIoctl(int fd, unsigned long request, void* arg) {
    return syscall(SYS_ioctl, fd, request, arg) < 0 ? -errno : 0;
}

void rawClose(int fd) {
    syscall(SYS_close, fd);
}

struct Capabilities {
    unsigned long ev[(EV_MAX + LONG_BITS) / LONG_BITS] = {};
    unsigned long key[(KEY_MAX + LONG_BITS) / LONG_BITS] = {};
    unsigned long abs[(ABS_MAX + LONG_BITS) / LONG_BITS] = {};
    std::string name;
    std::string guid;
};

Capabilities readCapabilities(int fd) {
    Capabilities caps;
    char name[256] = {};
    if (rawIoctl(fd, EVIOCGNAME(sizeof(name) - 1), name) == 0) { caps.name = name; }
    input_id id = {};
    if (rawIoctl(fd, EVIOCGID, &id) == 0) { caps.guid = EvdevGamepad::sdlGuid(id.bustype, id.vendor, id.product, id.version); }
    rawIoctl(fd, EVIOCGBIT(0, sizeof(caps.ev)), caps.ev);
    if (testBit(caps.ev, EV_KEY)) { rawIoctl(fd, EVIOCGBIT(EV_KEY, sizeof(caps.key)), caps.key); }
    if (testBit(caps.ev, EV_ABS)) { rawIoctl(fd, EVIOCGBIT(EV_ABS, sizeof(caps.abs)), caps.abs); }
    return caps;
}

// SDL's Linux order: BTN_JOYSTICK and up first, then the codes below it.
template <typename Callback>
void forEachButton(const Capabilities& caps, Callback callback) {
    for (int code = BTN_JOYSTICK; code < KEY_MAX; ++code) {
        if (testBit(caps.key, code)) { callback(code); }
    }
    for (int code = 0; code < BTN_JOYSTICK; ++code) {
        if (testBit(caps.key, code)) { callback(code); }
    }
}

template <typename Callback>
void forEachAxis(const Capabilities& caps, Callback callback) {
    for (int code = 0; code < ABS_MAX; ++code) {
        if (code >= ABS_HAT0X && code <= ABS_HAT3Y) { continue; }
        if (testBit(caps.abs, code)) { callback(code); }
    }
}

int hatCount(const Capabilities& caps) {
    int count = 0;
    for (int code = ABS_HAT0X; code <= ABS_HAT3Y; code += 2) {
        if (testBit(caps.abs, code) || testBit(caps.abs, code + 1)) { ++count; }
    }
    return count;
}

}

std::vector<EvdevGamepad::DeviceInfo> EvdevGamepad::scan() {
    std::vector<DeviceInfo> devices;
    for (int i = 0; i < 32; ++i) {
        DeviceInfo info;
        info.path = "/dev/input/event" + std::to_string(i);
        int fd = rawOpen(info.path.c_str());
        if (fd == -ENOENT) { continue; }
        int libcFd = ::open(info.path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        info.libcError = libcFd < 0 ? errno : 0;
        if (libcFd >= 0) { ::close(libcFd); }
        if (fd < 0) {
            info.openError = -fd;
            devices.push_back(info);
            continue;
        }
        Capabilities caps = readCapabilities(fd);
        info.name = caps.name;
        info.guid = caps.guid;
        forEachButton(caps, [&](int) { ++info.buttons; });
        forEachAxis(caps, [&](int) { ++info.axes; });
        info.hats = hatCount(caps);
        // An exclusive grab by another process would starve every reader.
        int grab = 1;
        if (rawIoctl(fd, EVIOCGRAB, (void*)(long)grab) == -EBUSY) { info.grabbed = true; }
        else { rawIoctl(fd, EVIOCGRAB, (void*)0); }
        rawClose(fd);
        devices.push_back(info);
    }
    return devices;
}

bool EvdevGamepad::open(const std::string& path) {
    close();
    int handle = rawOpen(path.c_str());
    if (handle < 0) { return false; }
    Capabilities caps = readCapabilities(handle);
    keyMap.assign(KEY_MAX + 1, -1);
    absMap.assign(ABS_MAX + 1, -1);
    int buttonCount = 0;
    forEachButton(caps, [&](int code) { keyMap[code] = buttonCount++; });
    ranges.clear();
    forEachAxis(caps, [&](int code) {
        absMap[code] = (int)ranges.size();
        AxisRange range;
        input_absinfo info = {};
        if (rawIoctl(handle, EVIOCGABS(code), &info) == 0 && info.maximum > info.minimum) {
            range.min = info.minimum;
            range.max = info.maximum;
        }
        ranges.push_back(range);
    });
    buttonValues.assign(buttonCount, 0);
    axisValues.assign(ranges.size(), 0.0f);
    int hats = 0;
    hatMap.assign(4, -1);
    for (int code = ABS_HAT0X; code <= ABS_HAT3Y; code += 2) {
        if (testBit(caps.abs, code) || testBit(caps.abs, code + 1)) { hatMap[(code - ABS_HAT0X) / 2] = hats++; }
    }
    hatValues.assign(hats, 0);
    hatX.assign(hats, 0);
    hatY.assign(hats, 0);
    fd = handle;
    // Start from the current stick positions, not from the centre.
    for (int code = 0; code <= ABS_MAX; ++code) {
        if (absMap[code] < 0) { continue; }
        input_absinfo info = {};
        if (rawIoctl(fd, EVIOCGABS(code), &info) == 0) { setAxis(absMap[code], info.value); }
    }
    return true;
}

void EvdevGamepad::close() {
    if (fd >= 0) { rawClose(fd); }
    fd = -1;
}

void EvdevGamepad::setAxis(int index, int value) {
    const AxisRange& range = ranges[index];
    float normalized = 2.0f * (float)(value - range.min) / (float)(range.max - range.min) - 1.0f;
    axisValues[index] = std::clamp(normalized, -1.0f, 1.0f);
}

bool EvdevGamepad::poll() {
    if (fd < 0) { return false; }
    input_event events[64];
    while (true) {
        long bytes = syscall(SYS_read, fd, events, sizeof(events));
        if (bytes < 0) {
            if (errno == EAGAIN || errno == EINTR) { return true; }
            close();
            return false;
        }
        if (bytes == 0) { return true; }
        int count = (int)(bytes / sizeof(input_event));
        for (int i = 0; i < count; ++i) {
            const input_event& event = events[i];
            if (event.type == EV_KEY && event.code <= KEY_MAX && keyMap[event.code] >= 0) {
                buttonValues[keyMap[event.code]] = event.value ? 1 : 0;
            }
            else if (event.type == EV_ABS && event.code >= ABS_HAT0X && event.code <= ABS_HAT3Y) {
                // Hats keep SDL's numbering: only the pairs the device has.
                int hat = hatMap[(event.code - ABS_HAT0X) / 2];
                if (hat < 0) { continue; }
                if ((event.code - ABS_HAT0X) % 2 == 0) { hatX[hat] = event.value; }
                else { hatY[hat] = event.value; }
                hatValues[hat] = (hatY[hat] < 0 ? 1 : 0) | (hatX[hat] > 0 ? 2 : 0) | (hatY[hat] > 0 ? 4 : 0) | (hatX[hat] < 0 ? 8 : 0);
            }
            else if (event.type == EV_ABS && event.code <= ABS_MAX && absMap[event.code] >= 0) {
                setAxis(absMap[event.code], event.value);
            }
        }
        if (count < 64) { return true; }
    }
}

#else

std::vector<EvdevGamepad::DeviceInfo> EvdevGamepad::scan() { return {}; }
bool EvdevGamepad::open(const std::string&) { return false; }
void EvdevGamepad::close() {}
void EvdevGamepad::setAxis(int, int) {}
bool EvdevGamepad::poll() { return false; }

#endif

}
