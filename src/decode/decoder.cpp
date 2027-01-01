#include "backends.hpp"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace decode {

namespace {

// Có cài phần tử này chưa đủ: thử đưa lên READY, lúc đó nó mới mở thiết bị phần cứng thật
bool works(const std::string& element) {
    GstElement* e = gst_element_factory_make(element.c_str(), nullptr);
    if (!e) return false;
    gst_object_ref_sink(e);
    const bool ok = gst_element_set_state(e, GST_STATE_READY) != GST_STATE_CHANGE_FAILURE;
    gst_element_set_state(e, GST_STATE_NULL);
    gst_object_unref(e);
    return ok;
}

std::vector<std::unique_ptr<DecoderBackend>> allBackends() {
    std::vector<std::unique_ptr<DecoderBackend>> v;
    v.push_back(makeJetson());
    v.push_back(makeRockchip());
    v.push_back(makeRaspberry());
    v.push_back(makeCpu());      // luôn đứng cuối
    return v;
}

}  // namespace

std::string boardName() {
    // File này gồm nhiều tên, ngăn cách nhau bằng byte 0
    std::ifstream f("/proc/device-tree/compatible", std::ios::binary);
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::replace(s.begin(), s.end(), '\0', ' ');
    return s;
}

std::vector<std::unique_ptr<DecoderBackend>> backendsFor(const std::string& board) {
    std::vector<std::unique_ptr<DecoderBackend>> out;
    for (auto& b : allBackends())
        if (b->matches(board)) out.push_back(std::move(b));
    return out;
}

GstElement* createDecoder(Codec codec) {
    const char* forced = std::getenv("CAM_DECODER");
    std::string tried;
    for (const auto& b : forced ? allBackends() : backendsFor(boardName())) {
        if (forced && b->name() != forced) continue;
        for (const auto& element : b->elements(codec)) {
            if (works(element)) {
                std::cout << "[decode] " << b->name() << ": " << element << std::endl;
                return gst_element_factory_make(element.c_str(), nullptr);
            }
            tried += " " + element;
        }
    }
    throw std::runtime_error("không có bộ giải mã nào dùng được, đã thử:" + (tried.empty() ? " (không có)" : tried));
}

}  // namespace decode
