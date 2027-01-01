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

/**
 * @brief Thời gian chờ sau khi camera từ chối đăng nhập: 30 phút, để camera không khóa tài khoản.
 *
 * Mật khẩu từng dùng được thì hai lần đầu chỉ chờ 1 phút, vì camera đang khởi động lại
 * hoặc đang quá tải cũng có thể từ chối nhầm.
 *
 * @param worked mật khẩu này từng đăng nhập được
 * @param failures số lần bị từ chối liên tiếp, bắt đầu từ 1
 */
std::chrono::minutes authRetryDelay(bool worked, int failures);
