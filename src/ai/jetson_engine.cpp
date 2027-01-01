// Chạy model bằng TensorRT

#include "ai/engine.hpp"

#include <stdexcept>

namespace {

class JetsonEngine : public Engine {
public:
    std::string name() const override { return "jetson"; }
    void load(const std::string& /*modelPath*/) override {
        throw std::runtime_error("JetsonEngine::load: chưa làm");
    }
};

}  // namespace

std::unique_ptr<Engine> makeJetsonEngine() { return std::make_unique<JetsonEngine>(); }
