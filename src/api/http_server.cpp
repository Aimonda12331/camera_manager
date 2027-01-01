#include "api/http_server.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

#include <httplib.h>

#include "api/auth.hpp"
#include "api/camera_form.hpp"
#include "app/camera_manager.hpp"
#include "core/logger.hpp"
#include "record/disk_finder.hpp"
#include "record/keep_days.hpp"
#include "record/recordings.hpp"
#include "record/retention.hpp"

// Bọc chữ trong dấu nháy theo chuẩn JSON
static std::string quote(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') out += '\\';
        out += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
    }
    return out + "\"";
}

static std::string toJson(const CameraStatus& s) {
    char numbers[128];
    std::snprintf(numbers, sizeof(numbers), ",\"fps\":%.1f,\"mbps\":%.2f,\"recording\":%s,\"writing\":%s}",
                  s.fps, s.mbps, s.recording ? "true" : "false", s.writing ? "true" : "false");
    return "{\"name\":" + quote(s.name) + ",\"state\":" + quote(toString(s.state)) + numbers;
}

static std::string toJson(const Recording& r) {
    return "{\"camera\":" + quote(r.camera) + ",\"file\":" + quote(r.file) +
           ",\"start\":" + quote(r.start) + ",\"end\":" + quote(r.end) +
           ",\"size\":" + std::to_string(r.size) +
           ",\"recording\":" + (r.recording ? "true" : "false") + "}";
}

static bool hasCamera(const CameraManager& manager, const std::string& name) {
    for (const auto& s : manager.status())
        if (s.name == name) return true;
    return false;
}

static void reply(httplib::Response& res, int code, const std::string& json) {
    res.status = code;
    res.set_content(json, "application/json");
}

static void reply(httplib::Response& res, CommandResult result) {
    switch (result) {
        case CommandResult::Ok:       return reply(res, 200, "{\"ok\":true}");
        case CommandResult::NotFound: return reply(res, 404, "{\"error\":\"không có camera này\"}");
        case CommandResult::Exists:   return reply(res, 409, "{\"error\":\"đã có camera tên này\"}");
        case CommandResult::Busy:     return reply(res, 409, "{\"error\":\"camera đang tắt dở, thử lại sau\"}");
    }
}

static void replyError(httplib::Response& res, int code, const std::exception& e) {
    reply(res, code, "{\"error\":" + quote(e.what()) + "}");
}

// Gửi file từng phần, không nạp cả file vào RAM. httplib tự lo phần tua (header Range)
static void sendFile(httplib::Response& res, const std::string& path) {
    auto file = std::make_shared<std::ifstream>(path, std::ios::binary | std::ios::ate);
    const std::streamoff size = *file ? static_cast<std::streamoff>(file->tellg()) : -1;
    if (size < 0) return reply(res, 404, "{\"error\":\"không có file này\"}");
    if (size == 0) return reply(res, 409, "{\"error\":\"file chưa có dữ liệu\"}");

    res.set_content_provider(static_cast<size_t>(size), "video/x-matroska",
        [file](size_t offset, size_t length, httplib::DataSink& sink) {
            char buffer[64 * 1024];
            file->clear();
            file->seekg(static_cast<std::streamoff>(offset));
            file->read(buffer, static_cast<std::streamsize>(std::min(length, sizeof(buffer))));
            const std::streamsize got = file->gcount();
            return got > 0 && sink.write(buffer, static_cast<size_t>(got));
        });
}

// Token nằm ở header "Authorization: Bearer ...". VLC không gửi được header này,
// nên riêng đường dẫn tải bản ghi cho phép thêm ?token=... vào URL
static std::string tokenOf(const httplib::Request& req) {
    const std::string header = req.get_header_value("Authorization");
    if (header.compare(0, 7, "Bearer ") == 0) return header.substr(7);
    if (req.path.compare(0, 16, "/api/recordings/") == 0) return req.get_param_value("token");
    return "";
}

