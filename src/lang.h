#pragma once
#include <string>
#include <vector>

namespace lang {
// Codice ISO 639-1 della lingua più probabile tra quelle note ("" se incerto)
std::string detect(const std::string& text, const std::vector<std::string>& priority);
}
