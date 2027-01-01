// Thêm, xóa camera: kiểm tra form, sửa file cấu hình, và gọi từ nhiều thread. Không cần camera hay mạng.
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <thread>
#include <vector>

#include <gst/gst.h>

#include "api/camera_form.hpp"
#include "app/camera_manager.hpp"
#include "core/config_loader.hpp"
#include "stream/rtsp_restreamer.hpp"

static int g_failed = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cerr << "SAI dòng " << __LINE__ << ": " #cond "\n"; ++g_failed; } } while (0)

using Form = std::multimap<std::string, std::string>;

static bool refused(const Form& form) {
    try { parseCameraForm(form); } catch (const std::exception&) { return true; }
    return false;
}

static std::string readAll(const std::string& path) {
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

static void writeAll(const std::string& path, const std::string& text) { std::ofstream(path) << text; }

static const std::string kUrl = "rtsp://127.0.0.1:1/x";

static void testForm() {
    const CameraConfig c = parseCameraForm({{"name", "cam-2_a"}, {"url", "rtsp://10.0.0.1:554/s?x=1"}, {"codec", "h265"},
                                            {"user", "a"}, {"password", "p@ :\"'#"}, {"latency_ms", "0"}, {"enabled", "false"}});
    CHECK(c.name == "cam-2_a" && c.codec == Codec::H265 && c.password == "p@ :\"'#" && c.latencyMs == 0 && !c.enabled);
    const CameraConfig usb = parseCameraForm({{"name", "u"}, {"type", "usb"}, {"fps", "15"}});
    CHECK(usb.type == SourceType::USB && usb.device == "/dev/video0" && usb.fps == 15 && usb.width == 1280);

    for (const char* name : {"", ".", "..", "../x", "a/b", "a b", "ca\nm", "máy", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"})
        CHECK(refused({{"name", name}, {"url", kUrl}}));
    for (const char* url : {"", "http://h/x", "rtsp://", "rtsp:///x", "rtsp://u:p@h/x", "rtsp://u:p/w@h/x", "rtsp://h/ x", "rtsp://h/\nx"})
        CHECK(refused({{"name", "a"}, {"url", url}}));
    for (const char* ms : {"", "-1", "5001", "1x", "99999999999999999999"})
        CHECK(refused({{"name", "a"}, {"url", kUrl}, {"latency_ms", ms}}));
    CHECK(refused({{"name", "a"}, {"url", kUrl}, {"codec", "mjpeg"}}));
    CHECK(refused({{"name", "a"}, {"url", kUrl}, {"enabled", "1"}}));
    CHECK(refused({{"name", "a"}, {"url", kUrl}, {"latency", "100"}}));        // gõ sai tên mục
    CHECK(refused({{"name", "a"}, {"type", "usb"}, {"url", kUrl}}));
    CHECK(refused({{"name", "a"}, {"type", "usb"}, {"device", "/dev/../etc/passwd"}}));
}

static void testFile(const std::string& path) {
    const std::string original = "cameras:   # ghi chú\n  - name: cu\n    url: rtsp://10.0.0.1/a\n    password: 0123\n";
    writeAll(path, original);

    // Các mật khẩu dễ bị YAML hiểu sai phải đọc lại đúng từng ký tự
    const std::vector<std::string> passwords = {"null", "~", "true", "0123", "a: b #c", "\"\\'", "  ", "mật khẩu", "- x", "", "{[&*!%@`"};
    for (size_t i = 0; i < passwords.size(); ++i) {
        CameraConfig c;
        c.name = "cam_" + std::to_string(i);
        c.url = kUrl;
        c.password = passwords[i];
        c.codec = i % 2 ? Codec::H265 : Codec::H264;
        c.enabled = i % 3 != 0;
        CHECK(addCameraToFile(path, c));
        CHECK(!addCameraToFile(path, c));
    }
    CameraConfig usb;
    usb.name = "usb";
    usb.type = SourceType::USB;
    usb.device = "/dev/video3";
    usb.fps = 15;
    CHECK(addCameraToFile(path, usb));

    auto cams = loadCameras(path);
    CHECK(cams.size() == passwords.size() + 2);
    CHECK(cams.at(0).name == "cu" && cams.at(0).password == "0123");
    for (size_t i = 0; i < passwords.size(); ++i) {
        const CameraConfig& c = cams.at(i + 1);
        CHECK(c.password == passwords[i] && c.url == kUrl && c.enabled == (i % 3 != 0));
        CHECK(c.codec == (i % 2 ? Codec::H265 : Codec::H264));
    }
    CHECK(cams.back().device == "/dev/video3" && cams.back().fps == 15);
    CHECK(readAll(path + ".bak") == original);           // bản sao lưu là bản đầu tiên, còn nguyên ghi chú

    for (const auto& c : cams) removeCameraFromFile(path, c.name);
    CHECK(loadCameras(path).empty());                    // xóa hết thì lần sau chương trình vẫn chạy được

    writeAll(path, "cameras: [hỏng");                    // file hỏng thì báo lỗi, không được ghi đè
    bool thrown = false;
    try { addCameraToFile(path, usb); } catch (const std::exception&) { thrown = true; }
    CHECK(thrown && readAll(path) == "cameras: [hỏng");
}

static CameraConfig fakeCamera(const std::string& name) {
    CameraConfig c;
    c.name = name;
    c.url = kUrl;
    return c;
}

static void testManager(const std::string& path) {
    writeAll(path, "cameras: []\n");
    RtspRestreamer live([](const std::string&) { return false; });
    CameraManager manager(loadCameras(path), live, path);

    CHECK(manager.add(fakeCamera("a")) == CommandResult::Ok);
    CHECK(manager.add(fakeCamera("a")) == CommandResult::Exists);
    CHECK(manager.status().size() == 1 && manager.status().at(0).state != CameraState::Stopped);
    CHECK(manager.remove("khong_co") == CommandResult::NotFound);

    // Vừa sửa tay file, chưa chạy lại chương trình: phần sửa tay phải còn sau khi thêm và xóa
    removeCameraFromFile(path, "a");
    addCameraToFile(path, fakeCamera("sua_tay"));
    CHECK(manager.add(fakeCamera("b")) == CommandResult::Ok);
    CHECK(manager.remove("a") == CommandResult::Ok);
    CHECK(loadCameras(path).size() == 2 && loadCameras(path).at(0).name == "sua_tay");
    CHECK(manager.add(fakeCamera("sua_tay")) == CommandResult::Exists);

    // Không lưu được thì camera vẫn còn và phải chạy tiếp
    const std::string good = readAll(path);
    writeAll(path, "hỏng: [");
    bool thrown = false;
    try { manager.remove("b"); } catch (const std::exception&) { thrown = true; }
    CHECK(thrown && manager.status().size() == 1 && manager.status().at(0).state != CameraState::Stopped);
    thrown = false;
    try { manager.add(fakeCamera("c")); } catch (const std::exception&) { thrown = true; }
    CHECK(thrown && manager.status().size() == 1);
    writeAll(path, good);

    // Nhiều thread cùng thêm, xóa, bật, tắt một camera
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&manager, t] {
            for (int i = 0; i < 10; ++i) {
                switch ((t + i) % 4) {
                    case 0: manager.add(fakeCamera("x")); break;
                    case 1: manager.remove("x"); break;
                    case 2: manager.start("x"); break;
                    case 3: manager.stop("x"); break;
                }
                manager.status();
                std::this_thread::sleep_for(std::chrono::milliseconds(5 * t + 5));
            }
        });
    for (auto& t : threads) t.join();

    manager.remove("x");
    CHECK(manager.start("x") == CommandResult::NotFound);
    CHECK(manager.status().size() == 1 && loadCameras(path).size() == 2);      // còn b, trong file thêm sua_tay
    CHECK(manager.add(fakeCamera("x")) == CommandResult::Ok);                   // xóa xong thêm lại được
    CHECK(manager.status().size() == 2);
}

int main(int argc, char** argv) {
    gst_init(&argc, &argv);
    const std::string path = "test_edit_camera.yaml";
    std::remove((path + ".bak").c_str());
    try {
        testForm();
        testFile(path);
        testManager(path);
    } catch (const std::exception& e) {
        std::cerr << "lỗi ngoài dự kiến: " << e.what() << "\n";
        ++g_failed;
    }
    std::remove(path.c_str());
    std::remove((path + ".bak").c_str());
    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
