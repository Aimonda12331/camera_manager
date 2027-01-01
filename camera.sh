#!/usr/bin/env bash
# Bật, tắt camera_manager và web chạy nền. Xem cách dùng: ./camera.sh

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
APP="$ROOT/build/camera_manager"
LOG="$ROOT/logs/camera_manager.log"
WEB="$ROOT/third-party/web/web.sh"
STOP_TIMEOUT=30                     # giây, đủ để đóng xong các file đang ghi
MAX_LOG=$((10 * 1024 * 1024))       # log quá 10 MB thì lúc start chuyển sang file .1

cd "$ROOT" || exit 1                # config/ và recordings/ tính từ thư mục này

# In PID của chương trình đang chạy, kể cả khi được bật bằng tay. Không có thì in rỗng
find_pid() {
    local link exe pid
    for link in /proc/[0-9]*/exe; do
        exe="$(readlink "$link" 2>/dev/null)" || continue
        [ "${exe% (deleted)}" = "$APP" ] || continue      # build lại khi đang chạy thì có chữ (deleted)
        pid="${link#/proc/}"; pid="${pid%/exe}"
        tr '\0' ' ' < "/proc/$pid/cmdline" 2>/dev/null | grep -q -- '--add-user' && continue
        echo "$pid"
        return
    done
}

start() {
    local pid
    pid="$(find_pid)"
    if [ -n "$pid" ]; then echo "Camera đang chạy rồi (PID $pid)"; return 0; fi
    if [ ! -x "$APP" ]; then echo "Chưa có $APP, chạy: $0 build"; return 1; fi

    mkdir -p "$(dirname "$LOG")"
    if [ -f "$LOG" ] && [ "$(wc -c < "$LOG")" -gt "$MAX_LOG" ]; then mv -f "$LOG" "$LOG.1"; fi

    echo "===== start $(date "+%Y-%m-%d %H:%M:%S") =====" >> "$LOG"
    nohup "$APP" "$@" >> "$LOG" 2>&1 < /dev/null &
    sleep 2                          # lỗi cấu hình hay trùng cổng thì chương trình thoát ngay
    pid="$(find_pid)"
    if [ -z "$pid" ]; then
        echo "Camera không chạy được, các dòng log cuối:"
        tail -n 30 "$LOG" | awk '/^===== start/ {text = ""} {text = text $0 "\n"} END {printf "%s", text}'
        return 1
    fi
    echo "Camera đã chạy (PID $pid). Xem log: $0 log"
}

stop() {
    local pid i
    pid="$(find_pid)"
    if [ -z "$pid" ]; then echo "Camera không chạy"; return 0; fi

    echo "Đang dừng camera (PID $pid), chờ đóng file ghi..."
    kill -TERM "$pid" || return 1
    for ((i = 0; i < STOP_TIMEOUT * 2; i++)); do
        if [ -z "$(find_pid)" ]; then echo "Camera đã dừng"; return 0; fi
        sleep 0.5
    done
    echo "Sau $STOP_TIMEOUT giây camera vẫn chưa dừng. Nếu chắc chắn bị treo thì chạy: kill -9 $pid"
    return 1
}

status() {
    local pid
    pid="$(find_pid)"
    if [ -z "$pid" ]; then echo "Camera đang tắt"; return 1; fi
    echo "Camera đang chạy (PID $pid)"
    ps -o etime=,pcpu=,rss= -p "$pid" 2>/dev/null |
        awk '{printf "Thời gian chạy: %s | CPU: %s%% | RAM: %d MB\n", $1, $2, $3 / 1024}'
    if [ -d recordings ]; then echo "Bản ghi: $(du -sh recordings | cut -f1)"; fi
}

# ---------- Web ----------
# Web là chương trình riêng, do third-party/web/web.sh điều khiển
web() {
    if [ ! -f "$WEB" ]; then echo "Không có phần web ($WEB)"; return 1; fi
    bash "$WEB" "$@"
}

start_web() {
    if [ ! -x "$(dirname "$WEB")/build/mediamtx" ]; then echo "Web chưa cài, chạy: $0 install"; return 1; fi
    web start
}

# ---------- Cả hai ----------
# Kết quả chỉ tính theo camera: web hỏng thì báo, camera vẫn ghi hình
start_all() {
    start "$@" || return 1
    start_web || echo "Web không bật được, camera vẫn ghi hình"
    return 0
}

stop_all() {
    web stop            # web dừng không được thì vẫn phải dừng camera
    stop
}

status_all() {
    local result=0
    status || result=1
    web status
    return $result
}

usage() {
    cat <<USAGE
Cách dùng: $0 LỆNH [CỜ]

Lệnh:
  start [file cấu hình]     bật, mặc định dùng config/camera_IP.yaml
  stop                      tắt, chờ đóng xong file đang ghi
  restart [file cấu hình]   tắt rồi bật lại
  status                    xem đang chạy hay tắt
  log                       xem log của camera, thêm --web để xem log của web. Ctrl+C để thoát
  build                     biên dịch chương trình camera
  install                   cài web, làm một lần
  substream                 tìm luồng phụ H.264 cho web, làm một lần

Cờ cho start, stop, restart, status, không ghi thì làm cả camera và web:
  --cam                     chỉ camera
  --web                     chỉ web

Ví dụ:
  $0 start                  bật camera và web
  $0 stop --web             tắt web, camera vẫn ghi hình
  $0 restart --web          chạy lại web, không mất hình
USAGE
}

cmd=""; target=all; args=()
for arg in "$@"; do
    case "$arg" in
        --cam) [ "$target" = web ] && target=all || target=cam ;;     # ghi cả hai cờ là cả hai
        --web) [ "$target" = cam ] && target=all || target=web ;;
        -h|--help) usage; exit 0 ;;
        -*) echo "Không có cờ $arg"; echo; usage; exit 2 ;;
        *) if [ -z "$cmd" ]; then cmd="$arg"; else args+=("$arg"); fi ;;
    esac
done
# Chỉ start và restart nhận thêm file cấu hình, và chỉ camera dùng tới nó
case "$cmd" in start|restart) max=1 ;; *) max=0 ;; esac
[ "$target" = web ] && max=0
if [ "${#args[@]}" -gt "$max" ]; then echo "Thừa tham số: ${args[$max]}"; echo; usage; exit 2; fi

case "$cmd:$target" in
    start:all)   start_all "${args[@]}" ;;
    start:cam)   start "${args[@]}" ;;
    start:web)   start_web ;;
    stop:all)    stop_all ;;
    stop:cam)    stop ;;
    stop:web)    web stop ;;
    restart:all) stop_all && start_all "${args[@]}" ;;
    restart:cam) stop && start "${args[@]}" ;;
    restart:web) web stop && start_web ;;
    status:all)  status_all ;;
    status:cam)  status ;;
    status:web)  web status ;;
    log:web)     web log ;;
    log:*)       tail -n 50 -F "$LOG" ;;
    build:*)     mkdir -p build && cd build && cmake .. && cmake --build . ;;
    install:*)   web install ;;
    substream:*) web substream ;;
    *)           usage; exit 1 ;;
esac
