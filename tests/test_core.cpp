#include <iostream>

#include "core/backoff.hpp"
#include "core/config_loader.hpp"
#include "core/logger.hpp"

static int g_failed = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cerr << "SAI dòng " << __LINE__ << ": " #cond "\n"; ++g_failed; } } while (0)

int main(int argc, char** argv) {
    if (argc != 2) return 2;

    CHECK(maskUrl("lỗi rtsp://u:p@ss@h:554/x") == "lỗi rtsp://***@h:554/x");
    CHECK(maskUrl("rtsp://h:554/x") == "rtsp://h:554/x");

    // Tên có ký tự xuống dòng không được tạo ra dòng log mới, chữ tiếng Việt giữ nguyên
    CHECK(oneLine("bật\nx\r\x1b[31m") == "bật x  [31m");

    // Số lần lỗi rất lớn cũng không được tràn số thành âm
    for (int failures : {1, 5, 32, 1000}) CHECK(reconnectDelay(failures).count() > 0);

    // Bị từ chối đăng nhập: mật khẩu từng dùng được thì thử lại sớm hai lần, còn lại thì rất thưa
    CHECK(authRetryDelay(true, 1).count() == 1 && authRetryDelay(true, 2).count() == 1);
    CHECK(authRetryDelay(true, 3).count() == 30 && authRetryDelay(false, 1).count() == 30);

    const auto cams = loadCameras(argv[1]);
    CHECK(cams.size() == 2);
    CHECK(cams.at(0).codec == Codec::H265);
    CHECK(cams.at(0).password == "p@ss");
    CHECK(cams.at(0).latencyMs == 200);
    CHECK(cams.at(1).type == SourceType::USB);

    bool thrown = false;
    try { loadCameras("khong_ton_tai.yaml"); } catch (const std::exception&) { thrown = true; }
    CHECK(thrown);

    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
