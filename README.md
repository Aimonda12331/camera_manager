# camera_manager

Chương trình C++ quản lý nhiều camera RTSP và USB trên Jetson Nano: nhận hình, tự kết nối lại khi lỗi, ghi MKV, tự xóa file cũ, và có REST API để xem trạng thái, thêm, xóa, bật/tắt camera, tìm và tải bản ghi, xem trực tiếp bằng RTSP.

Tài liệu khác:
- [doc/TIEN_DO.md](doc/TIEN_DO.md): phần đã có, phần chưa làm, vấn đề đã biết
- [doc/VAN_HANH.md](doc/VAN_HANH.md): bật, tắt bằng `camera.sh`, dùng web, xử lý lỗi thường gặp
- [doc/API.md](doc/API.md): cách gọi API
- [doc/BAO_CAO_REVIEW.md](doc/BAO_CAO_REVIEW.md): các lỗi đã tìm thấy, cách sửa và kết quả thử
- `doc/Kien-truc-backend-camera-NVR.docx`: kiến trúc và lộ trình đầy đủ

## Cài đặt và chạy

Cần CMake 3.10.2 trở lên, trình biên dịch hỗ trợ C++17, GStreamer 1.14 trở lên, yaml-cpp và libsodium.

```bash
sudo apt install build-essential cmake pkg-config libgstreamer1.0-dev \
    libgstreamer-plugins-base1.0-dev libgstrtspserver-1.0-dev libyaml-cpp-dev libsodium-dev \
    gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad
```

