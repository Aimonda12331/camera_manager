#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>

#include <fcntl.h>
#include <unistd.h>

#include "core/log_file.hpp"
#include "core/logger.hpp"

static std::string read(const std::string& path) {
    std::ifstream in(path);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

int main() {
    const std::string file = "test_log.txt", old = file + ".1";
    std::remove(file.c_str());
    std::remove(old.c_str());

    // Giống camera.sh: cả hai luồng ra cùng ghi vào một file
    const int screen = dup(STDOUT_FILENO), screenErr = dup(STDERR_FILENO);
    const int fd = open(file.c_str(), O_CREAT | O_WRONLY | O_APPEND, 0644);
    dup2(fd, STDOUT_FILENO);
    dup2(fd, STDERR_FILENO);
    close(fd);

    logInfo("dong_1");
    rotateLogFile(1000000);              // chưa đủ lớn: giữ nguyên
    const bool kept = has(read(file), "dong_1") && access(old.c_str(), F_OK) != 0;
    rotateLogFile(10);
    logInfo("dong_2");
    logError("dong_3");

    dup2(screen, STDOUT_FILENO);
    dup2(screenErr, STDERR_FILENO);
    const std::string now = read(file), before = read(old);
    const bool ok = kept && has(before, "dong_1") && !has(before, "dong_2") && !has(now, "dong_1") &&
                    has(now, "dong_2") && has(now, "dong_3");
    std::remove(file.c_str());
    std::remove(old.c_str());
    std::cout << (ok ? "đạt hết\n" : "có lỗi\n");
    return ok ? 0 : 1;
}
