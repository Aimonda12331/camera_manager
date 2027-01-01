#!/usr/bin/env bash
# Kiểm tra camera_manager chạy liên tục 24 giờ trên Jetson, cuối cùng kết luận ĐẠT hay KHÔNG ĐẠT.
#   bash tests/test_24h.sh start [số giờ]   chạy nền, mặc định 24 giờ, đóng terminal vẫn chạy
#   bash tests/test_24h.sh status           xem đã chạy bao lâu và số liệu mới nhất
#   bash tests/test_24h.sh report           xem báo cáo, xem giữa chừng cũng được
#   bash tests/test_24h.sh stop             dừng bài kiểm tra sớm (chương trình camera vẫn chạy)
# Bật camera trước: ./camera.sh start. Không tắt, bật hay dừng ghi camera nào trong lúc chạy.
# Cần tài khoản API. Không muốn gõ mật khẩu thì đặt biến môi trường CAM_USER và CAM_PASS.
#
# monitor.sh đo RAM, thread, CPU, nhiệt độ, ổ đĩa. File này thêm phần nó không làm:
#   mỗi phút   gọi API, xem trạng thái từng camera, mở trang web, ghi lại giờ của các file đang ghi
#   mỗi 5 phút lần lượt một camera: xem trực tiếp, đọc hết một file ghi đã đóng
# Kết quả nằm ở logs/test24h/<ngày giờ>/: report.txt, checks.csv, files.csv

# Ngưỡng ĐẠT, sửa theo yêu cầu của bạn
MIN_RECORDED=99.5      # % thời gian phải có hình trong file ghi, 99.5% là mất tối đa khoảng 7 phút mỗi ngày
MIN_ONLINE=99          # % số lần đo camera phải Online
MIN_OK=99              # % số lần gọi API, mở web, đọc file phải thành công
MIN_LIVE=95            # % số lần xem trực tiếp phải thành công. Mỗi ngày chỉ thử vài chục lần nên để thấp hơn
MAX_GAP=3              # giây, hai file liền nhau cách nhau quá chừng này thì tính là mất hình

STEP=60                # giây giữa hai lần đo
DEEP_EVERY=5           # bao nhiêu lần đo thì xem trực tiếp và đọc file một lần

export LC_ALL=C.UTF-8
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
SELF="$ROOT/tests/test_24h.sh"
MONITOR="$ROOT/tests/monitor.sh"
BASE="$ROOT/logs/test24h"
API="${CAM_API:-http://127.0.0.1:8080}"
RTSP="${CAM_RTSP:-rtsp://127.0.0.1:8554}"
WEB="http://127.0.0.1:${WEB_PORT:-8090}/"
TMP=""; TOKEN=""; CHILD=""; LOGIN_BLOCKED=0
cd "$ROOT" || exit 1
. tests/record_dirs.sh || exit 1

uptime_s()   { cut -d. -f1 /proc/uptime; }       # không bị ảnh hưởng khi giờ của máy bị chỉnh
latest_dir() { ls -d "$BASE"/[0-9]*/ 2> /dev/null | tail -n 1 | sed 's#/$##'; }
running_as() { tr '\0' ' ' 2> /dev/null < "/proc/$1/cmdline" | grep -qF -- "$2"; }
test_pid() {     # PID của bài kiểm tra đang chạy, không có thì rỗng
    local pid
    pid="$(cat "$BASE/pid" 2> /dev/null)"
    [ -n "$pid" ] && running_as "$pid" "test_24h.sh run" && echo "$pid"
}

