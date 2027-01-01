/**
 * @file engine.hpp
 * @brief Giao diện chung để chạy model AI trên nhiều loại board.
 */
#pragma once

#include <memory>
#include <string>

/**
 * @brief Bộ chạy model. Mỗi loại board là một lớp con, nằm trong file `<board>_engine.cpp`.
 *
 * @note Mới có khung: load() của mọi lớp con hiện đều ném std::runtime_error.
 */
class Engine {
public:
    virtual ~Engine() = default;

    /// Tên bộ chạy, ví dụ "jetson"
    virtual std::string name() const = 0;

    /**
     * @brief Nạp model.
     * @param modelPath đường dẫn file model
     */
    virtual void load(const std::string& modelPath) = 0;
};

std::unique_ptr<Engine> makeJetsonEngine();     ///< Dùng TensorRT
std::unique_ptr<Engine> makeRockchipEngine();   ///< Dùng RKNN
std::unique_ptr<Engine> makeCpuEngine();        ///< Dùng ONNX Runtime
