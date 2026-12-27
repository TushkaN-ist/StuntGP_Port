#pragma once
#include <string_view>

namespace sgn::retail::vita_stick {
int level();
bool adjust(int direction);
inline constexpr int max_level = 9;
std::u8string_view controls_label(unsigned language);
std::u8string_view sensitivity_label(unsigned language);
std::u8string_view value_label();
}