# ---------- API ----------
# Mật khẩu và token đi qua stdin và file tạm chỉ mình đọc được, để không hiện khi gõ ps
login() {        # in mã HTTP, đạt thì đặt TOKEN
    local code
    printf '%s' "$PASS" | curl -s -m 30 -o "$TMP/login" -w '%{http_code}' --data-urlencode "user=$USER_NAME" \
        --data-urlencode "password@-" "$API/api/login" > "$TMP/code"
    code="$(cat "$TMP/code")"
    if [ "$code" = 200 ]; then
        TOKEN="$(sed 's/.*"token":"\([0-9a-f]*\)".*/\1/' "$TMP/login")"
        printf 'Authorization: Bearer %s' "$TOKEN" > "$TMP/header"
    fi
    rm -f "$TMP/login"
    LOGIN_CODE="$code"
}
logout() {
    [ -n "$TOKEN" ] && curl -s -m 10 -o /dev/null -H "@$TMP/header" -d "" "$API/api/logout"
    TOKEN=""
}
cameras() {      # danh sách camera vào $TMP/cams, mỗi dòng: tên,trạng thái,fps,recording. In "mã HTTP,mili giây"
    curl -s -m 10 -o "$TMP/body" -w '%{http_code} %{time_total}' -H "@$TMP/header" "$API/api/cameras" \
        | awk '{printf "%s,%d", $1, $2 * 1000}'
    grep -o '{[^}]*}' "$TMP/body" 2> /dev/null | sed -n \
        's/.*"name":"\([^"]*\)","state":"\([^"]*\)","fps":\([0-9.]*\),.*"recording":\([a-z]*\).*/\1,\2,\3,\4/p' \
        > "$TMP/cams"
    rm -f "$TMP/body"
}

# ---------- Các bài kiểm tra ----------
note() { echo "$(date +%s),$(uptime_s),$1,$2,$3,$4" >> "$DIR/checks.csv"; }   # loại, tên, kết quả, chi tiết

# Chạy lệnh ở nền rồi chờ, để lệnh stop có tác dụng ngay thay vì phải chờ lệnh này xong
waited() { "$@" > "$TMP/out" 2>&1 & CHILD=$!; wait "$CHILD"; }
reason() {       # dòng lỗi đầu tiên của lệnh vừa chạy. Bỏ dấu phẩy để không hỏng file csv
    { grep -m1 ERROR "$TMP/out" || echo "quá thời gian chờ"; } | tr ',' ' '
}

check_basic() {
    local result name state fps recording
    result="$(cameras)"
    if [ "${result%%,*}" = 401 ] && [ "$LOGIN_BLOCKED" = 0 ]; then
        # Token chỉ dùng được 12 giờ, và mất khi chương trình chạy lại
        login
        # Mật khẩu vừa bị đổi: thử mãi sẽ làm web trên cùng máy cũng bị khóa đăng nhập
        [ "$LOGIN_CODE" = 401 ] && LOGIN_BLOCKED=1
        note login - "$LOGIN_CODE" ""
        result="$(cameras)"
    fi
    note api - "$result"
    while IFS=, read -r name state fps recording; do
        note cam "$name" "$state" "$fps $recording"
    done < "$TMP/cams"
    [ "$HAS_WEB" = 1 ] && note web - "$(curl -s -m 10 -o /dev/null -w '%{http_code}' "$WEB")" ""
}

