#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>

static bool parseDebugHudScale(const std::string& text, float& value) {
    if (text.empty() || text.size() > 32) {
        return false;
    }
    if (!std::all_of(text.begin(), text.end(), [](char c) {
        return (c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == 'e' || c == 'E';
    })) {
        return false;
    }

    std::istringstream input(text);
    input.imbue(std::locale::classic());
    double parsed = 0;
    if (!(input >> std::noskipws >> parsed) || !input.eof() || !std::isfinite(parsed) || parsed < .5f || parsed > 3.f) {
        return false;
    }
    value = static_cast<float>(parsed);
    return true;
}

static bool parseVolumeColor(const wchar_t* text, std::array<float, 3>& color) {
    if (std::wcslen(text) != 7 || text[0] != L'#') {
        return false;
    }
    auto hex = [](wchar_t c) -> int {
        if (c >= L'0' && c <= L'9') {
            return c - L'0';
        }
        if (c >= L'a' && c <= L'f') {
            return c - L'a' + 10;
        }
        if (c >= L'A' && c <= L'F') {
            return c - L'A' + 10;
        }
        return -1;
    };
    for (size_t i = 1; i < 7; ++i) {
        if (hex(text[i]) < 0) {
            return false;
        }
    }
    for (size_t i = 0; i < 3; ++i) {
        color[i] = float(hex(text[i * 2 + 1]) * 16 + hex(text[i * 2 + 2])) / 255.f;
    }
    return true;
}

static bool parseVolumeOpacity(const wchar_t* text, float& opacity) {
    if (!text[0]) {
        return false;
    }
    wchar_t* end = nullptr;
    long parsed = std::wcstol(text, &end, 10);
    if (end == text || *end) {
        return false;
    }
    opacity = float(std::clamp(parsed, 0L, 100L)) / 100.f;
    return true;
}

static std::string parseSyncAnimationKey(std::wstring_view text) {
    if (text.size() > 180) {
        return {};
    }
    for (wchar_t c : text) {
        if (!((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
            c == L'_' || c == L'.' || c == L'/' || c == L'-')) {
            return {};
        }
    }
    std::string name;
    for (wchar_t c : text) {
        name.push_back(static_cast<char>(c));
    }
    return name;
}
