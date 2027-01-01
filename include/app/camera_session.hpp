/**
 * @file camera_session.hpp
 * @brief Một phiên chạy của một camera: kết nối, ghi hình, tự kết nối lại.
 */
#pragma once

#include <atomic>
#include <string>
#include <thread>

#include <gst/gst.h>

#include "core/camera_config.hpp"

class RtspRestreamer;

/// Trạng thái của một camera
enum class CameraState {
    Connecting,   ///< Đang kết nối
    Online,       ///< Đang nhận và ghi hình
    Offline,      ///< Mất kết nối hoặc gặp lỗi
    AuthFailed,   ///< Sai tài khoản hoặc mật khẩu, không tự thử lại để camera không khóa tài khoản
    Stopping,     ///< Đang tắt dở, chờ đóng file
    Stopped       ///< Đã tắt
};

/// Tên trạng thái, ví dụ "Online"
const char* toString(CameraState s);

/// Tình trạng của một camera tại thời điểm hỏi
struct CameraStatus {
    std::string name;    ///< Tên camera
    CameraState state;   ///< Trạng thái lúc hỏi
    double fps;    ///< Số khung hình nhận được mỗi giây, 0 khi không Online
    double mbps;   ///< Tốc độ dữ liệu hình (megabit mỗi giây), 0 khi không Online
};

/// Một camera: có thread và pipeline riêng, nên camera hỏng không ảnh hưởng camera khác.
class CameraSession {
public:
    /**
     * @param cfg cấu hình của camera
     * @param live nơi phát hình cho người xem, phải sống lâu hơn CameraSession
     */
    CameraSession(const CameraConfig& cfg, RtspRestreamer& live) : cfg_(cfg), live_(live) {}

    /// Báo dừng rồi chờ thread kết thúc, gồm cả việc đóng file đang ghi
    ~CameraSession();

    CameraSession(const CameraSession&) = delete;
    CameraSession& operator=(const CameraSession&) = delete;

    /// Bắt đầu chạy trong thread riêng. Chỉ gọi một lần
    void start();

    /// Chỉ báo dừng rồi trả về ngay, destructor mới chờ thread kết thúc
    void requestStop() { stop_ = true; }

    /// Đã thôi hẳn, không tự thử lại nữa (ví dụ sai mật khẩu)
    bool finished() const { return finished_; }

    /// Trạng thái hiện tại
    CameraState state() const { return state_; }

    /// Trạng thái kèm số đo hiện tại
    CameraStatus status() const { return {cfg_.name, state_, fps_, mbps_}; }

private:
    void run();                  ///< Kết nối, lỗi thì chờ rồi kết nối lại
    void runOnce();              ///< Một lần kết nối, tới khi lỗi hoặc dừng
    bool handleMessage(GstMessage* msg);   ///< Trả về false khi kết nối đã hỏng
    void setState(CameraState s);

    CameraConfig cfg_;
    RtspRestreamer& live_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> finished_{false};
    std::atomic<CameraState> state_{CameraState::Offline};
    std::atomic<double> fps_{0.0};       ///< Đo mỗi 5 giây, 0 khi không Online
    std::atomic<double> mbps_{0.0};
    int failures_ = 0;           ///< Số lần lỗi liên tiếp
    std::thread thread_;
};
