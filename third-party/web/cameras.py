#!/usr/bin/env python3
"""Đọc camera trong config/camera_IP.yaml và tìm luồng phụ H.264 cho web.

Chạy trực tiếp: python3 cameras.py    (hoặc: web.sh substream)
Camera nào đang phát H.265 thì thử vài đường dẫn luồng phụ thường gặp, tìm được thì lưu vào substreams.json.
"""
import base64
import hashlib
import json
import os
import re
import socket
import sys
from urllib.parse import quote, urlsplit

HERE = os.path.dirname(os.path.abspath(__file__))
CONFIG = os.environ.get("CAM_CONFIG", os.path.join(HERE, "..", "..", "config", "camera_IP.yaml"))
SUBSTREAMS = os.path.join(HERE, "substreams.json")
COMMON_PATHS = ["/stream2", "/stream_2", "/Streaming/Channels/102", "/cam/realmonitor?channel=1&subtype=1"]


def _value(text):
    text = text.strip()
    if text.startswith('"'):
        m = re.match(r'"(?:[^"\\]|\\.)*"', text)
        if m:
            try:
                return json.loads(m.group(0))
            except ValueError:
                return m.group(0)[1:-1]
    if text.startswith("'"):
        m = re.match(r"'((?:[^']|'')*)'", text)
        if m:
            return m.group(1).replace("''", "'")
    return "" if text.startswith("#") else re.split(r"\s#", text)[0].strip()


def load_cameras():
    """{tên: {url, user, password, codec...}}. Chỉ hiểu dạng danh sách phẳng của camera_IP.yaml,
    vì Jetson có thể chưa cài thư viện YAML cho Python"""
    cameras, current = [], None
    with open(CONFIG, encoding="utf-8-sig") as f:
        for line in f:
            m = re.match(r"^\s*(- +)?([A-Za-z_]+):(.*)$", line)
            if not m:
                continue
            if m.group(1):
                current = {}
                cameras.append(current)
            if current is not None:
                current[m.group(2)] = _value(m.group(3))
    return {c["name"]: c for c in cameras if c.get("name")}


def with_login(url, camera):
    """Thêm tài khoản của camera vào URL"""
    if not camera.get("user"):
        return url
    login = quote(camera["user"], safe="") + ":" + quote(camera.get("password", ""), safe="")
    return url.replace("://", "://" + login + "@", 1)


# ---------- Tìm luồng phụ ----------
def _digest(challenge, camera, url):
    fields = dict(re.findall(r'(\w+)="?([^",]*)"?', challenge))
    md5 = lambda s: hashlib.md5(s.encode("utf-8")).hexdigest()
    ha1 = md5("%s:%s:%s" % (camera["user"], fields.get("realm", ""), camera.get("password", "")))
    ha2 = md5("DESCRIBE:" + url)
    nonce = fields.get("nonce", "")
    extra = ""
    if "auth" in fields.get("qop", "").split(",") or fields.get("qop") == "auth":
        cnonce = os.urandom(8).hex()
        response = md5(":".join([ha1, nonce, "00000001", cnonce, "auth", ha2]))
        extra = ', qop=auth, nc=00000001, cnonce="%s"' % cnonce
    else:
        response = md5(":".join([ha1, nonce, ha2]))
    if fields.get("opaque"):
        extra += ', opaque="%s"' % fields["opaque"]
    return 'Digest username="%s", realm="%s", nonce="%s", uri="%s", response="%s"%s' % (
        camera["user"], fields.get("realm", ""), nonce, url, response, extra)


def describe(url, camera):
    """Hỏi camera về một luồng. Trả về (mã RTSP, codec), ví dụ (200, "H264")"""
    parts = urlsplit(url)
    auth = ""
    with socket.create_connection((parts.hostname, parts.port or 554), timeout=5) as s:
        reader = s.makefile("rb")
        for cseq in (1, 2):
            s.sendall(("DESCRIBE %s RTSP/1.0\r\nCSeq: %d\r\nAccept: application/sdp\r\n%s\r\n"
                       % (url, cseq, auth)).encode("utf-8"))
            m = re.match(r"RTSP/1\.0 (\d+)", reader.readline(4096).decode("latin-1"))
            code = int(m.group(1)) if m else 0
            headers = []
            while True:
                line = reader.readline(4096).decode("latin-1").strip()
                if not line:
                    break
                name, _, value = line.partition(":")
                headers.append((name.strip().lower(), value.strip()))
            size = next((v for k, v in headers if k == "content-length"), "0")
            size = int(size) if size.isdigit() else 0
            sdp = reader.read(min(size, 65536)).decode("latin-1")
            if code != 401 or auth or not camera.get("user"):
                m = re.search(r"a=rtpmap:\d+ (H26[45])/", sdp, re.I)
                return code, m.group(1).upper() if m else ""
            asks = [v for k, v in headers if k == "www-authenticate"]
            digest = next((v for v in asks if v.lower().startswith("digest")), None)
            if digest:
                auth = "Authorization: %s\r\n" % _digest(digest, camera, url)
            else:
                plain = "%s:%s" % (camera["user"], camera.get("password", ""))
                auth = "Authorization: Basic %s\r\n" % base64.b64encode(plain.encode("utf-8")).decode()
    return 401, ""


def find_substream(camera):
    url = camera["url"]
    root = url[:url.index("/", url.index("://") + 3)] if url.count("/") > 2 else url
    guesses = [re.sub(r"1(\D*)$", r"2\1", url)] + [root + p for p in COMMON_PATHS]
    for guess in dict.fromkeys(guesses):
        if guess == url:
            continue
        code, codec = describe(guess, camera)
        print("  thử %s: %s %s" % (guess, code, codec))
        if code == 200 and codec == "H264":
            return guess
        if code == 401:           # thử tiếp có thể làm camera khóa tài khoản
            print("  camera từ chối tài khoản, dừng thử")
            return None
    return None


def main():
    try:
        with open(SUBSTREAMS, encoding="utf-8") as f:
            saved = json.load(f)
    except FileNotFoundError:
        saved = {}
    for name, camera in load_cameras().items():
        if not camera.get("url"):
            print("%s: không phải camera RTSP, web dùng luồng của camera_manager" % name)
            continue
        if saved.get(name):
            print("%s: đã khai báo %s" % (name, saved[name]))
            continue
        try:
            code, codec = describe(camera["url"], camera)
            print("%s: luồng chính %s %s" % (name, code, codec))
            if code != 200 or codec != "H265":
                continue
            found = find_substream(camera)
        except (OSError, ValueError) as e:
            print("%s: không hỏi được camera: %s" % (name, e))
            continue
        if found:
            saved[name] = found
            print("  -> web sẽ dùng luồng này")
        else:
            print("  -> không thấy luồng phụ H.264. Hãy bật trong trang cài đặt camera (sub-stream, H.264)")
    with open(SUBSTREAMS, "w", encoding="utf-8") as f:
        json.dump(saved, f, indent=2)
        f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
