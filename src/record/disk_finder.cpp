#include "record/disk_finder.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <glib.h>
#include <unistd.h>      // access, fsync

#include "record/recorder.hpp"
#include "record/retention.hpp"

static const char* const kMarker = "/.camera_manager";
static const char* const kFolder = "/recordings";

struct Mount {
    std::string device;      // /dev/sda1
    std::string path;        // /mnt/hdd1
};

// Linux viết dấu cách trong đường dẫn thành \040
static std::string unescape(const std::string& text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        const std::string code = text[i] == '\\' ? text.substr(i + 1, 3) : "";
        if (code.size() == 3 && code.find_first_not_of("01234567") == std::string::npos) {
            out += static_cast<char>(std::stoi(code, nullptr, 8));
            i += 3;
        } else out += text[i];
    }
    return out;
}

static bool exists(const std::string& path) { return access(path.c_str(), F_OK) == 0; }

// Mỗi dòng: <thiết bị> <nơi gắn> <loại> <tùy chọn> 0 0. Bỏ ổ hệ thống và những thứ không phải ổ đĩa
static std::vector<Mount> readMounts(const std::string& file) {
    std::vector<Mount> list;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream fields(line);
        Mount m;
        fields >> m.device >> m.path;
        m.device = unescape(m.device);
        m.path = unescape(m.path);
        if (m.device.find('/') == std::string::npos || m.path == "/") continue;
        if (m.device.compare(0, 11, "/dev/mmcblk") == 0) continue;        // thẻ nhớ, eMMC của máy
        // Ổ bị rút đột ngột thì vẫn còn trong danh sách, nhưng file thiết bị đã mất
        if (!exists(m.device)) continue;
        const bool repeated = std::any_of(list.begin(), list.end(),
                                          [&](const Mount& other) { return other.device == m.device; });
        if (!repeated) list.push_back(m);
    }
    return list;
}

// Ghi thử xuống tận ổ. Chỉ xem quyền thì không biết được ổ đã hỏng hoặc vừa bị rút
static bool canWrite(const std::string& folder) {
    const std::string path = folder + "/.write_test." + std::to_string(g_random_int());   // nhiều camera thử cùng lúc
    std::FILE* file = std::fopen(path.c_str(), "w");
    if (!file) return false;
    bool ok = std::fputs("ok", file) >= 0 && std::fflush(file) == 0 && fsync(fileno(file)) == 0;
    ok = std::fclose(file) == 0 && ok;
    std::remove(path.c_str());
    return ok;
}

std::vector<std::string> DiskFinder::recordFolders() const {
    std::vector<std::string> list;
    for (const Mount& m : readMounts(mounts_))
        if (exists(m.path + kMarker)) list.push_back(m.path + kFolder);
    return list;
}

std::vector<std::string> DiskFinder::folders() const {
    std::vector<std::string> list = recordFolders();
    list.push_back(old_);
    return list;
}

std::string DiskFinder::pick() const {
    std::vector<std::pair<double, std::string>> disks;       // phần còn trống (0 tới 1), thư mục
    for (const std::string& folder : recordFolders()) {
        if (g_mkdir_with_parents(folder.c_str(), 0755) != 0) continue;
        const DiskSpace disk = readDisk(folder);
        if (disk.total > 0) disks.push_back({disk.free / disk.total, folder});
    }
    std::sort(disks.rbegin(), disks.rend());
    for (const auto& disk : disks)
        if (canWrite(disk.second)) return disk.second;
    throw StorageError(disks.empty() ? "chưa có ổ rời nào để ghi, hãy chọn ổ ở thẻ Bản ghi trên web"
                                     : "không có ổ rời nào ghi được");
}

std::vector<Disk> DiskFinder::disks() const {
    std::vector<Disk> list;
    for (const Mount& m : readMounts(mounts_)) {
        const bool used = exists(m.path + kMarker);
        if (used || m.device.compare(0, 7, "/dev/sd") == 0) list.push_back({m.path, used});
    }
    return list;
}

static std::string withoutSlash(std::string path) {
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    return path;
}

void DiskFinder::addDisk(const std::string& mountPoint) const {
    const std::string path = withoutSlash(mountPoint);
    const std::vector<Mount> mounts = readMounts(mounts_);
    if (std::none_of(mounts.begin(), mounts.end(), [&](const Mount& m) { return m.path == path; }))
        throw std::runtime_error(path + " không phải ổ rời đã gắn, xem các ổ bằng lệnh: lsblk");

    const std::string folder = path + kFolder;
    if (g_mkdir_with_parents(folder.c_str(), 0755) != 0 || !canWrite(folder))
        throw std::runtime_error("không ghi được vào " + folder + " (" + std::strerror(errno) +
                                 "), thử: sudo chown $USER " + path);
    std::ofstream marker(path + kMarker);
    marker << "camera_manager ghi hinh vao o nay\n";
    marker.close();
    if (!marker) throw std::runtime_error("không lưu được " + path + kMarker + ", thử: sudo chown $USER " + path);
}

void DiskFinder::removeDisk(const std::string& mountPoint) const {
    const std::string path = withoutSlash(mountPoint);
    const std::vector<std::string> used = recordFolders();
    if (std::find(used.begin(), used.end(), path + kFolder) == used.end())
        throw std::runtime_error(path + " đang không được dùng để ghi");
    if (std::remove((path + kMarker).c_str()) != 0) throw std::runtime_error("không xóa được " + path + kMarker);
}
