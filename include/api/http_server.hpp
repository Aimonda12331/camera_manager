/**
 * @file http_server.hpp
 * @brief REST API để xem và điều khiển camera, tìm và tải bản ghi.
 */
#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <thread>

class Auth;
class CameraManager;
class DiskFinder;
class KeepDays;
namespace httplib { class Server; }

/**
 * @brief Nhận yêu cầu HTTP rồi gọi CameraManager. Không đụng tới GStreamer.
 *
 * | Đường dẫn | Công dụng |
 * |---|---|
 * | `POST /api/login` | đổi tài khoản, mật khẩu lấy token |
 * | `POST /api/logout` | hủy token |
 * | `GET /api/cameras` | danh sách và tình trạng camera |
 * | `POST /api/cameras` | thêm một camera, lưu vào file cấu hình |
 * | `DELETE /api/cameras/TEN` | xóa một camera, giữ lại bản ghi cũ |
 * | `POST /api/cameras/TEN/start` | bật một camera |
 * | `POST /api/cameras/TEN/stop` | tắt một camera, chờ tới khi đóng xong file |
 * | `POST /api/cameras/TEN/recording/start` | ghi hình trở lại |
 * | `POST /api/cameras/TEN/recording/stop` | dừng ghi, vẫn xem trực tiếp được |
 * | `GET /api/recordings` | tìm file đã ghi, lọc bằng camera, from, to |
 * | `GET /api/recordings/TEN/FILE` | tải hoặc xem một file |
 * | `GET /api/storage` | dung lượng bản ghi và số ngày lưu |
 * | `POST /api/storage` | đổi số ngày lưu |
 * | `GET /api/disks` | các ổ rời đang cắm |
 * | `POST /api/disks/add`, `/api/disks/remove` | dùng hoặc thôi dùng một ổ để ghi |
 *
 * Mọi đường dẫn trừ `/api/login` đều cần token. Chi tiết: doc/API.md.
 *
 * @warning Chạy HTTP, không mã hóa. Chỉ dùng trong LAN tin cậy hoặc qua VPN.
 */
class HttpServer {
public:
    /**
     * @param manager nơi nhận lệnh, phải sống lâu hơn HttpServer
     * @param auth nơi kiểm tra đăng nhập, phải sống lâu hơn HttpServer
     * @param keepDays số ngày lưu bản ghi, phải sống lâu hơn HttpServer
     * @param disks nơi có các bản ghi, phải sống lâu hơn HttpServer
     */
    HttpServer(CameraManager& manager, Auth& auth, KeepDays& keepDays, const DiskFinder& disks);

    /// Gọi stop()
    ~HttpServer();

    /**
     * @brief Mở cổng và chạy trong thread riêng.
     * @param port cổng TCP
     * @param address 0.0.0.0 là mọi địa chỉ của máy, 127.0.0.1 là chỉ chương trình trong máy gọi được
     * @throw std::runtime_error không mở được cổng
     */
    void start(int port, const std::string& address = "0.0.0.0");

    /// Đóng cổng và chờ thread kết thúc. Chưa chạy thì không làm gì
    void stop();

private:
    std::mutex keepDaysMutex_;      ///< Mỗi lúc chỉ một yêu cầu đổi số ngày lưu
    std::unique_ptr<httplib::Server> server_;
    std::thread thread_;
};
