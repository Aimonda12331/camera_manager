#include "storage/database.hpp"

#include <stdexcept>

void Database::open(const std::string& /*path*/) {
    throw std::runtime_error("Database::open: chưa làm");
}
