# Báo cáo review và sửa lỗi camera_manager

Ngày: 01/01/2027. Có hai đợt, đợt 2 làm sau khi thêm chức năng thêm/xóa camera, dừng ghi và đổi số ngày lưu.

# Đợt 2

Review tìm được 11 mục, gồm 6 lỗi chắc chắn và 5 nghi ngờ. **10 mục đã sửa. Mục 11 (mật khẩu không mã hóa) mới giảm được một phần**, và phải tự bật.

Code mới **chưa được build và chạy trên Jetson**. Mọi bài thử dưới đây chạy trên PC Windows với GStreamer 1.28.8, còn Jetson dùng bản 1.14.5.

## Các mục đã sửa

| # | Mức | Vấn đề | Sau khi sửa |
|---|---|---|---|
| 1 | Cao | Người chưa đăng nhập gửi yêu cầu lớn tới API làm cạn RAM | API từ chối yêu cầu quá 64 KB, trả `413` |
| 2 | Cao | Mất điện làm đồng hồ lùi, ổ đầy trên 90%: xóa bản ghi **mới** và giữ bản ghi cũ | File có giờ ở tương lai được coi là cũ nhất nên bị xóa trước. Giờ bị chỉnh lùi khi đang chạy cũng được xử lý |
| 3 | Cao, hiếm | Tắt camera đúng lúc máy hết RAM hoặc hết thread thì chương trình sập | Camera được tắt trực tiếp, chương trình chạy tiếp |
| 4 | Vừa | Ổ đầy hoặc ghi lỗi thì mất luôn hình trực tiếp | Vẫn xem được, khoảng 60 giây thử ghi lại một lần. Web báo "Ổ ghi lỗi" |
| 5 | Vừa | Ổ bị treo thì hình trực tiếp đứng theo, và camera không tự kết nối lại được | Chỉ nhánh ghi bị mất hình. Sau khoảng 15 giây thì báo trong log và trên web |
| 6 | Vừa | Camera từ chối đăng nhập một lần thì ngừng ghi cho tới khi có người bật lại | Mật khẩu từng dùng được: thử lại sau 1 phút, hai lần. Sau đó, hoặc mật khẩu chưa từng đúng: 30 phút một lần |
| 7 | Thấp | Xóa camera không thành vì ổ treo thì camera bị tắt luôn | Camera tự chạy lại khi tắt xong |
| 8 | Thấp | Camera tự ngắt kết nối thì chờ thừa 5 giây, log báo nhầm là file chưa đóng xong | Kết nối lại ngay, không báo nhầm |
| 9 | Thấp | Thoát khi có lệnh API đang chờ thì các camera khác có thể không kịp đóng file | Mọi camera bắt đầu đóng file ngay, lệnh đang chờ trả lời ngay |
| 10 | Thấp | Biến báo dừng được hai thread đọc mà không đồng bộ | Dùng `std::atomic<bool>` |
| 11 | Tùy mạng | Mật khẩu đi qua mạng không mã hóa | **Sửa một phần:** đặt `CAM_API_BIND=127.0.0.1` thì máy khác không gọi thẳng API được. Mặc định vẫn mở như cũ. Trang web cổng 8090 vẫn chưa mã hóa |

Sửa thêm một lỗi cùng nguyên nhân với mục 2: khi đồng hồ bị lùi, web ghi "Đang ghi" cho mọi bản ghi cũ nên không tải về được.

## Bằng chứng

Camera RTSP giả phát H.264. Lỗi được tạo bằng cách chèn vào bản sao của code, thời gian chờ được rút ngắn để thử nhanh. Cùng một bài thử được chạy trên code trước và sau khi sửa.

| # | Cách thử | Trước | Sau |
|---|---|---|---|
| 1 | Gửi 4 yêu cầu 95 MB, không có token | RAM lên 434 MB | `413`, RAM cao nhất 8 MB |
| 2 | 40 file cũ, lùi đồng hồ 10 ngày, thêm 3 file mới, ổ dùng 95% | Xóa 3 file mới | Xóa 5 file cũ nhất |
| 3 | Giả lập không tạo được thread khi tắt camera | Chương trình sập | Tắt được và bật lại được |
| 4 | Ổ còn 100 MB, và lỗi không mở được file khi đang ghi | Không xem được. Với lỗi mở file, chương trình còn bị treo khi thoát, phải ép dừng | Vẫn xem được, ổ tốt lại thì tự ghi |
| 5 | Ổ treo 14 giây khi đang có người xem | Hình đứng | Hình vẫn chạy, ổ hết treo thì ghi tiếp |
| 6 | Camera từ chối đăng nhập rồi chấp nhận lại | Không tự chạy lại | Tự chạy lại |
| 7 | Xóa camera khi ổ treo | Camera bị tắt luôn | Camera chạy lại |
| 8 | Camera đóng kết nối | Kết nối lại sau 6,3 giây, log báo nhầm | Sau 1,5 giây, không báo nhầm |
| 9 | Thoát khi lệnh tắt đang chờ | Không thử | Lệnh trả lời trong chưa tới 1 giây |
| 11 | Gọi API từ địa chỉ mạng LAN khi đặt `127.0.0.1` | Không thử | Không kết nối được |

- Mỗi tình huống của mục 3 tới 9 được chạy 3 lần trên code mới, lần nào cũng đạt.
- Mục 10 sửa dựa trên đọc code, không có bài thử riêng.
- File MKV ghi trong lúc thử đều đọc được.
- Các test có sẵn đã chạy lại và đạt: `core`, `manager`, `edit_camera`, `retention`, `recordings`. `auth` và `log_file` chưa chạy lại, phần code của chúng không đổi.

## Cần thử trên Jetson

1. `./camera.sh stop`, rồi `bash tests/test_jetson.sh --full`. Bài này build, chạy test tự động, và thử dừng ghi, ghi lại.
2. Rút nguồn khi ổ đã dùng trên 90%, bật lại, kiểm tra bản ghi mới nhất vẫn còn.
3. Chạy liên tục 72 giờ: `bash tests/monitor.sh start 72`.

## Dung lượng thẻ nhớ

Bản ghi đang nằm trên thẻ nhớ. Theo trang Bản ghi lúc 16:45 ngày 01/01/2027, mỗi camera tốn khoảng 72 MB cho 5 phút, tức là **4 camera tốn khoảng 3,5 GB mỗi giờ**. Ổ chỉ còn trống 6,65 GB, nên chưa tới 2 giờ là bắt đầu xóa bản ghi cũ, dù số ngày lưu đặt là 7. Muốn giữ đủ 7 ngày cần khoảng 580 GB.

# Đợt 1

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
- Sai mật khẩu camera: không thử dồn dập, tránh bị khóa tài khoản.
- Mất mạng rồi có lại: tự kết nối, người đang xem không phải mở lại.

## Giới hạn còn lại

- Ổ bị treo đúng lúc camera mất kết nối thì camera đó chỉ kết nối lại được khi ổ hết treo.
- Ghi lúc sai giờ thì tên file vẫn mang giờ sai.
- Jetson không có mạng từ lúc khởi động thì không xóa file theo ngày, chỉ xóa khi ổ đầy.
- Đăng xuất không ngắt người đang xem trực tiếp.
- API và RTSP không mã hóa đường truyền. Chỉ dùng trong mạng LAN tin cậy hoặc qua VPN.

## Việc cần làm tiếp

1. Thử trên Jetson: rút ổ ghi khi đang ghi, làm đầy ổ, rút nguồn.
2. Chạy liên tục 72 giờ với 4 camera, theo dõi bằng `bash tests/monitor.sh start 72`.
