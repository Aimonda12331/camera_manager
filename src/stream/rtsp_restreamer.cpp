#include "stream/rtsp_restreamer.hpp"

#include <atomic>
#include <mutex>
#include <stdexcept>

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>
#include <gst/rtsp-server/rtsp-server.h>

#include "core/logger.hpp"

static const gint64 kOfflineAfter = 10 * G_USEC_PER_SEC;     // chừng này không có hình thì coi như camera tắt
static const guint64 kMaxQueued = 4 * 1024 * 1024;           // byte, người xem chậm thì bỏ hình chứ không dồn RAM

// Chỗ nối giữa pipeline của camera và pipeline phát cho người xem.
// Hai bên chạy ở thread khác nhau và bật tắt độc lập với nhau.
struct LiveChannel {
    std::string name;
    std::atomic<gint64> lastFrame{0};    // lần cuối có hình từ camera
    std::atomic<bool> closing{false};    // đang thoát, từ chối người xem mới
    std::mutex mutex;                    // bảo vệ các biến dưới
    GstElement* appsrc = nullptr;        // nullptr khi không có ai xem
    bool waitKey = true;                 // bỏ hình cho tới keyframe, vì hình khác không tự giải mã được

    ~LiveChannel() { if (appsrc) gst_object_unref(appsrc); }

    bool online() const {
        const gint64 last = lastFrame;
        return !closing && last > 0 && g_get_monotonic_time() - last < kOfflineAfter;
    }
};

using ChannelPtr = std::shared_ptr<LiveChannel>;

// Các hàm của GStreamer chỉ nhận con trỏ thường, nên gói shared_ptr lại và tự hủy khi không dùng nữa
static void freeChannelPtr(gpointer p) { delete static_cast<ChannelPtr*>(p); }
static void freeChannelPtr(gpointer p, GClosure*) { freeChannelPtr(p); }

// ========================== Nhận hình từ camera ===============================
// Chạy trong thread của pipeline camera, không được chờ ở đây
static GstFlowReturn onSample(GstAppSink* sink, gpointer p) {
    LiveChannel& channel = **static_cast<ChannelPtr*>(p);
    GstSample* sample = gst_app_sink_pull_sample(sink);
    if (!sample) return GST_FLOW_OK;
    channel.lastFrame = g_get_monotonic_time();

    GstBuffer* buffer = gst_sample_get_buffer(sample);
    std::lock_guard<std::mutex> lock(channel.mutex);
    if (buffer && channel.appsrc) {
        GstAppSrc* src = GST_APP_SRC(channel.appsrc);
        if (!GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)) channel.waitKey = false;
        if (gst_app_src_get_current_level_bytes(src) > kMaxQueued) channel.waitKey = true;
        if (!channel.waitKey) {
            // Pipeline phát có đồng hồ riêng, nên bỏ giờ cũ để appsrc ghi giờ mới (do-timestamp).
            // gst_buffer_copy chỉ chép thông tin, dữ liệu hình vẫn dùng chung
            GstBuffer* copy = gst_buffer_copy(buffer);
            GST_BUFFER_PTS(copy) = GST_BUFFER_DTS(copy) = GST_CLOCK_TIME_NONE;
            gst_app_src_set_caps(src, gst_sample_get_caps(sample));
            gst_app_src_push_buffer(src, copy);       // appsrc giữ copy và tự hủy
        }
    }
    gst_sample_unref(sample);
    return GST_FLOW_OK;        // luôn OK: lỗi phía người xem không được làm hỏng nhánh ghi hình
}

ChannelPtr RtspRestreamer::findChannel(const std::string& name) const {
    std::lock_guard<std::mutex> lock(channelsMutex_);
    const auto it = channels_.find(name);
    return it == channels_.end() ? nullptr : it->second;
}

GstElement* RtspRestreamer::createBin(const std::string& name) {
    const ChannelPtr channel = findChannel(name);
    if (!channel) throw std::runtime_error("chưa khai báo camera để xem trực tiếp: " + name);
    GError* error = nullptr;
    // queue leaky: nếu nghẽn thì bỏ hình cũ, không bắt nhánh ghi phải chờ
    GstElement* bin = gst_parse_bin_from_description(
        "queue leaky=downstream ! appsink name=out sync=false async=false", TRUE, &error);
    if (!bin) {
        const std::string why = error ? error->message : "?";
        g_clear_error(&error);
        throw std::runtime_error("không tạo được nhánh xem trực tiếp: " + why);
    }
    g_clear_error(&error);

    GstAppSinkCallbacks callbacks = {};
    callbacks.new_sample = onSample;
    GstElement* sink = gst_bin_get_by_name(GST_BIN(bin), "out");
    gst_app_sink_set_callbacks(GST_APP_SINK(sink), &callbacks, new ChannelPtr(channel), freeChannelPtr);
    gst_object_unref(sink);

    std::lock_guard<std::mutex> lock(channel->mutex);
    channel->waitKey = true;
    return bin;
}

