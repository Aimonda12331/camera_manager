#include "record/recorder.hpp"

#include <ctime>
#include <stdexcept>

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

// splitmuxsink gọi hàm này mỗi khi mở file mới. Giờ của máy có thể bị lùi lại sau khi mất điện,
// nên nếu tên đã có thì tăng thêm từng giây cho tới khi không trùng, để không ghi đè file cũ
static gchar* makeFileName(GstElement*, guint, gpointer folder) {
    std::time_t time = std::time(nullptr);
    std::string path;
    do {
        path = std::string(static_cast<const char*>(folder)) + "/" +
               formatLocalTime(time++, "%Y-%m-%d_%H-%M-%S.mkv");
    } while (g_file_test(path.c_str(), G_FILE_TEST_EXISTS));
    logInfo("ghi vào " + path);
    return g_strdup(path.c_str());
}

static void freeFolder(gpointer folder, GClosure*) { g_free(folder); }

GstElement* Recorder::createBin(const std::string& folder) {
    if (g_mkdir_with_parents(folder.c_str(), 0755) != 0)
        throw StorageError("không tạo được thư mục ghi hình: " + folder);
    const DiskSpace disk = readDisk(folder);
    if (disk.total > 0 && disk.free < kMinFreeBytes)
        throw StorageError("ổ ghi đã đầy, chỉ còn " + std::to_string(static_cast<int>(disk.free / 1e6)) + " MB");

    GstElement* bin = gst_bin_new(nullptr);
    try {
        // 1. Tạo element
        GstElement* queue = addElement(bin, "queue");
        GstElement* split = addElement(bin, "splitmuxsink");
        GstElement* muxer = gst_element_factory_make("matroskamux", nullptr);
        if (!muxer) throw std::runtime_error("thiếu phần tử GStreamer: matroskamux");

        // Chứa được 10 giây hình: thẻ nhớ, ổ USB đôi khi đứng vài giây, lúc đó không được làm nghẽn camera
        g_object_set(queue, "max-size-time", static_cast<guint64>(10 * GST_SECOND),
                     "max-size-bytes", 20u * 1024 * 1024, "max-size-buffers", 0u, nullptr);

        // 2. Cấu hình: đóng gói MKV, độ dài mỗi file, cách đặt tên
        g_object_set(split, "muxer", muxer, "max-size-time", kSegmentTime, nullptr);
        g_signal_connect_data(split, "format-location", G_CALLBACK(makeFileName),
                              g_strdup(folder.c_str()), freeFolder,
                              static_cast<GConnectFlags>(0));

        // 3. Nối lại
        if (!gst_element_link_pads(queue, "src", split, "video"))
            throw std::runtime_error("không nối được queue - splitmuxsink");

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