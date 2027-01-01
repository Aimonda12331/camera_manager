#include "core/logger.hpp"

#include "core/local_time.hpp"

#include <iostream>
#include <mutex>
#include <regex>
#include <ctime>

std::string maskUrl(const std::string& text) {
    // [^\s]* lấy tới dấu @ cuối cùng, nên mật khẩu có chứa @ vẫn được che hết
    static const std::regex credentials(R"((rtsps?://)[^\s]*@)");
    return std::regex_replace(text, credentials, "$1***@");
}

std::string oneLine(std::string text) {
    for (char& c : text)
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
    return text;
}

static void write(std::ostream& out, const char* level, const std::string& msg) {
    static std::mutex mutex;      // nhiều luồng cùng ghi log thì không lẫn dòng
    std::lock_guard<std::mutex> lock(mutex);
    const std::time_t now = std::time(nullptr);
    out << formatLocalTime(now, "%Y-%m-%d %H:%M:%S ") << level << maskUrl(oneLine(msg)) << std::endl;
}

void logInfo(const std::string& msg)  { write(std::cout, "[INFO]  ", msg); }
void logError(const std::string& msg) { write(std::cerr, "[ERROR] ", msg); }
