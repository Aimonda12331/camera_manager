#include "api/camera_form.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>

#include "core/config_loader.hpp"

using Form = std::multimap<std::string, std::string>;

static std::string get(const Form& form, const std::string& key, const std::string& fallback = "") {
    const auto it = form.find(key);
    return it == form.end() ? fallback : it->second;
}

static int getNumber(const Form& form, const std::string& key, int fallback, int min, int max) {
    const std::string text = get(form, key, std::to_string(fallback));
    const bool digits = !text.empty() && text.size() <= 6 &&         // 6 chữ số thì stoi không thể tràn
                        text.find_first_not_of("0123456789") == std::string::npos;
    const int value = digits ? std::stoi(text) : -1;
    if (value < min || value > max)
        throw std::runtime_error(key + " phải là số từ " + std::to_string(min) + " tới " + std::to_string(max));
    return value;
}

static bool isName(const std::string& s) {
    return !s.empty() && s.size() <= 32 &&
           s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos;
}

static void checkUrl(const std::string& url) {
    const size_t scheme = url.compare(0, 7, "rtsp://") == 0 ? 7 : url.compare(0, 8, "rtsps://") == 0 ? 8 : 0;
    const std::string host = scheme ? url.substr(scheme, url.find('/', scheme) - scheme) : "";
    if (host.empty() || url.find(' ') != std::string::npos)
        throw std::runtime_error("url phải có dạng rtsp://192.168.1.10:554/stream1");
    if (url.find('@') != std::string::npos)
        throw std::runtime_error("không ghi tài khoản vào url, hãy gửi ở mục user và password");
}

CameraConfig parseCameraForm(const Form& form) {
    CameraConfig cfg;
    cfg.type = parseSourceType(get(form, "type", "rtsp"));
    const bool rtsp = (cfg.type == SourceType::RTSP);

    std::set<std::string> allowed = {"name", "enabled", "type"};
    if (rtsp) allowed.insert({"url", "user", "password", "codec", "latency_ms"});
    else allowed.insert({"device", "width", "height", "fps"});
    for (const auto& field : form) {
        if (!allowed.count(field.first))           // gõ sai tên mục mà bỏ qua thì người gọi không biết
            throw std::runtime_error("camera " + std::string(rtsp ? "rtsp" : "usb") + " không có mục " + field.first);
        const std::string& v = field.second;
        if (v.size() > 512 || std::any_of(v.begin(), v.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; }))
            throw std::runtime_error(field.first + " quá dài hoặc có ký tự lạ");
    }

    cfg.name = get(form, "name");
    if (!isName(cfg.name)) throw std::runtime_error("name chỉ gồm chữ không dấu, số, _ và -, tối đa 32 ký tự");
    const std::string enabled = get(form, "enabled", "true");
    if (enabled != "true" && enabled != "false") throw std::runtime_error("enabled phải là true hoặc false");
    cfg.enabled = (enabled == "true");

    if (rtsp) {
        cfg.url = get(form, "url");
        checkUrl(cfg.url);
        cfg.user = get(form, "user");
        cfg.password = get(form, "password");
        cfg.codec = parseCodec(get(form, "codec", "h264"));
        cfg.latencyMs = getNumber(form, "latency_ms", cfg.latencyMs, 0, 5000);
    } else {
        cfg.device = get(form, "device", cfg.device);
        if (cfg.device.compare(0, 5, "/dev/") != 0 || cfg.device.find("..") != std::string::npos)
            throw std::runtime_error("device phải có dạng /dev/video0");
        cfg.width = getNumber(form, "width", cfg.width, 16, 7680);
        cfg.height = getNumber(form, "height", cfg.height, 16, 4320);
        cfg.fps = getNumber(form, "fps", cfg.fps, 1, 120);
    }
    return cfg;
}
