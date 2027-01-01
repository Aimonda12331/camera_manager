#include <iostream>

#include "record/retention.hpp"

static int g_failed = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cerr << "SAI dòng " << __LINE__ << ": " #cond "\n"; ++g_failed; } } while (0)

static const std::time_t kNow = 1800000000;
static const std::time_t kHour = 3600;
static const std::time_t kDay = 24 * kHour;

// n file, mỗi file 1 byte, cách nhau 1 giờ, mới nhất cách đây 1 giờ. Ổ trong bài thử có 100 byte
static std::vector<VideoFile> hourly(int n) {
    std::vector<VideoFile> files;
    for (int i = 1; i <= n; ++i) files.push_back({std::to_string(i), kNow - i * kHour, 1});
    return files;
}

int main() {
    // Ổ còn trống: chỉ xóa file quá 7 ngày
    std::vector<VideoFile> files = hourly(3);
    files.push_back({"cu", kNow - 8 * kDay, 1});
    auto selected = selectOldVideos(files, kNow, 7, {100, 50}, true);
    CHECK(selected.size() == 1 && selected[0].path == "cu");

    // Giờ của máy chưa tin được: không xóa theo ngày
    CHECK(selectOldVideos(files, kNow, 7, {100, 50}, false).empty());

    // Ổ dùng 95%, trong đó bản ghi chiếm 40: xóa 5 file cũ nhất để về 90%
    selected = selectOldVideos(hourly(40), kNow, 7, {100, 5}, false);
    CHECK(selected.size() == 5);
    CHECK(!selected.empty() && selected[0].path == "40");

    // Ổ dùng 99% vì dữ liệu khác, bản ghi chỉ chiếm 12: vẫn phải chừa lại 10
    CHECK(selectOldVideos(hourly(12), kNow, 7, {100, 1}, true).size() == 2);
    CHECK(selectOldVideos(hourly(8), kNow, 7, {100, 1}, true).empty());

    // Không đọc được ổ đĩa: không xóa vì ổ đầy
    CHECK(selectOldVideos(hourly(40), kNow, 7, {0, 0}, true).empty());

    // File vừa ghi có thể đang mở: không bao giờ xóa
    CHECK(selectOldVideos({{"dang_ghi", kNow - 10, 50}}, kNow, 0, {100, 0}, true).empty());

    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
