#include "app/camera_session.hpp"

#include <chrono>
#include <exception>
#include <memory>
#include <stdexcept>
#include <string>
#include <cstdio>

#include "camera/camera_source.hpp"
#include "core/backoff.hpp"
#include "core/logger.hpp"
#include "record/recorder.hpp"
#include "stream/rtsp_restreamer.hpp"

static const gint64 kStableTime = 30 * G_USEC_PER_SEC;
static const gint64 kStorageRetry = 60 * G_USEC_PER_SEC;     // ổ ghi lỗi thì chừng này mới thử ghi lại
static const gint64 kWriteStall = 15 * G_USEC_PER_SEC;       // hình vẫn tới mà không ghi được: ổ đang bị treo

// Số liệu của luồng hình, onData ghi còn vòng lặp trong runOnce đọc
struct StreamStats {
    std::atomic<gint64> lastData;    // lần cuối có hình
    std::atomic<gint64> lastWrite;   // lần cuối nhánh ghi nhận được hình
    std::atomic<int> frames{0};      // số khung hình từ lần báo trước
    std::atomic<gint64> bytes{0};    // số byte hình từ lần báo trước
        GstClockTime lastPts = GST_CLOCK_TIME_NONE;   // chỉ onData dùng
};

const char* toString(CameraState s) {
    switch (s) {
        case CameraState::Connecting: return "Connecting";
        case CameraState::Online:     return "Online";
        case CameraState::Offline:    return "Offline";
        case CameraState::AuthFailed: return "AuthFailed";
        case CameraState::Stopping:   return "Stopping";
        case CameraState::Stopped:    return "Stopped";
    }
    return "?";
}

CameraSession::~CameraSession() {
    requestStop();
    if (thread_.joinable()) thread_.join();
}

void CameraSession::start() {
    thread_ = std::thread([this] {
        run();
        finished_ = true;
    });
}

void CameraSession::setState(CameraState s) {
    state_ = s;
    if (s == CameraState::Online) {
        wasOnline_ = true;
        authFailures_ = 0;
    }
    if (s != CameraState::Online) {   // mất kết nối thì không giữ số cũ
        fps_ = 0.0;
        mbps_ = 0.0;
    }
    logInfo(cfg_.name + ": " + toString(s));
}

bool CameraSession::handleMessage(GstMessage* msg) {
    switch (GST_MESSAGE_TYPE(msg)) {
        case GST_MESSAGE_ASYNC_DONE:      // dữ liệu đã tới cuối pipeline
            setState(CameraState::Online);
            return true;
        case GST_MESSAGE_ERROR: {
            GError* err = nullptr;
            gst_message_parse_error(msg, &err, nullptr);
            logError(cfg_.name + ": " + err->message);
            const bool auth = g_error_matches(err, GST_RESOURCE_ERROR, GST_RESOURCE_ERROR_NOT_AUTHORIZED);
            g_error_free(err);
            setState(auth ? CameraState::AuthFailed : CameraState::Offline);
            return false;
        }
        case GST_MESSAGE_EOS:
            setState(CameraState::Offline);
            return false;
        default:
            return true;
    }
}

// Chạy mỗi khi có một khung hình đi qua, trong thread của GStreamer
static GstPadProbeReturn onData(GstPad*, GstPadProbeInfo* info, gpointer p) {
    auto* stats = static_cast<StreamStats*>(p);
    stats->lastData = g_get_monotonic_time();
    if (GstBuffer* buffer = gst_pad_probe_info_get_buffer(info)) {
                // Các mảnh của cùng một khung hình có chung PTS, nên chỉ đếm khi PTS đổi
    const GstClockTime pts = GST_BUFFER_PTS(buffer);
        if (GST_CLOCK_TIME_IS_VALID(pts) && pts != stats->lastPts) {
            ++stats->frames;
            stats->lastPts = pts;
        }
        stats->bytes += static_cast<gint64>(gst_buffer_get_size(buffer));
    }
    return GST_PAD_PROBE_OK;
}

// Mô tả hình đang nhận, ví dụ "H.265 2560x1440, camera khai báo 15.0 fps". Chưa có hình thì trả về rỗng
static std::string describeVideo(GstElement* tee) {
    GstPad* pad = gst_element_get_static_pad(tee, "sink");
    GstCaps* caps = gst_pad_get_current_caps(pad);
    gst_object_unref(pad);
    if (!caps) return "";

    std::string text;
    const GstStructure* s = gst_caps_get_structure(caps, 0);
    int width = 0, height = 0, num = 0, den = 1;
    if (gst_structure_get_int(s, "width", &width) && gst_structure_get_int(s, "height", &height)) {
        text = gst_structure_has_name(s, "video/x-h265") ? "H.265 " : "H.264 ";
        text += std::to_string(width) + "x" + std::to_string(height);
        // Nhiều camera không khai báo fps, khi đó num = 0
        if (gst_structure_get_fraction(s, "framerate", &num, &den) && num > 0) {
            char fps[48];
            std::snprintf(fps, sizeof(fps), ", camera khai báo %.1f fps", static_cast<double>(num) / den);
            text += fps;
        }
    }
    gst_caps_unref(caps);
    return text;
}