// ========================== Phát cho người xem ================================
static void onUnprepared(GstRTSPMedia* media, gpointer p) {
    LiveChannel& channel = **static_cast<ChannelPtr*>(p);
    std::lock_guard<std::mutex> lock(channel.mutex);
    // Người xem mới có thể đã tạo media khác, khi đó không được gỡ nhầm
    if (!channel.appsrc || g_object_get_data(G_OBJECT(media), "live-src") != channel.appsrc) return;
    gst_object_unref(channel.appsrc);
    channel.appsrc = nullptr;
    logInfo(channel.name + ": không còn ai xem trực tiếp");
}

// Người xem đầu tiên kết nối thì media được tạo, những người sau dùng chung
static void onMediaConfigure(GstRTSPMediaFactory*, GstRTSPMedia* media, gpointer p) {
    const ChannelPtr& channel = *static_cast<ChannelPtr*>(p);
    GstElement* element = gst_rtsp_media_get_element(media);
    GstElement* src = gst_bin_get_by_name(GST_BIN(element), "src");
    gst_object_unref(element);
    if (!src) return;

    g_object_set_data(G_OBJECT(media), "live-src", src);     // chỉ để so sánh, không giữ
    g_signal_connect_data(media, "unprepared", G_CALLBACK(onUnprepared),
                          new ChannelPtr(channel), freeChannelPtr, static_cast<GConnectFlags>(0));
    {
        std::lock_guard<std::mutex> lock(channel->mutex);
        if (channel->appsrc) gst_object_unref(channel->appsrc);
        channel->appsrc = src;
        channel->waitKey = true;
    }
    logInfo(channel->name + ": có người xem trực tiếp");
}

// ========================== Kiểm tra đăng nhập ================================
struct LiveAuthAccess {
    static bool tokenOk(const RtspRestreamer& r, const std::string& token) { return r.checkToken_(token); }

    // Camera có trong danh sách nhưng đang không có hình
    static bool offline(const RtspRestreamer& r, const char* path) {
        const ChannelPtr channel = r.findChannel(path && *path == '/' ? path + 1 : "");
        return channel && !channel->online();
    }
};

struct LiveAuth { GstRTSPAuth parent; const RtspRestreamer* owner; };
struct LiveAuthClass { GstRTSPAuthClass parent; };
G_DEFINE_TYPE(LiveAuth, live_auth, GST_TYPE_RTSP_AUTH)

// Lấy mật khẩu trong header "Authorization: Basic base64(tên:mật khẩu)"
static std::string passwordOf(GstRTSPMessage* request) {
    gchar* header = nullptr;
    if (gst_rtsp_message_get_header(request, GST_RTSP_HDR_AUTHORIZATION, &header, 0) != GST_RTSP_OK ||
        g_ascii_strncasecmp(header, "Basic ", 6) != 0) return "";
    gsize size = 0;
    guchar* raw = g_base64_decode(header + 6, &size);
    const std::string text(reinterpret_cast<char*>(raw), size);
    g_free(raw);
    const size_t colon = text.find(':');
    return colon == std::string::npos ? "" : text.substr(colon + 1);
}

static gboolean refuse(GstRTSPContext* ctx, GstRTSPStatusCode code) {
    gst_rtsp_message_init_response(ctx->response, code, gst_rtsp_status_as_text(code), ctx->request);
    if (code == GST_RTSP_STS_UNAUTHORIZED)
        gst_rtsp_message_add_header(ctx->response, GST_RTSP_HDR_WWW_AUTHENTICATE,
                                    "Basic realm=\"camera_manager\"");
    gst_rtsp_client_send_message(ctx->client, ctx->session, ctx->response);
    return FALSE;
}

