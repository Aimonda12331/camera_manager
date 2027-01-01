// Rockchip: Orange Pi 3B (RK3566), Orange Pi 4 LTS (RK3399) và các board RK khác.
//   mppvideodec    : nhân Linux của hãng (Orange Pi OS...), cần cài plugin gstreamer-rockchip
//   v4l2slh26Xdec  : nhân Linux chính thức (Armbian mới...), cần GStreamer 1.20 trở lên

#include "backends.hpp"

namespace decode {
namespace {

class RockchipDecoder : public DecoderBackend {
public:
    std::string name() const override { return "rockchip"; }

    bool matches(const std::string& board) const override {
        return board.find("rockchip,") != std::string::npos;
    }

    std::vector<std::string> elements(Codec codec) const override {
        return {"mppvideodec", codec == Codec::H264 ? "v4l2slh264dec" : "v4l2slh265dec"};
    }
};

}  // namespace

std::unique_ptr<DecoderBackend> makeRockchip() { return std::make_unique<RockchipDecoder>(); }

}  // namespace decode
