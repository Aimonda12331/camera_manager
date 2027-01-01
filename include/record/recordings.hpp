/**
 * @file recordings.hpp
 * @brief Tìm các file đã ghi.
 */
#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// Một file đã ghi. Giờ là giờ địa phương của máy, dạng 2027-01-01T12:00:00
struct Recording {
    std::string camera;     ///< Tên camera
    std::string file;       ///< Tên file, không kèm thư mục
    std::string start;      ///< Lấy từ tên file
    std::string end;        ///< Lần cuối file được ghi
    std::int64_t size;      ///< Tính bằng byte
    bool recording;         ///< Vừa được ghi trong 10 giây qua, có thể chưa đóng
};

/**
 * @brief Tên có đúng dạng Recorder đặt không, ví dụ 2027-01-01_12-00-00.mkv.
 *
 * Dùng để chặn người gọi API đọc file khác, nên phải kiểm tra trước khi ghép tên vào đường dẫn.
 */
bool isRecordingName(const std::string& file);

/// Giờ lọc hợp lệ: 2027-01-01, 2027-01-01T12:00 hoặc 2027-01-01T12:00:00
bool isTimeFilter(const std::string& text);

/**
 * @brief Các file của một camera có phần nằm trong khoảng from..to, cũ nhất đứng trước.
 * @param folder thư mục ghi hình, bên trong chia theo tên camera
 * @param camera tên camera
 * @param from để trống là không giới hạn. Phải qua isTimeFilter() trước
 * @param to để trống là không giới hạn. Chỉ ghi ngày thì gồm cả ngày đó
 * @return rỗng nếu camera chưa ghi lần nào
 */
std::vector<Recording> listRecordings(const std::string& folder, const std::string& camera,
                                      const std::string& from, const std::string& to);
