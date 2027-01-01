#include "core/local_time.hpp"

std::string formatLocalTime(std::time_t time, const char* format) {
    std::tm parts = {};
    localtime_r(&time, &parts);      // std::localtime dùng chung một vùng nhớ cho mọi thread
    char text[64];
    return std::string(text, std::strftime(text, sizeof(text), format, &parts));
}
