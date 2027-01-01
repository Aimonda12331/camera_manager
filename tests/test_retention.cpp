#include <cstdio>
#include <fstream>
#include <iostream>
#include <stdexcept>

#include "record/keep_days.hpp"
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

static bool rejected(const std::string& text) {
    try { KeepDays::parse(text); } catch (const std::invalid_argument&) { return true; }
    return false;
}

static void testKeepDays() {
    const std::string path = "test_keep_days.txt";
    std::remove(path.c_str());
    KeepDays days(path);
    CHECK(days.get() == KeepDays::kDefault);        // chưa có file
    days.set(30);
    CHECK(days.get() == 30);
    CHECK(KeepDays(path).get() == 30);              // chạy lại chương trình vẫn nhớ

    std::ofstream(path) << "abc";
    CHECK(KeepDays(path).get() == KeepDays::kMax);  // file hỏng thì giữ lâu nhất, không xóa nhầm
    std::ofstream(path, std::ios::trunc).close();
    CHECK(KeepDays(path).get() == KeepDays::kMax);
    std::remove(path.c_str());

    CHECK(KeepDays::parse("1") == 1 && KeepDays::parse("365") == 365);
    for (const char* bad : {"", "0", "366", "-1", "7.5", " 7", "7 ", "7abc", "99999999999"}) CHECK(rejected(bad));

    bool failed = false;
    KeepDays nowhere("khong_co_thu_muc/keep_days.txt");
    try { nowhere.set(3); } catch (const std::runtime_error&) { failed = true; }
    CHECK(failed && nowhere.get() == KeepDays::kDefault);       // không lưu được thì giữ số cũ
}

int main() {
    testKeepDays();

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

    // Mất điện làm đồng hồ lùi 10 ngày, ổ dùng 95%: xóa 5 file cũ nhất, không đụng vào file vừa ghi
    const std::time_t back = kNow - 10 * kDay;
    files = hourly(40);
    for (int i = 1; i <= 3; ++i) files.push_back({"moi", back - i * 300, 1});
    selected = selectOldVideos(files, back, 7, {100, 5}, false);
    CHECK(selected.size() == 5);
    for (int i = 0; i < 5 && i < static_cast<int>(selected.size()); ++i)
        CHECK(selected[i].path == std::to_string(40 - i));

    // Chưa kịp ghi file mới nào thì vẫn phải xóa được khi ổ đầy
    CHECK(selectOldVideos(hourly(40), back, 7, {100, 5}, false).size() == 5);

    // Có file ở tương lai thì file quá số ngày lưu vẫn bị xóa
    selected = selectOldVideos({{"tuong_lai", kNow + kDay, 1}, {"cu", kNow - 8 * kDay, 1}}, kNow, 7, {100, 50}, true);
    CHECK(selected.size() == 1 && selected[0].path == "cu");

    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
