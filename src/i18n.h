#pragma once

#include <string>

namespace ols {

inline const wchar_t* LText(const std::string& lang, const wchar_t* tr, const wchar_t* en) {
    return (lang == "en") ? en : tr;
}

} // namespace ols
