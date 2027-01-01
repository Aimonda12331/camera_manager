/**
 * @file camera_config.hpp
 * @brief Cấu hình của một camera.
 */
#pragma once

#include <string>

#include "core/codec.hpp"

/// Loại camera
enum class SourceType {
    RTSP,   ///< Camera IP
    USB     ///< Camera cắm vào máy
};

/// Một mục trong danh sách `cameras` của file YAML. Mục nào không ghi thì giữ giá trị mặc định ở đây
struct CameraConfig {
    std::string name;                     ///< Không được trùng, cũng là tên thư mục ghi hình
    bool enabled = true;                  ///< Có tự chạy khi mở chương trình không
    SourceType type = SourceType::RTSP;   ///< Quyết định nhóm mục nào bên dưới được dùng

    /// @name Dùng khi type = RTSP
    /// @{
    std::string url;         ///< Không chứa tài khoản, ví dụ rtsp://192.168.1.10:554/stream1
    std::string user;        ///< Để riêng, vì mật khẩu có ký tự như @@ làm URL bị đọc sai
    std::string password;    ///< Mật khẩu của camera, không được ghi ra log
    Codec codec = Codec::H264;   ///< Phải đúng với chuẩn nén camera đang phát
    int latencyMs = 200;     ///< Bộ đệm chống giật, tính bằng mili giây
    /// @}

    /// @name Dùng khi type = USB
    /// Camera phải hỗ trợ MJPEG ở đúng khổ hình và fps này.
    /// @{
    std::string device = "/dev/video0";   ///< File thiết bị của camera
    int width = 1280, height = 720, fps = 30;
    /// @}
};