# Ghi lại giờ sửa của các file vừa được ghi. Làm mỗi phút vì file cũ có thể bị xóa trước khi test xong
check_files() {
    local cam file modified size start dirs
    for cam in $CAMS; do
        mapfile -t dirs < <(record_dirs "$cam")
        [ "${#dirs[@]}" -gt 0 ] || continue
        while read -r file modified size; do
            start="${file:11:8}"                      # 2027-01-01_12-00-00.mkv
            start="$(date -d "${file:0:10} ${start//-/:}" +%s 2> /dev/null)" || continue
            echo "$cam,$file,$start,$modified,$size" >> "$DIR/files.csv"
        done < <(find "${dirs[@]}" -maxdepth 1 -name '*.mkv' -newer "$DIR/info" -mmin -15 \
                     -printf '%f %Ts %s\n' 2> /dev/null)
    done
}

check_live() {   # $1 = camera. Đạt khi nhận đủ 100 gói hình
    if waited timeout 30 gst-launch-1.0 -q rtspsrc location="$RTSP/$1" protocols=tcp user-id=test user-pw="$TOKEN" \
           ! application/x-rtp,media=video ! fakesink num-buffers=100 sync=false
    then note live "$1" ok ""; else note live "$1" fail "$(reason)"; fi
}

check_closed_file() {   # $1 = camera. File mới nhất có thể đang mở, nên lấy file ngay trước nó
    local file files path
    # Các file của một camera có thể nằm ở nhiều ổ, xếp chung theo tên tức là theo giờ
    mapfile -t files < <(while IFS= read -r path; do ls "$path"; done < <(record_dirs "$1") 2> /dev/null \
        | grep '\.mkv$' | sort | tail -n 2)
    [ "${#files[@]}" = 2 ] || return
    file="${files[0]}"
    [[ "$file" > "$BEGIN_NAME" ]] || return           # file từ trước khi test
    path="$(record_path "$1" "$file")" || return
    if waited timeout 120 nice -n 19 gst-launch-1.0 -q filesrc location="$path" ! matroskademux \
           ! fakesink sync=false
    then note file "$1" ok "$file"
    elif [ -f "$path" ]; then note file "$1" fail "$file $(reason)"     # không tính file vừa bị xóa
    fi
}

# ---------- Chạy nền ----------
finish() {
    trap '' INT TERM
    [ -n "$CHILD" ] && kill "$CHILD" 2> /dev/null
    check_files
    logout
    # Chỉ dừng đúng bản monitor do bài này bật
    if running_as "$(cat "$ROOT/logs/monitor/pid" 2> /dev/null)" "$MON_DIR"; then bash "$MONITOR" stop > /dev/null; fi
    make_report "$DIR" > "$DIR/report.txt"
    rm -rf "$TMP"; rm -f "$BASE/pid"
}

run() {          # $1 = thư mục kết quả. Do start gọi, tài khoản và mật khẩu đọc từ stdin
    local end round=0 list cam
    DIR="$1"
    IFS= read -r USER_NAME; IFS= read -r PASS
    . "$DIR/info"                                     # HOURS, CAMS, HAS_WEB, MON_DIR, BEGIN_NAME
    echo $$ > "$BASE/pid"
    TMP="$(mktemp -d)" || exit 1
    trap finish EXIT
    trap 'exit 0' INT TERM
    login
    note login - "$LOGIN_CODE" ""
    read -r -a list <<< "$CAMS"
    end=$(($(uptime_s) + HOURS * 3600))
    while [ "$(uptime_s)" -lt "$end" ]; do
        check_basic
        check_files
        if [ $((round % DEEP_EVERY)) = 0 ] && [ -n "$TOKEN" ]; then
            cam="${list[$((round / DEEP_EVERY % ${#list[@]}))]}"
            check_live "$cam"
            check_closed_file "$cam"
        fi
        round=$((round + 1))
        sleep "$STEP" & CHILD=$!
        wait "$CHILD"
    done
}

# ---------- Báo cáo ----------
make_report() {  # $1 = thư mục kết quả. Trả về 1 nếu không đạt
    local HOURS CAMS HAS_WEB MON_DIR BEGIN_NAME body bad warn running=0 pid
    . "$1/info"
    pid="$(test_pid)"
    [ -n "$pid" ] && [ "$pid" != $$ ] && [ "$1" = "$(latest_dir)" ] && running=1     # xem giữa chừng
    body="$(report_body "$1")"
    bad="$(grep -c '^\[LỖI\]' <<< "$body")"
    warn="$(grep -c '^\[CHÚ Ý\]' <<< "$body")"
    echo "BÁO CÁO CHẠY LIÊN TỤC $HOURS GIỜ"
    if [ "$running" = 1 ]; then
        echo "CHƯA XONG, đây là kết quả tạm: $bad lỗi, $warn chú ý"
    elif [ "$bad" -gt 0 ]; then echo "KẾT LUẬN: KHÔNG ĐẠT ($bad lỗi, $warn chú ý)"
    elif [ "$warn" -gt 0 ]; then echo "KẾT LUẬN: ĐẠT, nhưng có $warn điểm cần xem lại"
    else echo "KẾT LUẬN: ĐẠT"; fi
    echo
    echo "$body"
    [ "$bad" = 0 ]
}

report_body() {
    awk -F, -v planned="$HOURS" -v step="$STEP" -v cams="$CAMS" -v web="$HAS_WEB" \
        -v min_online="$MIN_ONLINE" -v min_ok="$MIN_OK" -v min_live="$MIN_LIVE" \
        -v running="$running" '
    function rate(label, good, all, min,    p) {
        if (!all) { printf "[CHÚ Ý] %s: chưa kiểm tra được lần nào\n", label; return }
        p = good * 100 / all
        printf "%s %s: %d trên %d lần (%.1f%%)\n", (p < min ? "[LỖI]  " : "[ĐẠT]  "), label, good, all, p
    }
    {
        if (!n++) { first = $2; drift = $1 - $2 }
        last = $2
        if ($1 - $2 - drift > 60 || drift - ($1 - $2) > 60) { jumps++; drift = $1 - $2 }
    }
    $3 == "api" { api++; if ($5 == 200) { apiOk++; ms += $6; if ($6 > maxMs) maxMs = $6 } }
    $3 == "web" { webAll++; if ($5 == 200) webOk++ }
    $3 == "login" { logins++; if ($5 != 200) loginBad++ }
    $3 == "cam" {
        split($6, d, " ")
        if ($5 == "Online") { online[$4]++; fps[$4] += d[1] }
        if (d[2] == "false") paused[$4]++
    }
    $3 == "live" || $3 == "file" {
        all[$3, $4]++
        if ($5 == "ok") good[$3, $4]++
        else if (++fails <= 10) failed[fails] = "  " $4 (($3 == "live") ? ", xem trực tiếp: " : ", đọc file: ") $6
    }
    END {
        if (n < 2) { print "[CHÚ Ý] chưa đủ số liệu, chờ thêm vài phút"; exit }
        hours = (last - first) / 3600
        if (running) printf "        đã chạy %.1f trên %d giờ\n", hours, planned
        else if (last - first < planned * 3600 - 4 * step - 300)
            printf "[LỖI]   mới chạy được %.1f trên %d giờ\n", hours, planned
        else printf "[ĐẠT]   chạy đủ %.1f giờ\n", hours
        if (jumps) printf "[CHÚ Ý] giờ của máy bị chỉnh %d lần, phần \"thời gian có bản ghi\" có thể tính sai\n", jumps

        print "\n== API và web"
        rate("gọi API", apiOk, api, min_ok)
        if (apiOk) printf "        trả lời trung bình %d ms, chậm nhất %d ms\n", ms / apiOk, maxMs
        if (loginBad) printf "[LỖI]   đăng nhập không được %d trên %d lần\n", loginBad, logins
        if (web) rate("mở trang web", webOk, webAll, min_ok)
        else print "        web không chạy lúc bắt đầu nên không kiểm tra"

        print "\n== Camera"
        k = split(cams, c, " ")
        for (i = 1; i <= k; i++) {
            rate(c[i] " Online", online[c[i]], api, min_online)   # API không trả lời cũng tính là không Online
            if (online[c[i]]) printf "        trung bình %.1f fps\n", fps[c[i]] / online[c[i]]
            if (paused[c[i]]) printf "[CHÚ Ý] %s bị cho dừng ghi trong %d lần đo\n", c[i], paused[c[i]]
            rate(c[i] " xem trực tiếp", good["live", c[i]], all["live", c[i]], min_live)
            rate(c[i] " đọc hết file ghi", good["file", c[i]], all["file", c[i]], min_ok)
        }
        if (fails) print "Các lần không được, tối đa 10 dòng đầu:"
        for (i = 1; i <= fails && i <= 10; i++) print failed[i]
    }' "$1/checks.csv"

    echo
    echo "== Thời gian có bản ghi"
    report_gaps "$1"

    echo
    echo "== Số liệu của monitor.sh"
    # report của monitor.sh luôn lấy lần theo dõi mới nhất, nên phải chắc đó là lần của bài này
    if [ "$(ls -d "$ROOT"/logs/monitor/[0-9]*/ 2> /dev/null | tail -n 1)" = "$MON_DIR/" ]; then
        bash "$MONITOR" report | tail -n +3
    else
        tail -n +3 "$MON_DIR/report.txt" 2> /dev/null || echo "[CHÚ Ý] không có số liệu của monitor.sh"
    fi
}

# Giờ bắt đầu lấy từ tên file, giờ kết thúc là lần sửa cuối. File sau mở muộn hơn lúc file trước đóng là mất hình.
# Mỗi lần camera mất kết nối có thể thiếu thêm tối đa 10 giây, vì chương trình chờ 10 giây mới đóng file
report_gaps() {
    local cam begin end from to lost
    begin="$(head -n 1 "$1/checks.csv" 2> /dev/null | cut -d, -f1)"
    end="$(awk -F, '$3 == "api" {t = $1} END {print t}' "$1/checks.csv" 2> /dev/null)"
    [ -n "$begin" ] && [ -n "$end" ] && [ "$end" -gt "$begin" ] || { echo "[CHÚ Ý] chưa đủ số liệu"; return; }
    for cam in $CAMS; do
        # Mỗi file có nhiều dòng, dòng cuối cùng là đúng nhất
        awk -F, -v cam="$cam" '$1 == cam {start[$2] = $3; last[$2] = $4; size[$2] = $5}
            END {for (f in start) print start[f], last[f], size[f]}' "$1/files.csv" | sort -n \
        | awk -v cam="$cam" -v begin="$begin" -v end="$end" -v max="$MAX_GAP" -v min="$MIN_RECORDED" '
            function gap(from, to) {
                lost += to - from; gaps++
                if (to - from > worst) worst = to - from
                print "GAP", from, to, to - from
            }
            BEGIN { at = begin }
            {
                files++; bytes += $3
                if ($1 - at > max && $1 <= end) gap(at, $1)
                if ($2 > at) at = $2
            }
            END {
                if (end - at > 30) gap(at, end)       # file đang ghi có thể chậm vài giây, chưa phải mất hình
                p = 100 - lost * 100 / (end - begin)
                printf "%s %s: %.2f%%, %d file, %.1f GB, mất hình %d lần, tổng %d giây, lâu nhất %d giây\n", \
                    (p < min ? "[LỖI]  " : "[ĐẠT]  "), cam, p, files, bytes / 1e9, gaps, lost, worst
            }' > "$1/gaps.tmp"
        grep -v '^GAP' "$1/gaps.tmp"
        grep '^GAP' "$1/gaps.tmp" | sort -k4,4nr | head -n 5 | while read -r _ from to lost; do
            echo "        mất $lost giây, từ $(date -d "@$from" '+%d/%m %H:%M:%S') đến $(date -d "@$to" '+%d/%m %H:%M:%S')"
        done
    done
    rm -f "$1/gaps.tmp"
}

# ---------- Các lệnh ----------
start() {
    local hours="${1:-24}" pid out offline has_web=0 cams
    case "$hours" in *[!0-9]*|0*) echo "Số giờ phải là số nguyên lớn hơn 0"; return 2 ;; esac
    if [ -n "$(test_pid)" ]; then echo "Bài kiểm tra đang chạy rồi, xem: bash tests/test_24h.sh status"; return 1; fi
    for out in curl gst-launch-1.0 setsid; do
        command -v "$out" > /dev/null || { echo "Thiếu lệnh $out"; return 1; }
    done
    pid="$(bash camera.sh status --cam | sed -n 's/.*(PID \([0-9]*\)).*/\1/p')"
    if [ -z "$pid" ]; then echo "camera_manager chưa chạy, bật trước: ./camera.sh start"; return 1; fi
    case "$(readlink "/proc/$pid/exe")" in
        *"(deleted)") echo "Đang chạy bản cũ, vì đã build lại sau khi bật. Chạy: ./camera.sh restart"; return 1 ;;
    esac

    if [ -z "$(record_disks)" ]; then
        echo "Chưa chọn ổ rời nào nên camera không ghi hình. Chọn ở thẻ Bản ghi trên web, xem doc/VAN_HANH.md"
        return 1
    fi

    USER_NAME="${CAM_USER:-}"; PASS="${CAM_PASS:-}"
    if [ -z "$USER_NAME" ]; then read -r -p "Tài khoản API: " USER_NAME; fi
    if [ -z "$PASS" ]; then IFS= read -r -s -p "Mật khẩu: " PASS; echo; fi
    TMP="$(mktemp -d)" || return 1
    trap 'rm -rf "$TMP"' EXIT
    login
    if [ -z "$TOKEN" ]; then echo "Không đăng nhập được API (mã $LOGIN_CODE)"; return 1; fi
    cameras > /dev/null
    logout
    # Camera đang tắt hoặc đang dừng ghi từ trước thì không tính
    cams="$(awk -F, '$2 != "Stopped" && $2 != "Stopping" && $4 == "true" {printf "%s%s", s, $1; s = " "}' "$TMP/cams")"
    offline="$(awk -F, '$2 != "Online" {printf " %s (%s)", $1, $2}' "$TMP/cams")"
    if [ -z "$cams" ]; then echo "Không có camera nào đang bật và đang ghi"; return 1; fi
    [ "$(curl -s -m 10 -o /dev/null -w '%{http_code}' "$WEB")" = 200 ] && has_web=1

    if ! out="$(bash "$MONITOR" start "$hours")"; then
        echo "monitor.sh không bật được: $out"
        echo "Nếu đang có một lần theo dõi khác thì dừng nó trước: bash tests/monitor.sh stop"
        return 1
    fi
    DIR="$BASE/$(date +%Y%m%d_%H%M%S)"
    mkdir -p "$DIR" || return 1
    {
        printf 'HOURS=%q\nCAMS=%q\nHAS_WEB=%q\n' "$hours" "$cams" "$has_web"
        printf 'MON_DIR=%q\n' "$(sed -n 's/.*Kết quả: //p' <<< "$out")"
        printf 'BEGIN_NAME=%q\n' "$(date +%Y-%m-%d_%H-%M-%S)"
    } > "$DIR/info"
    : > "$DIR/checks.csv"; : > "$DIR/files.csv"
    printf '%s\n%s\n' "$USER_NAME" "$PASS" \
        | env -u CAM_USER -u CAM_PASS setsid nohup bash "$SELF" run "$DIR" > "$DIR/test.err" 2>&1 &
    sleep 3
    if [ -z "$(test_pid)" ]; then
        echo "Không chạy được:"; cat "$DIR/test.err"
        bash "$MONITOR" stop > /dev/null
        return 1
    fi
    echo "Đang kiểm tra trong $hours giờ, xong lúc $(date -d "+$hours hours" '+%H:%M ngày %d/%m'). Đóng terminal được."
    echo "Camera: $cams"
    [ -n "$offline" ] && echo "Chú ý, chưa Online:$offline"
    [ "$has_web" = 0 ] && echo "Chú ý, web đang tắt nên không kiểm tra web"
    echo "Kết quả: $DIR/report.txt"
}