// Tự tắt và hủy pipeline khi ra khỏi hàm, kể cả khi có lỗi được ném ra giữa chừng
struct PipelineCloser {
    void operator()(GstElement* p) const { gst_element_set_state(p, GST_STATE_NULL); gst_object_unref(p); }
};
struct ObjectCloser {
    void operator()(gpointer p) const { gst_object_unref(p); }
};

// Có phải dựng lại pipeline để chuyển giữa ghi và không ghi hay không
bool CameraSession::shouldSwitch(bool record) {
    if (record || !recording_) return record != recording_;

    // Muốn ghi mà đang không ghi được vì ổ lỗi: lâu lâu xem ổ đã dùng lại được chưa
    if (g_get_monotonic_time() < storageRetryAt_) return false;
    try {
        Recorder::prepare(folder());
        return true;
    } catch (const StorageError& e) {
        logError(cfg_.name + ": vẫn chưa ghi được: " + e.what());
        storageRetryAt_ = g_get_monotonic_time() + kStorageRetry;
        return false;
    }
}

bool CameraSession::runOnce(bool record) {
    setState(CameraState::Connecting);
    CameraSource source(cfg_);

    const gint64 startTime = g_get_monotonic_time();
    StreamStats stats;               // tạo trước pipeline để bị hủy sau, vì onData còn dùng
    stats.lastData = startTime;
    stats.lastWrite = startTime;

    // Phần tử nào tạo xong thì giao ngay cho pipeline giữ, để có lỗi cũng không rò rỉ.
    // tee chia luồng nén làm hai nhánh: ghi file (nếu record) và xem trực tiếp
    const std::unique_ptr<GstElement, PipelineCloser> owner(gst_pipeline_new(nullptr));
    GstElement* pipeline = owner.get();
    gst_bin_add(GST_BIN(pipeline), source.bin());
    GstElement* recorder = nullptr;
    if (record) {
        recorder = Recorder().createBin([this] { return folder(); }, stats.lastWrite);
        gst_bin_add(GST_BIN(pipeline), recorder);
    }
    GstElement* live = live_.createBin(cfg_.name);
    gst_bin_add(GST_BIN(pipeline), live);
    GstElement* tee = gst_element_factory_make("tee", nullptr);
    if (!tee) throw std::runtime_error("thiếu phần tử GStreamer: tee");
    gst_bin_add(GST_BIN(pipeline), tee);

    const std::unique_ptr<GstBus, ObjectCloser> busOwner(gst_element_get_bus(pipeline));
    GstBus* bus = busOwner.get();

    gint64 lastReport = startTime;
    gint64 onlineSince = startTime;
    std::string lastVideo;           // mô tả hình đã ghi log

    GstPad* pad = gst_element_get_static_pad(tee, "sink");
    gst_pad_add_probe(pad, static_cast<GstPadProbeType>(
                        GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST),
                    onData, &stats, nullptr);
    gst_object_unref(pad);

    bool ok = gst_element_link(source.bin(), tee) && gst_element_link(tee, live) &&
              (!record || gst_element_link(tee, recorder));
    if (ok) gst_element_set_state(pipeline, GST_STATE_PLAYING);
    else setState(CameraState::Offline);

    const auto wanted = static_cast<GstMessageType>(
        GST_MESSAGE_ASYNC_DONE | GST_MESSAGE_ERROR | GST_MESSAGE_EOS);
    bool ended = false;              // camera tự kết thúc luồng, file đã đóng xong
    bool switching = false;
    while (ok && !stop_) {
        if ((switching = shouldSwitch(record))) break;
        // Chờ từng 200 ms để còn kiểm tra stop_
        if (GstMessage* msg = gst_bus_timed_pop_filtered(bus, 200 * GST_MSECOND, wanted)) {
            ended = GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS;
            // Lỗi từ nhánh ghi là lỗi của ổ, không phải của camera: chuyển sang chỉ xem trực tiếp
            const bool storage = recorder && GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR &&
                                 gst_object_has_as_ancestor(GST_MESSAGE_SRC(msg), GST_OBJECT(recorder));
            ok = handleMessage(msg);
            gst_message_unref(msg);
            if (storage) throw StorageError("không ghi được vào ổ");
        }
        // Không có nhánh ghi thì GStreamer không báo ASYNC_DONE, nên có hình là coi như Online
        if (ok && !record && state_ == CameraState::Connecting && stats.lastData > startTime)
            setState(CameraState::Online);

        // Online một lúc mới coi là ổn. Nếu quên số lần lỗi ngay khi Online thì lúc ổ đầy
        // camera sẽ kết nối lại liên tục mỗi giây
        if (state_ != CameraState::Online) onlineSince = g_get_monotonic_time();
        else if (g_get_monotonic_time() - onlineSince > kStableTime) failures_ = 0;

        // Báo khi bắt đầu có hình, và báo lại nếu camera đổi độ phân giải
        const std::string video = describeVideo(tee);
        if (!video.empty() && video != lastVideo) {
            logInfo(cfg_.name + ": " + video);
            lastVideo = video;
        }

        // Mỗi 5 giây báo FPS và bitrate thực tế
        const gint64 now = g_get_monotonic_time();
        if (now - lastReport >= 5 * G_USEC_PER_SEC) {
            const double seconds = (now - lastReport) / 1e6;
            const double fps = stats.frames.exchange(0) / seconds;
            const double mbps = stats.bytes.exchange(0) * 8 / 1e6 / seconds;
            lastReport = now;
            fps_ = fps;
            mbps_ = mbps;
            char text[64];
            std::snprintf(text, sizeof(text), ": %.1f fps, %.2f Mbps", fps, mbps);
            if (state_ == CameraState::Online) logInfo(cfg_.name + text);
        }

        // Ổ bị treo thì nhánh ghi tự bỏ hình, người xem trực tiếp không bị ảnh hưởng
        const bool stalled = record && stats.lastData - stats.lastWrite > kWriteStall;
        if (stalled != stalled_) {
            if (stalled) logError(cfg_.name + ": ổ ghi bị treo, đang mất bản ghi");
            else logInfo(cfg_.name + ": ổ ghi hoạt động lại");
            stalled_ = stalled;
        }

        if (ok && g_get_monotonic_time() - stats.lastData > 10 * G_USEC_PER_SEC) {
            logError(cfg_.name + ": 10 giây không nhận được hình");
            setState(CameraState::Offline);
            ok = false;          // thoát vòng lặp, run() sẽ kết nối lại
        }
    }

    // Đã có hình thì báo hết dữ liệu (EOS) và chờ MKV ghi xong phần cuối, tối đa 5 giây
    if (!ended && stats.lastData > startTime) {
        GstPad* in = gst_element_get_static_pad(tee, "sink");    // qua tee để cả hai nhánh cùng kết thúc
        gst_pad_send_event(in, gst_event_new_eos());
        gst_object_unref(in);
        if (GstMessage* eos = gst_bus_timed_pop_filtered(bus, 5 * GST_SECOND, GST_MESSAGE_EOS))
            gst_message_unref(eos);
        else if (record)
            logError(cfg_.name + ": file ghi cuối có thể chưa đóng xong");
    }
    return switching;
}

