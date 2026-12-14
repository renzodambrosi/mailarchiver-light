// Log su console e su file (dati\mailarchiver.log)
#pragma once
#include <sstream>
#include <string>

namespace logx {
void init(const std::string& file_u8);
void write(const std::string& line);
}  // namespace logx

#define LOG(x)                         \
    do {                               \
        std::ostringstream _os;        \
        _os << x;                      \
        logx::write(_os.str());        \
    } while (0)
