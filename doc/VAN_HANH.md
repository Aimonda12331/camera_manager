# Vận hành camera_manager

Cách bật, tắt, xem trạng thái và dùng web trên Jetson. Mọi lệnh chạy ở thư mục gốc của dự án.

Có hai phần chạy riêng:
- **Camera** (`camera_manager`): nhận hình, ghi hình, API ở cổng 8080, RTSP ở cổng 8554.
- **Web** (`third-party/web/`): xem bằng trình duyệt ở cổng 8090. Tắt hay hỏng thì camera vẫn ghi hình.

`camera.sh` điều khiển cả hai.

## Chạy lần đầu

```bash
chmod +x camera.sh
./camera.sh build                          # biên dịch chương trình camera
./build/camera_manager --add-user admin    # tạo tài khoản, dùng chung cho API, RTSP và web
./camera.sh install                        # tải mediamtx cho web, cần Internet
./camera.sh start
./camera.sh substream                      # tìm luồng phụ H.264 cho camera H.265
```

Mở `http://<IP của Jetson>:8090` và đăng nhập bằng tài khoản vừa tạo.

Nếu `substream` báo không thấy luồng phụ H.264: bật sub-stream H.264 trong trang cài đặt của camera rồi chạy lại. Không có luồng phụ thì web vẫn chạy, nhưng chỉ trình duyệt hỗ trợ H.265 mới có hình.

## Lệnh của camera.sh

| Việc | Cả hai | Chỉ web | Chỉ camera |
|---|---|---|---|
| Bật | `start` | `start --web` | `start --cam` |
| Tắt | `stop` | `stop --web` | `stop --cam` |
| Chạy lại | `restart` | `restart --web` | `restart --cam` |
| Xem trạng thái | `status` | `status --web` | `status --cam` |
| Xem log | – | `log --web` | `log` |

Ví dụ: `./camera.sh restart --web` chạy lại web mà không mất hình.

| Lệnh | Công dụng |
|---|---|
| `build` | Biên dịch chương trình camera |
| `install` | Cài web, làm một lần |
| `substream` | Tìm luồng phụ H.264 cho web. Chạy lại khi thêm camera |

Lưu ý:
- Chương trình chạy nền, đóng terminal vẫn chạy. Khởi động lại Jetson thì phải chạy `./camera.sh start` lại.
- `start` khi camera đang chạy thì giữ nguyên camera, chỉ bật thêm web nếu web đang tắt.
- `start` và `restart` nhận thêm file cấu hình, ví dụ `./camera.sh start config/khac.yaml`. Không ghi thì dùng `config/camera_IP.yaml`.
- `stop` chờ đóng xong file đang ghi, tối đa 30 giây. Không nên dùng `kill -9`, vì file đang ghi có thể bị hỏng phần cuối.
- Web không bật được thì `start` chỉ báo, camera vẫn ghi. Camera không chạy được thì web cũng không được bật.
- Sửa `config/camera_IP.yaml` xong phải `restart --cam`. Build lại xong cũng vậy.

## Thêm và xóa camera

