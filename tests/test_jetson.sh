#!/usr/bin/env bash
# Kiểm tra camera_manager ngay trên Jetson: thư viện, build, API, bản ghi, xem trực tiếp.
#   bash tests/test_jetson.sh                bài thường, không làm gián đoạn việc ghi hình
#   bash tests/test_jetson.sh --full         thêm bài tắt, bật một camera (mất hình vài lần, mỗi lần vài giây)
#   bash tests/test_jetson.sh --skip-build   bỏ qua bước build và ctest
# Cần một tài khoản API: ./build/camera_manager --add-user TEN
# Không muốn gõ mật khẩu mỗi lần thì đặt biến môi trường CAM_USER và CAM_PASS.

cd "$(dirname "${BASH_SOURCE[0]}")/.." || exit 1
. tests/record_dirs.sh || exit 1
API="${CAM_API:-http://127.0.0.1:8080}"
RTSP="${CAM_RTSP:-rtsp://127.0.0.1:8554}"
FULL=0; BUILD=1
for arg in "$@"; do
    case "$arg" in
        --full) FULL=1 ;;
        --skip-build) BUILD=0 ;;
        *) sed -n '2,7p' "$0"; exit 2 ;;
    esac
done

PASSED=0; FAILED=0; WARNED=0; STARTED=0; TOKEN=""; ADDED=0; PAUSED=""
TMP="$(mktemp -d)"
ok()      { PASSED=$((PASSED + 1)); echo "  [ĐẠT]   $1"; }
bad()     { FAILED=$((FAILED + 1)); echo "  [LỖI]   $1"; }
warn()    { WARNED=$((WARNED + 1)); echo "  [CHÚ Ý] $1"; }
section() { echo; echo "== $1"; }
expect()  { if [ "$2" = "$3" ]; then ok "$1"; else bad "$1 (cần $2, nhận được $3)"; fi; }

# Gọi API kèm token: in mã HTTP, nội dung nằm ở $TMP/body. Token để trong file để không hiện khi gõ ps
call() {
    printf 'Authorization: Bearer %s' "$TOKEN" > "$TMP/header"
    curl -s -m 30 -o "$TMP/body" -w '%{http_code}' \
         -H "@$TMP/header" "$@"
}
login() {     # $1 = tài khoản, $2 = mật khẩu
    printf '%s' "$2" | curl -s -m 30 -o "$TMP/body" -w '%{http_code}' \
         --data-urlencode "user=$1" --data-urlencode "password@-" "$API/api/login"
}
state_of() {  # trạng thái của camera $1
    call "$API/api/cameras" > /dev/null
    grep -o "\"name\":\"$1\",\"state\":\"[A-Za-z]*\"" "$TMP/body" | sed 's/.*:"\(.*\)"/\1/'
}
online_cameras() {
    call "$API/api/cameras" > /dev/null
    grep -o '"name":"[^"]*","state":"Online"' "$TMP/body" | sed 's/"name":"\([^"]*\)".*/\1/'
}
watch_live() {  # $1 = camera, $2 = mật khẩu RTSP. Đạt khi nhận đủ 100 gói hình
    timeout 30 gst-launch-1.0 -q rtspsrc location="$RTSP/$1" protocols=tcp user-id=test user-pw="$2" \
        ! application/x-rtp,media=video ! fakesink num-buffers=100 sync=false > "$TMP/live_$3.log" 2>&1
}
finish() {
    [ "$ADDED" = 1 ] && call -X DELETE "$API/api/cameras/$NEW" > /dev/null     # bị ngắt giữa chừng thì vẫn dọn
    [ -n "$PAUSED" ] && call -d "" "$API/api/cameras/$PAUSED/recording/start" > /dev/null  # không để camera ngừng ghi
    [ -n "$TOKEN" ] && call -d "" "$API/api/logout" > /dev/null
    if [ "$STARTED" = 1 ]; then echo; bash camera.sh stop --cam; fi     # chỉ tắt nếu script này đã bật
    rm -rf "$TMP"
    echo; echo "Kết quả: $PASSED đạt, $FAILED lỗi, $WARNED chú ý"
    if [ "$FAILED" -gt 0 ]; then exit 1; fi
    exit 0
}
trap 'exit 130' INT TERM
trap finish EXIT

# ------------------------------------------------------------------------------
section "Thư viện và máy"
for cmd in cmake g++ pkg-config curl gst-launch-1.0 gst-inspect-1.0; do
    command -v "$cmd" > /dev/null || bad "thiếu lệnh $cmd"
