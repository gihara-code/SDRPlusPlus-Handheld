#pragma once
// Nomes de thread para profiling (/proc/<pid>/task/<tid>/comm, perf, top -H). So no Linux.
#ifdef __linux__
#include <cxxabi.h>
#include <pthread.h>
#include <stdlib.h>
#include <string>
#endif
#include <typeinfo>

namespace utils {
    // Nao chamar na thread principal: o nome dela e o do processo (pidof).
    inline void setThreadName(const char* name) {
#ifdef __linux__
        char buf[16] = {};
        for (int i = 0; i < 15 && name[i]; i++) { buf[i] = name[i]; }
        pthread_setname_np(pthread_self(), buf);
#else
        (void)name;
#endif
    }

    // "dsp::filter::FIR<float, float>" -> "FIR:float" (o kernel corta em 15 caracteres)
    inline void setThreadNameFromType(const std::type_info& type) {
#ifdef __linux__
        int status = 0;
        char* full = abi::__cxa_demangle(type.name(), NULL, NULL, &status);
        std::string name = full ? full : type.name();
        free(full);

        std::string arg;
        size_t open = name.find('<');
        if (open != std::string::npos) {
            arg = name.substr(open + 1, name.find_first_of(",<>", open + 1) - open - 1);
            name.erase(open);
        }
        auto unqualified = [](const std::string& s) {
            size_t colon = s.rfind(':');
            return colon == std::string::npos ? s : s.substr(colon + 1);
        };
        name = unqualified(name);
        if (!arg.empty()) { name += ":" + unqualified(arg); }
        setThreadName(name.c_str());
#else
        (void)type;
#endif
    }
}
