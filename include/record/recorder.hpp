/**
 * @file recorder.hpp
 * @brief Ghi hình ra file MKV.
 */
#pragma once

#include <stdexcept>
#include <string>

#include <gst/gst.h>

/// Ổ ghi đang có vấn đề (đầy, chưa gắn...). Có thể tự hết, nên đáng để thử lại
struct StorageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// Nhánh ghi hình: queue -> splitmuxsink (MKV, 5 phút một file), không giải mã
class Recorder {
public:
    /**
     * @brief Tạo nhánh ghi hình để bỏ vào pipeline.
     *
     * Tên file là giờ bắt đầu ghi, ví dụ 2027-01-01_12-00-00.mkv. Không ghi đè file đã có.
     *
     * @param folder thư mục chứa file, chưa có thì tự tạo
     * @return hộp có pad "sink", nhận luồng nén của camera
     * @throw StorageError không tạo được thư mục, hoặc ổ còn dưới 200 MB
     * @throw std::runtime_error thiếu phần tử GStreamer
     */
    GstElement* createBin(const std::string& folder);
};
