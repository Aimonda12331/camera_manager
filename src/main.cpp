// Chạy: ./camera_manager [file cấu hình]     mặc định: config/camera_IP.yaml
//       ./camera_manager --add-user TEN    thêm tài khoản API, hoặc đổi mật khẩu

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <exception>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include <fcntl.h>
#include <gst/gst.h>
#include <sys/file.h>    // flock
#include <unistd.h>      // getpass

#include "api/auth.hpp"
#include "app/camera_manager.hpp"
#include "core/config_loader.hpp"
#include "core/log_file.hpp"
#include "core/logger.hpp"
#include "record/keep_days.hpp"
#include "record/retention.hpp"
#include "api/http_server.hpp"
#include "stream/rtsp_restreamer.hpp"

static const char* const kUsersFile = "config/users.txt";

// Hàm xử lý tín hiệu chỉ được dùng atomic loại không khóa
static std::atomic<bool> g_stop{false};
static_assert(ATOMIC_BOOL_LOCK_FREE == 2, "atomic<bool> phải không khóa");
static void onSignal(int) { g_stop = true; }

// ./camera_manager --add-user TEN: hỏi mật khẩu rồi lưu, không chạy camera
static int addUser(const std::string& user) {
    try {
        const std::string password = getpass("Mật khẩu: ");       // không hiện chữ khi gõ
        if (password != getpass("Nhập lại: ")) throw std::runtime_error("hai lần nhập không giống nhau");
        Auth::saveUser(kUsersFile, user, password);
        logInfo("đã lưu tài khoản " + user);
        return 0;
    } catch (const std::exception& e) {
        logError(e.what());
        return 1;
    }
}

// Khóa được giữ tới khi chương trình thoát, kể cả khi bị crash. Hai bản chạy cùng lúc sẽ tranh camera và ổ ghi
static void allowOnlyOneInstance() {
    const int fd = open("camera_manager.lock", O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd < 0) return logError("không tạo được camera_manager.lock, bỏ qua kiểm tra chạy trùng");
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) throw std::runtime_error("chương trình đang chạy rồi");
}

// Không mở được cổng thì vẫn phải ghi hình, nên chỉ báo lỗi
static void startServer(const std::string& name, const std::function<void()>& start) {
    try {
        start();
    } catch (const std::exception& e) {
        logError(name + " không dùng được, vẫn tiếp tục ghi hình: " + e.what());
    }
}

// Ổ ghi bị treo thì việc đóng file có thể không bao giờ xong. Quá hạn thì thoát luôn, các camera
// khác đã đóng file từ trước. Ngắn hơn STOP_TIMEOUT trong camera.sh để script không báo lỗi oan
static void exitIfStuck() {
    while (!g_stop) std::this_thread::sleep_for(std::chrono::milliseconds(200));
    std::this_thread::sleep_for(std::chrono::seconds(25));
    std::thread([] { logError("dừng quá lâu, thoát luôn"); }).detach();    // ghi log cũng có thể bị treo
    std::this_thread::sleep_for(std::chrono::seconds(1));
    std::_Exit(1);
}

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--add-user") return addUser(argv[2]);

    gst_init(&argc, &argv);
    std::signal(SIGINT, onSignal);     // Ctrl+C
    std::signal(SIGTERM, onSignal);    // systemd dừng chương trình

    try {
        allowOnlyOneInstance();
        std::thread(exitIfStuck).detach();
        Auth auth(kUsersFile);
        if (!auth.hasUsers())
            logError("API chưa có tài khoản nào nên chưa ai dùng được, tạo bằng: camera_manager --add-user TEN");

        RtspRestreamer live([&auth](const std::string& token) { return auth.check(token); });
        const std::string config = argc > 1 ? argv[1] : "config/camera_IP.yaml";
        CameraManager manager(loadCameras(config), live, config);
        manager.start();
        startServer("xem trực tiếp", [&live] { live.start(8554); });

        KeepDays keepDays("config/keep_days.txt");
        HttpServer api(manager, auth, keepDays, "recordings");
        // Mặc định mở cho cả mạng. Chỉ dùng qua web thì đặt CAM_API_BIND=127.0.0.1 để máy khác không gọi thẳng được
        const char* bind = std::getenv("CAM_API_BIND");
        const std::string address = bind && *bind ? bind : "0.0.0.0";
        startServer("API", [&] { api.start(8080, address); });

        Retention retention;
        auto nextCleanup = std::chrono::steady_clock::now();
        auto nextStatus = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!g_stop) {
            if (std::chrono::steady_clock::now() >= nextCleanup) {
                retention.cleanup("recordings", keepDays.get());
                rotateLogFile(10 * 1024 * 1024);          // giữ tối đa khoảng 20 MB log
                nextCleanup = std::chrono::steady_clock::now() + std::chrono::minutes(1);
            }
            // In tạm ra log để thử, có HttpServer rồi thì bỏ
            if (std::chrono::steady_clock::now() >= nextStatus) {
                for (const auto& s : manager.status())
                    logInfo(s.name + " | " + toString(s.state) + " | " + std::to_string(s.fps) + " fps");
                nextStatus = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        logInfo("đang dừng...");
        manager.requestStop();    // mọi camera bắt đầu đóng file ngay, không phải chờ lệnh API đang chạy dở
        api.stop();
        manager.stop();   // đóng file ghi trước, vì quan trọng hơn người xem
        live.stop();
    } catch (const std::exception& e) {
        logError(e.what());
        return 1;
    }
    logInfo("đã dừng hẳn");
    return 0;
}
