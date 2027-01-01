#include "core/config_loader.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

#include <fcntl.h>
#include <unistd.h>
#include <yaml-cpp/yaml.h>

SourceType parseSourceType(const std::string& s) {
    if (s == "rtsp") return SourceType::RTSP;
    if (s == "usb") return SourceType::USB;
    throw std::runtime_error("type phải là rtsp hoặc usb, đang là: " + s);
}

Codec parseCodec(const std::string& s) {
    if (s == "h264") return Codec::H264;
    if (s == "h265") return Codec::H265;
    throw std::runtime_error("codec phải là h264 hoặc h265, đang là: " + s);
}

static CameraConfig parseCamera(const YAML::Node& node) {
        CameraConfig cfg;             // mục nào không ghi trong file thì giữ giá trị mặc định
        cfg.name = node["name"].as<std::string>("");
    if (cfg.name.empty()) throw std::runtime_error("thiếu name");
    if (node["enabled"]) cfg.enabled = node["enabled"].as<bool>();

    cfg.type = parseSourceType(node["type"].as<std::string>("rtsp"));
    if (cfg.type == SourceType::RTSP) {
            cfg.url = node["url"].as<std::string>("");
        if (cfg.url.empty()) throw std::runtime_error(cfg.name + ": thiếu url");
            cfg.user = node["user"].as<std::string>("");
            cfg.password = node["password"].as<std::string>("");
            cfg.codec = parseCodec(node["codec"].as<std::string>("h264"));
        if (node["latency_ms"]) cfg.latencyMs = node["latency_ms"].as<int>();
    } else {
            cfg.device = node["device"].as<std::string>(cfg.device);
        if (node["width"]) cfg.width = node["width"].as<int>();
        if (node["height"]) cfg.height = node["height"].as<int>();
        if (node["fps"]) cfg.fps = node["fps"].as<int>();
    }
    return cfg;
}

std::vector<CameraConfig> loadCameras(const std::string& path) {
    try {
        const YAML::Node root = YAML::LoadFile(path);
        const YAML::Node list = root.IsMap() ? root["cameras"] : YAML::Node();
        if (!list.IsSequence())
            throw std::runtime_error("thiếu danh sách cameras, chưa có camera nào thì ghi: cameras: []");

        std::vector<CameraConfig> cameras;
        std::set<std::string> names;
        for (const YAML::Node& node : list) {
            cameras.push_back(parseCamera(node));
            if (!names.insert(cameras.back().name).second)
                throw std::runtime_error("trùng tên camera: " + cameras.back().name);
        }
        return cameras;
    } catch (const std::exception& e) {      // gồm cả lỗi cú pháp của yaml-cpp
        throw std::runtime_error(path + ": " + e.what());
    }
}

// ========================== Sửa file cấu hình =================================
static std::string toYaml(const std::vector<CameraConfig>& cameras) {
    // Chữ luôn để trong nháy kép: mật khẩu như "null" hay "a: b" mà không có nháy sẽ bị hiểu sai
    const auto q = YAML::DoubleQuoted;
    YAML::Emitter out;
    out << YAML::BeginMap << YAML::Key << "cameras" << YAML::Value << YAML::BeginSeq;
    for (const CameraConfig& c : cameras) {
        const bool rtsp = (c.type == SourceType::RTSP);
        out << YAML::BeginMap;
        out << YAML::Key << "name" << YAML::Value << q << c.name;
        out << YAML::Key << "enabled" << YAML::Value << c.enabled;
        out << YAML::Key << "type" << YAML::Value << (rtsp ? "rtsp" : "usb");
        if (rtsp) {
            out << YAML::Key << "url" << YAML::Value << q << c.url;
            out << YAML::Key << "user" << YAML::Value << q << c.user;
            out << YAML::Key << "password" << YAML::Value << q << c.password;
            out << YAML::Key << "codec" << YAML::Value << (c.codec == Codec::H264 ? "h264" : "h265");
            out << YAML::Key << "latency_ms" << YAML::Value << c.latencyMs;
        } else {
            out << YAML::Key << "device" << YAML::Value << q << c.device;
            out << YAML::Key << "width" << YAML::Value << c.width;
            out << YAML::Key << "height" << YAML::Value << c.height;
            out << YAML::Key << "fps" << YAML::Value << c.fps;
        }
        out << YAML::EndMap;
    }
    out << YAML::EndSeq << YAML::EndMap;
    return std::string("# Danh sách camera. File này có mật khẩu nên không đưa lên git.\n"
                       "# API thêm, xóa camera ghi lại file này nên ghi chú tự viết sẽ mất. Bản đầu tiên nằm ở file .bak\n") +
           out.c_str() + "\n";
}

// Ghi xong hẳn xuống ổ mới trả về. Chỉ chủ file được đọc, vì trong đó có mật khẩu
static bool writePrivateFile(const std::string& path, const std::string& text) {
    const int fd = open(path.c_str(), O_CREAT | O_WRONLY | O_TRUNC, 0600);
    if (fd < 0) return false;
    size_t done = 0;
    while (done < text.size()) {
        const auto n = write(fd, text.data() + done, text.size() - done);
        if (n <= 0) break;
        done += static_cast<size_t>(n);
    }
    const bool synced = fsync(fd) == 0;
    return close(fd) == 0 && synced && done == text.size();
}

static void saveCameras(const std::string& path, const std::vector<CameraConfig>& cameras) {
    const std::string backup = path + ".bak";
    if (!std::ifstream(backup)) {            // giữ bản do người viết, vì còn các dòng ghi chú
        std::ostringstream old;
        old << std::ifstream(path).rdbuf();
        if (!writePrivateFile(backup, old.str())) throw std::runtime_error("không ghi được " + backup);
    }
    // Ghi ra file tạm rồi đổi tên, để mất điện giữa chừng không làm hỏng file cũ
    const std::string temp = path + ".tmp";
    if (!writePrivateFile(temp, toYaml(cameras)) || std::rename(temp.c_str(), path.c_str()) != 0)
        throw std::runtime_error("không ghi được " + path);
}

static std::vector<CameraConfig>::iterator findCamera(std::vector<CameraConfig>& cameras, const std::string& name) {
    return std::find_if(cameras.begin(), cameras.end(), [&](const CameraConfig& c) { return c.name == name; });
}

bool addCameraToFile(const std::string& path, const CameraConfig& camera) {
    auto cameras = loadCameras(path);
    if (findCamera(cameras, camera.name) != cameras.end()) return false;
    cameras.push_back(camera);
    saveCameras(path, cameras);
    return true;
}

void removeCameraFromFile(const std::string& path, const std::string& name) {
    auto cameras = loadCameras(path);
    const auto it = findCamera(cameras, name);
    if (it == cameras.end()) return;
    cameras.erase(it);
    saveCameras(path, cameras);
}
