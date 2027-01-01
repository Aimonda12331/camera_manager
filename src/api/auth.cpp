#include "api/auth.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <stdexcept>

#include <sodium.h>
#include <sys/stat.h>

#include "core/logger.hpp"

static const auto kTokenLife = std::chrono::hours(12);
static const auto kForgetFailures = std::chrono::hours(1);    // 1 giờ không sai nữa thì đếm lại từ đầu
static const size_t kMinPassword = 8;
static const size_t kMaxPassword = 128;

int loginLockSeconds(int failures) {
    // Ba lần đầu chờ 1 giây vì có thể chỉ gõ nhầm, sau đó 2, 4, 8... tối đa 15 phút
    const int mu = std::min(std::max(failures - 3, 0), 10);    // chặn số mũ để không tràn số
    return std::min(1 << mu, 15 * 60);
}

static std::map<std::string, std::string> readUsers(const std::string& path) {
    std::map<std::string, std::string> users;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t colon = line.find(':');
        if (colon != std::string::npos && colon > 0) users[line.substr(0, colon)] = line.substr(colon + 1);
    }
    return users;
}

static std::string hashPassword(const std::string& password) {
    char hash[crypto_pwhash_STRBYTES];
    if (crypto_pwhash_str_alg(hash, password.data(), password.size(), crypto_pwhash_OPSLIMIT_INTERACTIVE,
                              crypto_pwhash_MEMLIMIT_INTERACTIVE, crypto_pwhash_ALG_ARGON2ID13) != 0)
        throw std::runtime_error("không đủ RAM để băm mật khẩu");
    return hash;
}

static std::string newToken() {
    unsigned char raw[32];
    char hex[sizeof(raw) * 2 + 1];
    randombytes_buf(raw, sizeof(raw));
    return sodium_bin2hex(hex, sizeof(hex), raw, sizeof(raw));
}

Auth::Auth(const std::string& usersFile) : usersFile_(usersFile) {
    if (sodium_init() < 0) throw std::runtime_error("không khởi động được libsodium");
    dummyHash_ = hashPassword(newToken());
}

bool Auth::hasUsers() const { return !readUsers(usersFile_).empty(); }

LoginResult Auth::login(const std::string& user, const std::string& password, const std::string& ip) {
    // Giữ khóa từ lúc xem số lần sai tới lúc ghi lại, nếu không gửi nhiều yêu cầu cùng lúc sẽ né được
    std::lock_guard<std::mutex> lock(loginMutex_);
    LoginResult result;
    const auto now = Clock::now();
    for (auto it = failures_.begin(); it != failures_.end();)
        it = now - it->second.last > kForgetFailures ? failures_.erase(it) : std::next(it);

    const auto failed = failures_.find(ip);
    if (failed != failures_.end()) {
        const auto until = failed->second.last + std::chrono::seconds(loginLockSeconds(failed->second.count));
        if (now < until) {
            result.waitSeconds =
                static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(until - now).count()) + 1;
            return result;
        }
    }

    const auto users = readUsers(usersFile_);
    const auto found = users.find(user);
    const std::string& hash = found != users.end() ? found->second : dummyHash_;
    const bool match = password.size() <= kMaxPassword &&
                       crypto_pwhash_str_verify(hash.c_str(), password.data(), password.size()) == 0;
    if (!match || found == users.end()) {
        Failure& f = failures_[ip];          // chưa có thì count = 0
        ++f.count;
        f.last = Clock::now();
        logError("API: đăng nhập sai từ " + ip + ", lần " + std::to_string(f.count));
        return result;
    }

    failures_.erase(ip);
    result.token = newToken();
    std::lock_guard<std::mutex> tokenLock(tokenMutex_);
    for (auto it = tokens_.begin(); it != tokens_.end();)
        it = now >= it->second ? tokens_.erase(it) : std::next(it);
    tokens_[result.token] = now + kTokenLife;
    logInfo("API: " + user + " đăng nhập từ " + ip);
    return result;
}

void Auth::logout(const std::string& token) {
    std::lock_guard<std::mutex> lock(tokenMutex_);
    tokens_.erase(token);
}

bool Auth::check(const std::string& token) {
    std::lock_guard<std::mutex> lock(tokenMutex_);
    const auto it = tokens_.find(token);
    return it != tokens_.end() && Clock::now() < it->second;
}

void Auth::saveUser(const std::string& usersFile, const std::string& user, const std::string& password) {
    if (sodium_init() < 0) throw std::runtime_error("không khởi động được libsodium");
    static const std::string allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-";
    if (user.empty() || user.size() > 32 || user.find_first_not_of(allowed) != std::string::npos)
        throw std::runtime_error("tên tài khoản chỉ gồm chữ không dấu, số và _ . - , tối đa 32 ký tự");
    if (password.size() < kMinPassword || password.size() > kMaxPassword)
        throw std::runtime_error("mật khẩu phải dài từ 8 tới 128 ký tự");

    auto users = readUsers(usersFile);
    users[user] = hashPassword(password);

    // Ghi ra file tạm rồi đổi tên, để mất điện giữa chừng không làm hỏng file cũ
    const std::string temp = usersFile + ".tmp";
    const mode_t oldMask = umask(077);       // chỉ chủ file được đọc
    std::ofstream out(temp, std::ios::trunc);
    umask(oldMask);
    for (const auto& u : users) out << u.first << ':' << u.second << '\n';
    out.close();
    if (!out || std::rename(temp.c_str(), usersFile.c_str()) != 0)
        throw std::runtime_error("không ghi được " + usersFile);
}
