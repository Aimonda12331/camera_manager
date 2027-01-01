# Tiến độ camera_manager

Cập nhật: 01/01/2027

Chương trình hiện nhận hình từ camera RTSP và USB, tự kết nối lại khi lỗi, ghi MKV, tự xóa file cũ, và có API (cần đăng nhập) để xem trạng thái, bật/tắt camera, tìm và tải bản ghi, và phát trực tiếp cho nhiều người xem.

Danh sách dưới đây dựa trên mã nguồn. "Đã có" nghĩa là đã viết xong và đang được chương trình dùng, không phải đã qua kiểm thử dài ngày.

| Phần | Thư mục | Tình trạng |
|---|---|---|
| Lõi dùng chung | `src/core` | Đã có |
| Nhận hình | `src/camera` | Đã có |
| Quản lý camera | `src/app` | Đã có |
| Ghi hình | `src/record` | Đã có |
| REST API | `src/api` | Đã có |
| Giải mã | `src/decode` | Đã viết, chưa nối vào chương trình |
| Xem trực tiếp | `src/stream` | Đã có |
| Web | `third-party/web` | Đã có, chưa thử trên Jetson |
| Database | `src/storage` | Mới có khung |
| AI | `src/ai` | Mới có khung |

## Đã có

### Lõi dùng chung
- Đọc danh sách camera từ `config/camera_IP.yaml`. Báo lỗi khi thiếu tên, thiếu URL, trùng tên, sai loại camera hoặc sai codec.
- Ghi log có ngày giờ, tự che tài khoản và mật khẩu trong URL RTSP. File log tự chuyển sang `.1` khi quá 10 MB.
- Thời gian chờ kết nối lại: 1, 2, 4, 8, 16, rồi 30 giây, cộng ngẫu nhiên tối đa 0,5 giây.

### Nhận hình
- Camera RTSP qua TCP, H.264 hoặc H.265, không giải mã và không nén lại.
- Camera USB: nhận MJPEG, nén H.264 4 Mbps bằng phần cứng Jetson. Vì vậy camera USB hiện chỉ chạy trên Jetson.

### Quản lý camera
- Mỗi camera có thread và pipeline riêng, camera này lỗi không làm dừng camera khác.
- Năm trạng thái: `Connecting`, `Online`, `Offline`, `AuthFailed`, `Stopped`.
- Tự kết nối lại khi mất kết nối hoặc khi 10 giây không có hình. Camera từ chối đăng nhập thì thử lại rất thưa, để camera không khóa tài khoản.
- Đo FPS và bitrate thực tế mỗi 5 giây, ghi codec và độ phân giải ra log.
- Bật/tắt từng camera khi chương trình đang chạy. Không bao giờ có hai phiên cùng mở một camera.
- File cấu hình không có camera nào (`cameras: []`) thì chương trình vẫn chạy, để thêm bằng API.
- Chỉ cho chạy một bản chương trình cùng lúc. Không mở được cổng API hay cổng xem trực tiếp thì vẫn ghi hình.

### Ghi hình
- Ghi MKV, 5 phút một file, lưu tại `recordings/<tên camera>/<ngày>_<giờ>.mkv`.
- Chỉ ghi vào ổ rời, dùng được nhiều ổ, chọn trên web hoặc bằng API. Không ghi vào thẻ nhớ. Mỗi file mới nằm trên ổ còn trống nhiều nhất. Mới thử trên PC với ổ giả, chưa thử với ổ thật trên Jetson.
- Khi dừng, chờ tối đa 5 giây để đóng file cuối.
- Mỗi phút kiểm tra một lần: xóa file quá số ngày lưu (mặc định 7, đổi được trên web), và xóa dần file cũ nhất khi ổ đầy quá 90%. Luôn chừa lại lượng bản ghi bằng 10% ổ, để dữ liệu khác làm đầy ổ thì bản ghi không bị xóa sạch.
- Giờ của máy chưa đồng bộ thì không xóa theo ngày. Khi giờ được chỉnh lại, các file ghi lúc sai giờ không bị coi là file cũ.
- Không ghi đè file đã có. Ổ ghi lỗi hoặc còn dưới 200 MB thì tạm ngừng ghi, vẫn xem trực tiếp được, và khoảng 60 giây thử ghi lại một lần.
- Ổ đứng dưới khoảng 10 giây thì không mất hình. Ổ treo lâu hơn thì mất bản ghi nhưng vẫn xem trực tiếp được. Khi đó lệnh tắt camera trả lời sau 20 giây, và chương trình vẫn thoát được sau khoảng 26 giây.

### REST API
- Xem danh sách và trạng thái camera, bật hoặc tắt một camera, ở cổng 8080.
- Thêm và xóa camera khi đang chạy, lưu vào file cấu hình, không ảnh hưởng camera khác. Xóa camera thì giữ lại bản ghi cũ. Mới thử trên PC, chưa chạy trên Jetson.
- Dừng ghi một camera mà vẫn xem trực tiếp được. Chương trình chạy lại thì ghi bình thường. Mới thử trên PC, chưa chạy trên Jetson.
- Tìm bản ghi theo camera và thời gian, tải hoặc xem từng file.
- Đăng nhập bằng tài khoản, mật khẩu băm Argon2id. Mọi API khác cần token, token có hạn 12 giờ. Đăng nhập sai thì khóa tạm theo IP, từ 1 giây tăng dần tới 15 phút.
- Cách dùng: xem [API.md](API.md).

