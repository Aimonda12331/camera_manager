# Báo cáo review và sửa lỗi camera_manager

Ngày: 01/01/2027

Review tìm được 14 mục, gồm 8 lỗi chắc chắn và 6 nghi ngờ. Cả 14 mục đã được sửa. Phần lớn đã được thử riêng trên PC; mục 5 (trùng cổng) chưa được thử, mục 3, 6 và 14 chưa có bài thử riêng so sánh trước và sau khi sửa.

Sau khi sửa, chương trình được build và chạy trên Jetson Nano (GStreamer 1.14.5) với 2 camera RTSP và 1 camera USB, **đạt 59/59 bài** của `tests/test_jetson.sh --full`. Các bài này gồm cả tắt/bật camera cùng lúc và thoát khi có người đang xem. Ổ treo, ổ đầy, sai giờ và chạy dài ngày **chưa được thử trên Jetson**.

## Phạm vi

Review tập trung vào: crash, rò rỉ bộ nhớ, đa luồng, xử lý lỗi (mất mạng, sai mật khẩu, ổ đầy) và lộ mật khẩu trong log. Phần giải mã, AI và database không nằm trong review vì chưa được chương trình dùng tới.

## Các mục đã sửa

### Mức cao: có thể mất bản ghi hoặc làm chương trình treo

| # | Vấn đề | Sau khi sửa |
|---|---|---|
| 1 | Ổ đầy trên 90% vì dữ liệu khác thì bản ghi bị xóa gần hết | Luôn chừa lại lượng bản ghi bằng 10% ổ, và báo lỗi trong log |
| 2 | Bật camera khi lệnh tắt chưa xong thì hai phiên cùng mở một camera | Lệnh bật chờ tắt xong. Quá 20 giây thì trả `409` |
| 9 | Ổ ghi bị treo thì lệnh tắt camera và việc thoát chương trình chờ mãi | Lệnh tắt trả lời sau tối đa 20 giây, chương trình thoát sau khoảng 26 giây |
| 10 | Mất điện làm sai giờ: có thể ghi đè file cũ, hoặc xóa nhầm file mới | Không ghi đè file đã có. Chỉ xóa theo ngày khi giờ đã đồng bộ |

### Mức vừa

| # | Vấn đề | Sau khi sửa |
|---|---|---|
| 3 | Hàm đổi giờ không an toàn khi nhiều thread cùng gọi, có thể sai tên file | Dùng hàm an toàn `localtime_r` |
| 4 | Lỗi tạo thư mục ghi làm camera ngừng hẳn | Tự thử lại tới khi ghi được |
| 5 | Cổng 8080 hoặc 8554 bị chiếm thì chương trình thoát, mất luôn ghi hình | Báo lỗi và vẫn ghi hình. Thêm khóa để không chạy hai bản cùng lúc |
| 11 | Ổ đầy thì kết nối lại liên tục, mỗi lần tạo một file hỏng | Giãn dần tới 30 giây một lần. Còn dưới 200 MB thì không tạo file |
| 12 | Thoát khi có người đang xem có thể dùng đối tượng đã hủy | Chờ các thread phục vụ người xem kết thúc rồi mới hủy |

### Mức thấp

| # | Vấn đề | Sau khi sửa |
|---|---|---|
| 6 | Rò rỉ bộ nhớ khi tạo pipeline bị lỗi giữa chừng | Pipeline tự hủy trong mọi trường hợp |
| 7 | Người đã đăng nhập chèn được dòng log giả bằng ký tự xuống dòng | Mỗi lần ghi log luôn chỉ ra một dòng |
| 8 | File log lớn dần khi chạy nhiều ngày | Quá 10 MB thì chuyển sang file `.1`, giữ tối đa khoảng 20 MB |
| 13 | Token hết hạn sau 12 giờ thì người đang xem bị ngắt | Người đang xem không bị ngắt. Xem mới vẫn cần token còn hạn |
| 14 | Lệnh build dùng tùy chọn mà CMake 3.10 trên Jetson không có | Đổi sang lệnh dùng được với CMake 3.10 |

## Bằng chứng

| # | Cách thử | Trước | Sau |
|---|---|---|---|
| 1 | Test tự động với ổ đầy giả | Không thử | Chừa lại đúng 10% |
| 2 | 4 thread bật/tắt cùng lúc | 3 lần chồng phiên | 0 lần |
| 4 | Chặn thư mục ghi vài giây rồi bỏ chặn | Không thử | Tự ghi lại được |
| 5 | Chạy bản thứ hai cùng lúc | Không thử | Bị từ chối. Riêng trường hợp trùng cổng chưa chạy thử |
| 7 | Gọi API với tên camera có ký tự xuống dòng | Không thử | Log vẫn một dòng |
| 8 | Test tự động với file log nhỏ | Không thử | Chuyển file, không mất dòng |
| 9 | Giả lập ổ treo 28 giây | Chờ tới khi ổ hết treo | Trả lời sau 20 giây, ổ hết treo thì bật lại được |
| 10 | 13 file trùng tên, và giả lập nhảy giờ 20 năm | Không thử | Không mất file nào |
| 11 | Giả lập lỗi hết chỗ | Chờ khoảng 1 giây trước mỗi lần kết nối lại | Thời gian chờ tăng dần |
| 12 | Thoát khi có người đang xem | **Không tái hiện được lỗi** | Thoát trong khoảng 0,3 giây |
| 13 | Gửi lệnh giữ kết nối sau khi token hết hạn | `401` | `200` |

Mục 3, 6 và 14 được sửa dựa trên đọc code, không có bài thử riêng.

Bảng trên là kết quả trên PC với camera RTSP giả. Ổ treo và ổ đầy là giả lập bằng phần mềm. Các phần chỉ có trên Linux được thử trong môi trường tương tự Linux trên Windows.

## Không thấy vấn đề

- Mật khẩu RTSP không lộ trong log.
- Sai mật khẩu camera: dừng thử ngay, tránh bị khóa tài khoản.
- Mất mạng rồi có lại: tự kết nối, người đang xem không phải mở lại.

## Giới hạn còn lại

- Ổ không ghi được thì camera đó cũng không xem trực tiếp được.
- Ghi lúc sai giờ thì tên file vẫn mang giờ sai.
- Jetson không có mạng từ lúc khởi động thì không xóa file theo ngày, chỉ xóa khi ổ đầy.
- Đăng xuất không ngắt người đang xem trực tiếp.
- API và RTSP không mã hóa đường truyền. Chỉ dùng trong mạng LAN tin cậy hoặc qua VPN.

## Việc cần làm tiếp

1. Thử trên Jetson: rút ổ ghi khi đang ghi, làm đầy ổ, rút nguồn.
2. Chạy liên tục 72 giờ với 4 camera, theo dõi bằng `bash tests/monitor.sh start 72`.
