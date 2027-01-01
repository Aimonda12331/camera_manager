/**
 * @file rtsp_restreamer.hpp
 * @brief Phát lại hình của camera cho nhiều người xem bằng RTSP.
 */
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <gst/gst.h>

#include "core/codec.hpp"

typedef struct _GstRTSPServer GstRTSPServer;
struct LiveChannel;

/**
 * @brief Phát lại hình tại `rtsp://IP:cổng/<tên camera>`, camera chỉ bị kết nối một lần.
 *
 * Chuyển nguyên luồng nén, không giải mã. Phải sống lâu hơn mọi pipeline dùng createBin().
 *
 * Thứ tự gọi: addCamera() cho từng camera, start(), createBin() mỗi lần camera kết nối,
 * cuối cùng là stop().
 */
class RtspRestreamer {
public:
    /**
     * @param checkToken cho biết token có hợp lệ không. Người xem gửi token ở chỗ mật khẩu:
     *                   `rtsp://ten:TOKEN@IP...` Hàm này bị gọi từ nhiều thread
     */
    explicit RtspRestreamer(std::function<bool(const std::string&)> checkToken);
    ~RtspRestreamer();

    RtspRestreamer(const RtspRestreamer&) = delete;
    RtspRestreamer& operator=(const RtspRestreamer&) = delete;

    /**
     * @brief Khai báo một camera. Gọi được cả khi đang chạy.
     * @param name tên camera, cũng là đường dẫn để xem
     * @param codec chuẩn nén của luồng sẽ đưa vào
     */
    void addCamera(const std::string& name, Codec codec);

    /**
     * @brief Bỏ một camera và ngắt người đang xem nó. Không có camera này thì bỏ qua.
     *
     * Gọi sau khi pipeline của camera đã dừng, trước stop().
     */
    void removeCamera(const std::string& name);

    /**
     * @brief Mở cổng và phục vụ người xem trong thread riêng.
     * @param port cổng TCP
     * @throw std::runtime_error không mở được cổng
     */
    void start(int port);

    /**
     * @brief Ngắt mọi người xem và chờ họ bị ngắt hẳn.
     * @warning Chỉ gọi lúc thoát chương trình, sau đó không start() lại được.
     */
    void stop();

    /**
     * @brief Tạo nhánh xem trực tiếp để bỏ vào pipeline của camera.
     *
     * Tạo hộp mới mỗi lần camera kết nối lại, người đang xem không bị ngắt.
     *
     * @param name tên một camera đã addCamera()
     * @return hộp có pad "sink", nhận luồng nén rồi chia cho người xem
     * @throw std::runtime_error camera chưa được addCamera(), hoặc thiếu phần tử GStreamer
     */
    GstElement* createBin(const std::string& name);

private:
    std::shared_ptr<LiveChannel> findChannel(const std::string& name) const;   ///< nullptr nếu không có

    std::function<bool(const std::string&)> checkToken_;
    mutable std::mutex channelsMutex_;                               ///< Bảo vệ channels_
    std::map<std::string, std::shared_ptr<LiveChannel>> channels_;
    GstRTSPServer* server_ = nullptr;
    GMainContext* context_ = nullptr;
    GMainLoop* loop_ = nullptr;
    std::thread thread_;

    friend struct LiveAuthAccess;     // phần kiểm tra đăng nhập trong file .cpp
};
