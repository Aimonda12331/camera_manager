#include "record/recorder.hpp"

#include <ctime>
#include <stdexcept>

#include <unistd.h>      // access

#include "core/local_time.hpp"
#include "core/logger.hpp"
#include "record/retention.hpp"

static const guint64 kSegmentTime = 5 * 60 * GST_SECOND;    // 5 phút một file
static const double kMinFreeBytes = 200.0 * 1024 * 1024;     // ít hơn thì không đủ cho một file, khỏi ghi

static GstElement* addElement(GstElement* bin, const char* type) {
    GstElement* e = gst_element_factory_make(type, nullptr);
    if (!e) throw std::runtime_error(std::string("thiếu phần tử GStreamer: ") + type);
    gst_bin_add(GST_BIN(bin), e);
    return e;
}

using PickFolder = std::function<std::string()>;      // hỏi lại ở mỗi file, vì khi có nhiều ổ thì file sau có thể ở ổ khác

// splitmuxsink gọi hàm này mỗi khi mở file mới. Giờ của máy có thể bị lùi lại sau khi mất điện,
// nên nếu tên đã có thì tăng thêm từng giây cho tới khi không trùng, để không ghi đè file cũ
static gchar* makeFileName(GstElement*, guint, gpointer p) {
    std::string folder;
    try {
        folder = (*static_cast<PickFolder*>(p))();
        Recorder::prepare(folder);
    } catch (const std::exception& e) {
        // Không được ném lỗi qua GStreamer. Trả về tên rỗng thì filesink báo lỗi, và CameraSession xử lý như lỗi ổ
        logError(e.what());
        return g_strdup("");
    }
    std::time_t time = std::time(nullptr);
    std::string path;
    do {
        path = folder + "/" +
               formatLocalTime(time++, "%Y-%m-%d_%H-%M-%S.mkv");
    } while (g_file_test(path.c_str(), G_FILE_TEST_EXISTS));
    logInfo("ghi vào " + path);
    return g_strdup(path.c_str());
}

static void freePick(gpointer p, GClosure*) { delete static_cast<PickFolder*>(p); }

static GstPadProbeReturn onWrite(GstPad*, GstPadProbeInfo*, gpointer lastWrite) {
    *static_cast<std::atomic<gint64>*>(lastWrite) = g_get_monotonic_time();
    return GST_PAD_PROBE_OK;
}

void Recorder::prepare(const std::string& folder) {
    if (g_mkdir_with_parents(folder.c_str(), 0755) != 0)
        throw StorageError("không tạo được thư mục ghi hình: " + folder);
    if (access(folder.c_str(), W_OK) != 0)        // ví dụ thẻ nhớ lỗi nên bị chuyển sang chỉ đọc
        throw StorageError("không có quyền ghi vào thư mục: " + folder);
    const DiskSpace disk = readDisk(folder);
    if (disk.total > 0 && disk.free < kMinFreeBytes)
        throw StorageError("ổ ghi đã đầy, chỉ còn " + std::to_string(static_cast<int>(disk.free / 1e6)) + " MB");
}

GstElement* Recorder::createBin(const std::function<std::string()>& pickFolder, std::atomic<gint64>& lastWrite) {
    prepare(pickFolder());

    GstElement* bin = gst_bin_new(nullptr);
    try {
        // 1. Tạo element
        GstElement* queue = addElement(bin, "queue");
        GstElement* split = addElement(bin, "splitmuxsink");
        GstElement* muxer = gst_element_factory_make("matroskamux", nullptr);
        if (!muxer) throw std::runtime_error("thiếu phần tử GStreamer: matroskamux");

        // Chứa được 10 giây hình: thẻ nhớ, ổ USB đôi khi đứng vài giây, lúc đó không được làm nghẽn camera.
        // Ổ đứng lâu hơn thì bỏ hình cũ (leaky), nếu không cả nhánh xem trực tiếp cũng đứng theo
        gst_util_set_object_arg(G_OBJECT(queue), "leaky", "downstream");
        g_object_set(queue, "max-size-time", static_cast<guint64>(10 * GST_SECOND),
                     "max-size-bytes", 20u * 1024 * 1024, "max-size-buffers", 0u, nullptr);

        // 2. Cấu hình: đóng gói MKV, độ dài mỗi file, cách đặt tên
        g_object_set(split, "muxer", muxer, "max-size-time", kSegmentTime, nullptr);
        g_signal_connect_data(split, "format-location", G_CALLBACK(makeFileName),
                              new PickFolder(pickFolder), freePick,
                              static_cast<GConnectFlags>(0));

        // 3. Nối lại
        if (!gst_element_link_pads(queue, "src", split, "video"))
            throw std::runtime_error("không nối được queue - splitmuxsink");

        GstPad* out = gst_element_get_static_pad(queue, "src");
        gst_pad_add_probe(out, GST_PAD_PROBE_TYPE_BUFFER, onWrite, &lastWrite, nullptr);
        gst_object_unref(out);

        // 4. Đưa đầu vào của queue ra ngoài hộp, đặt tên "sink"
        GstPad* in = gst_element_get_static_pad(queue, "sink");
        gst_element_add_pad(bin, gst_ghost_pad_new("sink", in));
        gst_object_unref(in);
    } catch (...) {
        gst_object_unref(bin);
        throw;
    }
    return bin;
}