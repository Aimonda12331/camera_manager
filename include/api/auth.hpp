/**
 * @file auth.hpp
 * @brief Tài khoản, đăng nhập và token của API.
 */
#pragma once

#include <chrono>
#include <map>
#include <mutex>
#include <string>

/**
 * @brief Thời gian khóa sau khi đăng nhập sai.
 *
 * Ba lần đầu là 1 giây vì có thể chỉ gõ nhầm, sau đó 2, 4, 8... tối đa 900 giây.
 *
 * @param failures số lần sai liên tiếp, bắt đầu từ 1
 * @return số giây phải chờ
 */
int loginLockSeconds(int failures);

/// Kết quả của Auth::login()
struct LoginResult {
    std::string token;     ///< Rỗng nếu không đăng nhập được
    int waitSeconds = 0;   ///< Lớn hơn 0: đang bị khóa, chờ chừng này giây rồi thử lại
};

/**
 * @brief Đăng nhập bằng mật khẩu (băm Argon2id), sau đó dùng token.
 *
 * Các hàm gọi được từ nhiều thread. Token dùng được 12 giờ và chỉ nằm trong RAM,
 * nên chạy lại chương trình thì phải đăng nhập lại.
 */
class Auth {
public:
    /**
     * @param usersFile file tài khoản, mỗi dòng là "tên:mật khẩu đã băm". Đọc lại mỗi lần đăng nhập
     * @throw std::runtime_error không khởi động được libsodium hoặc không đủ RAM để băm
     */
    explicit Auth(const std::string& usersFile);

    /**
     * @brief Kiểm tra mật khẩu và cấp token.
     * @param user tên tài khoản
     * @param password mật khẩu chưa băm
     * @param ip địa chỉ người gọi. Số lần sai được đếm theo địa chỉ này, 1 giờ không sai nữa thì đếm lại
     * @return token nếu đúng, hoặc thời gian phải chờ nếu đang bị khóa
     */
    LoginResult login(const std::string& user, const std::string& password, const std::string& ip);

    /// Hủy token. Token không tồn tại thì bỏ qua
    void logout(const std::string& token);

    /// Token còn dùng được không
    bool check(const std::string& token);

    /// Đã có tài khoản nào trong file chưa
    bool hasUsers() const;

    /**
     * @brief Thêm tài khoản, hoặc đổi mật khẩu nếu đã có.
     *
     * Đổi mật khẩu không hủy các token đã cấp.
     *
     * @param usersFile file tài khoản, chưa có thì tạo mới
     * @param user chữ không dấu, số và `_ . -`, tối đa 32 ký tự
     * @param password từ 8 tới 128 ký tự
     * @throw std::runtime_error tên hoặc mật khẩu không hợp lệ, hoặc không ghi được file
     */
    static void saveUser(const std::string& usersFile, const std::string& user, const std::string& password);

private:
    using Clock = std::chrono::steady_clock;
    struct Failure { int count; Clock::time_point last; };

    const std::string usersFile_;
    std::string dummyHash_;                        ///< Dùng khi sai tên, để thời gian trả lời như nhau
    std::mutex loginMutex_;                        ///< Mỗi lúc chỉ băm một mật khẩu, mỗi lần tốn 64 MB RAM
    std::map<std::string, Failure> failures_;      ///< Theo IP
    std::mutex tokenMutex_;
    std::map<std::string, Clock::time_point> tokens_;   ///< Token -> lúc hết hạn
};
