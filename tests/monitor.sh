#!/usr/bin/env bash
# Theo dõi camera_manager chạy dài ngày: mỗi phút ghi lại RAM, thread, file đang mở, CPU, nhiệt độ, ổ đĩa
# và camera nào không ghi hình. Chỉ đọc số liệu, không tác động tới chương trình.
#   bash tests/monitor.sh start [số giờ]   theo dõi nền, mặc định 72 giờ, đóng terminal vẫn chạy
#   bash tests/monitor.sh status           xem còn theo dõi không và số liệu mới nhất
#   bash tests/monitor.sh report           xem báo cáo, xem giữa chừng cũng được
#   bash tests/monitor.sh stop             dừng theo dõi sớm (chương trình camera vẫn chạy)
# Kết quả nằm ở logs/monitor/<ngày giờ>/: report.txt, data.csv, events.log

export LC_ALL=C.UTF-8               # số thập phân luôn dùng dấu chấm
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)"
SELF="$ROOT/tests/monitor.sh"
APP="$ROOT/build/camera_manager"
BASE="$ROOT/logs/monitor"
INTERVAL="${MONITOR_INTERVAL:-60}"  # giây giữa hai lần đo
cd "$ROOT" || exit 1
. tests/record_dirs.sh || exit 1

is_app() {       # PID $1 có phải chương trình chính không
    local exe
    exe="$(readlink "/proc/$1/exe" 2> /dev/null)" || return 1
    [ "${exe% (deleted)}" = "$APP" ] || return 1
    ! tr '\0' ' ' 2> /dev/null < "/proc/$1/cmdline" | grep -q -- '--add-user'
}
find_pid() {
    local d
    for d in /proc/[0-9]*; do
        if is_app "${d#/proc/}"; then echo "${d#/proc/}"; return; fi
    done
}
monitor_pid() {  # PID của bản theo dõi đang chạy, không có thì rỗng
    local pid
    pid="$(cat "$BASE/pid" 2> /dev/null)"
    [ -n "$pid" ] && tr '\0' ' ' 2> /dev/null < "/proc/$pid/cmdline" | grep -q 'monitor\.sh run' && echo "$pid"
}
latest_dir() { ls -d "$BASE"/[0-9]*/ 2> /dev/null | tail -n 1 | sed 's#/$##'; }

