/**
 * @file camera_session.hpp
 * @brief Một phiên chạy của một camera: kết nối, ghi hình, tự kết nối lại.
 */
#pragma once

#include <atomic>
#include <functional>
#include <chrono>
#include <string>
#include <thread>

#include <gst/gst.h>

#include "core/camera_config.hpp"

class RtspRestreamer;

/// Trạng thái của một camera
enum class CameraState {
    Connecting,   ///< Đang kết nối
    Online,       ///< Đang nhận hình
    Offline,      ///< Mất kết nối hoặc gặp lỗi
    AuthFailed,   ///< Sai tài khoản hoặc mật khẩu. Thử lại rất thưa để camera không khóa tài khoản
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
    bool recording;   ///< false khi người dùng đã cho dừng ghi, lúc đó vẫn xem trực tiếp được
    bool writing;     ///< Đang thật sự ghi. recording là true mà Online vẫn không ghi thì ổ ghi có vấn đề
};

/// Trả về thư mục ghi hình chung cho file tiếp theo, bên trong chia theo tên camera. Xem DiskFinder::pick()
using PickFolder = std::function<std::string()>;

/// Một camera: có thread và pipeline riêng, nên camera hỏng không ảnh hưởng camera khác.
class CameraSession {
public:
    /**
     * @param cfg cấu hình của camera
     * @param live nơi phát hình cho người xem, phải sống lâu hơn CameraSession
     * @param pickFolder được gọi từ thread của camera, mỗi khi mở file mới
     * @param recording có ghi hình ngay từ đầu không
     */
    CameraSession(const CameraConfig& cfg, RtspRestreamer& live, const PickFolder& pickFolder, bool recording = true)
        : cfg_(cfg), live_(live), pickFolder_(pickFolder), recording_(recording) {}

    /// Báo dừng rồi chờ thread kết thúc, gồm cả việc đóng file đang ghi
    ~CameraSession();

    CameraSession(const CameraSession&) = delete;
    CameraSession& operator=(const CameraSession&) = delete;

    /// Bắt đầu chạy trong thread riêng. Chỉ gọi một lần
    void start();

    /// Chỉ báo dừng rồi trả về ngay, destructor mới chờ thread kết thúc
    void requestStop() { stop_ = true; }

    /// Cho ghi hoặc dừng ghi. Trả về ngay, sau đó camera đóng file và kết nối lại, mất hình vài giây
    void setRecording(bool on) { recording_ = on; }

    /// Còn file đang mở hoặc sắp mở
    bool writing() const { return writing_; }

    /// Đang chờ kết nối lại thì thử ngay, không chờ nữa
    void retryNow() { retryNow_ = true; }

    /// Đã thôi hẳn, không tự thử lại nữa (ví dụ sai mật khẩu)
    bool finished() const { return finished_; }

    /// Trạng thái hiện tại
    CameraState state() const { return state_; }

    /// Trạng thái kèm số đo hiện tại
    CameraStatus status() const {
        const CameraState s = state_;
        return {cfg_.name, s, fps_, mbps_, recording_, s == CameraState::Online && writing_ && !stalled_};
    }

private:
    void run();                  ///< Kết nối, lỗi thì chờ rồi kết nối lại
    /// Một lần kết nối, tới khi lỗi hoặc dừng. Trả về true nếu chỉ thoát để chuyển giữa ghi và không ghi
    bool runOnce(bool record);
    bool shouldSwitch(bool record);
    void waitToRetry(std::chrono::milliseconds delay, bool wanted);   ///< Thoát sớm nếu recording_ khác wanted
    std::string folder() const { return pickFolder_() + "/" + cfg_.name; }
    bool handleMessage(GstMessage* msg);   ///< Trả về false khi kết nối đã hỏng
    void setState(CameraState s);

    CameraConfig cfg_;
    RtspRestreamer& live_;
    const PickFolder pickFolder_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> finished_{false};
    std::atomic<bool> recording_;          ///< Người dùng có muốn ghi không
    std::atomic<bool> writing_{false};     ///< Xem writing()
    std::atomic<CameraState> state_{CameraState::Offline};
    std::atomic<double> fps_{0.0};       ///< Đo mỗi 5 giây, 0 khi không Online
    std::atomic<double> mbps_{0.0};
    std::atomic<bool> stalled_{false};     ///< Hình vẫn tới nhưng ổ ghi bị treo
    std::atomic<bool> retryNow_{false};    ///< Xem retryNow()
    int failures_ = 0;           ///< Số lần lỗi liên tiếp
    int authFailures_ = 0;       ///< Số lần bị từ chối đăng nhập liên tiếp
    bool wasOnline_ = false;     ///< Mật khẩu này từng dùng được
    gint64 storageRetryAt_ = 0;  ///< Ổ ghi lỗi: tới lúc này mới thử ghi lại
    std::thread thread_;
};