stop() {
    local pid
    pid="$(test_pid)"
    if [ -z "$pid" ]; then echo "Không có bài kiểm tra nào đang chạy"; return 0; fi
    kill -TERM "$pid"
    for _ in $(seq 120); do [ -z "$(test_pid)" ] && break; sleep 0.5; done
    if [ -n "$(test_pid)" ]; then echo "Sau 60 giây vẫn chưa dừng (PID $pid)"; return 1; fi
    echo "Đã dừng. Báo cáo: $(latest_dir)/report.txt"
}

status() {
    local dir first
    dir="$(latest_dir)"
    if [ -z "$dir" ]; then echo "Chưa chạy lần nào"; return 0; fi
    . "$dir/info"
    first="$(head -n 1 "$dir/checks.csv" | cut -d, -f2)"
    if [ -n "$(test_pid)" ]; then
        awk -v s="$(($(uptime_s) - ${first:-$(uptime_s)}))" -v h="$HOURS" \
            'BEGIN {printf "Đang chạy, được %.1f trên %d giờ\n", s / 3600, h}'
    else
        echo "Không chạy. Lần gần nhất: $dir"
    fi
    echo "Lần đo mới nhất của từng loại (loại, tên, kết quả, chi tiết):"
    awk -F, '{k = $3 "," $4; if (!(k in row)) order[++n] = k; row[k] = k "," $5 "," $6}
        END {for (i = 1; i <= n; i++) print "  " row[order[i]]}' "$dir/checks.csv"
}

case "${1:-}" in
    start)  start "${2:-}" ;;
    run)    run "$2" ;;
    stop)   stop ;;
    status) status ;;
    report)
        dir="$(latest_dir)"
        if [ -z "$dir" ]; then echo "Chưa có số liệu, chạy: bash tests/test_24h.sh start"; exit 1; fi
        if [ -z "$(test_pid)" ] && [ -s "$dir/report.txt" ]; then
            cat "$dir/report.txt"
            ! grep -q 'KHÔNG ĐẠT' "$dir/report.txt"
        else
            make_report "$dir"
        fi
        ;;
    *) sed -n '2,8p' "$0"; exit 2 ;;
esac
