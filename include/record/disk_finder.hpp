/**
 * @file disk_finder.hpp
 * @brief Tìm các ổ rời để ghi hình và chọn ổ cho từng file.
 */
#pragma once

#include <string>
#include <vector>

/// Một ổ rời đang cắm
struct Disk {
    std::string path;    ///< Nơi ổ được gắn, ví dụ /mnt/hdd1
    bool used;           ///< Đã được đánh dấu để ghi hình
};

/**
 * @brief Chọn ổ rời để ghi hình. Không bao giờ ghi vào thẻ nhớ của máy, vì ghi liên tục làm thẻ mau hỏng.
 *
 * Linux lo việc gắn (mount) ổ, lớp này chỉ tìm trong các ổ đã gắn. Không nhớ gì giữa các lần gọi,
 * nên cắm thêm hay rút ổ lúc nào cũng được, và các hàm gọi được từ nhiều thread.
 *
 * Chỉ dùng ổ có file `.camera_manager` ở thư mục gốc, xem addDisk(). Nhờ vậy ổ cá nhân cắm nhầm vào
 * không bị ghi hay bị xóa file, và ổ bị rút thì không ghi nhầm vào thư mục rỗng nằm trên thẻ nhớ.
 */
class DiskFinder {
public:
    /**
     * @param old thư mục của bản cũ, từng ghi vào thẻ nhớ. Chỉ để tìm và dọn bản ghi cũ, không ghi thêm
     * @param mounts danh sách ổ đã gắn của Linux, chỉ đổi khi thử
     */
    explicit DiskFinder(const std::string& old, const std::string& mounts = "/proc/mounts")
        : old_(old), mounts_(mounts) {}

    /**
     * @brief Thư mục để ghi file tiếp theo: ổ rời còn trống nhiều nhất, tính theo phần trăm.
     *
     * Tính theo phần trăm để các ổ to nhỏ khác nhau cùng đầy đều, khi đầy thì cùng xoay vòng.
     *
     * @throw StorageError chưa chọn ổ nào, hoặc không có ổ nào ghi được
     */
    std::string pick() const;

    /// Mọi thư mục có thể chứa bản ghi, gồm cả thư mục của bản cũ
    std::vector<std::string> folders() const;

    /// Các thư mục đang được dùng để ghi. Rỗng nếu không thấy ổ nào đã chọn
    std::vector<std::string> recordFolders() const;

    /// Mọi ổ rời đang cắm: ổ đã đánh dấu, và ổ USB, SATA chưa đánh dấu
    std::vector<Disk> disks() const;

    /**
     * @brief Đánh dấu một ổ để dùng. Không xóa dữ liệu có sẵn.
     * @param mountPoint nơi ổ được gắn, ví dụ /mnt/hdd1
     * @throw std::runtime_error không phải ổ rời đã gắn, hoặc không có quyền ghi
     */
    void addDisk(const std::string& mountPoint) const;

    /**
     * @brief Thôi dùng một ổ. Không xóa bản ghi trên ổ. Hết ổ thì ngừng ghi, vẫn xem trực tiếp được.
     *
     * File đang ghi dở vẫn nằm trên ổ này tới khi đủ 5 phút, sau đó mới nên rút ổ.
     *
     * @throw std::runtime_error ổ này đang không được dùng
     */
    void removeDisk(const std::string& mountPoint) const;

private:
    const std::string old_;
    const std::string mounts_;
};
