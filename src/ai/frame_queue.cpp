#include "ai/frame_queue.hpp"

#include <stdexcept>

void FrameQueue::push(GstSample* /*sample*/) {
    throw std::runtime_error("FrameQueue::push: chưa làm");
}

GstSample* FrameQueue::pop() {
    throw std::runtime_error("FrameQueue::pop: chưa làm");
}