done
for lib in gstreamer-1.0 gstreamer-app-1.0 gstreamer-rtsp-1.0 gstreamer-rtsp-server-1.0 yaml-cpp libsodium; do
    if pkg-config --exists "$lib" 2> /dev/null; then ok "$lib $(pkg-config --modversion "$lib")"
    else bad "thiếu thư viện $lib (xem lệnh apt trong CMakeLists.txt)"; fi
done
if [ -f third-party/httplib.h ]; then ok "third-party/httplib.h"; else bad "thiếu third-party/httplib.h"; fi

missing=""
for e in rtspsrc rtph264depay rtph265depay h264parse h265parse tee queue splitmuxsink matroskamux \
         appsink appsrc rtph264pay rtph265pay; do
    gst-inspect-1.0 "$e" > /dev/null 2>&1 || missing="$missing $e"
done
if [ -z "$missing" ]; then ok "đủ phần tử GStreamer"; else bad "thiếu phần tử GStreamer:$missing"; fi
if grep -Eq '^[^#]*type: *usb' config/camera_IP.yaml 2> /dev/null; then
    for e in v4l2src jpegdec videoconvert nvvidconv nvv4l2h264enc; do
        gst-inspect-1.0 "$e" > /dev/null 2>&1 || warn "camera USB cần $e nhưng máy không có"
    done
fi

used="$(df -P . | awk 'NR == 2 {print $5 + 0}')"
if [ "$used" -lt 85 ]; then ok "ổ của máy đã dùng $used%"; else warn "ổ của máy đã dùng $used%"; fi
mapfile -t disks < <(record_disks)
if [ "${#disks[@]}" -eq 0 ]; then
    bad "chưa chọn ổ rời nào nên camera không ghi hình, chọn ở thẻ Bản ghi trên web hoặc xem doc/VAN_HANH.md"
fi
for disk in "${disks[@]}"; do
    used="$(df -P "$disk" | awk 'NR == 2 {print $5 + 0}')"
    if [ "${used:-100}" -lt 85 ]; then ok "ổ ghi $disk đã dùng $used%"
    else warn "ổ ghi $disk đã dùng ${used:-?}%, quá 90% thì bản ghi cũ bị xóa dần"; fi
done
if timedatectl 2> /dev/null | grep -q 'synchronized: yes'; then ok "giờ đã đồng bộ"
else warn "giờ chưa đồng bộ qua mạng, tên file ghi có thể sai giờ"; fi

# ------------------------------------------------------------------------------
if [ "$BUILD" = 1 ]; then
    section "Build và test tự động"
    if (mkdir -p build && cd build && cmake .. && cmake --build .) > "$TMP/build.log" 2>&1; then
        ok "build"
    else
        bad "build, các dòng cuối:"; tail -n 25 "$TMP/build.log"; exit 1
    fi
    if (cd build && ctest --output-on-failure) > "$TMP/ctest.log" 2>&1; then ok "ctest"
    else bad "ctest:"; cat "$TMP/ctest.log"; fi
fi

# ------------------------------------------------------------------------------
section "Chương trình"
if bash camera.sh status --cam > /dev/null 2>&1; then
    ok "đang chạy"
    [ "$BUILD" = 1 ] && warn "đang chạy bản cũ nếu vừa build lại, muốn thử bản mới: ./camera.sh restart --cam"
else
    STARTED=1
    if bash camera.sh start --cam > "$TMP/start.log" 2>&1; then ok "khởi động"
    else STARTED=0; bad "khởi động:"; cat "$TMP/start.log"; exit 1; fi
fi

# ------------------------------------------------------------------------------
section "Đăng nhập"
expect "không có token thì bị từ chối" 401 "$(curl -s -m 10 -o /dev/null -w '%{http_code}' "$API/api/cameras")"
TOKEN=sai; expect "token sai thì bị từ chối" 401 "$(call "$API/api/cameras")"; TOKEN=""

user="${CAM_USER:-}"; pass="${CAM_PASS:-}"
if [ -z "$user" ]; then read -r -p "  Tài khoản API: " user; fi
if [ -z "$pass" ]; then read -r -s -p "  Mật khẩu: " pass; echo; fi
code="$(login "$user" "$pass")"
if [ "$code" != 200 ]; then bad "đăng nhập (mã $code): $(cat "$TMP/body" 2> /dev/null)"; exit 1; fi
TOKEN="$(sed 's/.*"token":"\([0-9a-f]*\)".*/\1/' "$TMP/body")"
ok "đăng nhập"

