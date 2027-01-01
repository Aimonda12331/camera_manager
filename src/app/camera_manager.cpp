#include "app/camera_manager.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

#include "core/config_loader.hpp"
#include "core/logger.hpp"
#include "stream/rtsp_restreamer.hpp"

static const auto kStopWait = std::chrono::seconds(20);    // đóng file mất tối đa khoảng 5 giây

// Camera USB được nén lại thành H.264, xem CameraSource::buildUsb
static Codec liveCodec(const CameraConfig& cfg) { return cfg.type == SourceType::USB ? Codec::H264 : cfg.codec; }

CameraManager::CameraManager(const std::vector<CameraConfig>& cameras, RtspRestreamer& live,
                             const std::string& configPath, const PickFolder& pickFolder)
    : configPath_(configPath), configs_(cameras), live_(live), pickFolder_(pickFolder) {
    for (const auto& cfg : configs_)         // gồm cả camera đang tắt, vì có thể bật lại sau
        live_.addCamera(cfg.name, liveCodec(cfg));
}

CameraManager::~CameraManager() {
    stop();
    std::unique_lock<std::mutex> lock(mutex_);
    stopped_.wait(lock, [this] { return stopping_.empty(); });     // các thread tắt camera còn dùng lớp này
}

void CameraManager::start() {
    std::vector<CameraConfig> configs;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        configs = configs_;
    }
    for (const auto& cfg : configs) {
        if (cfg.enabled) start(cfg.name);
        else logInfo(cfg.name + ": đang tắt, bỏ qua");
    }
}

// Phải đang giữ mutex_. Con trỏ chỉ dùng được tới khi nhả khóa
const CameraConfig* CameraManager::findConfig(const std::string& name) const {
    for (const auto& cfg : configs_)
        if (cfg.name == name) return &cfg;
    return nullptr;
}

// Trả về false nếu chờ quá lâu, ví dụ ổ ghi bị treo, hoặc chương trình đang thoát
bool CameraManager::waitUntilStopped(std::unique_lock<std::mutex>& lock, const std::string& name) {
    stopped_.wait_for(lock, kStopWait, [&] { return closing_ || stopping_.count(name) == 0; });
    return stopping_.count(name) == 0;
}

// Phải đang giữ mutex_
void CameraManager::startSession(const CameraConfig& cfg) {
    auto session = std::make_unique<CameraSession>(cfg, live_, pickFolder_, notRecording_.count(cfg.name) == 0);
    session->start();
    sessions_[cfg.name] = std::move(session);
}

CommandResult CameraManager::start(const std::string& name) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!findConfig(name)) return CommandResult::NotFound;
    if (!waitUntilStopped(lock, name) || name == removing_ || closing_) return CommandResult::Busy;
    const CameraConfig* cfg = findConfig(name);      // tìm lại, vì trong lúc chờ camera có thể đã bị xóa
    if (!cfg) return CommandResult::NotFound;

    const auto it = sessions_.find(name);
    if (it != sessions_.end()) {
        if (!it->second->finished()) {       // đang chạy rồi, chỉ giục nếu nó đang chờ thử lại
            it->second->retryNow();
            return CommandResult::Ok;
        }
        sessions_.erase(it);                 // phiên cũ đã thôi hẳn (lỗi cài đặt): tạo phiên mới
    }
    startSession(*cfg);
    return CommandResult::Ok;
}

CommandResult CameraManager::stop(const std::string& name) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!findConfig(name)) return CommandResult::NotFound;
    restart_.erase(name);
    if (!waitUntilStopped(lock, name)) return CommandResult::Busy;
    const auto it = sessions_.find(name);
    if (it == sessions_.end()) return CommandResult::Ok;

    // Đóng file có thể rất lâu nếu ổ ghi bị treo, nên làm ở thread riêng còn ở đây chỉ chờ có hạn.
    // Tên nằm trong stopping_ tới khi xong, nên trong lúc đó không ai mở camera này lần nữa.
    // Gỡ khỏi sessions_ trước khi tạo thread: tạo thread có thể lỗi khi máy hết RAM, lúc đó
    // không được để lại con trỏ rỗng trong sessions_
    stopping_.insert(name);
    std::unique_ptr<CameraSession> owned = std::move(it->second);
    sessions_.erase(it);
    try {
        std::thread([this, name, session = std::move(owned)]() mutable {
            session.reset();
            logInfo(name + ": " + toString(CameraState::Stopped));
            std::lock_guard<std::mutex> done(mutex_);
            stopping_.erase(name);
            if (restart_.erase(name)) restartAfterFailedRemove(name);
            stopped_.notify_all();   // báo khi còn giữ khóa: destructor chỉ chạy tiếp sau khi thread này xong
        }).detach();
    } catch (const std::exception& e) {      // phiên đã bị hủy cùng với thread, tức là đã đóng xong file
        logError(name + ": không tạo được thread để tắt, đã tắt trực tiếp: " + e.what());
        stopping_.erase(name);
        stopped_.notify_all();
        return CommandResult::Ok;
    }
    return waitUntilStopped(lock, name) ? CommandResult::Ok : CommandResult::Busy;
}

