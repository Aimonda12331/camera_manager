#include <cstdio>
#include <iostream>
#include <string>

#include "api/auth.hpp"

static int g_failed = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::cerr << "SAI dòng " << __LINE__ << ": " #cond "\n"; ++g_failed; } } while (0)

static bool rejected(const std::string& file, const std::string& user, const std::string& password) {
    try { Auth::saveUser(file, user, password); } catch (const std::exception&) { return true; }
    return false;
}

int main() {
    const std::string file = "test_users.txt";
    std::remove(file.c_str());

    // Thời gian khóa: luôn có, không giảm khi sai thêm, và không khóa quá 1 giờ
    for (int n : {1, 2, 3, 5, 10, 32, 1000}) {
        CHECK(loginLockSeconds(n) >= 1);
        CHECK(loginLockSeconds(n) <= 3600);
        CHECK(loginLockSeconds(n + 1) >= loginLockSeconds(n));
    }

    Auth auth(file);
    CHECK(!auth.hasUsers());
    CHECK(auth.login("admin", "", "ip0").token.empty());     // chưa có tài khoản thì không ai vào được

    CHECK(rejected(file, "a:b", "mat-khau-1"));
    CHECK(rejected(file, "a\nb", "mat-khau-1"));
    CHECK(rejected(file, "admin", "ngan"));
    Auth::saveUser(file, "admin", "mat-khau-1");
    Auth::saveUser(file, "khach", "mat-khau-2");
    CHECK(auth.hasUsers());

    const std::string token = auth.login("admin", "mat-khau-1", "ip1").token;
    CHECK(token.size() == 64);
    CHECK(auth.check(token));
    CHECK(!auth.check(""));
    CHECK(!auth.check(token.substr(1)));
    CHECK(auth.login("khach", "mat-khau-2", "ip1").token != token);

    // Sai thì bị khóa theo IP, kể cả khi lần sau đúng mật khẩu. IP khác không bị ảnh hưởng
    CHECK(auth.login("admin", "sai-mat-khau", "ip2").token.empty());
    const LoginResult locked = auth.login("admin", "mat-khau-1", "ip2");
    CHECK(locked.token.empty() && locked.waitSeconds > 0);
    CHECK(auth.login("khong-co", "mat-khau-1", "ip3").token.empty());
    CHECK(!auth.login("admin", "mat-khau-1", "ip4").token.empty());

    auth.logout(token);
    CHECK(!auth.check(token));

    std::remove(file.c_str());
    std::cout << (g_failed ? "có lỗi\n" : "đạt hết\n");
    return g_failed ? 1 : 0;
}
