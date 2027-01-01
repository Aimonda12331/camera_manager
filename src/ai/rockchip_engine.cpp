// Chạy model bằng RKNN

#include "ai/engine.hpp"

#include <stdexcept>

namespace {

class RockchipEngine : public Engine {
public:
    std::string name() const override { return "rockchip"; }
    void load(const std::string& /*modelPath*/) override {
        throw std::runtime_error("RockchipEngine::load: chưa làm");
    }
};

}  // namespace

std::unique_ptr<Engine> makeRockchipEngine() { return std::make_unique<RockchipEngine>(); }