// Phải đang giữ mutex_. Chạy trong thread riêng nên không được để lỗi lọt ra ngoài
void CameraManager::restartAfterFailedRemove(const std::string& name) {
    const CameraConfig* cfg = findConfig(name);
    if (!cfg || closing_ || name == removing_) return;
    try {
        logInfo(name + ": chưa xóa được nên bật lại");
        startSession(*cfg);
    } catch (const std::exception& e) {
        logError(name + ": không bật lại được: " + e.what());
    }
}

CommandResult CameraManager::setRecording(const std::string& name, bool on) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!findConfig(name)) return CommandResult::NotFound;
    if (on) notRecording_.erase(name);
    else notRecording_.insert(name);

    const auto it = sessions_.find(name);
    if (it != sessions_.end()) it->second->setRecording(on);
    if (on) return CommandResult::Ok;

    // Nhả khóa giữa các lần hỏi, nên mỗi lần phải tìm lại: camera có thể vừa bị tắt hoặc xóa
    const auto until = std::chrono::steady_clock::now() + kStopWait;
    for (;;) {
        const auto now = sessions_.find(name);
        const bool closing = now != sessions_.end() ? now->second->writing() : stopping_.count(name) > 0;
        if (!closing || notRecording_.count(name) == 0) return CommandResult::Ok;
        if (closing_ || std::chrono::steady_clock::now() > until) return CommandResult::Busy;
        lock.unlock();
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        lock.lock();
    }
}

CommandResult CameraManager::add(const CameraConfig& camera) {
    std::lock_guard<std::mutex> edit(editMutex_);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (findConfig(camera.name)) return CommandResult::Exists;
    }
    // Ghi file trước: ghi không được thì coi như chưa thêm gì. Không giữ mutex_ trong lúc ghi,
    // vì ổ chậm sẽ làm API xem trạng thái phải chờ theo
    if (!configPath_.empty() && !addCameraToFile(configPath_, camera)) return CommandResult::Exists;

    live_.addCamera(camera.name, liveCodec(camera));       // phải có trước khi phiên bắt đầu chạy
    {
        std::lock_guard<std::mutex> lock(mutex_);
        configs_.push_back(camera);
    }
    logInfo(camera.name + ": đã thêm camera");
    return camera.enabled ? start(camera.name) : CommandResult::Ok;
}

CommandResult CameraManager::remove(const std::string& name) {
    std::lock_guard<std::mutex> edit(editMutex_);
    bool wasRunning;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!findConfig(name)) return CommandResult::NotFound;
        wasRunning = sessions_.count(name) > 0 || restart_.count(name) > 0;
        removing_ = name;                    // từ đây không ai bật lại camera này được
    }
    const auto cancel = [this] {
        std::lock_guard<std::mutex> lock(mutex_);
        removing_.clear();
    };

    // Dừng hẳn rồi mới xóa. Ổ ghi bị treo thì chưa xóa gì, và camera phải chạy lại khi tắt xong
    if (stop(name) != CommandResult::Ok) {
        bool stopping;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            removing_.clear();
            stopping = stopping_.count(name) > 0;
            if (wasRunning && stopping) restart_.insert(name);
        }
        if (wasRunning && !stopping) start(name);      // vừa tắt xong ngay sau khi hết giờ chờ
        return CommandResult::Busy;
    }
    try {
        if (!configPath_.empty()) removeCameraFromFile(configPath_, name);
    } catch (...) {
        cancel();
        if (wasRunning) start(name);         // không xóa được thì phải ghi hình tiếp
        throw;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        configs_.erase(std::remove_if(configs_.begin(), configs_.end(),
                                      [&](const CameraConfig& c) { return c.name == name; }), configs_.end());
        notRecording_.erase(name);           // thêm lại camera cùng tên thì ghi bình thường
        removing_.clear();
    }
    live_.removeCamera(name);
    logInfo(name + ": đã xóa camera, bản ghi cũ được giữ lại");
    return CommandResult::Ok;
}

void CameraManager::requestStop() {
    std::lock_guard<std::mutex> lock(mutex_);
    closing_ = true;
    for (auto& s : sessions_) s.second->requestStop();
    stopped_.notify_all();                   // các lệnh đang chờ trả lời ngay
}

void CameraManager::stop() {
    requestStop();
    std::map<std::string, std::unique_ptr<CameraSession>> sessions;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        sessions.swap(sessions_);
    }
}   // sessions bị hủy ở đây: chờ từng thread kết thúc

std::vector<CameraStatus> CameraManager::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<CameraStatus> list;
    for (const auto& cfg : configs_) {
        const auto it = sessions_.find(cfg.name);
        if (it != sessions_.end()) list.push_back(it->second->status());
        else list.push_back({cfg.name, stopping_.count(cfg.name) ? CameraState::Stopping : CameraState::Stopped,
                             0.0, 0.0, notRecording_.count(cfg.name) == 0, false});
    }
    return list;
}

