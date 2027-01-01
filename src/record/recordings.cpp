#include "record/recordings.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <regex>

#include <glib.h>
#include <glib/gstdio.h>

#include "core/local_time.hpp"

static const int kOpenSeconds = 10;    // file vừa ghi trong 10 giây coi như đang mở

bool isRecordingName(const std::string& file) {
    // Chỉ nhận đúng mẫu này, nên tên chứa "/" hay ".." không lọt qua được
    static const std::regex format(R"(\d{4}-\d{2}-\d{2}_\d{2}-\d{2}-\d{2}\.mkv)");
    return std::regex_match(file, format);
}

bool isTimeFilter(const std::string& text) {
    static const std::regex format(R"(\d{4}-\d{2}-\d{2}(T\d{2}:\d{2}(:\d{2})?)?)");
    return std::regex_match(text, format);
}

// 2027-01-01_12-00-00.mkv -> 2027-01-01T12:00:00
static std::string startFromName(const std::string& file) {
    std::string t = file.substr(0, 19);
    t[10] = 'T';
    t[13] = t[16] = ':';
    return t;
}

static std::string formatTime(std::time_t time) { return formatLocalTime(time, "%Y-%m-%dT%H:%M:%S"); }

std::vector<Recording> listRecordings(const std::string& folder, const std::string& camera,
                                      const std::string& from, const std::string& to) {
    std::vector<Recording> list;
    const std::string cameraDir = folder + "/" + camera;
    GDir* dir = g_dir_open(cameraDir.c_str(), 0, nullptr);
    if (!dir) return list;                   // camera chưa ghi lần nào

    const std::time_t now = std::time(nullptr);
    while (const char* name = g_dir_read_name(dir)) {
        if (!isRecordingName(name)) continue;
        GStatBuf info;
        if (g_stat((cameraDir + "/" + name).c_str(), &info) != 0) continue;   // vừa bị xóa

        const std::string start = startFromName(name);
        const std::string end = formatTime(info.st_mtime);
        // Giờ viết từ năm tới giây, nên so sánh chuỗi cũng là so sánh thời gian
        if (!from.empty() && end < from) continue;
        if (!to.empty() && start.substr(0, to.size()) > to) continue;

        list.push_back({camera, name, start, end, static_cast<std::int64_t>(info.st_size),
                        std::abs(std::difftime(now, info.st_mtime)) < kOpenSeconds});   // giờ máy có thể bị lùi
    }
    g_dir_close(dir);
    std::sort(list.begin(), list.end(),
              [](const Recording& a, const Recording& b) { return a.file < b.file; });
    return list;
}
