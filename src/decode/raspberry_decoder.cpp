// Raspberry Pi. Khối giải mã khác nhau theo đời máy:
//   Pi 3 : H.264        Pi 4 : H.264 và H.265        Pi 5 : chỉ H.265
// Không có phần cứng cho codec đó thì phần tử không tồn tại, chương trình tự chuyển sang CPU.

#include "backends.hpp"

namespace decode {
namespace {

class RaspberryDecoder : public DecoderBackend {
public:
    std::string name() const override { return "raspberry"; }

    bool matches(const std::string& board) const override {
        return board.find("raspberrypi,") != std::string::npos;
    }

    std::vector<std::string> elements(Codec codec) const override {
        if (codec == Codec::H264) return {"v4l2h264dec"};
        return {"v4l2slh265dec", "v4l2h265dec"};
    }
};

}  // namespace

std::unique_ptr<DecoderBackend> makeRaspberry() { return std::make_unique<RaspberryDecoder>(); }

}  // namespace decode
