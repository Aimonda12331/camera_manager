/**
 * @file logger.hpp
 * @brief Ghi log có ngày giờ, tự che mật khẩu.
 */
#pragma once

#include <string>

/// Đổi `rtsp://user:pass@host` thành `rtsp://***@host`
std::string maskUrl(const std::string& text);

/// Đổi ký tự điều khiển (xuống dòng, mã màu terminal...) thành dấu cách, để người ngoài không chèn được dòng log giả
std::string oneLine(std::string text);

/// @name Ghi log
/// Mọi log đi qua hai hàm này để mật khẩu trong URL luôn được che. Gọi được từ nhiều thread.
/// @{
void logInfo(const std::string& msg);    ///< Ghi ra stdout
void logError(const std::string& msg);   ///< Ghi ra stderr
/// @}
