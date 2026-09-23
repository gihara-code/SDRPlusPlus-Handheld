#pragma once

#include <string>
#include <vector>

struct FrequencyManagerBookmark {
    std::string listName;
    std::string name;
    double frequency = 0.0;
    double bandwidth = 0.0;
    int mode = 0;
};

enum {
    FREQUENCY_MANAGER_IFACE_GET_BOOKMARKS,
    FREQUENCY_MANAGER_IFACE_APPLY_BOOKMARK,
    FREQUENCY_MANAGER_IFACE_ADD_BOOKMARK,
    FREQUENCY_MANAGER_IFACE_REMOVE_BOOKMARK,
};
