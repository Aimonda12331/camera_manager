#!/usr/bin/env bash
# Bật, tắt phần web. Tách biệt với camera_manager. Xem cách dùng: ./web.sh

DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
ROOT="$(cd "$DIR/../.." && pwd -P)"
LOG="$ROOT/logs/web.log"
PID_FILE="$DIR/build/web.pid"
PORT="${WEB_PORT:-8090}"
VERSION=1.22.1
cd "$DIR" || exit 1

web_pid() {      # PID của server web đang chạy, không có thì rỗng
    local pid
    pid="$(cat "$PID_FILE" 2> /dev/null)"
    [ -n "$pid" ] && tr '\0' ' ' 2> /dev/null < "/proc/$pid/cmdline" | grep -qF "$DIR/server.py" && echo "$pid"
}

install() {
    local arch sha name tmp
    command -v python3 > /dev/null || { echo "Thiếu python3, cài: sudo apt install python3"; return 1; }
    case "$(uname -m)" in
        aarch64) arch=arm64; sha=8e87db9faa4f875a1edbae708cfc817ded30ea24a0a249a7f30ae46015d53bf7 ;;
        x86_64)  arch=amd64; sha=654fefeaefacec7af6b439ab918cddef24189111a50a6df23ee29aa0c0c31d13 ;;
        *) echo "Chưa hỗ trợ máy $(uname -m)"; return 1 ;;
    esac
    if [ "$(./build/mediamtx --version 2> /dev/null)" = "v$VERSION" ]; then echo "Đã có mediamtx v$VERSION"; return 0; fi
    name="mediamtx_v${VERSION}_linux_$arch.tar.gz"
    tmp="$(mktemp -d)" || return 1
    echo "Đang tải $name..."
    if curl -fL --retry 3 -o "$tmp/$name" "https://github.com/bluenviron/mediamtx/releases/download/v$VERSION/$name" &&
       echo "$sha  $tmp/$name" | sha256sum -c - &&
       mkdir -p build && tar -xzf "$tmp/$name" -C build mediamtx LICENSE; then
        rm -rf "$tmp"; echo "Đã cài $(./build/mediamtx --version)"; return 0
    fi
    rm -rf "$tmp"; echo "Cài không thành công"; return 1
}

start() {
    if [ -n "$(web_pid)" ]; then echo "Web đang chạy rồi (PID $(web_pid))"; return 0; fi
    if [ ! -x build/mediamtx ]; then echo "Chưa có mediamtx, chạy: $0 install"; return 1; fi
    mkdir -p "$ROOT/logs"
    # Lần trước bị kill -9 thì mediamtx có thể còn sót lại và giữ cổng
    pkill -f "^$DIR/build/mediamtx " 2> /dev/null && sleep 1
    if [ -f "$LOG" ] && [ "$(wc -c < "$LOG")" -gt 5242880 ]; then mv -f "$LOG" "$LOG.1"; fi
    nohup python3 "$DIR/server.py" >> "$LOG" 2>&1 < /dev/null &
    echo $! > "$PID_FILE"
    sleep 2
    if [ -z "$(web_pid)" ]; then echo "Web không chạy được, log cuối:"; tail -n 15 "$LOG"; return 1; fi
    echo "Web đã chạy. Mở trình duyệt: http://$(hostname -I 2> /dev/null | awk '{print $1}'):$PORT"
}

stop() {
    local pid
    pid="$(web_pid)"
    if [ -z "$pid" ]; then echo "Web không chạy"; return 0; fi
    kill -TERM "$pid"
    for _ in $(seq 20); do
        if [ -z "$(web_pid)" ]; then rm -f "$PID_FILE"; echo "Web đã dừng"; return 0; fi
        sleep 0.5
    done
    echo "Sau 10 giây web vẫn chưa dừng (PID $pid)"; return 1
}

case "${1:-}" in
    install)   install ;;
    substream) python3 cameras.py ;;
    start)     start ;;
    stop)      stop ;;
    restart)   stop && start ;;
    status)    if [ -n "$(web_pid)" ]; then echo "Web đang chạy (PID $(web_pid), cổng $PORT)"; else echo "Web đang tắt"; fi ;;
    log)       tail -n 50 -F "$LOG" ;;
    *) cat <<USAGE
Cách dùng: $0 LỆNH
  install      tải mediamtx, làm một lần
  substream    tìm luồng phụ H.264 cho camera H.265, làm một lần
  start        chạy nền, cổng $PORT
  stop         dừng (camera_manager vẫn ghi hình)
  restart      dừng rồi chạy lại
  status       xem đang chạy hay tắt
  log          xem log, Ctrl+C để thoát
USAGE
    exit 1 ;;
esac
