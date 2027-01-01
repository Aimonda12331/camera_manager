# Web của camera_manager

Xem camera trực tiếp và tải bản ghi bằng trình duyệt. Phần này chạy riêng: tắt web thì camera_manager vẫn ghi hình.

Trang này nói về cách hoạt động. Lệnh dùng hằng ngày: xem [doc/VAN_HANH.md](../../doc/VAN_HANH.md).

## Chạy lần đầu (trên Jetson)

Cần có tài khoản API trước: `./build/camera_manager --add-user admin` (chạy ở thư mục gốc của dự án).

```bash
cd ~/Documents/camera-manager
./camera.sh install      # tải mediamtx, khoảng 30 MB, có kiểm tra checksum
./camera.sh substream    # tìm luồng phụ H.264 cho camera H.265
./camera.sh start        # bật camera và web
```

Mở `http://<IP của Jetson>:8090` và đăng nhập bằng tài khoản API.

Chỉ điều khiển web thì thêm `--web`: `./camera.sh stop --web`, `restart --web`, `status --web`, `log --web`. Ghi hình không bị ảnh hưởng.

## Cách hoạt động

```
Trình duyệt ──HTTP :8090──► server.py ──► API của camera_manager (:8080)
     ▲                          └───────► mediamtx (:8889, chỉ mở trong máy)
     └──────WebRTC :8189───────────────── mediamtx ◄── RTSP :8554 hoặc luồng phụ của camera
```

- Hình được giải mã trên máy mở web. Jetson chỉ chuyển tiếp, không giải mã và không nén lại.
- mediamtx chỉ kết nối tới camera khi có người xem, và ngắt sau 10 giây không còn ai.

| File | Công dụng |
|---|---|
| `server.py` | Gửi giao diện, kiểm tra đăng nhập, chuyển tiếp yêu cầu, chạy kèm mediamtx |
| `cameras.py` | Đọc `config/camera_IP.yaml`, tìm luồng phụ |
| `mediamtx.yml` | Cấu hình mediamtx |
| `static/` | Giao diện: `live.js` xem trực tiếp, `grid.js` chia lưới, `edit.js` thêm và xóa camera, `recordings.js` bản ghi, `storage.js` số ngày lưu, `app.js` phần chung |
| `build/` | mediamtx tải về, không đưa lên git |
| `substreams.json` | Luồng phụ của từng camera, do `./camera.sh substream` tạo |

## Camera H.265

Không phải trình duyệt nào cũng xem được H.265, tùy phiên bản và phần cứng của máy đang mở web. H.264 thì hầu hết đều xem được.

`./camera.sh substream` hỏi từng camera H.265 và lưu luồng phụ H.264 tìm được vào `substreams.json`. Nếu không tìm thấy, hãy bật luồng phụ H.264 trong trang cài đặt của camera rồi chạy lại. Cũng có thể tự viết file này, không ghi mật khẩu vào đây vì web tự lấy từ `config/camera_IP.yaml`:

```json
{"cam_1": "rtsp://192.168.10.16:554/stream2"}
```

Ghi hình không đổi, vẫn dùng luồng chính. Camera không có trong file này thì web xem luồng chính.

Camera đã có luồng phụ sẽ bị kết nối thêm một lần khi có người xem.

## Cổng

| Cổng | Ai dùng |
|---|---|
| 8090 TCP | Trình duyệt mở web. Đổi bằng biến môi trường `WEB_PORT` |
| 8189 UDP và TCP | Hình trực tiếp |
| 8889, 9997 TCP | Chỉ dùng trong máy |

Máy có tường lửa thì mở cổng 8090 và 8189.

## Giới hạn

- Web chạy HTTP, không mã hóa mật khẩu lúc đăng nhập và lúc thêm camera. Chỉ dùng trong mạng LAN tin cậy hoặc qua VPN.
- Đăng xuất trên một máy không ngắt hình đang xem ở máy khác.
- Mật khẩu cho luồng phụ luôn lấy từ `config/camera_IP.yaml`, kể cả khi camera_manager chạy bằng file cấu hình khác.
- Luồng phụ chỉ được dùng khi cùng địa chỉ IP với luồng chính của camera đó. Khác địa chỉ thì web xem luồng chính.
- Chưa có âm thanh, và chưa xem lại bản ghi ngay trên trình duyệt: phải tải về rồi mở bằng VLC.
- Log ở `logs/web.log`. Log chỉ được xoay lúc `start`, khi đã quá 5 MB.

## Khi gặp lỗi

| Hiện tượng | Cách xử lý |
|---|---|
| "camera_manager chưa chạy" | `./camera.sh start` |
| "mediamtx chưa chạy" | `./camera.sh install` rồi `./camera.sh restart --web`, xem thêm `./camera.sh log --web` |
| "Trình duyệt này không xem được H.265" | `./camera.sh substream`, hoặc thử Chrome bản mới |
| "Không nhận được hình, kiểm tra tường lửa" | Mở cổng 8189 UDP và TCP trên Jetson |
| "Chưa lấy được hình từ camera" | `./camera.sh log --web`. Hay gặp khi `substreams.json` ghi sai đường dẫn |
