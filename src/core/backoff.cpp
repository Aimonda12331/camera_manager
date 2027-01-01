#include "core/backoff.hpp"
#include <algorithm>   // std::min, std::max
#include <random>      // số ngẫu nhiêns

std::chrono::milliseconds reconnectDelay(int failures) {
    // Chờ tăng dần 1, 2, 4... tối đa 30 giây, cộng một khoảng ngẫu nhiên

    const int mu = std::min(std::max(failures - 1, 0), 5); //Giới hạn số mũ từ 0 tới 5, vì 2⁵ = 32 đã vượt 30 giây
    const int giay = std::min(1 << mu, 30);     // 1, 2, 4, 8, 16, 30

    thread_local std::mt19937 rng{std::random_device{}()}; // Tạo khoảng ngẫu nhiên từ 0 tới 500 ms
    std::uniform_int_distribution<int> ngauNhien(0, 500);

    (void)failures;
     return std::chrono::seconds(giay) + std::chrono::milliseconds (ngauNhien(rng));
}

std::chrono::minutes authRetryDelay(bool worked, int failures) {
    return std::chrono::minutes(worked && failures <= 2 ? 1 : 30);
}