HttpServer::HttpServer(CameraManager& manager, Auth& auth, KeepDays& keepDays, const DiskFinder& disks)
    : server_(new httplib::Server) {
    // Mọi yêu cầu đều là form ngắn. Mặc định của httplib là 100 MB, người chưa đăng nhập cũng gửi được
    server_->set_payload_max_length(64 * 1024);

    // Chạy trước mọi đường dẫn: chưa đăng nhập thì chỉ gọi được /api/login
    server_->set_pre_routing_handler([&auth](const httplib::Request& req, httplib::Response& res) {
        if (req.path == "/api/login" || auth.check(tokenOf(req)))
            return httplib::Server::HandlerResponse::Unhandled;
        reply(res, 401, "{\"error\":\"chưa đăng nhập hoặc token hết hạn\"}");
        return httplib::Server::HandlerResponse::Handled;
    });

    server_->Post("/api/login", [&auth](const httplib::Request& req, httplib::Response& res) {
        const LoginResult r = auth.login(req.get_param_value("user"), req.get_param_value("password"),
                                         req.remote_addr);
        if (r.waitSeconds > 0) {
            res.set_header("Retry-After", std::to_string(r.waitSeconds));
            return reply(res, 429, "{\"error\":\"sai nhiều lần, thử lại sau " +
                                   std::to_string(r.waitSeconds) + " giây\"}");
        }
        if (r.token.empty()) return reply(res, 401, "{\"error\":\"sai tài khoản hoặc mật khẩu\"}");
        reply(res, 200, "{\"token\":" + quote(r.token) + "}");
    });

    server_->Post("/api/logout", [&auth](const httplib::Request& req, httplib::Response& res) {
        auth.logout(tokenOf(req));
        reply(res, 200, "{\"ok\":true}");
    });

    // 1. Danh sách camera
    server_->Get("/api/cameras", [&manager](const httplib::Request&, httplib::Response& res) {
        std::string json;
        for (const auto& s : manager.status()) json += (json.empty() ? "" : ",") + toJson(s);
        reply(res, 200, "[" + json + "]");
    });

    // 2. Bật/tắt: matches[1] là tên camera, matches[2] là start hoặc stop
    server_->Post(R"(/api/cameras/([^/]+)/(start|stop))",
                  [&manager](const httplib::Request& req, httplib::Response& res) {
        const std::string name = req.matches[1];
        const std::string action = req.matches[2];
        logInfo("API: " + action + " " + name);
        reply(res, action == "start" ? manager.start(name) : manager.stop(name));
    });

    // Dừng ghi hoặc ghi lại, camera vẫn chạy
    server_->Post(R"(/api/cameras/([^/]+)/recording/(start|stop))",
                  [&manager](const httplib::Request& req, httplib::Response& res) {
        const std::string name = req.matches[1];
        const bool on = (req.matches[2] == "start");
        logInfo("API: " + std::string(on ? "ghi lại " : "dừng ghi ") + name);
        const CommandResult result = manager.setRecording(name, on);
        if (result == CommandResult::Busy)
            return reply(res, 409, "{\"error\":\"chưa đóng xong file đang ghi, thử lại sau\"}");
        reply(res, result);
    });

    // 3. Thêm camera
    server_->Post("/api/cameras", [&manager](const httplib::Request& req, httplib::Response& res) {
        CameraConfig camera;
        try {
            camera = parseCameraForm({req.params.begin(), req.params.end()});
        } catch (const std::exception& e) {
            return replyError(res, 400, e);
        }
        logInfo("API: thêm camera " + camera.name);
        try {
            const CommandResult result = manager.add(camera);
            if (result == CommandResult::Ok) return reply(res, 201, "{\"ok\":true}");
            reply(res, result);
        } catch (const std::exception& e) {
            logError(e.what());
            replyError(res, 500, e);
        }
    });

    // 4. Xóa camera, giữ lại bản ghi cũ
    server_->Delete(R"(/api/cameras/([^/]+))", [&manager](const httplib::Request& req, httplib::Response& res) {
        const std::string name = req.matches[1];
        logInfo("API: xóa camera " + name);
        try {
            reply(res, manager.remove(name));
        } catch (const std::exception& e) {
            logError(e.what());
            replyError(res, 500, e);
        }
    });

    // 5. Tìm file đã ghi
    server_->Get("/api/recordings",
                 [&manager, &disks](const httplib::Request& req, httplib::Response& res) {
        const std::string camera = req.get_param_value("camera");   // không có thì trả về rỗng
        const std::string from = req.get_param_value("from");
        const std::string to = req.get_param_value("to");
        if (!camera.empty() && !hasCamera(manager, camera))
            return reply(res, 404, "{\"error\":\"không có camera này\"}");
        if ((!from.empty() && !isTimeFilter(from)) || (!to.empty() && !isTimeFilter(to)))
            return reply(res, 400, "{\"error\":\"from, to phải có dạng 2027-01-01 hoặc 2027-01-01T12:00:00\"}");

        const std::vector<std::string> folders = disks.folders();
        std::string json;
        for (const auto& s : manager.status()) {
            if (!camera.empty() && s.name != camera) continue;
            std::vector<Recording> list;             // một camera có thể nằm trên nhiều ổ
            for (const auto& folder : folders)
                for (auto& r : listRecordings(folder, s.name, from, to)) list.push_back(std::move(r));
            std::sort(list.begin(), list.end(),
                      [](const Recording& a, const Recording& b) { return a.file < b.file; });
            for (const auto& r : list) json += (json.empty() ? "" : ",") + toJson(r);
        }
        reply(res, 200, "[" + json + "]");
    });

    // 6. Tải một file. Kiểm tra cả hai tên trước khi ghép đường dẫn, để không đọc được file khác
    server_->Get(R"(/api/recordings/([^/]+)/([^/]+))",
                 [&manager, &disks](const httplib::Request& req, httplib::Response& res) {
        const std::string camera = req.matches[1];
        const std::string file = req.matches[2];
        if (!hasCamera(manager, camera) || !isRecordingName(file))
            return reply(res, 404, "{\"error\":\"không có file này\"}");
        for (const auto& folder : disks.folders()) {
            const std::string path = folder + "/" + camera + "/" + file;
            if (std::ifstream(path)) return sendFile(res, path);
        }
        reply(res, 404, "{\"error\":\"không có file này\"}");
    });

    // 7. Dung lượng bản ghi và số ngày lưu
    server_->Get("/api/storage", [&keepDays, &disks](const httplib::Request&, httplib::Response& res) {
        RecordingUsage usage = {0, 0, 0};
        for (const auto& folder : disks.folders()) {
            const RecordingUsage one = readUsage(folder);
            usage.bytes += one.bytes;
            if (one.oldest && (!usage.oldest || one.oldest < usage.oldest)) usage.oldest = one.oldest;
            usage.newest = std::max(usage.newest, one.newest);
        }
        DiskSpace disk = {0, 0};             // cộng các ổ đang dùng để ghi
        for (const auto& folder : disks.recordFolders()) {
            const DiskSpace one = readDisk(folder);
            disk.total += one.total;
            disk.free += one.free;
        }
        char json[200];
        std::snprintf(json, sizeof(json),
                      "{\"keep_days\":%d,\"used\":%.0f,\"free\":%.0f,\"total\":%.0f,\"estimated_days\":%.1f}",
                      keepDays.get(), usage.bytes, disk.free, disk.total, estimateDays(usage, disk));
        reply(res, 200, json);
    });

    // Các ổ rời đang cắm
    server_->Get("/api/disks", [&disks](const httplib::Request&, httplib::Response& res) {
        std::string list;
        for (const Disk& d : disks.disks()) {
            const DiskSpace space = readDisk(d.path);
            char rest[120];
            std::snprintf(rest, sizeof(rest), ",\"used\":%s,\"free\":%.0f,\"total\":%.0f}",
                          d.used ? "true" : "false", space.free, space.total);
            list += (list.empty() ? "" : ",") + ("{\"path\":" + quote(d.path)) + rest;
        }
        reply(res, 200, "[" + list + "]");
    });

    // Dùng hoặc thôi dùng một ổ, có tác dụng từ file kế tiếp. DiskFinder chỉ nhận ổ rời đã gắn
    server_->Post(R"(/api/disks/(add|remove))", [&disks](const httplib::Request& req, httplib::Response& res) {
        const std::string path = req.get_param_value("path");
        const bool add = (req.matches[1] == "add");
        logInfo(std::string("API: ") + (add ? "dùng" : "thôi dùng") + " ổ " + oneLine(path));
        try {
            add ? disks.addDisk(path) : disks.removeDisk(path);
            reply(res, 200, "{\"ok\":true}");
        } catch (const std::exception& e) {
            replyError(res, 400, e);
        }
    });

    // 8. Đổi số ngày lưu. Retention áp dụng ở lần dọn kế tiếp, trong vòng một phút
    server_->Post("/api/storage", [this, &keepDays](const httplib::Request& req, httplib::Response& res) {
        try {
            const int days = KeepDays::parse(req.get_param_value("keep_days"));
            std::lock_guard<std::mutex> lock(keepDaysMutex_);
            logInfo("API: giữ bản ghi " + std::to_string(days) + " ngày, trước đó là " +
                    std::to_string(keepDays.get()));
            keepDays.set(days);
            reply(res, 200, "{\"ok\":true}");
        } catch (const std::invalid_argument& e) {
            replyError(res, 400, e);
        } catch (const std::exception& e) {
            logError(e.what());
            replyError(res, 500, e);
        }
    });
}

HttpServer::~HttpServer() { stop(); }

void HttpServer::start(int port, const std::string& address) {
    if (!server_->bind_to_port(address, port))
        throw std::runtime_error("không mở được cổng HTTP " + address + ":" + std::to_string(port));
    thread_ = std::thread([this] { server_->listen_after_bind(); });
    logInfo("API chạy ở " + address + ":" + std::to_string(port));
}

void HttpServer::stop() {
    if (!thread_.joinable()) return;
    server_->wait_until_ready();
    server_->stop();
    thread_.join();
}