# Tên các camera đang bật trong file cấu hình $1
camera_names() {
    tr -d '\r' < "$1" | awk '
        function flush() { if (name != "" && on) print name }
        /^[ \t]*#/ { next }
        { sub(/[ \t]#.*/, "") }
        /^[ \t]*- / { flush(); name = ""; on = 1; sub(/- /, "  ") }
        /^[ \t]*name:/ { sub(/^[ \t]*name:[ \t]*/, ""); gsub(/["\047 \t]/, ""); name = $0 }
        /^[ \t]*enabled:[ \t]*(false|no|off)/ { on = 0 }
        END { flush() }'
}

temperature() {  # độ C cao nhất. Bỏ PMIC vì trên Jetson Nano cảm biến này luôn báo 100
    local zone max=0 t
    for zone in /sys/class/thermal/thermal_zone*; do
        grep -qi pmic "$zone/type" 2> /dev/null && continue
        t="$(cat "$zone/temp" 2> /dev/null)"
        case "$t" in ''|*[!0-9]*) continue ;; esac
        [ "$t" -gt "$max" ] && max="$t"
    done
    echo $((max / 1000))
}

# ------------------------------------------------------------------------------
# Đo một lần, thêm một dòng vào data.csv. Dùng các biến PID, CAMS, PREV_* của run
sample() {
    local up id=- ram=0 threads=0 fds=0 cpu=0 ticks start mem disk missing="" cam path dirs disks
    up="$(cut -d. -f1 /proc/uptime)"

    if [ -z "$PID" ] || ! is_app "$PID"; then
        if [ -n "$PID" ]; then
            echo "$(date '+%Y-%m-%d %H:%M:%S') [MONITOR] không còn thấy chương trình PID $PID" >> "$DIR/events.log"
            # Kernel có giết vì hết RAM, hoặc chương trình có bị segfault thì dòng này cho biết
            dmesg 2> /dev/null | grep -iE 'out of memory|oom|killed process|segfault|camera_manager' \
                | tail -n 10 | sed 's/^/[DMESG] /' >> "$DIR/events.log"
        fi
        PID="$(find_pid)"
        PREV_ID=""
    fi
    if [ -n "$PID" ]; then
        read -r ticks start <<< "$(awk '{print $14 + $15, $22}' "/proc/$PID/stat" 2> /dev/null)"
        read -r ram threads <<< "$(awk '/^VmRSS|^VmSwap/ {r += $2} /^Threads/ {t = $2} END {print r + 0, t + 0}' \
            "/proc/$PID/status" 2> /dev/null)"
        fds="$(ls "/proc/$PID/fd" 2> /dev/null | wc -l)"
        if [ -n "$start" ] && [ "${ram:-0}" -gt 0 ]; then
            id="$PID:$start"
            if [ "$id" = "$PREV_ID" ] && [ "$up" -gt "$PREV_UP" ]; then
                cpu=$(((ticks - PREV_TICKS) * 100 / TCK / (up - PREV_UP)))      # 100 = một nhân chạy hết
            fi
            PREV_ID="$id"; PREV_TICKS="$ticks"; PREV_UP="$up"
        fi
    fi

    # Camera đang ghi thì file mới nhất luôn vừa được sửa
    for cam in $CAMS; do
        mapfile -t dirs < <(record_dirs "$cam")
        [ "${#dirs[@]}" -gt 0 ] && [ -n "$(find "${dirs[@]}" -type f -mmin -2 2> /dev/null | head -n 1)" ] \
            || missing="$missing $cam"
    done
    mem="$(awk '/^MemAvailable/ {print int($2 / 1024)}' /proc/meminfo)"
    # Nhiều ổ thì lấy ổ đầy nhất. Không còn ổ nào thì để trống, report sẽ báo
    mapfile -t disks < <(record_disks)
    disk=","
    [ "${#disks[@]}" -gt 0 ] && disk="$(for path in "${disks[@]}"; do
        df -Pm "$path" 2> /dev/null | awk 'NR == 2 {sub(/%/, "", $5); print $5 "," $4}'
    done | sort -t, -k1,1nr | head -n 1)"

    echo "$(date '+%Y-%m-%d %H:%M:%S'),$up,$id,$ram,$threads,$fds,$cpu,${mem:-0},$(temperature),${disk:-,},${missing# }" \
        >> "$DIR/data.csv"
}

run() {          # $1 = số giờ, $2 = thư mục kết quả. Chạy nền, do start gọi
    local config log end
    DIR="$2"
    echo $$ > "$BASE/pid"
    PID="$(find_pid)"; PREV_ID=""; PREV_TICKS=0; PREV_UP=0
    TCK="$(getconf CLK_TCK 2> /dev/null || echo 100)"
    config="$(tr '\0' '\n' < "/proc/$PID/cmdline" | sed -n 2p)"
    CAMS="$(camera_names "${config:-config/camera_IP.yaml}" | tr '\n' ' ')"
    log="$(readlink "/proc/$PID/fd/1")"
    [ -f "$log" ] || log="$ROOT/logs/camera_manager.log"

    echo "# interval=$INTERVAL hours=$1 cams=$CAMS" > "$DIR/data.csv"
    echo "time,uptime,id,ram_kb,threads,fds,cpu,mem_avail_mb,temp,disk_pct,disk_free_mb,not_recording" >> "$DIR/data.csv"
    : > "$DIR/events.log"
    # Log của chương trình chỉ giữ khoảng 20 MB, nên chép lại các dòng đáng chú ý, bỏ dòng fps mỗi 5 giây
    tail --pid=$$ -n 0 -F "$log" 2> /dev/null \
        | grep -a --line-buffered -vE ': [0-9.]+ fps, [0-9.]+ Mbps$' >> "$DIR/events.log" &

    trap 'make_report "$DIR" > "$DIR/report.txt"; rm -f "$BASE/pid"' EXIT
    trap 'exit 0' INT TERM
    end=$(($(cut -d. -f1 /proc/uptime) + $1 * 3600))      # theo uptime nên đổi giờ hệ thống không ảnh hưởng
    while [ "$(cut -d. -f1 /proc/uptime)" -lt "$end" ]; do
        sample
        sleep "$INTERVAL" & wait $!                       # wait để lệnh stop có tác dụng ngay
    done
}

# ------------------------------------------------------------------------------
make_report() {  # $1 = thư mục kết quả
    echo "BÁO CÁO THEO DÕI CAMERA_MANAGER"
    echo
    awk -F, '
    function median(a, from, to,    i, j, v, b, n) {
        n = 0
        for (i = from; i <= to; i++) {
            v = a[i]
            for (j = n; j > 0 && b[j] > v; j--) b[j + 1] = b[j]
            b[j + 1] = v; n++
        }
        return b[int((n + 1) / 2)]
    }
    # So phần tư cuối với phần tư đầu. limit: tăng quá mức này mới đáng ngờ
    function trend(label, a, unit, limit, pct,    q, first, last, grow) {
        q = int(m / 4)
        first = median(a, 1, q); last = median(a, m - q + 1, m); grow = last - first
        printf "%s %s: %.0f -> %.0f %s (%+.1f mỗi ngày)\n", \
            (grow > limit && grow > first * pct / 100) ? "[CHÚ Ý]" : "[ĐẠT]  ", \
            label, first, last, unit, grow / (span * 0.75) * 24
    }
    function hours(s) { return sprintf("%.1f giờ", s / 3600) }

    /^#/ {
        split($0, p, " cams="); ncam = split(p[2], cams, " ")
        split(p[1], h, /[= ]+/); interval = h[3]; planned = h[5]
        next
    }
    /^time/ || NF < 12 { next }
    {
        n++
        time[n] = $1; up[n] = $2; id[n] = $3; ram[n] = $4 / 1024; thr[n] = $5; fd[n] = $6
        cpu[n] = $7; avail[n] = $8; temp[n] = $9; disk[n] = $10; free[n] = $11
        if ($3 == "-") down++
        else {
            if (!($3 in life)) lives++
            life[$3]++
            if (life[$3] > life[longest]) longest = $3
        }
        if (n > 1 && up[n] - up[n - 1] > 2 * interval + 30) {
            gaps++
            if (up[n] - up[n - 1] > worst) worst = up[n] - up[n - 1]
        }
        k = split($12, miss, " ")
        for (i = 1; i <= k; i++) lost[miss[i]]++
        if (n == 1 || avail[n] < minAvail) minAvail = avail[n]
        if (temp[n] > maxTemp) maxTemp = temp[n]
        if ($10 == "") noDisk++
        if (disk[n] + 0 > maxDisk) maxDisk = disk[n] + 0
    }
    END {
        if (n < 2) { print "Chưa đủ số liệu, chờ thêm vài phút."; exit }
        total = up[n] - up[1]
        printf "Từ %s đến %s, %s trên %s giờ dự định, %d lần đo\n\n", time[1], time[n], hours(total), planned, n

        if (total < planned * 3600 - 2 * interval - 30) print "[CHÚ Ý] chưa theo dõi đủ thời gian dự định"
        if (gaps) printf "[CHÚ Ý] %d lần số liệu bị ngắt quãng, dài nhất %d giây (máy hoặc ổ đĩa bị treo?)\n", gaps, worst
        if (down) printf "[LỖI]   chương trình không chạy trong %d trên %d lần đo\n", down, n
        if (lives > 1) printf "[LỖI]   chương trình đã chạy lại %d lần (bỏ qua nếu do bạn tự bật lại)\n", lives - 1
        if (!down && lives == 1) print "[ĐẠT]   chương trình chạy liên tục, không thoát lần nào"

        # Tìm rò rỉ trên lần chạy dài nhất, bỏ giờ đầu vì lúc mới theo dõi RAM có thể còn tăng
        for (i = 1; i <= n; i++) if (id[i] == longest && longest != "") {
            if (!from) from = up[i]
            if (up[i] - from < 3600) continue
            m++; r[m] = ram[i]; t[m] = thr[i]; f[m] = fd[i]; u[m] = up[i]
        }
        span = m > 1 ? (u[m] - u[1]) / 3600 : 0
        if (span < 6) print "[CHÚ Ý] cần ít nhất 7 giờ chạy liên tục mới kết luận được về rò rỉ"
        else {
            trend("RAM", r, "MB", 20, 10)
            trend("số thread", t, "", 3, 0)
            trend("số file đang mở", f, "", 5, 0)
        }

        for (i = 1; i <= ncam; i++) {
            c = lost[cams[i]] + 0
            printf "%s %s không ghi hình ở %d trên %d lần đo (%.1f%%)\n", \
                (c > n / 100 ? "[CHÚ Ý]" : "[ĐẠT]  "), cams[i], c, n, c * 100 / n
        }
        if (!ncam) print "[CHÚ Ý] không đọc được tên camera trong file cấu hình"
        printf "%s RAM trống của máy thấp nhất %d MB\n", (minAvail < 200 ? "[CHÚ Ý]" : "[ĐẠT]  "), minAvail
        printf "%s nhiệt độ cao nhất %d độ C\n", (maxTemp >= 85 ? "[CHÚ Ý]" : "[ĐẠT]  "), maxTemp
        if (noDisk) printf "[LỖI]   không có ổ ghi nào ở %d trên %d lần đo (ổ chưa chọn, bị rút hoặc mất nguồn)\n", noDisk, n
        if (noDisk < n) printf "%s ổ ghi đầy nhất tới %d%%\n", (maxDisk > 92 ? "[CHÚ Ý]" : "[ĐẠT]  "), maxDisk

        print "\nDiễn biến (RAM thấp nhất-cao nhất; CPU 100% = một nhân; 0 = chương trình tắt)"
        print "Bắt đầu lúc          RAM MB     thread  file  CPU%  temp  disk%  free MB"
        rows = n < 12 ? n : 12
        for (w = 0; w < rows; w++) {
            a = int(w * n / rows) + 1; b = int((w + 1) * n / rows)
            lo = hi = ram[a]; th = fm = cs = tm = 0
            for (i = a; i <= b; i++) {
                if (ram[i] < lo) lo = ram[i]
                if (ram[i] > hi) hi = ram[i]
                if (thr[i] > th) th = thr[i]
                if (fd[i] > fm) fm = fd[i]
                if (temp[i] > tm) tm = temp[i]
                cs += cpu[i]
            }
            printf "%s  %-10s %6d %5d %5d %5d %6d %8d\n", time[a], int(lo) "-" int(hi), th, fm, cs / (b - a + 1), tm, disk[b], free[b]
        }
    }' "$1/data.csv"

    echo
    echo "Số lần mỗi camera phải kết nối lại:"
    grep -a 'kết nối lại sau' "$1/events.log" | sed 's/.*\[INFO\] *//; s/: kết nối lại sau.*//' \
        | sort | uniq -c | grep . || echo "  không có"
    echo
    echo "Các lỗi trong log, nhiều nhất trước:"
    grep -a '\[ERROR\]' "$1/events.log" | sed 's/.*\[ERROR\] *//' \
        | sort | uniq -c | sort -rn | head -n 15 | grep . || echo "  không có"
    if grep -aqE '\[MONITOR\]|\[DMESG\]' "$1/events.log"; then
        echo
        echo "Lúc chương trình biến mất:"
        grep -aE -B 5 '\[MONITOR\]|\[DMESG\]' "$1/events.log" | tail -n 40
    fi
}

# ------------------------------------------------------------------------------
case "${1:-}" in
    start)
        hours="${2:-72}"
        case "$hours" in *[!0-9]*|0*) echo "Số giờ phải là số nguyên lớn hơn 0"; exit 2 ;; esac
        if [ -n "$(monitor_pid)" ]; then echo "Đang theo dõi rồi, xem: bash tests/monitor.sh status"; exit 1; fi
        if [ -z "$(find_pid)" ]; then echo "camera_manager chưa chạy, bật trước: ./camera.sh start"; exit 1; fi
        dir="$BASE/$(date +%Y%m%d_%H%M%S)"
        mkdir -p "$dir" || exit 1
        setsid nohup bash "$SELF" run "$hours" "$dir" > "$dir/monitor.err" 2>&1 < /dev/null &
        sleep 3
        if [ -z "$(monitor_pid)" ]; then echo "Không chạy được:"; cat "$dir/monitor.err"; exit 1; fi
        echo "Đang theo dõi trong $hours giờ. Kết quả: $dir"
        [ -z "$(record_disks)" ] && echo "Chú ý, chưa chọn ổ rời nào nên camera không ghi hình"
        sed -n '1s/.*cams=/Camera: /p' "$dir/data.csv"
        ;;
    run) run "$2" "$3" ;;
    stop)
        pid="$(monitor_pid)"
        if [ -z "$pid" ]; then echo "Không có bản theo dõi nào đang chạy"; exit 0; fi
        kill -TERM "$pid"
        for _ in $(seq 20); do [ -z "$(monitor_pid)" ] && break; sleep 0.5; done
        echo "Đã dừng. Báo cáo: $(latest_dir)/report.txt"
        ;;
    status)
        if [ -n "$(monitor_pid)" ]; then echo "Đang theo dõi"; else echo "Không theo dõi"; fi
        dir="$(latest_dir)"
        [ -n "$dir" ] && sed -n 2p "$dir/data.csv" && tail -n 3 "$dir/data.csv"
        ;;
    report)
        dir="$(latest_dir)"
        if [ -z "$dir" ]; then echo "Chưa có số liệu, chạy: bash tests/monitor.sh start"; exit 1; fi
        make_report "$dir" | tee "$dir/report.txt"
        ;;
    *) sed -n '2,8p' "$0"; exit 2 ;;
esac
