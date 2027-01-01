#include "core/log_file.hpp"

#include <cstdio>
#include <string>

#include <fcntl.h>
#include <limits.h>
#include <sys/stat.h>
#include <unistd.h>

#include "core/logger.hpp"

static bool sameFile(const struct stat& a, const struct stat& b) {
    return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}

void rotateLogFile(std::int64_t maxBytes) {
    struct stat out, err, onDisk;
    if (fstat(STDOUT_FILENO, &out) != 0 || !S_ISREG(out.st_mode) || out.st_size <= maxBytes) return;

    char buffer[PATH_MAX];
    const ssize_t length = readlink("/proc/self/fd/1", buffer, sizeof(buffer));
    if (length <= 0 || length == static_cast<ssize_t>(sizeof(buffer))) return;
    const std::string path(buffer, length);
    // File đã bị xóa hoặc đổi tên từ bên ngoài thì thôi, để không đụng nhầm file khác
    if (stat(path.c_str(), &onDisk) != 0 || !sameFile(out, onDisk)) return;

    const bool errToo = fstat(STDERR_FILENO, &err) == 0 && sameFile(out, err);
    if (std::rename(path.c_str(), (path + ".1").c_str()) != 0) return;
    const int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_APPEND | O_CLOEXEC, 0644);
    if (fd < 0) return;                  // vẫn ghi tiếp vào file .1, không mất log

    // dup2 đổi đích ghi trong một bước, nên thread khác đang ghi log cũng không mất dòng nào
    dup2(fd, STDOUT_FILENO);
    if (errToo) dup2(fd, STDERR_FILENO);
    close(fd);
    logInfo("log cũ đã chuyển sang " + path + ".1");
}
