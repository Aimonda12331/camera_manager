// Chạy model bằng ONNX Runtime

#include "ai/engine.hpp"

#include <stdexcept>

namespace {

class CpuEngine : public Engine {
public:
    std::string name() const override { return "cpu"; }
    void load(const std::string& /*modelPath*/) override {
        throw std::runtime_error("CpuEngine::load: chưa làm");
    }
};

}  // namespace

std::unique_ptr<Engine> makeCpuEngine() { return std::make_unique<CpuEngine>(); }
