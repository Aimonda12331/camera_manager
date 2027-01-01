// Nhiều thread cùng bật/tắt một camera. Địa chỉ camera không có thật nên không cần camera hay mạng.
#include <chrono>
#include <iostream>
#include <map>
#include <sstream>
#include <thread>
#include <vector>

#include <gst/gst.h>

#include "app/camera_manager.hpp"
#include "stream/rtsp_restreamer.hpp"

static int g_failed = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cerr << "SAI dòng " << __LINE__ << ": " #cond "\n"; ++g_failed; } } while (0)

static bool endsWith(const std::string& text, const std::string& tail) {
    return text.size() >= tail.size() && text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

// Một phiên luôn báo Offline trước khi Connecting lần nữa. Hai Connecting liền nhau là hai phiên chồng nhau
static int countOverlaps(const std::string& log, const std::string& camera, int& sessions) {
    std::istringstream in(log);
    std::string line;
    bool open = false;
    int overlaps = 0;
    while (std::getline(in, line)) {
        if (endsWith(line, " " + camera + ": Connecting")) {
            if (open) ++overlaps;
            open = true;
            ++sessions;
        } else if (endsWith(line, " " + camera + ": Offline")) {
            open = false;
        }
    }
    return overlaps;
}

int main(int argc, char** argv) {
    gst_init(&argc, &argv);
    std::ostringstream log;
    std::streambuf* screen = std::cout.rdbuf(log.rdbuf());      // giữ log lại để kiểm tra

    CameraConfig cfg;
    cfg.name = "cam_thu";
    cfg.url = "rtsp://127.0.0.1:1/khong_co";
    {
        RtspRestreamer live([](const std::string&) { return false; });
        CameraManager manager({cfg}, live);
        manager.start("khong_co");
        CHECK(manager.status().at(0).state == CameraState::Stopped);

        std::vector<std::thread> threads;
        for (int t = 0; t < 4; ++t)
            threads.emplace_back([&manager, t] {
                for (int i = 0; i < 8; ++i) {
                    if ((t + i) % 2) manager.start("cam_thu");
                    else manager.stop("cam_thu");
                    std::this_thread::sleep_for(std::chrono::milliseconds(20 * t + 10));
                }
            });
        for (auto& t : threads) t.join();

        manager.start("cam_thu");
        CHECK(manager.status().at(0).state != CameraState::Stopped);
        manager.stop("cam_thu");
        CHECK(manager.status().at(0).state == CameraState::Stopped);

        // Dừng ghi: được nhớ khi camera tắt rồi bật lại, tới khi cho ghi trở lại
        CHECK(manager.setRecording("khong_co", false) == CommandResult::NotFound);
        CHECK(manager.status().at(0).recording);
        CHECK(manager.setRecording("cam_thu", false) == CommandResult::Ok);
        CHECK(!manager.status().at(0).recording);
        manager.start("cam_thu");
        CHECK(!manager.status().at(0).recording);
        CHECK(manager.setRecording("cam_thu", true) == CommandResult::Ok);
        CHECK(manager.status().at(0).recording);
        CHECK(manager.setRecording("cam_thu", false) == CommandResult::Ok);
    }
    std::cout.rdbuf(screen);

    int sessions = 0;
    const int overlaps = countOverlaps(log.str(), "cam_thu", sessions);
    std::cout << sessions << " lần kết nối, " << overlaps << " lần chồng nhau\n";
    CHECK(sessions >= 2);
    CHECK(overlaps == 0);

    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
