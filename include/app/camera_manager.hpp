/**
 * @file camera_manager.hpp
 * @brief Quản lý nhiều camera cùng lúc.
 */
#pragma once

#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "app/camera_session.hpp"

/// Kết quả của lệnh bật, tắt một camera
enum class CommandResult {
    Ok,          ///< Đã làm xong
    NotFound,    ///< Không có camera tên này
    Exists,      ///< Đã có camera tên này
    Busy         ///< Chưa tắt xong sau một thời gian dài, thường do ổ ghi bị treo
};

/// Giữ và chạy nhiều camera. Các hàm gọi được từ nhiều thread.
class CameraManager {
public:
    /**
     * @param cameras mọi camera trong file cấu hình, gồm cả camera đang tắt
     * @param live nơi phát hình cho người xem, phải sống lâu hơn CameraManager
     * @param configPath file YAML sẽ được sửa khi gọi add(), remove(). Để trống thì không lưu
     * @param pickFolder chọn nơi ghi cho từng file, mặc định luôn là thư mục recordings
     */
    CameraManager(const std::vector<CameraConfig>& cameras, RtspRestreamer& live,
                  const std::string& configPath = "",
                  const PickFolder& pickFolder = [] { return std::string("recordings"); });

    /// Dừng mọi camera và chờ các lệnh tắt còn dở làm xong
    ~CameraManager();

    /// Chạy các camera có `enabled: true`
    void start();

    /// Bắt đầu dừng mọi camera và không nhận lệnh nữa. Không chờ, các lệnh đang chờ trả về Busy
    void requestStop();

    /// Gọi requestStop() rồi chờ tất cả camera đang chạy dừng hẳn. Sau đó không bật lại được
    void stop();

    /**
     * @brief Bật một camera. Camera đang chạy thì giữ nguyên, đang chờ kết nối lại thì thử ngay.
     *
     * Camera đang được tắt thì cả hai lệnh bật và tắt đều chờ tắt xong rồi mới làm tiếp,
     * để không bao giờ có hai phiên cùng mở một camera.
     *
     * @param name tên camera trong file cấu hình
     * @return CommandResult::Busy nếu chờ quá khoảng 20 giây. Khi đó việc tắt vẫn tiếp tục ở phía sau
     */
    CommandResult start(const std::string& name);

    /**
     * @brief Tắt một camera, chờ tới khi đóng xong file đang ghi.
     * @param name tên camera trong file cấu hình
     * @return như start(const std::string&)
     */
    CommandResult stop(const std::string& name);

    /**
     * @brief Cho ghi hoặc dừng ghi một camera. Camera vẫn chạy nên vẫn xem trực tiếp được.
     *
     * Camera kết nối lại nên mất hình vài giây. Lựa chọn được giữ khi tắt rồi bật camera,
     * nhưng chương trình chạy lại thì mọi camera đều ghi.
     *
     * @param on false thì chờ tới khi đóng xong file đang ghi
     * @return CommandResult::Busy nếu sau khoảng 20 giây vẫn chưa đóng xong file
     */
    CommandResult setRecording(const std::string& name, bool on);

    /**
     * @brief Thêm một camera, lưu vào file cấu hình rồi chạy ngay nếu `enabled`.
     * @param camera tên phải hợp lệ sẵn, xem parseCameraForm()
     * @return CommandResult::Exists nếu đã có camera tên này, trong chương trình hoặc trong file cấu hình
     * @throw std::runtime_error không lưu được, khi đó camera chưa được thêm
     */
    CommandResult add(const CameraConfig& camera);

    /**
     * @brief Tắt một camera rồi xóa khỏi file cấu hình. Người đang xem trực tiếp bị ngắt.
     *
     * Bản ghi cũ được giữ lại, Retention sẽ tự xóa khi quá hạn.
     *
     * @return CommandResult::Busy nếu không tắt được sau khoảng 20 giây, khi đó camera chưa bị xóa
     * @throw std::runtime_error không lưu được, khi đó camera chưa bị xóa và được chạy lại
     */
    CommandResult remove(const std::string& name);

    /// Tình trạng mọi camera, gồm cả camera đang tắt
    std::vector<CameraStatus> status() const;

private:
    const CameraConfig* findConfig(const std::string& name) const;
    void startSession(const CameraConfig& cfg);
    void restartAfterFailedRemove(const std::string& name);
    bool waitUntilStopped(std::unique_lock<std::mutex>& lock, const std::string& name);

    const std::string configPath_;
    std::mutex editMutex_;                                            ///< Mỗi lúc chỉ một lệnh thêm hoặc xóa. Khóa trước mutex_
    std::vector<CameraConfig> configs_;                               ///< Mọi camera trong YAML
    RtspRestreamer& live_;
    const PickFolder pickFolder_;
    mutable std::mutex mutex_;                                        ///< Bảo vệ mọi biến dưới và configs_
    std::map<std::string, std::unique_ptr<CameraSession>> sessions_;  ///< Chỉ camera đang chạy
    std::set<std::string> stopping_;                                  ///< Camera đang tắt dở
    std::set<std::string> restart_;                                   ///< Tắt xong thì bật lại, vì lệnh xóa không thành
    bool closing_ = false;                                            ///< Chương trình đang thoát, không nhận lệnh nữa
    std::set<std::string> notRecording_;                              ///< Camera được cho dừng ghi
    std::string removing_;                                            ///< Camera đang bị xóa, rỗng nếu không có
    std::condition_variable stopped_;                                 ///< Báo khi một camera tắt xong
};
