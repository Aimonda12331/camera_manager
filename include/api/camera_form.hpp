/**
 * @file camera_form.hpp
 * @brief Kiểm tra thông tin camera do người dùng gửi lên.
 */
#pragma once

#include <map>
#include <string>

#include "core/camera_config.hpp"

/**
 * @brief Đổi form của `POST /api/cameras` thành CameraConfig.
 *
 * Tên các mục giống trong file YAML. Chặt hơn file YAML, vì dữ liệu đến từ bên ngoài:
 * tên camera được dùng làm tên thư mục ghi hình, nên không được chứa dấu `/` hay `..`.
 *
 * @throw std::runtime_error thiếu mục, sai giá trị hoặc có mục lạ, có nói rõ sai ở đâu
 */
CameraConfig parseCameraForm(const std::multimap<std::string, std::string>& form);
