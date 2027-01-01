# API của camera_manager

Địa chỉ gốc: `http://<IP của Jetson>:8080`

Dữ liệu trả về là JSON, mã hóa UTF-8, trừ API tải bản ghi. Phải đăng nhập trước, xem mục [Đăng nhập](#đăng-nhập).

> **Cảnh báo:** API chạy HTTP, không mã hóa mật khẩu và token trên đường truyền. Chỉ dùng trong mạng LAN tin cậy hoặc qua VPN, không mở cổng 8080 ra Internet.

## Danh sách API

| Phương thức | Đường dẫn | Công dụng |
|---|---|---|
| POST | `/api/login` | Đăng nhập, lấy token |
| POST | `/api/logout` | Đăng xuất, hủy token |
| GET | `/api/cameras` | Xem danh sách và tình trạng camera |
| POST | `/api/cameras` | Thêm một camera |
| DELETE | `/api/cameras/{name}` | Xóa một camera, giữ lại bản ghi cũ |
| POST | `/api/cameras/{name}/start` | Bật một camera |
| POST | `/api/cameras/{name}/stop` | Tắt một camera |
| POST | `/api/cameras/{name}/recording/stop` | Dừng ghi, vẫn xem trực tiếp được |
| POST | `/api/cameras/{name}/recording/start` | Ghi hình trở lại |
| GET | `/api/recordings` | Tìm file đã ghi |
| GET | `/api/recordings/{name}/{file}` | Tải hoặc xem một file |
| GET | `/api/storage` | Xem dung lượng bản ghi và số ngày lưu |
| POST | `/api/storage` | Đổi số ngày lưu |
| GET | `/api/disks` | Xem các ổ rời đang cắm |
| POST | `/api/disks/add`, `/api/disks/remove` | Dùng hoặc thôi dùng một ổ để ghi |

`{name}` là tên camera trong `config/camera_IP.yaml`, ví dụ `cam_1`.

## Đăng nhập

Mọi API đều cần token, trừ `/api/login`. Thiếu token, token sai hoặc hết hạn thì nhận `401`.

**1. Tạo tài khoản** (làm một lần, trên Jetson, tại thư mục gốc của dự án). Chạy lại với tên cũ để đổi mật khẩu:

```bash
./build/camera_manager --add-user admin
```

Mật khẩu dài từ 8 tới 128 ký tự. Không cần chạy lại chương trình đang ghi hình.

**2. Lấy token** bằng `POST /api/login`, gửi `user` và `password` dạng form:

```bash
curl http://<IP>:8080/api/login --data-urlencode "user=admin" --data-urlencode "password=MAT_KHAU"
```

| Mã | Nội dung | Khi nào |
|---|---|---|
| `200` | `{"token":"..."}` | Đăng nhập được |
| `401` | `{"error":"sai tài khoản hoặc mật khẩu"}` | Sai, hoặc chưa tạo tài khoản nào |
| `429` | `{"error":"sai nhiều lần, thử lại sau 8 giây"}` | Địa chỉ IP này vừa đăng nhập sai. Ba lần đầu chờ 1 giây, sau đó 2, 4, 8... tối đa 15 phút. Header `Retry-After` là số giây cần chờ |

**3. Gửi token** trong header của các yêu cầu sau:

```bash
TOKEN=...        # token vừa nhận
curl -H "Authorization: Bearer $TOKEN" http://<IP>:8080/api/cameras
```

Các ví dụ bên dưới dùng lại biến `TOKEN` này. Token dùng được 12 giờ, và mất khi chương trình chạy lại. `POST /api/logout` hủy token ngay (gửi kèm header như trên). Đổi mật khẩu không hủy các token đã cấp.

## GET /api/cameras

Trả về mọi camera trong file cấu hình, gồm cả camera đang tắt.

```bash
curl -H "Authorization: Bearer $TOKEN" http://<IP>:8080/api/cameras
```

Kết quả `200`:

```json
[
  {"name": "cam_1", "state": "Online", "fps": 25.0, "mbps": 1.93, "recording": true, "writing": true},
  {"name": "usb_1", "state": "Stopped", "fps": 0.0, "mbps": 0.00, "recording": true, "writing": false}
]
```

| Trường | Kiểu | Ý nghĩa |
|---|---|---|
| `name` | chuỗi | Tên camera |
| `state` | chuỗi | Trạng thái, xem bảng dưới |
| `fps` | số | Số khung hình nhận được mỗi giây |
| `mbps` | số | Tốc độ dữ liệu hình, tính bằng megabit mỗi giây |
| `recording` | đúng/sai | `false` khi đã cho dừng ghi bằng API. Đây là lựa chọn của người dùng, không phải tình trạng ghi |
| `writing` | đúng/sai | Đang thật sự ghi. `Online`, `recording` là `true` mà `writing` là `false` thì ổ ghi bị đầy, lỗi hoặc treo. Vẫn xem trực tiếp được, và chương trình tự ghi lại khi ổ dùng được |

`fps` và `mbps` cập nhật mỗi 5 giây. Khoảng 5 giây đầu sau khi camera `Online`, hai số này có thể vẫn là 0. Khi camera không `Online`, chúng luôn là 0.

| `state` | Ý nghĩa |
|---|---|
| `Connecting` | Đang kết nối |
| `Online` | Đang nhận hình |
| `Offline` | Mất kết nối hoặc gặp lỗi. Mất kết nối hay lỗi ổ ghi thì tự thử lại, lỗi cài đặt thì không |
| `AuthFailed` | Camera từ chối đăng nhập. Tự thử lại 30 phút một lần để camera không khóa tài khoản. Nếu mật khẩu này từng dùng được thì hai lần đầu chỉ chờ 1 phút |
| `Stopping` | Đang tắt dở, chờ đóng file |
| `Stopped` | Đã tắt |

## POST /api/cameras

Thêm một camera, lưu vào file cấu hình rồi chạy ngay. Các camera khác không bị ảnh hưởng. Gửi dạng form, tên các mục giống trong file cấu hình.

```bash
curl -H "Authorization: Bearer $TOKEN" http://<IP>:8080/api/cameras \
    -d name=cam_3 --data-urlencode "url=rtsp://192.168.1.30:554/stream1" \
    -d codec=h265 -d user=admin --data-urlencode "password=MAT_KHAU"
```

| Mục | Dùng cho | Giá trị | Không gửi thì |
|---|---|---|---|
| `name` | cả hai | Chữ không dấu, số, `_`, `-`, tối đa 32 ký tự | bắt buộc |
| `type` | cả hai | `rtsp` hoặc `usb` | `rtsp` |
| `enabled` | cả hai | `true` hoặc `false`. `false` thì chỉ lưu, chưa chạy | `true` |
| `url` | RTSP | Không chứa tài khoản | bắt buộc |
| `user`, `password` | RTSP | Tài khoản của camera | trống |
| `codec` | RTSP | `h264` hoặc `h265`, phải đúng với camera | `h264` |
| `latency_ms` | RTSP | 0 tới 5000 | `200` |
| `device` | USB | Bắt đầu bằng `/dev/` | `/dev/video0` |
| `width`, `height`, `fps` | USB | Camera phải hỗ trợ MJPEG ở khổ hình này | `1280`, `720`, `30` |

| Mã | Nội dung | Khi nào |
|---|---|---|
| `201` | `{"ok":true}` | Đã lưu và bắt đầu chạy |
| `400` | `{"error":"..."}` | Thiếu mục, sai giá trị, hoặc có mục lạ. Nội dung nói rõ sai ở đâu |
| `409` | `{"error":"đã có camera tên này"}` | Trùng tên với camera đang có, hoặc với camera vừa thêm tay vào file cấu hình |
| `500` | `{"error":"..."}` | Không đọc hoặc ghi được file cấu hình. Camera chưa được thêm |

`201` chưa có nghĩa là kết nối được. Gọi `GET /api/cameras` để xem `state`. Ghi sai thông tin thì xóa camera rồi thêm lại.

## DELETE /api/cameras/{name}

Tắt một camera, chờ đóng xong file, rồi xóa khỏi file cấu hình. Người đang xem trực tiếp camera đó bị ngắt.

```bash
curl -H "Authorization: Bearer $TOKEN" -X DELETE http://<IP>:8080/api/cameras/cam_3
```

| Mã | Nội dung | Khi nào |
|---|---|---|
| `200` | `{"ok":true}` | Đã xóa |
| `404` | `{"error":"không có camera này"}` | Không có camera tên này |
| `409` | `{"error":"camera đang tắt dở, thử lại sau"}` | Sau khoảng 20 giây vẫn chưa tắt xong. Camera **chưa** bị xóa, nhưng đang tắt |
| `500` | `{"error":"..."}` | Không ghi được file cấu hình. Camera chưa bị xóa và được chạy lại |

**Bản ghi cũ được giữ lại** trong `recordings/<tên camera>/` và tự bị xóa khi quá số ngày lưu hoặc khi ổ đầy, như các camera khác. API tìm và tải bản ghi không thấy chúng nữa, trừ khi thêm lại camera cùng tên.

## POST /api/cameras/{name}/start

Bật một camera. Camera đang chạy thì giữ nguyên và vẫn trả về `200`. Nếu camera đang tắt dở thì lệnh chờ tắt xong rồi mới bật.

```bash
curl -H "Authorization: Bearer $TOKEN" -d "" http://<IP>:8080/api/cameras/cam_1/start
```

| Mã | Nội dung | Khi nào |
|---|---|---|
| `200` | `{"ok":true}` | Đã nhận lệnh bật |
| `404` | `{"error":"không có camera này"}` | Không có camera tên này |
| `409` | `{"error":"camera đang tắt dở, thử lại sau"}` | Sau khoảng 20 giây vẫn chưa tắt xong, thường do ổ ghi bị treo. Việc tắt vẫn tiếp tục ở phía sau |

`200` chưa có nghĩa là camera đã có hình. Gọi `GET /api/cameras` và chờ `state` thành `Online`.

Camera đang `AuthFailed`: gọi `start` để thử lại ngay. Nếu đã sửa mật khẩu trong file cấu hình thì phải chạy lại chương trình.

## POST /api/cameras/{name}/stop

Tắt một camera và đóng file đang ghi. Camera đã tắt thì vẫn trả về `200`.

```bash
curl -H "Authorization: Bearer $TOKEN" -d "" http://<IP>:8080/api/cameras/cam_1/stop
```

| Mã | Nội dung | Khi nào |
|---|---|---|
| `200` | `{"ok":true}` | Camera đã dừng hẳn |
| `404` | `{"error":"không có camera này"}` | Không có camera tên này |
| `409` | `{"error":"camera đang tắt dở, thử lại sau"}` | Sau khoảng 20 giây vẫn chưa tắt xong, thường do ổ ghi bị treo. Việc tắt vẫn tiếp tục ở phía sau |

Lệnh này chỉ trả lời sau khi đóng xong file, nên có thể mất vài giây. Với cả `start` và `stop`, nên đặt thời gian chờ phía gọi từ 30 giây trở lên.

## POST /api/cameras/{name}/recording/stop

Dừng ghi một camera nhưng camera vẫn chạy, nên vẫn xem trực tiếp được. Muốn tắt hẳn camera thì dùng `/stop`.

```bash
curl -H "Authorization: Bearer $TOKEN" -d "" http://<IP>:8080/api/cameras/cam_1/recording/stop
```

| Mã | Nội dung | Khi nào |
|---|---|---|
| `200` | `{"ok":true}` | Đã đóng xong file, không ghi nữa. Gọi lại khi đã dừng ghi thì vẫn `200` |
| `404` | `{"error":"không có camera này"}` | Không có camera tên này |
| `409` | `{"error":"chưa đóng xong file đang ghi, thử lại sau"}` | Sau khoảng 20 giây vẫn chưa đóng xong file, thường do ổ ghi bị treo |

- Camera kết nối lại sau lệnh này, nên hình trực tiếp bị đứng vài giây. Camera khác không bị ảnh hưởng.
- Lựa chọn này được giữ khi tắt rồi bật camera, nhưng **không lưu vào file cấu hình**: chương trình chạy lại thì mọi camera đều ghi.
- Xem camera nào đang dừng ghi: `recording` là `false` trong `GET /api/cameras`.

## POST /api/cameras/{name}/recording/start

Ghi hình trở lại, vào một file mới. Camera đang ghi thì không có gì thay đổi. Camera đang tắt thì vẫn tắt, lần bật sau sẽ ghi.

```bash
curl -H "Authorization: Bearer $TOKEN" -d "" http://<IP>:8080/api/cameras/cam_1/recording/start
```

Trả về `200` ngay, `404` nếu không có camera tên này. File mới xuất hiện sau khi camera kết nối lại, thường trong vài giây.

## GET /api/storage

Dung lượng bản ghi và số ngày lưu. Các dung lượng tính bằng byte.

```json
{"keep_days": 7, "used": 120000000000, "free": 40000000000, "total": 250000000000, "estimated_days": 0.0}
```

| Mục | Ý nghĩa |
|---|---|
| `keep_days` | Số ngày giữ bản ghi |
| `used` | Tổng dung lượng bản ghi, gồm cả của camera đã xóa |
| `free`, `total` | Phần còn trống và tổng dung lượng của ổ ghi |
| `estimated_days` | Ước tính ổ chứa được bao nhiêu ngày, `0` là chưa ước tính được |

## POST /api/storage

Đổi số ngày lưu, áp dụng cho mọi camera. Giá trị được lưu vào `config/keep_days.txt`, chạy lại chương trình vẫn còn.

```bash
curl -H "Authorization: Bearer $TOKEN" -d "keep_days=14" http://<IP>:8080/api/storage
```

| Mã | Khi nào |
|---|---|
| `200` | Đã lưu |
| `400` | Không phải số nguyên từ 1 tới 365 |
| `500` | Không ghi được file, số ngày giữ nguyên |

**Giảm số ngày thì các bản ghi cũ hơn bị xóa trong khoảng 1 phút và không lấy lại được.** Khi ổ đầy quá 90%, file cũ nhất vẫn bị xóa trước hạn.

## GET /api/disks

Các ổ rời đang cắm. Dung lượng tính bằng byte.

```json
[{"path": "/mnt/hdd1", "used": true, "free": 900000000000, "total": 1000000000000}]
```

`used` là `true` nếu ổ đang được dùng để ghi. Ổ phải được Linux gắn (mount) trước thì mới có trong danh sách.

## POST /api/disks/add, POST /api/disks/remove

Dùng hoặc thôi dùng một ổ để ghi hình, có tác dụng từ file kế tiếp (tối đa 5 phút). Không xóa dữ liệu nào trên ổ.

```bash
curl -H "Authorization: Bearer $TOKEN" --data-urlencode "path=/mnt/hdd1" http://<IP>:8080/api/disks/add
```

| Mã | Khi nào |
|---|---|
| `200` | Đã xong |
| `400` | Không phải ổ rời đã gắn, không có quyền ghi, hoặc ổ đang không được dùng. Nội dung nói rõ lý do |

- Có nhiều ổ thì mỗi file mới nằm trên ổ còn trống nhiều nhất, tính theo phần trăm. Tìm và tải bản ghi vẫn như cũ, API tự tìm trên mọi ổ.
- **Không bao giờ ghi vào thẻ nhớ.** Chưa chọn ổ, hết ổ hoặc thôi dùng ổ cuối cùng thì camera ngừng ghi, chỉ xem trực tiếp được.
- Có ổ trở lại thì camera tự ghi sau tối đa khoảng 1 phút.

## GET /api/recordings

Tìm file đã ghi của các camera trong file cấu hình. Xếp theo camera, trong mỗi camera thì cũ nhất đứng trước.

| Tham số | Ý nghĩa | Không ghi thì |
|---|---|---|
| `camera` | Tên camera | Lấy mọi camera |
| `from` | Từ lúc nào | Không giới hạn |
| `to` | Tới lúc nào. Chỉ ghi ngày thì gồm cả ngày đó | Không giới hạn |

`from`, `to` theo giờ địa phương của Jetson, viết dạng `2027-01-01`, `2027-01-01T12:00` hoặc `2027-01-01T12:00:00`. File chỉ cần có một phần nằm trong khoảng này là được trả về.

```bash
curl -H "Authorization: Bearer $TOKEN" "http://<IP>:8080/api/recordings?camera=cam_1&from=2027-01-01T12:00&to=2027-01-01T13:00"
```

Kết quả `200`, không có file nào thì là `[]`:

```json
[
  {"camera": "cam_1", "file": "2027-01-01_12-00-00.mkv", "start": "2027-01-01T12:00:00", "end": "2027-01-01T12:05:00", "size": 72000000, "recording": false}
]
```

| Trường | Ý nghĩa |
|---|---|
| `camera`, `file` | Dùng để ghép đường dẫn tải file |
| `start` | Lúc bắt đầu ghi |
| `end` | Lần cuối file được ghi |
| `size` | Dung lượng, tính bằng byte |
| `recording` | `true` nếu file vừa được ghi trong 10 giây qua, có thể chưa đóng |

| Mã lỗi | Khi nào |
|---|---|
| `400` | `from` hoặc `to` sai dạng |
| `404` | Không có camera tên này |

## GET /api/recordings/{name}/{file}

Tải một file MKV. Có hỗ trợ tua (header `Range`). VLC không gửi được header `Authorization`, nên riêng API này nhận thêm token trên URL bằng `?token=`. Đừng chia sẻ URL có token.

```bash
curl -H "Authorization: Bearer $TOKEN" -O http://<IP>:8080/api/recordings/cam_1/2027-01-01_12-00-00.mkv
vlc "http://<IP>:8080/api/recordings/cam_1/2027-01-01_12-00-00.mkv?token=$TOKEN"
```

| Mã | Khi nào |
|---|---|
| `200`, `206` | Trả về cả file, hoặc phần được yêu cầu |
| `404` | Không có camera hoặc file này |
| `409` | File vừa tạo, chưa có dữ liệu |

File đang ghi vẫn tải được, nhưng chỉ tới phần đã có lúc gọi và có thể không tua được. Nên xem bằng VLC, vì nhiều trình duyệt không mở được MKV hoặc H.265.

## Xem trực tiếp

Muốn xem bằng trình duyệt thì dùng web ở cổng 8090, xem [VAN_HANH.md](VAN_HANH.md). Phần dưới đây dành cho VLC và các chương trình khác.

Xem bằng RTSP ở cổng 8554, dùng token thay cho mật khẩu. Tên tài khoản ghi gì cũng được:

```bash
vlc "rtsp://admin:$TOKEN@<IP>:8554/cam_1"
```

- Hình được chuyển nguyên dạng nén của camera. Nhiều người xem cùng lúc mà camera chỉ bị kết nối một lần.
- Chỉ dùng RTSP qua TCP.
- Token chỉ cần còn hạn lúc bắt đầu xem. Hết hạn giữa chừng hay đăng xuất thì người đang xem không bị ngắt.
- Camera mất kết nối rồi có lại thì người đang xem không phải mở lại.

| Mã RTSP | Khi nào |
|---|---|
| `401` | Thiếu token, token sai hoặc hết hạn |
| `404` | Không có camera tên này |
| `503` | Camera đang không có hình |

## Lưu ý chung

- **Bật/tắt không được lưu lại.** Khi chương trình khởi động lại, camera chạy theo mục `enabled` trong file cấu hình.
- **Thêm và xóa thì được lưu lại** vào file cấu hình. Chương trình ghi lại cả file, nên các dòng ghi chú trong đó bị mất. Bản đầu tiên được giữ ở `config/camera_IP.yaml.bak`.
- **POST không có body vẫn phải gửi `Content-Length: 0`.** Với curl thì dùng `-d ""`. Nếu chỉ dùng `-X POST`, lệnh có thể bị chậm thêm 5 giây.
- **`404` không có nội dung** nghĩa là sai đường dẫn hoặc sai phương thức, ví dụ gọi `stop` bằng GET.
- **`413`** nghĩa là nội dung gửi lên quá 64 KB.
- **Không kết nối được (`ECONNREFUSED`)** nghĩa là chương trình chưa chạy, chưa mở cổng 8080, hoặc đang đặt `CAM_API_BIND=127.0.0.1` nên chỉ gọi được từ trong Jetson.
