#pragma once

// Chỉ dùng bên trong src/decode/. Thêm phần cứng mới:
//   1. viết file xxx_decoder.cpp   2. khai báo ở đây
//   3. thêm vào backendsFor() trong decoder.cpp   4. thêm vào CMakeLists.txt

#include "decode/decoder.hpp"

namespace decode {

std::unique_ptr<DecoderBackend> makeJetson();
std::unique_ptr<DecoderBackend> makeRockchip();
std::unique_ptr<DecoderBackend> makeRaspberry();
std::unique_ptr<DecoderBackend> makeCpu();

}  // namespace decode