expect "sai mật khẩu thì bị từ chối" 401 "$(login "$user" "sai-$RANDOM")"
expect "thử lại ngay thì bị khóa tạm" 429 "$(login "$user" "$pass")"
sleep 1.5
expect "hết khóa thì đăng nhập lại được" 200 "$(login "$user" "$pass")"
spare="$(sed 's/.*"token":"\([0-9a-f]*\)".*/\1/' "$TMP/body")"
keep="$TOKEN"; TOKEN="$spare"
expect "đăng xuất" 200 "$(call -d "" "$API/api/logout")"
expect "token đã đăng xuất thì hết dùng được" 401 "$(call "$API/api/cameras")"
TOKEN="$keep"

# ------------------------------------------------------------------------------
section "Camera"
for _ in $(seq 30); do            # chờ mọi camera kết nối xong
    call "$API/api/cameras" > /dev/null
    if ! grep -q '"state":"Connecting"' "$TMP/body" && grep -q '"state":"Online"' "$TMP/body"; then break; fi
    sleep 1
done
expect "xem danh sách camera" 200 "$(call "$API/api/cameras")"
while IFS='|' read -r name state; do
    case "$state" in
        Online)  ok "$name: Online" ;;
        Stopped) warn "$name: đang tắt" ;;
        *)       bad "$name: $state (xem ./camera.sh log)" ;;
    esac
done < <(grep -o '"name":"[^"]*","state":"[^"]*"' "$TMP/body" | sed 's/"name":"\(.*\)","state":"\(.*\)"/\1|\2/')
mapfile -t cams < <(online_cameras)
expect "bật camera không tồn tại" 404 "$(call -d "" "$API/api/cameras/khong_co/start")"
expect "xóa camera không tồn tại" 404 "$(call -X DELETE "$API/api/cameras/khong_co")"
expect "dừng ghi camera không tồn tại" 404 "$(call -d "" "$API/api/cameras/khong_co/recording/stop")"
head -c 100000 /dev/zero > "$TMP/big"
expect "yêu cầu quá lớn khi chưa đăng nhập thì bị từ chối" 413 \
       "$(curl -s -m 10 -o /dev/null -w '%{http_code}' --data-binary "@$TMP/big" "$API/api/login")"
expect "xem dung lượng bản ghi" 200 "$(call "$API/api/storage")"
keep="$(grep -o '"keep_days":[0-9]*' "$TMP/body" | cut -d: -f2)"
expect "đổi số ngày lưu sai" 400 "$(call -d "keep_days=0" "$API/api/storage")"
expect "đặt lại đúng số ngày đang dùng" 200 "$(call -d "keep_days=$keep" "$API/api/storage")"
expect "xem các ổ ghi" 200 "$(call "$API/api/disks")"
expect "chọn ổ ghi không tồn tại" 400 "$(call -d "path=/khong_co" "$API/api/disks/add")"
expect "thêm camera sai tên" 400 "$(call --data-urlencode "name=../x" -d "url=rtsp://127.0.0.1:1/x" "$API/api/cameras")"
expect "thêm camera thiếu url" 400 "$(call -d "name=thieu_url" "$API/api/cameras")"

# ------------------------------------------------------------------------------
section "Bản ghi"
touch "$TMP/record_start"
expect "tìm bản ghi" 200 "$(call "$API/api/recordings?from=$(date +%F)")"
expect "from sai dạng" 400 "$(call "$API/api/recordings?from=hom-qua")"
expect "camera không tồn tại" 404 "$(call "$API/api/recordings?camera=khong_co")"
expect "không đọc được file ngoài thư mục ghi" 404 \
       "$(call --path-as-is "$API/api/recordings/${cams[0]:-cam_1}/..%2F..%2Fconfig%2Fcamera_IP.yaml")"