void CameraSession::waitToRetry(std::chrono::milliseconds delay, bool wanted) {
    retryNow_ = false;
    logInfo(cfg_.name + ": kết nối lại sau " + std::to_string(delay.count()) + " ms");
    const auto until = std::chrono::steady_clock::now() + delay;
    while (!stop_ && !retryNow_ && std::chrono::steady_clock::now() < until) {
        // Sai mật khẩu thì bấm dừng ghi cũng không được đăng nhập lại sớm hơn
        if (state_ != CameraState::AuthFailed && recording_ != wanted) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
}

void CameraSession::run() {
    try {
        while (!stop_) {
            // Đặt writing_ trước rồi mới đọc recording_: ai vừa cho dừng ghi mà thấy writing_ là false
            // thì chắc chắn không còn file nào được mở nữa
            writing_ = true;
            const bool wanted = recording_;
            const bool record = wanted && g_get_monotonic_time() >= storageRetryAt_;
            writing_ = record;
            bool again = false;                    // không phải lỗi của camera, nên kết nối lại ngay
            try {
                again = runOnce(record);
            } catch (const StorageError& e) {
                logError(cfg_.name + ": " + e.what() + ". Tạm thời chỉ xem trực tiếp, sẽ tự thử ghi lại");
                if (state_ != CameraState::Offline) setState(CameraState::Offline);
                storageRetryAt_ = g_get_monotonic_time() + kStorageRetry;
                again = true;
            }
            writing_ = false;
            stalled_ = false;
            if (stop_) break;
            if (again) {
                if (record != recording_)
                    logInfo(cfg_.name + (record ? ": dừng ghi, vẫn xem trực tiếp được" : ": ghi hình trở lại"));
                continue;
            }

            if (state_ == CameraState::AuthFailed) {
                // Thử dồn dập với mật khẩu sai có thể làm camera khóa tài khoản
                waitToRetry(authRetryDelay(wasOnline_, ++authFailures_), wanted);
                continue;
            }
            waitToRetry(reconnectDelay(++failures_), wanted);
        }
    } catch (const std::exception& e) {
        // Lỗi cài đặt hoặc cấu hình, thử lại cũng vô ích. Không để lọt ra ngoài làm chết cả chương trình.
        logError(cfg_.name + ": " + e.what());
    }
    writing_ = false;
    setState(CameraState::Offline);
}