### Xem trực tiếp
- Phát lại luồng RTSP ở cổng 8554 cho nhiều người xem, dùng token để đăng nhập. Không giải mã, không nén lại.
- Người xem chậm không ảnh hưởng tới việc ghi hình.

### Web
- Chạy riêng trong `third-party/web/`, không đụng chương trình chính. Xem trực tiếp bằng WebRTC (mediamtx), bật/tắt, thêm, xóa camera, tìm và tải bản ghi.
- Dùng chung tài khoản với API. Hình được giải mã trên máy mở web, không phải trên Jetson.
- Camera H.265: tự tìm luồng phụ H.264 để trình duyệt nào cũng xem được. Ghi hình vẫn dùng luồng chính.
- Mới thử trên PC với camera giả và Chrome, chưa chạy trên Jetson. Cách hoạt động: xem [README của web](../third-party/web/README.md).

### Vận hành
- `camera.sh` bật, tắt, xem trạng thái và log của cả camera và web. Thêm `--web` hoặc `--cam` để chỉ làm một phần.
- Web hỏng hoặc chưa cài thì camera vẫn ghi hình.
- Cách dùng: xem [VAN_HANH.md](VAN_HANH.md).

### Kiểm thử
- Test tự động (`ctest`): phần lõi, xoay file log, tìm bản ghi, đăng nhập, chọn file cũ để xóa, bật/tắt, thêm/xóa camera cùng lúc từ nhiều thread.
- `tests/test_jetson.sh`: kiểm tra toàn bộ trên Jetson với camera thật. Thêm `--full` để thử cả tắt/bật camera. Lần chạy ngày 01/01/2027 với 2 camera RTSP và 1 camera USB: đạt 59/59.
- `tests/monitor.sh`: theo dõi chạy dài ngày, mỗi phút đo một lần rồi tự kết luận có rò rỉ hay không. Chưa chạy trên Jetson.
- `tests/record_dirs.sh`: phần tìm ổ rời dùng chung cho các script trên. Mới thử trên PC với ổ giả, chưa chạy trên Jetson với ổ thật.

## Đã viết, chưa nối vào chương trình

**Giải mã:** tự chọn bộ giải mã theo board (Jetson, Rockchip, Raspberry Pi), không được thì chuyển sang CPU. Ghi hình không cần phần này, AI sẽ dùng tới.

## Chưa làm

- Phân quyền theo tài khoản: hiện tài khoản nào cũng làm được mọi việc
- Tự chạy cùng máy bằng systemd: **để sau**, khi chương trình ổn định. Đang phát triển thì bật/tắt bằng `camera.sh`. Khi làm cần nhớ:
  - Đặt `WorkingDirectory` là thư mục gốc của dự án, vì `config/` và `recordings/` tính theo nơi chạy.
  - Đặt `Restart=on-failure` để tự chạy lại khi bị crash, và `TimeoutStopSec=30` để kịp đóng file đang ghi.
  - Từ lúc đó bật/tắt bằng `systemctl`, không dùng `camera.sh start` và `stop` nữa.
- Lưu danh sách bản ghi và sự kiện vào SQLite
- Cảnh báo ổ đĩa, kiểm tra đồng bộ giờ
- AI, sự kiện, thông báo Telegram và webhook
- ONVIF và PTZ

## Vấn đề đã biết

- API và web chạy HTTP, không mã hóa. Chỉ dùng trong LAN tin cậy hoặc qua VPN.
- Ghi lúc sai giờ thì tên file vẫn giữ giờ sai đó.
- Bản sửa lỗi đợt 2 mới thử trên PC, chưa build và chạy trên Jetson.
- Tình huống ổ treo, ổ đầy mới thử bằng giả lập trên PC, chưa thử với ổ thật trên Jetson.
- Chi tiết các lỗi đã sửa: xem [BAO_CAO_REVIEW.md](BAO_CAO_REVIEW.md).
- Ngưỡng ổ đầy, độ dài file và các cổng đang đặt cứng trong mã nguồn.

## So với lộ trình

Lộ trình đầy đủ nằm trong `Kien-truc-backend-camera-NVR.docx`.

| Giai đoạn | Tình trạng | Còn thiếu |
|---|---|---|
| 1. Lõi | Gần đủ tính năng | systemd (để sau), bài thử 4 camera chạy 72 giờ |
| 2. Dùng được | Đang làm | Lưu danh sách bản ghi vào SQLite, đồng bộ giờ, cảnh báo ổ đĩa, sao lưu database, bài thử rút nguồn |
| 3. Thông minh | Chưa làm | Toàn bộ |
| 4. Mở rộng | Chưa làm | Toàn bộ |
