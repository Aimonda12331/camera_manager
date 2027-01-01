/**
 * @file retention.hpp
 * @brief Tự xóa bản ghi cũ.
 */
#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

/// Một file có thể bị xóa
struct VideoFile {
    std::string path;        ///< Đường dẫn đầy đủ
    std::time_t modified;    ///< Lần cuối file được ghi
    std::int64_t size;       ///< Tính bằng byte
};

/// Dung lượng của ổ ghi, tính bằng byte
struct DiskSpace {
    double total;            ///< 0 nếu không đọc được
    double free;             ///< Phần chương trình còn ghi được
};

/// Đọc dung lượng của ổ chứa thư mục này
DiskSpace readDisk(const std::string& folder);

/**
 * @brief Chọn các file cần xóa, cũ nhất trước. Không tự xóa.
 *
 * Một file bị chọn khi:
 * - quá maxDays ngày, chỉ xét khi giờ của máy tin được
 * - hoặc ổ dùng quá 90%, nhưng luôn chừa lại lượng bản ghi bằng 10% ổ. Nhờ vậy khi ổ đầy vì
 *   dữ liệu khác thì bản ghi không bị xóa sạch
 *
 * File có giờ sửa ở tương lai được coi là cũ nhất, vì chỉ có thể ghi trước khi đồng hồ bị lùi.
 *
 * @param files mọi bản ghi đang có
 * @param now giờ hiện tại
 * @param maxDays số ngày giữ bản ghi
 * @param disk dung lượng ổ hiện tại
 * @param clockOk giờ của máy có tin được không
 */
std::vector<VideoFile> selectOldVideos(std::vector<VideoFile> files, std::time_t now, int maxDays,
                                       DiskSpace disk, bool clockOk);

/// Tổng hợp mọi bản ghi đang có
struct RecordingUsage {
    double bytes;            ///< Tổng dung lượng
    std::time_t oldest;      ///< Lần cuối file cũ nhất được ghi, 0 nếu chưa có bản ghi
    std::time_t newest;      ///< Lần cuối file mới nhất được ghi, 0 nếu chưa có bản ghi
};

/// Cộng mọi bản ghi trong thư mục ghi hình, gồm cả của camera đã xóa
RecordingUsage readUsage(const std::string& folder);

/**
 * @brief Ước tính ổ chứa được bao nhiêu ngày bản ghi, theo tốc độ ghi từ trước tới nay.
 * @return 0 nếu chưa đủ dữ liệu để ước tính
 */
double estimateDays(const RecordingUsage& usage, DiskSpace disk);

/// Xóa file cũ. Giữ nguyên một đối tượng suốt lúc chạy, vì nó theo dõi việc máy bị chỉnh giờ
class Retention {
public:
    /**
     * @brief Tìm và xóa file cũ. Gọi đều đặn, khoảng mỗi phút một lần.
     * @param folder thư mục ghi hình, bên trong chia theo tên camera
     * @param maxDays số ngày giữ bản ghi
     */
    void cleanup(const std::string& folder, int maxDays);

private:
    void fixTimesAfterClockJump(std::vector<VideoFile>& files);

    bool clockOk_ = false;            ///< Giờ đã từng được đồng bộ từ lúc chạy
    bool diskWarned_ = false;         ///< Đã báo ổ đầy vì dữ liệu khác
    std::time_t startWall_ = 0;       ///< Giờ máy lúc gọi lần đầu
    std::time_t lastWall_ = 0;        ///< Giờ máy ở lần gọi trước
    std::int64_t lastSteady_ = 0;     ///< Giây, đồng hồ không bị chỉnh giờ
};
