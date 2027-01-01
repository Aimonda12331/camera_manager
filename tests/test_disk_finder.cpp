// Ổ giả: thư mục thường, khai báo trong một file có dạng như /proc/mounts
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include <glib.h>

#include "record/disk_finder.hpp"
#include "record/recorder.hpp"

static int g_failed = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cerr << "SAI dòng " << __LINE__ << ": " #cond "\n"; ++g_failed; } } while (0)

static const std::string kRoot = "test_disks";
static void touch(const std::string& path) { std::ofstream(path) << "x"; }
static bool has(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}
static bool addFails(const DiskFinder& disks, const std::string& path) {
    try { disks.addDisk(path); } catch (const std::runtime_error&) { return true; }
    return false;
}
static bool pickFails(const DiskFinder& disks) {
    try { disks.pick(); } catch (const StorageError&) { return true; }
    return false;
}

int main() {
    const std::string a = kRoot + "/a", b = kRoot + "/o b", mounts = kRoot + "/mounts";
    for (const std::string& dir : {a, b, kRoot + "/khong_gan"}) g_mkdir_with_parents(dir.c_str(), 0755);
    for (const std::string& old : {a + "/.camera_manager", b + "/.camera_manager"}) std::remove(old.c_str());
    touch(kRoot + "/sda1");
    touch(kRoot + "/sdb1");
    std::ofstream(mounts) << "proc /proc proc rw 0 0\n"
                          << kRoot << "/sda1 / ext4 rw 0 0\n"
                          << kRoot << "/sda1 " << kRoot << "/a ext4 rw 0 0\n"
                          << kRoot << "/sdb1 " << kRoot << "/o\\040b ext4 rw 0 0\n";
    const DiskFinder disks("trong_may", mounts);

    // Chưa chọn ổ nào: không ghi vào đâu cả, nhất là không ghi vào thẻ nhớ
    CHECK(pickFails(disks));
    CHECK(disks.folders().size() == 1);

    // Chỉ nhận ổ đã gắn, không nhận ổ hệ thống
    CHECK(addFails(disks, kRoot + "/khong_gan"));
    CHECK(addFails(disks, "/"));
    std::ofstream(mounts, std::ios::app) << "/dev/mmcblk0p1 /mnt/the_nho ext4 rw 0 0\n";
    CHECK(addFails(disks, "/mnt/the_nho"));
    CHECK(pickFails(disks));

    // Thêm một ổ: chỉ ghi vào ổ đó, ổ kia chưa đánh dấu thì không đụng tới. Bản ghi cũ trong máy vẫn tìm được
    disks.addDisk(a + "/");
    CHECK(disks.pick() == a + "/recordings");
    CHECK(disks.recordFolders().size() == 1);
    CHECK(has(disks.folders(), "trong_may"));

    // Ổ có dấu cách trong tên
    disks.addDisk(b);
    CHECK(disks.recordFolders().size() == 2 && has(disks.recordFolders(), b + "/recordings"));

    // Rút ổ a: còn trong danh sách của Linux nhưng thiết bị đã mất thì chuyển sang ổ b
    std::remove((kRoot + "/sda1").c_str());
    CHECK(disks.pick() == b + "/recordings");
    CHECK(!has(disks.folders(), a + "/recordings"));

    // Mất hết ổ: báo lỗi, không ghi lén vào máy
    std::ofstream(mounts) << "proc /proc proc rw 0 0\n";
    CHECK(pickFails(disks));
    CHECK(disks.recordFolders().empty());

    // Cắm lại thì dùng được ngay
    touch(kRoot + "/sda1");
    std::ofstream(mounts) << kRoot << "/sda1 " << kRoot << "/a ext4 rw 0 0\n";
    CHECK(disks.pick() == a + "/recordings");

    // Bỏ từng ổ: bỏ ổ cuối thì ngừng ghi, bản ghi trên ổ vẫn còn
    std::ofstream(mounts, std::ios::app) << kRoot << "/sdb1 " << kRoot << "/o\\040b ext4 rw 0 0\n";
    touch(a + "/recordings/giu_lai");
    CHECK(disks.recordFolders().size() == 2);
    disks.removeDisk(a);
    CHECK(disks.pick() == b + "/recordings");
    disks.removeDisk(b);
    CHECK(pickFails(disks));
    CHECK(std::ifstream(a + "/recordings/giu_lai").good());
    bool failed = false;
    try { disks.removeDisk(a); } catch (const std::runtime_error&) { failed = true; }
    CHECK(failed);

    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
