#!/usr/bin/env python3
"""Server web của camera_manager, chạy tách biệt với chương trình chính.

Trình duyệt chỉ nói chuyện với server này:
  /            giao diện trong static/
  /api/...     chuyển tiếp tới API của camera_manager (cổng 8080)
  /live/<cam>  mở hình trực tiếp, chuyển tiếp tới mediamtx (WebRTC)

Token nằm trong cookie HttpOnly, JavaScript không đọc được. Chỉ dùng thư viện có sẵn của Python 3.6.
"""
import http.client
import json
import os
import re
import signal
import subprocess
import sys
import threading
import time
from http.cookies import CookieError, SimpleCookie
from http.server import BaseHTTPRequestHandler, HTTPServer
from socketserver import ThreadingMixIn
from urllib.parse import quote, unquote, urlsplit

from cameras import load_cameras, with_login

HERE = os.path.dirname(os.path.abspath(__file__))
STATIC = os.path.join(HERE, "static")
SUBSTREAMS = os.path.join(HERE, "substreams.json")
MEDIAMTX = os.environ.get("MEDIAMTX", os.path.join(HERE, "build", "mediamtx"))

WEB_PORT = int(os.environ.get("WEB_PORT", "8090"))
API = ("127.0.0.1", int(os.environ.get("CAM_API_PORT", "8080")))
RTSP_PORT = int(os.environ.get("CAM_RTSP_PORT", "8554"))
MTX_API = ("127.0.0.1", 9997)
MTX_WEBRTC = ("127.0.0.1", 8889)

