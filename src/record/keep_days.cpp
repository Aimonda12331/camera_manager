#include "record/keep_days.hpp"

#include <cstdio>
#include <fstream>
#include <stdexcept>

#include <unistd.h>      // fsync

#include "core/logger.hpp"

int KeepDays::parse(const std::string& text) {
    const bool digits = !text.empty() && text.size() <= 3 &&
                        text.find_first_not_of("0123456789") == std::string::npos;
    const int days = digits ? std::stoi(text) : 0;
    if (days < kMin || days > kMax)
        throw std::invalid_argument("số ngày lưu phải từ " + std::to_string(kMin) + " tới " + std::to_string(kMax));
    return days;
}

KeepDays::KeepDays(const std::string& path) : path_(path) {
    if (access(path.c_str(), F_OK) != 0) return;       // chưa đổi lần nào
    std::string text;
    std::ifstream(path) >> text;
    try {
        days_ = parse(text);
    } catch (const std::exception& e) {
        days_ = kMax;
        logError(path + ": " + e.what() + ". Tạm giữ bản ghi " + std::to_string(kMax) + " ngày");
    }
}

void KeepDays::set(int days) {
    // Ghi ra file tạm rồi đổi tên, để mất điện giữa chừng không làm hỏng file cũ
    const std::string temp = path_ + ".tmp";
    std::FILE* file = std::fopen(temp.c_str(), "w");
    bool ok = file != nullptr;
    if (file) {
        ok = std::fprintf(file, "%d\n", days) > 0 && std::fflush(file) == 0 && fsync(fileno(file)) == 0;
        ok = std::fclose(file) == 0 && ok;
    }
    if (!ok || std::rename(temp.c_str(), path_.c_str()) != 0) throw std::runtime_error("không ghi được " + path_);
    days_ = days;
}
