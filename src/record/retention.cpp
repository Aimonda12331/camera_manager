#include "record/retention.hpp"

#include <algorithm>
#include <cmath>

#include <glib.h>
#include <glib/gstdio.h>
#include <sys/statvfs.h>
#include <sys/timex.h>
#include <utime.h>

#include "core/logger.hpp"

static const double kMaxDiskUsed = 0.90;
static const double kMinRecordings = 0.10;   // phần ổ luôn chừa cho bản ghi
static const int kKeepRecentSeconds = 60;    // file vừa ghi trong 60 giây có thể đang mở, không đụng vào
static const int kClockJumpSeconds = 60;     // giờ lệch quá chừng này là máy vừa được chỉnh giờ

// Tìm file .mkv trong từng thư mục camera: folder/<tên camera>/*.mkv
static std::vector<VideoFile> listVideos(const std::string& folder) {
    std::vector<VideoFile> files;
    GDir* root = g_dir_open(folder.c_str(), 0, nullptr);
    if (!root) return files;                 // chưa ghi lần nào nên chưa có thư mục

    while (const char* camera = g_dir_read_name(root)) {
        const std::string cameraDir = folder + "/" + camera;
        GDir* dir = g_dir_open(cameraDir.c_str(), 0, nullptr);
        if (!dir) continue;                  // không phải thư mục
        while (const char* name = g_dir_read_name(dir)) {
            if (!g_str_has_suffix(name, ".mkv")) continue;
            const std::string path = cameraDir + "/" + name;
            GStatBuf info;
            if (g_stat(path.c_str(), &info) == 0) files.push_back({path, info.st_mtime, info.st_size});
        }
        g_dir_close(dir);
    }
    g_dir_close(root);
    return files;
}

DiskSpace readDisk(const std::string& folder) {
    struct statvfs disk;
    if (statvfs(folder.c_str(), &disk) != 0) return {0, 0};
    const double block = disk.f_frsize;
    return {disk.f_blocks * block, disk.f_bavail * block};
}

RecordingUsage readUsage(const std::string& folder) {
    RecordingUsage usage = {0, 0, 0};
    for (const VideoFile& f : listVideos(folder)) {
        usage.bytes += f.size;
        if (usage.oldest == 0 || f.modified < usage.oldest) usage.oldest = f.modified;
        usage.newest = std::max(usage.newest, f.modified);
    }
    return usage;
}

double estimateDays(const RecordingUsage& usage, DiskSpace disk) {
    // TODO(human): ước tính ổ chứa được bao nhiêu ngày. Trả về 0 thì web không hiện phần ước tính
    (void)usage;
    (void)disk;
    return 0;
}

// Nhân Linux biết giờ đã được đồng bộ qua mạng hay chưa
static bool clockSynced() {
    struct timex info = {};                  // chỉ đọc, không chỉnh gì
    const int state = adjtimex(&info);
    return state != -1 && state != TIME_ERROR;
}

static bool diskTooFull(const DiskSpace& disk, double freed) {
    return disk.total > 0 && disk.total - disk.free - freed > kMaxDiskUsed * disk.total;
}

std::vector<VideoFile> selectOldVideos(std::vector<VideoFile> files, std::time_t now, int maxDays,
                                       DiskSpace disk, bool clockOk) {
    // File có giờ ở tương lai: được ghi trước khi đồng hồ bị lùi (mất điện, máy không có pin đồng hồ).
    // Chúng cũ hơn mọi file ghi sau đó, nên phải xếp trước chứ không phải cuối cùng
    const auto future = [now](const VideoFile& f) { return std::difftime(f.modified, now) > kClockJumpSeconds; };
    std::sort(files.begin(), files.end(), [&](const VideoFile& a, const VideoFile& b) {
        return future(a) != future(b) ? future(a) : a.modified < b.modified;
    });
    double remaining = 0;
    for (const VideoFile& f : files) remaining += f.size;

    std::vector<VideoFile> selected;
    double freed = 0;
    bool makeRoom = true;
    for (const VideoFile& f : files) {       // từ cũ nhất tới mới nhất
        const double age = std::difftime(now, f.modified);
        if (!future(f) && age < kKeepRecentSeconds) break;

        const bool expired = clockOk && age > maxDays * 24.0 * 3600.0;
        // Đã giữ một file vì đủ chỗ thì các file mới hơn cũng giữ
        makeRoom = makeRoom && diskTooFull(disk, freed) && remaining - f.size >= kMinRecordings * disk.total;
        if (!expired && !makeRoom) {
            if (future(f)) continue;         // sau nhóm này vẫn có thể có file quá số ngày lưu
            break;
        }

        selected.push_back(f);
        freed += f.size;
        remaining -= f.size;
    }
    return selected;
}

// Mất điện thì Jetson có thể chạy với giờ cũ, tới khi có mạng mới nhảy về giờ đúng. Các file ghi trong lúc
// đó sẽ trông như rất cũ và bị xóa nhầm, nên phải dời giờ sửa file theo đúng khoảng đã nhảy.
// Giờ bị chỉnh lùi trong lúc chạy cũng vậy: không dời thì file đang ghi trông như ở tương lai
void Retention::fixTimesAfterClockJump(std::vector<VideoFile>& files) {
    const std::time_t wall = std::time(nullptr);
    const std::int64_t steady = g_get_monotonic_time() / G_USEC_PER_SEC;
    if (lastWall_ == 0) startWall_ = lastWall_ = wall;
    else {
        const std::time_t expected = lastWall_ + (steady - lastSteady_);     // giờ cũ nếu không bị chỉnh
        const std::time_t jump = wall - expected;
        if (std::abs(std::difftime(wall, expected)) > kClockJumpSeconds) {
            logInfo("giờ của máy vừa được chỉnh " + std::to_string(jump) + " giây");
            for (VideoFile& f : files) {
                if (f.modified < startWall_ || f.modified > expected) continue;   // không phải ghi lúc sai giờ
                struct utimbuf times = {f.modified + jump, f.modified + jump};
                if (g_utime(f.path.c_str(), &times) == 0) f.modified += jump;
            }
            startWall_ += jump;
        }
        lastWall_ = wall;
    }
    lastSteady_ = steady;
}

void Retention::cleanup(const std::string& folder, int maxDays) {
    std::vector<VideoFile> files = listVideos(folder);
    fixTimesAfterClockJump(files);
    if (!clockOk_) clockOk_ = clockSynced();

    const DiskSpace disk = readDisk(folder);
    double freed = 0;
    for (const VideoFile& f : selectOldVideos(files, std::time(nullptr), maxDays, disk, clockOk_)) {
        if (g_remove(f.path.c_str()) == 0) {
            freed += f.size;
            logInfo("đã xóa " + f.path);
        } else {
            logError("không xóa được " + f.path);
        }
    }

    const bool stillFull = diskTooFull(disk, freed);
    if (stillFull && !diskWarned_)
        logError("ổ ghi đầy trên 90% nhưng không còn bản ghi cũ để xóa, hãy dọn dữ liệu khác trên ổ");
    diskWarned_ = stillFull;
}
