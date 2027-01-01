// Giải mã bằng CPU (FFmpeg), chạy trên mọi máy: PC, hoặc dự phòng khi phần cứng không dùng được.
// Cần gói gstreamer1.0-libav.

#include "backends.hpp"

namespace decode {
namespace {

class CpuDecoder : public DecoderBackend {
public:
    std::string name() const override { return "cpu"; }

    bool matches(const std::string&) const override {
        return true;
    }

    std::vector<std::string> elements(Codec codec) const override {
        return {codec == Codec::H264 ? "avdec_h264" : "avdec_h265"};
    }
};

}  // namespace

std::unique_ptr<DecoderBackend> makeCpu() { return std::make_unique<CpuDecoder>(); }

}  // namespace decode