Có ba cách:
- **Trên web**, thẻ Trực tiếp: nút "Thêm camera" ở góc trên, nút "Xóa" ở từng camera. Có tác dụng ngay, các camera khác vẫn ghi.
- **Gọi API** `POST /api/cameras` và `DELETE /api/cameras/{name}`: giống như trên web. Xem [API.md](API.md#post-apicameras).
- **Sửa tay** `config/camera_IP.yaml` rồi `./camera.sh restart --cam`: mọi camera mất hình vài giây.

**Cẩn thận khi đồng bộ từ PC:** web và API sửa file cấu hình trên Jetson. Nếu sau đó đồng bộ Local -> Remote, file cũ trên PC sẽ đè lên, và camera vừa thêm sẽ mất ở lần chạy sau. Hãy tải file này từ Jetson về PC trước khi đồng bộ.

Thêm camera H.265 xong thì chạy lại `./camera.sh substream` để web xem được trên mọi trình duyệt.

## Dùng web

| Thẻ | Làm được gì |
|---|---|
| Trực tiếp | Xem mọi camera đang chạy, phóng toàn màn hình, dừng ghi, ghi lại, tắt, bật, thêm, xóa camera |
| Bản ghi | Tìm file theo camera và thời gian, tải về. Mở bằng VLC |

- **Lưới:** bấm nút có hình bốn ô vuông ở thanh trên cùng (bên cạnh ghi số ô đang chọn) rồi chọn 1, 2, 4, 6, 9, 16 ô hoặc tất cả. Có nhiều camera hơn số ô thì hiện thêm mũi tên sang trang. Bấm đúp vào hình để phóng to một camera, bấm đúp lần nữa để quay lại. Camera không hiện vẫn ghi hình, chỉ ngừng truyền tới trình duyệt.
- **Số ngày lưu:** thẻ Bản ghi, nút "Đổi số ngày lưu", từ 1 tới 365 ngày cho mọi camera. Giảm số ngày thì bản ghi cũ hơn bị xóa trong khoảng 1 phút, không lấy lại được. Ổ đầy quá 90% thì file cũ nhất vẫn bị xóa sớm hơn.
- **Nút "Dừng ghi" chỉ ngừng lưu file**, vẫn xem trực tiếp được. Thẻ Trực tiếp có nút cho từng camera. Thẻ Bản ghi có nút cho tất cả, hoặc cho camera đang chọn trong ô lọc. Camera đó hiện chữ "Không ghi", bấm "Ghi lại" để lưu tiếp. Hình đứng vài giây sau mỗi lần bấm. Khi chương trình chạy lại, mọi camera đều ghi.
- **Nút ở từng camera** là biểu tượng, trỏ chuột vào để xem tên: dừng ghi, toàn màn hình, tắt, xóa. Chữ **REC** nghĩa là đang ghi.
- **Thanh cuối trang** cho biết số camera trực tuyến, số camera đang ghi, tổng băng thông nhận từ camera và dung lượng ổ ghi.
- **Chữ "Ổ ghi lỗi"** nghĩa là camera vẫn có hình nhưng không ghi được, vì ổ đầy, lỗi hoặc bị treo. Xem lý do bằng `./camera.sh log`. Chương trình tự ghi lại khi ổ dùng được.
- **Nút "Tắt" làm camera đó ngừng ghi hình.** Camera bị tắt nằm ở cuối trang, bấm "Bật" để chạy lại. Khi chương trình chạy lại, camera theo mục `enabled` trong file cấu hình.
- Đăng nhập dùng được 12 giờ. camera_manager chạy lại thì phải đăng nhập lại.
- Hình được giải mã trên máy mở web, Jetson chỉ chuyển tiếp.

## Ghi vào ổ HDD rời

**Bắt buộc phải có ổ rời thì mới ghi hình.** Chương trình không ghi hình vào thẻ nhớ. Chưa chọn ổ thì chỉ xem trực tiếp được.

Nên dùng hub USB có nguồn riêng. Chương trình chỉ tìm ổ đã được Linux gắn, nên mỗi ổ mới cần làm một lần:

```bash
lsblk -f                                   # tìm ổ, ví dụ sda1, và xem UUID
# Ổ mới chưa định dạng: sudo mkfs.ext4 /dev/sda1   (XÓA HẾT dữ liệu trên ổ, kiểm tra kỹ tên trước khi chạy)
sudo mkdir -p /mnt/hdd1
echo "UUID=<UUID của ổ> /mnt/hdd1 ext4 defaults,nofail,x-systemd.device-timeout=10 0 2" | sudo tee -a /etc/fstab
sudo mount /mnt/hdd1 && sudo chown $USER /mnt/hdd1
```

`nofail` để thiếu ổ thì Jetson vẫn khởi động được. Sau đó mở web, thẻ **Bản ghi**, bấm **Tìm lại ổ** rồi **Dùng để ghi**. Hoặc chạy `./build/camera_manager --add-disk /mnt/hdd1`.

- Có nhiều ổ thì mỗi file 5 phút nằm trên ổ còn trống nhiều nhất, tính theo phần trăm.
- **Muốn rút ổ:** bấm "Thôi dùng", chờ 5 phút, rồi `sudo umount /mnt/hdd1`.
- **Ổ bị rút đột ngột:** file đang ghi dở có thể hỏng. Camera tự ghi lại sau khoảng 1 phút vào ổ khác nếu còn. Hết ổ thì báo "Ổ ghi lỗi" chứ không ghi vào thẻ nhớ.
- **Cắm lại ổ** mà web không thấy thì chạy `sudo mount -a`.
- Ổ nào được chọn có file `.camera_manager` ở thư mục gốc. Không thêm ổ của một Jetson khác nếu muốn giữ bản ghi trong đó: bản ghi quá số ngày lưu sẽ bị xóa.

## Cổng

| Cổng | Dùng cho |
|---|---|
| 8090 TCP | Trang web |
| 8189 UDP và TCP | Hình trực tiếp trên web |
| 8080 TCP | API, xem [API.md](API.md). Đặt `CAM_API_BIND=127.0.0.1` khi bật thì chỉ gọi được từ trong Jetson |
| 8554 TCP | RTSP, xem bằng VLC |

Tất cả đều không mã hóa. Chỉ dùng trong mạng LAN tin cậy hoặc qua VPN, không mở ra Internet.

## File log

| File | Nội dung |
|---|---|
| `logs/camera_manager.log` | Chương trình camera. Quá 10 MB thì chuyển sang file `.1` |
| `logs/web.log` | Web và mediamtx. Quá 5 MB thì lần `start` sau mới chuyển sang file `.1` |
| `logs/monitor/` | Kết quả theo dõi dài ngày |

## Kiểm tra và theo dõi

```bash
bash tests/test_jetson.sh --full     # kiểm tra toàn bộ phần camera, có tắt/bật một camera
bash tests/monitor.sh start 72       # theo dõi nền 72 giờ
bash tests/monitor.sh report         # xem báo cáo, xem giữa chừng cũng được
```

Cả ba script `test_jetson.sh`, `monitor.sh`, `test_24h.sh` tự tìm bản ghi trên các ổ rời đang dùng để ghi, nên phải gắn và chọn ổ trước khi chạy.

Trong lúc theo dõi dài ngày, đừng `stop`, `restart` hay `build` phần camera. Web thì tắt, bật được bình thường.

## Khi gặp lỗi

| Hiện tượng | Cách xử lý |
|---|---|
| "Camera không chạy được" | Xem các dòng log in kèm theo, thường là sai cú pháp trong file cấu hình |
| "Chưa có .../build/camera_manager" | `./camera.sh build` |
| "Web chưa cài" | `./camera.sh install` |
| Không mở được trang web | `./camera.sh status`, rồi kiểm tra tường lửa cổng 8090 |
| Đăng nhập được nhưng không có hình | Đọc dòng chữ trên ô camera, rồi xem bảng lỗi trong [README của web](../third-party/web/README.md#khi-gặp-lỗi) |
| Quên mật khẩu | `./build/camera_manager --add-user admin` để đặt lại, không cần chạy lại chương trình |
| "sai nhiều lần, thử lại sau ... giây" | Chờ hết thời gian đó. Mỗi địa chỉ IP bị khóa riêng |
