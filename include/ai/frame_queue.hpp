/**
 * @file frame_queue.hpp
 * @brief Chuyển frame từ nhánh giải mã sang nhánh AI.
 */
#pragma once

#include <gst/gst.h>

/**
 * @brief Chỉ giữ frame mới nhất: frame mới ghi đè frame cũ, nên GPU quá tải thì độ trễ không tăng.
 *
 * @note Mới có khung: cả hai hàm hiện đều ném std::runtime_error.
 */
class FrameQueue {
public:
    /// Đưa frame mới vào, thay cho frame cũ chưa kịp lấy
    void push(GstSample* sample);

    /// Lấy frame mới nhất
    GstSample* pop();
};
