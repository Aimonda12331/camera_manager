/**
 * @file camera_source.hpp
 * @brief Nguồn hình từ camera IP hoặc USB.
 */
#pragma once

#include <gst/gst.h>

#include "core/camera_config.hpp"

/**
 * @brief Nhận hình từ một camera.
 *
 * Đầu ra "src" của bin() là H.264/H.265 còn nén, chưa giải mã, để ghi hình không tốn công giải mã.
 * Chỉ nhánh AI mới dùng decode::createDecoder().
 *
 * Camera USB gửi MJPEG nên được nén lại thành H.264 bằng phần cứng Jetson.
 */
class CameraSource {
public:
    /**
     * @param cfg cấu hình của camera
     * @throw std::runtime_error thiếu phần tử GStreamer hoặc không nối được chúng
     */
    explicit CameraSource(const CameraConfig& cfg);
    ~CameraSource();

    CameraSource(const CameraSource&) = delete;
    CameraSource& operator=(const CameraSource&) = delete;

    /// Hộp chứa các phần tử nhận hình, để bỏ vào pipeline. CameraSource vẫn giữ một phần sở hữu
    GstElement* bin() const { return bin_; }

private:
    void buildRtsp(const CameraConfig& cfg);
    void buildUsb(const CameraConfig& cfg);
    static void onPadAdded(GstElement* src, GstPad* pad, gpointer self);   ///< rtspsrc vừa có luồng mới

    GstElement* bin_ = nullptr;
    GstElement* depay_ = nullptr;   ///< Nơi nối rtspsrc vào, chỉ có với camera RTSP
};