for cam in "${cams[@]}"; do
    file=""; size=0
    for _ in $(seq 15); do       # camera vừa bật thì chờ file có dữ liệu
        call "$API/api/recordings?camera=$cam" > /dev/null
        entry="$(grep -o '{[^}]*}' "$TMP/body" | tail -n 1)"
        file="$(sed 's/.*"file":"\([^"]*\)".*/\1/' <<< "$entry")"
        size="$(sed 's/.*"size":\([0-9]*\).*/\1/' <<< "$entry")"
        [ "${size:-0}" -gt 100000 ] && break
        sleep 1
    done
    if [ "${size:-0}" -le 100000 ]; then bad "$cam: không có file ghi nào đủ 100 KB"; continue; fi
    expect "$cam: tải một đoạn $file" 206 "$(call -r 1000-50999 "$API/api/recordings/$cam/$file")"
    path="$(record_path "$cam" "$file")"
    if [ -z "$path" ]; then bad "$cam: không thấy file $file trên ổ nào"; continue; fi
    if cmp -s "$TMP/body" <(tail -c +1001 "$path" | head -c 50000); then
        ok "$cam: nội dung tải về đúng"
    else bad "$cam: nội dung tải về khác file trên ổ"; fi
    if timeout 30 gst-launch-1.0 -q filesrc location="$path" ! matroskademux \
           ! fakesink num-buffers=30 sync=false > "$TMP/mkv.log" 2>&1; then ok "$cam: file MKV đọc được"
    else bad "$cam: file MKV không đọc được: $(head -n 1 "$TMP/mkv.log")"; fi
done
on_card="$(find recordings -name '*.mkv' -newer "$TMP/record_start" 2> /dev/null | head -n 1)"
if [ -z "$on_card" ]; then ok "không ghi vào ổ của máy"
else bad "vẫn đang ghi vào ổ của máy: $on_card (đang chạy bản cũ? ./camera.sh restart --cam)"; fi

# ------------------------------------------------------------------------------
section "Xem trực tiếp"
if [ "${#cams[@]}" -eq 0 ]; then
    bad "không có camera nào Online để thử"
else
    if watch_live "${cams[0]}" sai 0; then bad "sai token vẫn xem được"; else ok "sai token thì không xem được"; fi
    for cam in "${cams[@]}"; do
        watch_live "$cam" "$TOKEN" 1 & a=$!
        watch_live "$cam" "$TOKEN" 2 & b=$!
        wait "$a"; ra=$?; wait "$b"; rb=$?
        if [ "$ra$rb" = 00 ]; then ok "$cam: hai người xem cùng lúc"
        else bad "$cam: không xem được: $(grep -hm1 ERROR "$TMP"/live_[12].log || echo 'hết 30 giây chờ')"; fi
        expect "$cam: vẫn Online sau khi xem" Online "$(state_of "$cam")"
    done
fi

# ------------------------------------------------------------------------------
if [ "$FULL" = 1 ] && [ "${#cams[@]}" -gt 0 ]; then
    cam="${cams[0]}"
    section "Tắt và bật lại $cam"
    expect "tắt" 200 "$(call -d "" "$API/api/cameras/$cam/stop")"
    expect "trạng thái sau khi tắt" Stopped "$(state_of "$cam")"
    expect "bật" 200 "$(call -d "" "$API/api/cameras/$cam/start")"
    for _ in $(seq 30); do [ "$(state_of "$cam")" = Online ] && break; sleep 1; done
    expect "Online lại trong 30 giây" Online "$(state_of "$cam")"

    section "Dừng ghi $cam, vẫn xem được"
    size_of() {       # tổng dung lượng bản ghi của camera $1 trên mọi ổ
        local dir
        while IFS= read -r dir; do stat -c %s "$dir"/*.mkv 2> /dev/null; done < <(record_dirs "$1") \
            | awk '{s += $1} END {printf "%d", s}'
    }
    PAUSED="$cam"
    expect "dừng ghi" 200 "$(call -d "" "$API/api/cameras/$cam/recording/stop")"
    for _ in $(seq 30); do [ "$(state_of "$cam")" = Online ] && break; sleep 1; done
    expect "camera vẫn Online" Online "$(state_of "$cam")"
    before="$(size_of "$cam")"; sleep 5
    expect "file ghi không tăng thêm" "$before" "$(size_of "$cam")"
    if watch_live "$cam" "$TOKEN" 1; then ok "vẫn xem trực tiếp được"; else bad "không xem trực tiếp được"; fi
    expect "ghi lại" 200 "$(call -d "" "$API/api/cameras/$cam/recording/start")"
    PAUSED=""
    for _ in $(seq 30); do [ "$(size_of "$cam")" -gt "$((before + 100000))" ] && break; sleep 1; done
    if [ "$(size_of "$cam")" -gt "$((before + 100000))" ]; then ok "ghi hình trở lại trong 30 giây"
    else bad "sau 30 giây vẫn chưa ghi lại"; fi

    section "Thêm và xóa camera"
    NEW=test_them_xoa; config=config/camera_IP.yaml     # camera giả, không kết nối được
    cp -p "$config" "$TMP/config"; had_backup=0; [ -e "$config.bak" ] && had_backup=1
    code="$(call -d "name=$NEW" -d "url=rtsp://127.0.0.1:1/x" "$API/api/cameras")"
    [ "$code" = 201 ] && ADDED=1
    expect "thêm" 201 "$code"
    expect "thêm trùng tên" 409 "$(call -d "name=$NEW" -d "url=rtsp://127.0.0.1:1/x" "$API/api/cameras")"
    if [ -n "$(state_of "$NEW")" ]; then ok "có trong danh sách"; else bad "không có trong danh sách"; fi
    in_file=0
    if grep -q "$NEW" "$config"; then in_file=1; ok "đã lưu vào $config"
    else warn "không thấy trong $config, chương trình đang dùng file cấu hình khác?"; fi
    code="$(call -X DELETE "$API/api/cameras/$NEW")"
    [ "$code" = 200 ] && ADDED=0
    expect "xóa" 200 "$code"
    expect "không còn trong danh sách" "" "$(state_of "$NEW")"
    expect "$cam không bị ảnh hưởng" Online "$(state_of "$cam")"
    if [ "$in_file" = 1 ] && [ "$ADDED" = 0 ]; then
        if grep -q "$NEW" "$config"; then bad "vẫn còn trong $config"; else ok "đã xóa khỏi $config"; fi
        cp -p "$TMP/config" "$config"                # trả lại file cũ, còn nguyên các dòng ghi chú
        [ "$had_backup" = 0 ] && rm -f "$config.bak"
    fi
    while IFS= read -r dir; do rmdir "$dir" 2> /dev/null; done < <(record_dirs "$NEW")

    section "Tắt và bật $cam cùng lúc"
    log=logs/camera_manager.log
    before="$(cat "$log" 2> /dev/null | wc -l)"
    for round in 1 2 3; do
        # Hai lệnh chạy song song nên mỗi lệnh ghi ra file riêng
        for action in stop start; do
            curl -s -m 30 -o /dev/null -w '%{http_code}' -H "@$TMP/header" -d "" \
                 "$API/api/cameras/$cam/$action" > "$TMP/$action.code" &
            sleep 0.05
        done
        wait
        expect "lần $round: cả hai lệnh đều được nhận" "200 200" "$(cat "$TMP/stop.code") $(cat "$TMP/start.code")"
        for _ in $(seq 30); do [ "$(state_of "$cam")" = Online ] && break; sleep 1; done
        expect "lần $round: Online lại" Online "$(state_of "$cam")"
    done
    if [ -f "$log" ]; then
        # Một phiên luôn báo Offline trước khi Connecting lần nữa, nên hai Connecting liền nhau là hai phiên chồng nhau
        overlaps="$(tail -n "+$((before + 1))" "$log" | awk -v c="$cam:" '
            $(NF-1) == c && ($NF == "Offline" || $NF == "AuthFailed") {open = 0}
            $(NF-1) == c && $NF == "Connecting" {if (open) n++; open = 1}
            BEGIN {open = 1} END {print n + 0}')"
        expect "không có hai phiên cùng mở camera" 0 "$overlaps"
    else
        warn "không có $log nên không kiểm tra được hai phiên chồng nhau"
    fi

    section "Thoát khi có người đang xem"
    if [ "$STARTED" = 1 ]; then
        for i in 1 2 3; do
            timeout 30 gst-launch-1.0 -q rtspsrc location="$RTSP/$cam" protocols=tcp user-id=test user-pw="$TOKEN" \
                ! fakesink sync=false > /dev/null 2>&1 &
        done
        sleep 4
        begin="$(date +%s)"
        if bash camera.sh stop --cam > "$TMP/stop.log" 2>&1; then ok "dừng sau $(($(date +%s) - begin)) giây"
        else bad "không dừng được:"; cat "$TMP/stop.log"; fi
        if tail -n 3 "$log" | grep -q 'đã dừng hẳn'; then ok "thoát bình thường, không bị crash"
        else bad "chương trình không thoát bình thường, các dòng log cuối:"; tail -n 8 "$log"; fi
        STARTED=0; TOKEN=""
        wait
    else
        warn "bỏ qua, vì chương trình không do script này bật"
    fi
fi
