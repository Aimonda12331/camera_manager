#include "camera/camera_source.hpp"

#include <stdexcept>
#include <string>

// Tạo một phần tử GStreamer và bỏ vào hộp, không có thì báo rõ tên
static GstElement* addElement(GstElement* bin, const char* type) {
    GstElement* e = gst_element_factory_make(type, nullptr);
    if (!e) 
        throw std::runtime_error(std::string("thiếu phần tử GStreamer: ") + type);
    gst_bin_add(GST_BIN(bin), e);
    return e;
}

// 1- Constructor tạo 1 hộp rỗng tên bin_ (build chạy RTSP hay USB theo cfg.type)
CameraSource::CameraSource(const CameraConfig& cfg) {
    bin_ = gst_bin_new(nullptr);
    gst_object_ref_sink(bin_);      // lớp này giữ một phần sở hữu
    try {
        switch (cfg.type) {
            case SourceType::RTSP: buildRtsp(cfg); break;
            case SourceType::USB:  buildUsb(cfg);  break;
        }
    } catch (...) {
        gst_object_unref(bin_);     // constructor lỗi thì destructor không chạy
        throw;
    }
}

CameraSource::~CameraSource() {
    gst_object_unref(bin_);
}

// ========================== cho camera RTSP ===================================
// rtspsrc -> depay -> parse -> đầu ra của hộp
void CameraSource::buildRtsp(const CameraConfig& cfg) {
    const bool h264 = (cfg.codec == Codec::H264);

    // 1. Tạo element (addElement cho luôn vào hộp bin_)
    GstElement* src   = addElement(bin_, "rtspsrc");
    depay_            = addElement(bin_, h264 ? "rtph264depay" : "rtph265depay");
    GstElement* parse = addElement(bin_, h264 ? "h264parse" : "h265parse");

    // 2. Cấu hình từng element
    g_object_set(src, "location", cfg.url.c_str(),
                 "latency", static_cast<guint>(cfg.latencyMs), 
                 "tcp-timeout", G_GUINT64_CONSTANT(5000000), nullptr); // 5 giây, tính bằng micro giây
                 
    gst_util_set_object_arg(G_OBJECT(src), "protocols", "tcp");
    if (!cfg.user.empty())
        g_object_set(src, "user-id", cfg.user.c_str(), "user-pw", cfg.password.c_str(), nullptr);

    // 3. Nối lại
    if (!gst_element_link(depay_, parse))
        throw std::runtime_error("không nối được depay - parse");

    // 4. rtspsrc phải nối sau, khi nó có pad
    g_signal_connect(src, "pad-added", G_CALLBACK(onPadAdded), this);

    // 5. Đưa đầu ra của parse ra ngoài hộp, đặt tên "src"
    GstPad* out = gst_element_get_static_pad(parse, "src");
    gst_element_add_pad(bin_, gst_ghost_pad_new("src", out));
    gst_object_unref(out);
}

//============ Cho USB ==================
void CameraSource::buildUsb(const CameraConfig& cfg) {
    GstElement* src = addElement(bin_, "v4l2src");
    g_object_set(src, "device", cfg.device.c_str(), nullptr);
    
    // 1. Tạo các element còn lại
    GstElement* filter  = addElement(bin_, "capsfilter");        // chọn khổ hình
    GstElement* jpegdec = addElement(bin_, "jpegdec");          // giải nén MJPEG
    GstElement* convert = addElement(bin_, "videoconvert");
    GstElement* nvconv  = addElement(bin_, "nvvidconv");         // chuyển sang bộ nhớ NVIDIA
    GstElement* enc     = addElement(bin_, "nvv4l2h264enc");    // nén bằng NVENC
    GstElement* parse   = addElement(bin_, "h264parse");

    // Cấu hình
    g_object_set(enc, "bitrate", 4000000u,        //4Mbps
                 "insert-sps-pps", TRUE, nullptr);
    
    const std::string format = "image/jpeg,width=" + std::to_string(cfg.width) +
                               ",height=" + std::to_string(cfg.height) +
                               ",framerate=" + std::to_string(cfg.fps) + "/1";
    
    GstCaps* caps = gst_caps_from_string(format.c_str());
    g_object_set(filter, "caps", caps, nullptr);
    gst_caps_unref(caps);

    // 3. Nối lại
    if (!gst_element_link_many(src, filter, jpegdec, convert, nvconv, enc, parse, nullptr))
        throw std::runtime_error("Không nối được pipeline USB");
    
    // 4. Đưa đầu ra của pasre ra ngoài hộp, đặt tên "src"
    GstPad* out = gst_element_get_static_pad(parse, "src");
    gst_element_add_pad(bin_, gst_ghost_pad_new("src", out));
    gst_object_unref(out);
}

void CameraSource::onPadAdded(GstElement*, GstPad* pad, gpointer self) {
    auto* me = static_cast<CameraSource*>(self);

    // Pad này là hình hay tiếng?
    GstCaps* caps = gst_pad_query_caps(pad, nullptr);
    const char* media = gst_caps_get_size(caps) > 0
        ? gst_structure_get_string(gst_caps_get_structure(caps, 0), "media") : nullptr;
    const bool video = media && std::string(media) == "video";

    gst_caps_unref(caps);
    if (!video) return;

    GstPad* sink = gst_element_get_static_pad(me->depay_, "sink");
    if (!gst_pad_is_linked(sink) && GST_PAD_LINK_FAILED(gst_pad_link(pad, sink))) {
        // Đưa lỗi lên bus để CameraSession biết, nếu không nó sẽ chờ mãi
        GST_ELEMENT_ERROR(me->bin_, STREAM, WRONG_TYPE,
                          ("không nối được rtspsrc với depay, kiểm tra lại codec"), (nullptr));
    }
    gst_object_unref(sink);   
}
