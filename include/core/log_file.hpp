/**
 * @file log_file.hpp
 * @brief Giữ cho file log không lớn mãi.
 */
#pragma once

#include <cstdint>

/**
 * @brief Chuyển log cũ sang `<file>.1` khi file log quá lớn, rồi ghi tiếp vào file mới.
 *
 * Khi chạy nền, camera.sh chuyển log của chương trình vào một file. Bản `.1` cũ bị đè.
 * Log ra màn hình hay ra pipe thì không làm gì. Gọi đều đặn, mỗi phút một lần.
 *
 * @param maxBytes dung lượng tối đa của file log, tính bằng byte
 */
void rotateLogFile(std::int64_t maxBytes);
