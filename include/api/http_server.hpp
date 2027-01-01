/**
 * @file http_server.hpp
 * @brief REST API để xem và điều khiển camera, tìm và tải bản ghi.
 */
#pragma once

#include <memory>
#include <string>
#include <thread>

class Auth;
class CameraManager;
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
     * @param recordings thư mục ghi hình, bên trong chia theo tên camera
     */
    HttpServer(CameraManager& manager, Auth& auth, const std::string& recordings);

    /// Gọi stop()
    ~HttpServer();

    /**
     * @brief Mở cổng và chạy trong thread riêng.
     * @param port cổng TCP, mở trên mọi địa chỉ của máy
     * @throw std::runtime_error không mở được cổng
     */
    void start(int port);

    /// Đóng cổng và chờ thread kết thúc. Chưa chạy thì không làm gì
    void stop();

private:
    std::unique_ptr<httplib::Server> server_;
    std::thread thread_;
};