API dùng thư viện [cpp-httplib](https://github.com/yhirose/cpp-httplib): đặt file `httplib.h` vào `third-party/`.

Camera USB cần `nvvidconv` và `nvv4l2h264enc`, có sẵn trong JetPack, nên hiện chỉ chạy trên Jetson.

Build và chạy từ thư mục gốc của dự án:

```bash
mkdir -p build && cd build
cmake .. && cmake --build . && cd ..
./build/camera_manager                     # dùng config/camera_IP.yaml
./build/camera_manager duong_dan/khac.yaml # dùng file cấu hình khác
```

Hoặc chạy nền bằng `camera.sh`, đóng terminal vẫn chạy:

```bash
chmod +x camera.sh      # chỉ cần một lần
./camera.sh start            # bật camera và web. Lệnh khác: stop, restart, status, log, build
./camera.sh stop --web       # chỉ web. Chỉ camera thì dùng --cam
```

Hình được ghi vào thư mục `recordings/` tại nơi đứng chạy lệnh. Nhấn Ctrl+C để dừng, chương trình sẽ đóng file đang ghi rồi mới thoát.

Muốn dùng API thì tạo tài khoản trước, lưu trong `config/users.txt` (không đưa lên git):

```bash
./build/camera_manager --add-user admin
```

Chạy test:

```bash
(cd build && ctest --output-on-failure)     # test tự động
bash tests/test_jetson.sh --full           # kiểm tra toàn bộ trên Jetson với camera thật
bash tests/monitor.sh start 72              # theo dõi nền 72 giờ: RAM, thread, ổ đĩa, camera mất hình
bash tests/monitor.sh report                # xem báo cáo, xem giữa chừng cũng được
```

## Xem bằng trình duyệt

Phần web nằm riêng trong `third-party/web/`, không build cùng chương trình chính. Hướng dẫn: [doc/VAN_HANH.md](doc/VAN_HANH.md).

```bash
./camera.sh install          # làm một lần
./camera.sh start            # rồi mở http://<IP của Jetson>:8090
```

## Cấu hình

File `config/camera_IP.yaml` có mật khẩu, không đưa lên git.

```yaml
cameras:
  - name: cam_1
    enabled: true
    type: rtsp
    url: rtsp://192.168.1.10:554/stream1   # không ghi tài khoản vào đây
    user: "ten_dang_nhap"
    password: "mat_khau"
    codec: h265
    latency_ms: 200
  - name: usb_1
    enabled: true
    type: usb
    device: /dev/video0
```

| Mục | Dùng cho | Mặc định |
|---|---|---|
| `name` | cả hai | bắt buộc, không được trùng |
| `enabled` | cả hai | `true` |
| `type` | cả hai | `rtsp` |
| `url` | RTSP | bắt buộc |
| `user`, `password` | RTSP | trống |
| `codec` | RTSP | `h264` |
| `latency_ms` | RTSP | `200` |
| `device` | USB | `/dev/video0` |
| `width`, `height`, `fps` | USB | `1280`, `720`, `30` |

Camera USB phải hỗ trợ MJPEG ở đúng khổ hình và fps đã chọn. Sửa cấu hình xong phải chạy lại chương trình.

## Cấu trúc thư mục

```
camera_manager/
├── camera.sh                   bật, tắt camera và web, xem trạng thái và log
├── config/camera_IP.yaml       danh sách camera
├── doc/                        tài liệu
├── third-party/                httplib.h, web/ (giao diện web, chạy riêng)
├── include/<phần>/             header, chia giống src/
├── src/
│   ├── main.cpp                đọc cấu hình, chạy, dọn file cũ, dừng
│   ├── core/                   cấu hình, log, thời gian chờ kết nối lại
│   ├── camera/                 nhận hình từ RTSP, USB
│   ├── app/                    CameraSession (một camera), CameraManager (nhiều camera)
│   ├── record/                 ghi MKV, xóa file cũ
│   ├── api/                    REST API, đăng nhập
│   ├── decode/                 giải mã theo board (đã viết, chưa nối vào)
│   ├── stream/                 phát trực tiếp cho nhiều người xem
│   ├── storage/                SQLite (chưa làm)
│   └── ai/                     chạy model AI (chưa làm)
└── tests/                      test tự động và test trên Jetson
```

## Cách hoạt động

### Phần điều khiển

```
main
 ├─ loadCameras()           đọc YAML
 ├─ CameraManager
 │    ├─ cam_1 → CameraSession, thread riêng
 │    └─ usb_1 → CameraSession, thread riêng
 ├─ HttpServer              cổng 8080, gọi CameraManager
 ├─ RtspRestreamer          cổng 8554, phát cho người xem
 └─ Retention               mỗi phút dọn file cũ một lần
```

### Đường đi của hình

```
RTSP   rtspsrc → depay → parse ───────────────┐        ┌─► queue → splitmuxsink → .mkv
                                              ├─► tee ─┤
USB    v4l2src → jpegdec → videoconvert       │        └─► queue → RtspRestreamer → người xem
          → nvvidconv → nvv4l2h264enc         │
          → h264parse ────────────────────────┘
```

Hình từ camera RTSP được ghi nguyên luồng nén, không giải mã, nên tốn ít CPU. Hình USB được nén H.264 bằng phần cứng Jetson.

File nằm ở `recordings/<tên camera>/<ngày>_<giờ>.mkv`, 5 phút một file. File bị xóa khi quá 7 ngày (đổi được trên web, thẻ Bản ghi), hoặc xóa dần từ cũ nhất khi ổ đầy quá 90%. Luôn chừa lại lượng bản ghi bằng 10% ổ.

### Kết nối lại

```
┌─► Connecting ──► Online ──► lỗi, hoặc 10 giây không có hình ──► Offline
│                                                                    │
└───────────────── chờ reconnectDelay(số lần lỗi liên tiếp) ◄────────┘
```

| Lần lỗi liên tiếp | 1 | 2 | 3 | 4 | 5 | 6 trở đi |
|---|---|---|---|---|---|---|
| Thời gian chờ | 1s | 2s | 4s | 8s | 16s | 30s |

Mỗi lần chờ cộng thêm ngẫu nhiên tối đa 0,5 giây, để các camera không kết nối lại cùng lúc. Khi `Online`, số lần lỗi về 0. Mỗi lần kết nối lại, chương trình dựng pipeline mới từ đầu.

Nếu sai mật khẩu, camera chuyển sang `AuthFailed` và chỉ thử lại 30 phút một lần, để tránh bị camera khóa tài khoản. Mật khẩu từng dùng được thì hai lần đầu chỉ chờ 1 phút.

## Lưu ý bảo mật

API cần đăng nhập nhưng chạy HTTP, không mã hóa. Chỉ dùng trong mạng LAN tin cậy hoặc qua VPN, không mở cổng 8080 ra Internet. Nếu chỉ dùng trang web thì chạy `CAM_API_BIND=127.0.0.1 ./camera.sh restart --cam` để máy khác không gọi thẳng API được.