// Server gọi hàm này với mọi yêu cầu có URL, trước khi xử lý
static gboolean checkRequest(GstRTSPAuth* auth, GstRTSPContext* ctx, const gchar* check) {
    if (g_strcmp0(check, GST_RTSP_AUTH_CHECK_URL) != 0) return TRUE;
    const RtspRestreamer& owner = *reinterpret_cast<LiveAuth*>(auth)->owner;

    // Đã có phiên tức là đã qua kiểm tra token lúc SETUP. Các lệnh giữ kết nối sau đó không kiểm tra lại,
    // để người đang xem không bị ngắt khi token hết hạn. Muốn xem camera khác vẫn phải SETUP, tức là cần token
    if (ctx->session && ctx->method != GST_RTSP_DESCRIBE && ctx->method != GST_RTSP_SETUP) return TRUE;
    if (!LiveAuthAccess::tokenOk(owner, passwordOf(ctx->request))) return refuse(ctx, GST_RTSP_STS_UNAUTHORIZED);

    // Camera tắt thì báo ngay, nếu không người xem phải chờ 20 giây mới thấy lỗi
    if (ctx->method == GST_RTSP_DESCRIBE && ctx->uri && LiveAuthAccess::offline(owner, ctx->uri->abspath))
        return refuse(ctx, GST_RTSP_STS_SERVICE_UNAVAILABLE);
    return TRUE;
}

static void live_auth_class_init(LiveAuthClass* c) { c->parent.check = checkRequest; }
static void live_auth_init(LiveAuth*) {}

// ========================== Server ============================================
RtspRestreamer::RtspRestreamer(std::function<bool(const std::string&)> checkToken)
    : checkToken_(std::move(checkToken)), server_(gst_rtsp_server_new()) {}

RtspRestreamer::~RtspRestreamer() {
    stop();
    g_object_unref(server_);
}

void RtspRestreamer::addCamera(const std::string& name, Codec codec) {
    auto channel = std::make_shared<LiveChannel>();
    channel->name = name;
    {
        std::lock_guard<std::mutex> lock(channelsMutex_);
        channels_[name] = channel;
    }

    const bool h264 = (codec == Codec::H264);
    // config-interval=-1: gửi lại thông số giải mã trước mỗi keyframe, để người vào sau cũng xem được
    const std::string launch = std::string("( appsrc name=src is-live=true format=time do-timestamp=true ! ") +
        (h264 ? "h264parse ! rtph264pay" : "h265parse ! rtph265pay") + " name=pay0 pt=96 config-interval=-1 )";

    GstRTSPMediaFactory* factory = gst_rtsp_media_factory_new();
    gst_rtsp_media_factory_set_launch(factory, launch.c_str());
    gst_rtsp_media_factory_set_shared(factory, TRUE);        // mọi người xem dùng chung một pipeline
    // Chỉ TCP: không mất gói khi qua Wi-Fi hay VPN, và tường lửa chỉ cần mở một cổng
    gst_rtsp_media_factory_set_protocols(factory, GST_RTSP_LOWER_TRANS_TCP);
    g_signal_connect_data(factory, "media-configure", G_CALLBACK(onMediaConfigure),
                          new ChannelPtr(channel), freeChannelPtr, static_cast<GConnectFlags>(0));

    GstRTSPMountPoints* mounts = gst_rtsp_server_get_mount_points(server_);
    gst_rtsp_mount_points_add_factory(mounts, ("/" + name).c_str(), factory);   // mounts giữ factory
    g_object_unref(mounts);
}

// Từ chối người xem mới. Người vừa kết nối có thể đang chờ hình đầu tiên mà hình không tới nữa:
// báo lỗi vào pipeline phát để họ thôi chờ ngay, nếu không phải đợi khoảng 20 giây
static void closeChannel(LiveChannel& channel, const char* why) {
    channel.closing = true;
    std::lock_guard<std::mutex> lock(channel.mutex);
    if (channel.appsrc) GST_ELEMENT_ERROR(channel.appsrc, RESOURCE, CLOSE, ("%s", why), (nullptr));
}

// Ngắt người đang xem một camera. GStreamer chỉ cho đi lần lượt: server -> người xem -> phiên -> hình đang xem
struct ViewerSearch { std::string path; bool found; };

static GstRTSPFilterResult matchMedia(GstRTSPSession*, GstRTSPSessionMedia* media, gpointer p) {
    auto* search = static_cast<ViewerSearch*>(p);
    gint matched = 0;        // so đúng cả đoạn đường dẫn: /cam_1 không khớp với /cam_10
    if (gst_rtsp_session_media_matches(media, search->path.c_str(), &matched)) search->found = true;
    return GST_RTSP_FILTER_KEEP;
}

static GstRTSPFilterResult matchSession(GstRTSPClient*, GstRTSPSession* session, gpointer p) {
    g_list_free_full(gst_rtsp_session_filter(session, matchMedia, p), g_object_unref);
    return GST_RTSP_FILTER_KEEP;
}

