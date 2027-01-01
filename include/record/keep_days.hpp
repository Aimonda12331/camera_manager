/**
 * @file keep_days.hpp
 * @brief Số ngày giữ bản ghi, người dùng đổi được khi chương trình đang chạy.
 */
#pragma once

#include <atomic>
#include <string>

/// Nhớ số ngày trong một file chỉ có một con số. get() gọi được từ nhiều thread
class KeepDays {
public:
    static constexpr int kMin = 1;
    static constexpr int kMax = 365;
    static constexpr int kDefault = 7;

    /**
     * @brief Đọc số ngày đã lưu. Chưa có file thì dùng kDefault.
     *
     * File hỏng thì dùng kMax và báo lỗi trong log: xóa nhầm không lấy lại được, còn giữ thừa
     * thì Retention vẫn tự xóa khi ổ đầy.
     */
    explicit KeepDays(const std::string& path);

    int get() const { return days_; }

    /**
     * @brief Lưu vào file rồi mới áp dụng. Không gọi từ hai thread cùng lúc.
     * @throw std::runtime_error không ghi được file, khi đó số ngày giữ nguyên
     */
    void set(int days);

    /**
     * @brief Đổi chữ thành số ngày.
     * @throw std::invalid_argument không phải số nguyên từ kMin tới kMax
     */
    static int parse(const std::string& text);

private:
    const std::string path_;
    std::atomic<int> days_{kDefault};
};
