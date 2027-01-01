/**
 * @file backoff.hpp
 * @brief Giãn dần thời gian giữa các lần kết nối lại.
 */
#pragma once

#include <chrono>

/**
 * @brief Thời gian chờ trước khi kết nối lại: 1, 2, 4, 8, 16, rồi 30 giây.
 *
 * Có cộng ngẫu nhiên tối đa 0,5 giây, để nhiều camera không kết nối lại cùng một lúc.
 *
 * @param failures số lần lỗi liên tiếp, bắt đầu từ 1
 */
std::chrono::milliseconds reconnectDelay(int failures);