static GstRTSPFilterResult removeViewer(GstRTSPServer*, GstRTSPClient* client, gpointer p) {
    auto* search = static_cast<ViewerSearch*>(p);
    search->found = false;
    g_list_free_full(gst_rtsp_client_session_filter(client, matchSession, p), g_object_unref);
    return search->found ? GST_RTSP_FILTER_REMOVE : GST_RTSP_FILTER_KEEP;
}

void RtspRestreamer::removeCamera(const std::string& name) {
    const ChannelPtr channel = findChannel(name);
    if (!channel) return;

    ViewerSearch search{"/" + name, false};
    GstRTSPMountPoints* mounts = gst_rtsp_server_get_mount_points(server_);
    gst_rtsp_mount_points_remove_factory(mounts, search.path.c_str());      // người xem mới nhận 404
    g_object_unref(mounts);
    closeChannel(*channel, "camera đã bị xóa");
    g_list_free_full(gst_rtsp_server_client_filter(server_, removeViewer, &search), g_object_unref);

    std::lock_guard<std::mutex> lock(channelsMutex_);
    channels_.erase(name);
}

// Xóa phiên của người xem đã mất kết nối
static gboolean cleanSessions(gpointer server) {
    GstRTSPSessionPool* pool = gst_rtsp_server_get_session_pool(static_cast<GstRTSPServer*>(server));
    gst_rtsp_session_pool_cleanup(pool);
    g_object_unref(pool);
    return G_SOURCE_CONTINUE;
}

void RtspRestreamer::start(int port) {
    auto* auth = static_cast<LiveAuth*>(g_object_new(live_auth_get_type(), nullptr));
    auth->owner = this;
    gst_rtsp_server_set_auth(server_, GST_RTSP_AUTH(auth));
    g_object_unref(auth);

    // Mỗi thread phục vụ vài người xem, để một người kết nối chậm không làm người khác phải chờ
    GstRTSPThreadPool* threads = gst_rtsp_server_get_thread_pool(server_);
    gst_rtsp_thread_pool_set_max_threads(threads, 4);
    g_object_unref(threads);

    gst_rtsp_server_set_service(server_, std::to_string(port).c_str());
    context_ = g_main_context_new();
    if (gst_rtsp_server_attach(server_, context_) == 0) {
        g_main_context_unref(context_);
        context_ = nullptr;
        throw std::runtime_error("không mở được cổng RTSP " + std::to_string(port));
    }
    GSource* timer = g_timeout_source_new_seconds(5);
    g_source_set_callback(timer, cleanSessions, server_, nullptr);
    g_source_attach(timer, context_);
    g_source_unref(timer);

    loop_ = g_main_loop_new(context_, FALSE);
    thread_ = std::thread([this] {
        g_main_context_push_thread_default(context_);
        g_main_loop_run(loop_);
        g_main_context_pop_thread_default(context_);
    });
    logInfo("xem trực tiếp ở cổng " + std::to_string(port));
}

static GstRTSPFilterResult removeClient(GstRTSPServer*, GstRTSPClient*, gpointer) {
    return GST_RTSP_FILTER_REMOVE;
}

void RtspRestreamer::stop() {
    if (!thread_.joinable()) return;

    // 1. Thôi nhận người xem mới. Dừng vòng lặp từ bên trong nó, để không bị lỡ nếu thread còn chưa kịp chạy
    GSource* quit = g_idle_source_new();
    g_source_set_callback(quit, [](gpointer loop) -> gboolean {
        g_main_loop_quit(static_cast<GMainLoop*>(loop));
        return G_SOURCE_REMOVE;
    }, loop_, nullptr);
    g_source_attach(quit, context_);
    g_source_unref(quit);
    thread_.join();

    // 2. Người vừa kết nối có thể đang chờ hình đầu tiên, mà camera đã tắt nên hình không tới nữa.
    //    Báo lỗi vào pipeline phát để họ thôi chờ ngay, nếu không phải đợi khoảng 20 giây
    {
        std::lock_guard<std::mutex> lock(channelsMutex_);
        for (auto& c : channels_) closeChannel(*c.second, "chương trình đang thoát");
    }

    // 3. Ngắt người đang xem, rồi chờ các thread phục vụ họ kết thúc, vì chúng còn dùng lớp này.
    //    Hàm cleanup tắt luôn nhóm thread chung của cả chương trình, nên sau đó không start() lại được
    g_list_free_full(gst_rtsp_server_client_filter(server_, removeClient, nullptr), g_object_unref);
    gst_rtsp_thread_pool_cleanup();

    g_main_loop_unref(loop_);
    g_main_context_unref(context_);
    loop_ = nullptr;
    context_ = nullptr;
}
