/**
 * @file recorder.hpp
 * @brief Ghi hình ra file MKV.
 */
#pragma once

#include <atomic>
#include <functional>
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
     * @brief Chuẩn bị thư mục ghi và kiểm tra ổ còn ghi được không.
     * @param folder thư mục chứa file, chưa có thì tự tạo
     * @throw StorageError không tạo được hoặc không ghi được vào thư mục, hoặc ổ còn dưới 200 MB
     */
    static void prepare(const std::string& folder);

    /**
     * @brief Tạo nhánh ghi hình để bỏ vào pipeline.
     *
     * Tên file là giờ bắt đầu ghi, ví dụ 2027-01-01_12-00-00.mkv. Không ghi đè file đã có.
     *
     * Ổ chậm quá 10 giây thì bỏ bớt hình cũ, không bắt camera và người xem trực tiếp phải chờ theo.
     *
     * @param pickFolder trả về thư mục cho file tiếp theo, chưa có thì tự tạo. Được hỏi lại ở mỗi file mới,
     *        từ thread của GStreamer. Ném StorageError nếu không có chỗ ghi
     * @param lastWrite được cập nhật (giờ của g_get_monotonic_time) mỗi khi có hình đi vào file.
     *        Phải sống lâu hơn pipeline
     * @return hộp có pad "sink", nhận luồng nén của camera
     * @throw StorageError xem prepare()
     * @throw std::runtime_error thiếu phần tử GStreamer
     */
    GstElement* createBin(const std::function<std::string()>& pickFolder, std::atomic<gint64>& lastWrite);
};
