/**
 * @file database.hpp
 * @brief Lưu dữ liệu vào SQLite.
 */
#pragma once

#include <string>

/**
 * @brief SQLite chế độ WAL: cameras, segments, events, users.
 *
 * @note Mới có khung: open() hiện ném std::runtime_error.
 */
class Database {
public:
    /**
     * @brief Mở file dữ liệu.
     * @param path đường dẫn file SQLite
     */
    void open(const std::string& path);
};