MAX_BODY = 256 * 1024
TYPES = {".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".svg": "image/svg+xml"}
NAME = r"([A-Za-z0-9_\-]{1,64})"
NO_CODEC = "Trình duyệt này không xem được H.265. Hãy dùng luồng phụ H.264: ./camera.sh substream"

live_locks = {}                  # mỗi camera một khóa, xem open_live
live_locks_guard = threading.Lock()


def log(text):
    print(time.strftime("%Y-%m-%d %H:%M:%S ") + text, flush=True)


class Failure(Exception):
    """Lỗi trả về cho trình duyệt dạng {"error": ...}"""

    def __init__(self, code, text):
        super().__init__(text)
        self.code = code


def request(address, method, path, body=None, headers=None, timeout=40, source=None):
    """Gửi một yêu cầu HTTP trong máy, trả về (kết nối, phản hồi). Bên gọi phải đóng kết nối."""
    conn = http.client.HTTPConnection(address[0], address[1], timeout=timeout,
                                      source_address=(source, 0) if source else None)
    try:
        conn.request(method, path, body=body, headers=headers or {})
        return conn, conn.getresponse()
    except Exception:
        conn.close()
        raise


def mediamtx(address, method, path, body=None, headers=None):
    """Gọi mediamtx, trả về (mã, header, nội dung)"""
    try:
        conn, res = request(address, method, path, body, headers, timeout=20)
    except (OSError, http.client.HTTPException):
        raise Failure(502, "mediamtx chưa chạy, xem log bằng: ./camera.sh log --web")
    try:
        return res.status, res.headers, res.read()
    except (OSError, http.client.HTTPException):
        raise Failure(502, "mediamtx ngắt kết nối giữa chừng")
    finally:
        conn.close()


def source_of(camera, token):
    """Nơi mediamtx lấy hình: luồng phụ nếu có khai báo, không thì từ camera_manager"""
    try:
        with open(SUBSTREAMS, encoding="utf-8") as f:
            url = json.load(f).get(camera)
    except FileNotFoundError:
        url = None
    except (ValueError, AttributeError):
        raise Failure(500, "file substreams.json sai cú pháp")
    main = load_cameras().get(camera, {}) if url else {}
    # Camera có thể đã bị xóa rồi thêm lại với địa chỉ khác, khi đó luồng phụ cũ là của camera khác
    if url and urlsplit(url).hostname == urlsplit(main.get("url", "")).hostname:
        return with_login(url, main)
    return "rtsp://web:%s@127.0.0.1:%d/%s" % (quote(token, safe=""), RTSP_PORT, camera)


def explain(code, body, camera):
    """Đổi lỗi của mediamtx thành câu dễ hiểu"""
    try:
        text = str(json.loads(body.decode("utf-8", "replace")).get("error", ""))
    except (ValueError, AttributeError):
        text = ""
    log("%s: mediamtx trả lỗi %d %s" % (camera, code, re.sub(r"//[^\s]*@", "//***@", text)))
    if "codec" in text.lower():
        return Failure(415, NO_CODEC)
    return Failure(503, "Chưa lấy được hình từ camera")


def open_live(camera, token, offer):
    """Mở một phiên xem. Trả về (SDP trả lời, mã phiên)"""
    with live_locks_guard:
        lock = live_locks.setdefault(camera, threading.Lock())
    # Đổi cấu hình một đường hình sẽ ngắt người đang xem nó, nên chỉ đổi khi chưa có hình.
    # Khóa giữ tới khi mở xong, để hai người vào cùng lúc không ngắt nhau
    with lock:
        code, _, body = mediamtx(MTX_API, "GET", "/v3/paths/get/" + camera)
        if code != 200 or not json.loads(body.decode("utf-8")).get("ready"):
            conf = {"source": source_of(camera, token), "sourceOnDemand": True, "rtspTransport": "tcp",
                    "sourceOnDemandStartTimeout": "10s", "sourceOnDemandCloseAfter": "10s"}
            code, _, body = mediamtx(MTX_API, "POST", "/v3/config/paths/replace/" + camera,
                                     json.dumps(conf).encode(), {"Content-Type": "application/json"})
            if code != 200:
                raise explain(code, body, camera)
        code, headers, body = mediamtx(MTX_WEBRTC, "POST", "/" + camera + "/whep", offer,
                                       {"Content-Type": "application/sdp"})
    if code != 201:
        raise explain(code, body, camera)
    session = headers.get("Location", "").rsplit("/", 1)[-1]
    if re.search(rb"^(m=video 0 |a=inactive)", body, re.M):
        # mediamtx vẫn trả 201 khi trình duyệt không có codec này, chỉ từ chối ngầm trong SDP
        mediamtx(MTX_WEBRTC, "DELETE", "/%s/whep/%s" % (camera, session))
        raise Failure(415, NO_CODEC)
    return body, session


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "camera_web"
    sys_version = ""
    timeout = 300                # giây, kết nối bỏ không thì tự đóng

    def log_message(self, *args):
        pass                     # trình duyệt hỏi trạng thái liên tục, không ghi log từng yêu cầu

    # ---------- Trả lời ----------
    def send(self, code, body, content_type, headers=()):
        self.send_response(code)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("X-Frame-Options", "DENY")
        for name, value in headers:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def send_json(self, code, data, headers=()):
        self.send(code, json.dumps(data, ensure_ascii=False).encode("utf-8"), "application/json",
                  [("Cache-Control", "no-store")] + list(headers))

    # ---------- Đọc yêu cầu ----------
    def token(self):
        try:
            cookie = SimpleCookie(self.headers.get("Cookie", "")).get("cam_token")
        except CookieError:
            return ""
        value = cookie.value if cookie else ""
        return value if re.match(r"^[A-Za-z0-9_\-+/=.]+$", value) else ""

    def read_body(self):
        try:
            size = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            size = -1
        if size < 0 or size > MAX_BODY or self.headers.get("Transfer-Encoding"):
            self.close_connection = True
            raise Failure(400, "yêu cầu không hợp lệ")
        return self.rfile.read(size)

    def check_origin(self):
        """Trang web khác không được mượn trình duyệt của người dùng để ra lệnh"""
        origin = self.headers.get("Origin")
        if origin and urlsplit(origin).netloc != self.headers.get("Host"):
            raise Failure(403, "yêu cầu đến từ trang web khác")

    def api(self, method, path, body=None, headers=None):
        # API khóa đăng nhập sai theo IP. Đổi 192.168.10.25 thành 127.168.10.25 (vẫn là máy này)
        # để một người gõ sai không khóa luôn những người khác
        source = "127." + self.client_address[0].split(".", 1)[1]
        send = {"Authorization": "Bearer " + self.token()}
        send.update(headers or {})
        try:
            return request(API, method, path, body, send, source=source)
        except (OSError, http.client.HTTPException):
            raise Failure(502, "camera_manager chưa chạy")

    # ---------- Đường dẫn ----------
    def handle_request(self):
        try:
            body = b""
            if self.command != "GET":
                body = self.read_body()
                self.check_origin()
            path = urlsplit(self.path).path
            live = re.match("^/live/" + NAME + "(?:/" + NAME + ")?$", path)
            camera = re.match("^/api/cameras/" + NAME + "$", path)
            if self.command == "POST" and path == "/api/login":
                self.login(body)
            elif path.startswith("/api/") and self.command in ("GET", "POST"):
                self.forward(path, body)
            elif camera and self.command == "DELETE":
                self.remove_camera(camera.group(1))
            elif live and self.command == "POST" and not live.group(2):
                self.live_start(live.group(1), body)
            elif live and self.command == "DELETE" and live.group(2):
                self.live_stop(live.group(1), live.group(2))
            elif self.command == "GET":
                self.static(path)
            else:
                raise Failure(404, "không có đường dẫn này")
        except Failure as e:
            self.send_json(e.code, {"error": str(e)})
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            self.close_connection = True          # người xem đóng trang giữa chừng
        except OSError as e:
            log("lỗi kết nối: %s" % e)
            self.close_connection = True

    do_GET = do_POST = do_DELETE = handle_request

    def static(self, path):
        name = path.lstrip("/") or "index.html"
        if name not in os.listdir(STATIC):        # chỉ nhận đúng tên file có trong static/
            raise Failure(404, "không có đường dẫn này")
        with open(os.path.join(STATIC, name), "rb") as f:
            body = f.read()
        kind = TYPES.get(os.path.splitext(name)[1], "application/octet-stream")
        self.send(200, body, kind + "; charset=utf-8", [
            ("Cache-Control", "no-cache"),
            ("Content-Security-Policy", "default-src 'self'; media-src 'self' blob:; frame-ancestors 'none'")])

    def login(self, body):
        conn, res = self.api("POST", "/api/login", body, {"Content-Type": "application/x-www-form-urlencoded"})
        try:
            data = json.loads(res.read().decode("utf-8"))
        except ValueError:
            raise Failure(502, "camera_manager trả lời không hợp lệ")
        finally:
            conn.close()
        if res.status != 200:
            return self.send_json(res.status, {"error": data.get("error", "không đăng nhập được")})
        self.send_json(200, {"ok": True}, [
            ("Set-Cookie", "cam_token=%s; Path=/; Max-Age=43200; HttpOnly; SameSite=Strict" % data["token"])])

    def forward(self, path, body):
        """Chuyển tiếp nguyên vẹn tới camera_manager. Bản ghi được gửi từng phần, không nạp cả file vào RAM"""
        headers = {k: self.headers[k] for k in ("Range", "Content-Type") if self.headers.get(k)}
        conn, res = self.api(self.command, self.path, body if self.command == "POST" else None, headers)
        try:
            self.send_response(res.status)
            for name in ("Content-Type", "Content-Range", "Accept-Ranges", "Retry-After"):
                if res.headers.get(name):
                    self.send_header(name, res.headers[name])
            length = res.headers.get("Content-Length")
            if length is None:
                self.close_connection = True
                self.send_header("Connection", "close")
            else:
                self.send_header("Content-Length", length)
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            parts = path.split("/")               # /api/recordings/cam_1/2027-01-01_12-00-00.mkv
            if len(parts) == 5 and res.status in (200, 206):
                safe = re.sub(r"[^A-Za-z0-9_.\-]", "_", unquote(parts[3]) + "_" + unquote(parts[4]))
                self.send_header("Content-Disposition", 'attachment; filename="%s"' % safe)
            if path == "/api/logout":
                self.send_header("Set-Cookie", "cam_token=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict")
            self.end_headers()
            sent = 0
            while True:
                chunk = res.read(64 * 1024)
                if not chunk:
                    break
                self.wfile.write(chunk)
                sent += len(chunk)
            if length is not None and sent != int(length):
                self.close_connection = True      # nguồn bị ngắt giữa chừng, báo cho trình duyệt biết
        except http.client.HTTPException:
            self.close_connection = True
        finally:
            conn.close()

    def remove_camera(self, camera):
        conn, res = self.api("DELETE", "/api/cameras/" + camera)
        try:
            body = res.read()
        finally:
            conn.close()
        if res.status == 200:
            # Người đang xem luồng phụ nhận hình thẳng từ camera, nên phải tự ngắt họ ở đây
            try:
                mediamtx(MTX_API, "DELETE", "/v3/config/paths/delete/" + camera)
            except Failure:
                pass                 # mediamtx chưa chạy thì cũng không có ai đang xem
        self.send(res.status, body, "application/json", [("Cache-Control", "no-store")])

    def check_login(self):
        """Trả về danh sách camera nếu token còn dùng được"""
        conn, res = self.api("GET", "/api/cameras")
        try:
            data = res.read()
        finally:
            conn.close()
        if res.status != 200:
            raise Failure(401, "chưa đăng nhập hoặc token hết hạn")
        return {c["name"]: c["state"] for c in json.loads(data.decode("utf-8"))}

    def live_start(self, camera, offer):
        cameras = self.check_login()
        if camera not in cameras:
            raise Failure(404, "không có camera này")
        if cameras[camera] != "Online":
            raise Failure(503, "Camera đang không có hình")
        answer, session = open_live(camera, self.token(), offer)
        self.send(201, answer, "application/sdp", [("Location", "/live/%s/%s" % (camera, session))])

    def live_stop(self, camera, session):
        self.check_login()
        mediamtx(MTX_WEBRTC, "DELETE", "/%s/whep/%s" % (camera, session))
        self.send_json(200, {"ok": True})


class Server(ThreadingMixIn, HTTPServer):
    daemon_threads = True
    request_queue_size = 32

    def handle_error(self, req, client_address):
        error = sys.exc_info()[1]
        if not isinstance(error, OSError):        # OSError: người xem đóng trang giữa chừng, không cần ghi
            log("lỗi khi phục vụ %s: %r" % (client_address[0], error))


class MediaMtx:
    """Chạy mediamtx kèm theo server web, tự bật lại nếu nó thoát"""

    def __init__(self):
        self.stopping = threading.Event()
        self.process = None
        self.lock = threading.Lock()
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while not self.stopping.is_set():
            started = time.monotonic()
            with self.lock:
                if self.stopping.is_set():
                    return
                try:
                    self.process = subprocess.Popen([MEDIAMTX, os.path.join(HERE, "mediamtx.yml")])
                except OSError as e:
                    log("không chạy được mediamtx: %s. Cài bằng: ./camera.sh install" % e)
                    return
            code = self.process.wait()
            if self.stopping.is_set():
                return
            log("mediamtx đã thoát (mã %s), bật lại" % code)
            self.stopping.wait(2 if time.monotonic() - started > 30 else 10)

    def stop(self):
        self.stopping.set()
        with self.lock:
            process = self.process
        if process and process.poll() is None:
            process.terminate()
            try:
                process.wait(5)
            except subprocess.TimeoutExpired:
                process.kill()


def main():
    try:
        server = Server(("0.0.0.0", WEB_PORT), Handler)
    except OSError as e:
        log("không mở được cổng %d: %s" % (WEB_PORT, e))
        return 1

    def on_signal(*_):           # shutdown() phải gọi từ thread khác, nếu không sẽ tự chờ chính mình
        threading.Thread(target=server.shutdown, daemon=True).start()

    signal.signal(signal.SIGTERM, on_signal)
    signal.signal(signal.SIGINT, on_signal)
    media = MediaMtx()
    log("web chạy ở cổng %d" % WEB_PORT)
    try:
        server.serve_forever()
    finally:
        media.stop()
        log("web đã dừng")
    return 0


if __name__ == "__main__":
    sys.exit(main())
