// NVIDIA Jetson (Nano, TX2, Xavier...): khối NVDEC, thư viện có sẵn trong JetPack.
// Ảnh ra nằm trong bộ nhớ riêng của NVIDIA (memory:NVMM), CPU không đọc trực tiếp được.

#include "backends.hpp"

namespace decode {
namespace {

class JetsonDecoder : public DecoderBackend {
public:
    std::string name() const override { return "jetson"; }

    bool matches(const std::string& board) const override {
        return board.find("nvidia,") != std::string::npos;
    }

    std::vector<std::string> elements(Codec codec) const override {
        (void)codec;   // một phần tử lo cả H.264 lẫn H.265
        return {"nvv4l2decoder"};
    }
};

}  // namespace

std::unique_ptr<DecoderBackend> makeJetson() { return std::make_unique<JetsonDecoder>(); }

}  // namespace decode
