/**
 * @file config_loader.hpp
 * @brief Đọc và sửa file cấu hình camera.
 */
#pragma once

#include <string>
#include <vector>

#include "core/camera_config.hpp"

/**
 * @brief Đổi "rtsp", "usb" sang SourceType.
 * @throw std::runtime_error chữ khác
 */
SourceType parseSourceType(const std::string& s);

/**
 * @brief Đổi "h264", "h265" sang Codec.
 * @throw std::runtime_error chữ khác
 */
Codec parseCodec(const std::string& s);

/**
 * @brief Đọc danh sách camera từ file YAML.
 * @param path đường dẫn file, ví dụ config/camera_IP.yaml
 * @return các camera theo thứ tự trong file, gồm cả camera có `enabled: false`. Có thể rỗng
 * @throw std::runtime_error không đọc được file hoặc nội dung sai, có nói rõ sai ở đâu
 */
std::vector<CameraConfig> loadCameras(const std::string& path);

/**
 * @brief Thêm một camera vào cuối file YAML.
 *
 * Đọc lại file trước khi sửa, nên phần vừa sửa tay vẫn được giữ. Các dòng ghi chú thì mất,
 * vì vậy lần đầu sửa sẽ giữ bản cũ ở `<path>.bak`. Không gọi từ hai thread cùng lúc.
 *
 * @return false nếu trong file đã có camera tên này, khi đó file giữ nguyên
 * @throw std::runtime_error không đọc hoặc không ghi được, khi đó file giữ nguyên
 */
bool addCameraToFile(const std::string& path, const CameraConfig& camera);

/**
 * @brief Xóa một camera khỏi file YAML. Không có camera này thì file giữ nguyên.
 *
 * Cách ghi và lỗi ném ra giống addCameraToFile().
 */
void removeCameraFromFile(const std::string& path, const std::string& name);
