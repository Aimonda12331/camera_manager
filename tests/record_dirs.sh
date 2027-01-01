# Tìm nơi chứa bản ghi, dùng chung cho các script trong tests/ (không chạy riêng file này).
# Cách nhận ổ phải giống src/record/disk_finder.cpp: ổ rời đang gắn, ở gốc có file .camera_manager.
# Các hàm tính theo thư mục hiện tại, nên script gọi phải cd về gốc dự án trước.

record_disks() {     # nơi gắn của các ổ đang dùng để ghi, mỗi dòng một ổ
    local device path seen=" "
    while read -r device path _; do
        device="$(printf '%b' "$device")"; path="$(printf '%b' "$path")"     # dấu cách được viết là \040
        case "$device" in /dev/mmcblk*) continue ;; */*) ;; *) continue ;; esac
        [ "$path" != / ] && [ -e "$device" ] || continue      # ổ bị rút thì file thiết bị đã mất
        case "$seen" in *" $device "*) continue ;; esac       # một ổ gắn ở hai nơi chỉ tính một lần
        seen="$seen$device "
        [ -e "$path/.camera_manager" ] && echo "$path"
    done < "${MOUNTS_FILE:-/proc/mounts}"
}

record_dirs() {      # $1 = camera. Các thư mục đang chứa bản ghi của nó trên ổ rời, mỗi dòng một thư mục
    local disk
    while IFS= read -r disk; do
        [ -d "$disk/recordings/$1" ] && echo "$disk/recordings/$1"
    done < <(record_disks)
}

record_path() {      # $1 = camera, $2 = tên file. Đường dẫn đầy đủ, tìm cả thư mục recordings cũ
    local dir
    while IFS= read -r dir; do
        if [ -f "$dir/$2" ]; then echo "$dir/$2"; return 0; fi
    done < <(record_dirs "$1"; echo "recordings/$1")
    return 1
}
