#include <fstream>
#include <iostream>

#include <glib.h>
#include <glib/gstdio.h>

#include "record/recordings.hpp"

static int g_failed = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cerr << "SAI dòng " << __LINE__ << ": " #cond "\n"; ++g_failed; } } while (0)

int main() {
    // Tên file: chỉ nhận đúng dạng Recorder đặt
    CHECK(isRecordingName("2027-01-01_12-00-00.mkv"));
    for (const char* bad : {"", ".", "..", "a.mkv", "../2027-01-01_12-00-00.mkv",
                            "2027-01-01_12-00-00.mkv/..", "2027-01-01_12-00-00.mkv.txt",
                            "2027-01-01_12-00-00.mp4", "2027-01-01_12-00-0x.mkv",
                            "2027-01-01T12-00-00.mkv", "2027-01-01_12-00-00xmkv",
                            "../../config/camera.mkv", "2027-01-01_12-00-00.mkv\n"})
        CHECK(!isRecordingName(bad));

    CHECK(isTimeFilter("2027-01-01"));
    CHECK(isTimeFilter("2027-01-01T12:00"));
    CHECK(isTimeFilter("2027-01-01T12:00:00"));
    CHECK(!isTimeFilter("01/01/2027"));
    CHECK(!isTimeFilter("2027-01-01 12:00"));

    // Danh sách: hai file, sửa lần cuối là bây giờ
    gchar* folder = g_dir_make_tmp("recordings-XXXXXX", nullptr);
    const std::string root = folder;
    g_free(folder);
    const std::string cam = root + "/cam_1";
    g_mkdir(cam.c_str(), 0755);
    const std::string names[] = {"2020-01-02_08-00-00.mkv", "2020-01-01_12-00-00.mkv", "ghi_chu.txt"};
    for (const auto& n : names) std::ofstream(cam + "/" + n) << "12345";

    const auto all = listRecordings(root, "cam_1", "", "");
    CHECK(all.size() == 2);
    if (all.size() == 2) {
        CHECK(all[0].start == "2020-01-01T12:00:00");   // cũ nhất đứng trước
        CHECK(all[0].size == 5);
        CHECK(all[0].recording);
    }
    CHECK(listRecordings(root, "cam_1", "", "2020-01-01").size() == 1);
    CHECK(listRecordings(root, "cam_1", "", "2020-01-02T07:59").size() == 1);
    CHECK(listRecordings(root, "cam_1", "2021-01-01", "").size() == 2);   // file kéo dài tới bây giờ
    CHECK(listRecordings(root, "cam_1", "2999-01-01", "").empty());
    CHECK(listRecordings(root, "khong_co", "", "").empty());

    for (const auto& n : names) g_remove((cam + "/" + n).c_str());
    g_rmdir(cam.c_str());
    g_rmdir(root.c_str());

    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
