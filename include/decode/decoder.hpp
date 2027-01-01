/**
 * @file decoder.hpp
 * @brief Chọn bộ giải mã theo máy đang chạy.
 *
 * Bên ngoài chỉ cần gọi decode::createDecoder(), không cần biết đang ở Jetson, Orange Pi,
 * Raspberry Pi hay PC.
 *
 * @note Chương trình chính chưa dùng tới: ghi hình và xem trực tiếp không giải mã. Phần này dành cho AI.
 */
#pragma once

#include <memory>
#include <string>
#include <vector>

#include <gst/gst.h>

#include "core/codec.hpp"

/// Giải mã H.264/H.265 bằng phần cứng của từng loại máy
namespace decode {

/// Giao diện chung: mỗi loại phần cứng là một lớp con, nằm trong một file ở src/decode/
class DecoderBackend {
public:
    virtual ~DecoderBackend() = default;

    /// Tên phần cứng: jetson, rockchip, raspberry hoặc cpu
    virtual std::string name() const = 0;

    /**
     * @brief Máy này có phải loại phần cứng của mình không?
     * @param board tên máy do nhân Linux cho biết, ví dụ "nvidia,jetson-nano nvidia,tegra210"
     */
    virtual bool matches(const std::string& board) const = 0;

    /// Tên các phần tử GStreamer giải mã được codec này, cái nên dùng đứng trước
    virtual std::vector<std::string> elements(Codec codec) const = 0;
};

/// Tên máy. Rỗng nếu là PC (PC không có thông tin này)
std::string boardName();

/// Các backend hợp với máy, theo thứ tự thử. CPU luôn đứng cuối để dự phòng
std::vector<std::unique_ptr<DecoderBackend>> backendsFor(const std::string& board);

/**
 * @brief Tạo bộ giải mã đầu tiên dùng được.
 *
 * Ép dùng một loại để thử: chạy với biến môi trường `CAM_DECODER=cpu`
 * (hoặc jetson, rockchip, raspberry).
 *
 * @param codec chuẩn nén của luồng cần giải mã
 * @return phần tử GStreamer chưa thuộc pipeline nào, bên gọi phải bỏ vào pipeline
 * @throw std::runtime_error không có bộ giải mã nào dùng được
 */
GstElement* createDecoder(Codec codec);

}  // namespace decode
