/**
 * @file local_time.hpp
 * @brief Đổi thời gian sang chuỗi.
 */
#pragma once

#include <ctime>
#include <string>

/**
 * @brief Đổi sang giờ địa phương. Gọi được từ nhiều thread.
 * @param time thời điểm cần đổi
 * @param format mẫu của strftime, ví dụ "%Y-%m-%d %H:%M:%S"
 */
std::string formatLocalTime(std::time_t time, const char* format);
