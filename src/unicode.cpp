#include "unicode.h"

#include "wcx_plugin.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace diskdir {

namespace {

int ClampToInt(std::size_t value) {
    const std::size_t max_int = static_cast<std::size_t>((std::numeric_limits<int>::max)());
    return static_cast<int>(std::min(value, max_int));
}

}  // namespace

std::wstring AnsiToWide(const char* data, std::size_t size) {
    if (data == nullptr || size == 0) {
        return std::wstring();
    }
    const int length = ClampToInt(size);
    const int required = MultiByteToWideChar(CP_ACP, 0, data, length, nullptr, 0);
    if (required <= 0) {
        return std::wstring();
    }
    std::wstring result(static_cast<std::size_t>(required), L'\0');
    const int written = MultiByteToWideChar(CP_ACP, 0, data, length, result.data(), required);
    if (written <= 0) {
        return std::wstring();
    }
    result.resize(static_cast<std::size_t>(written));
    return result;
}

std::wstring AnsiToWide(const std::string& text) {
    return AnsiToWide(text.data(), text.size());
}

std::string WideToAnsi(const wchar_t* data, std::size_t size) {
    if (data == nullptr || size == 0) {
        return std::string();
    }
    const int length = ClampToInt(size);
    const int required = WideCharToMultiByte(CP_ACP, 0, data, length, nullptr, 0, nullptr, nullptr);
    if (required <= 0) {
        return std::string();
    }
    std::string result(static_cast<std::size_t>(required), '\0');
    const int written = WideCharToMultiByte(CP_ACP, 0, data, length, result.data(), required,
                                            nullptr, nullptr);
    if (written <= 0) {
        return std::string();
    }
    result.resize(static_cast<std::size_t>(written));
    return result;
}

std::string WideToAnsi(const std::wstring& text) {
    return WideToAnsi(text.data(), text.size());
}

bool TryUtf8ToWide(const char* data, std::size_t size, std::wstring& out) {
    out.clear();
    if (data == nullptr || size == 0) {
        return true;
    }
    const int length = ClampToInt(size);
    const int required = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, length, nullptr, 0);
    if (required <= 0) {
        return false;
    }
    std::wstring result(static_cast<std::size_t>(required), L'\0');
    const int written = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, length,
                                            result.data(), required);
    if (written <= 0) {
        return false;
    }
    result.resize(static_cast<std::size_t>(written));
    out = std::move(result);
    return true;
}

std::wstring Utf8ToWide(const char* data, std::size_t size, bool strict, bool* converted) {
    std::wstring result;
    if (TryUtf8ToWide(data, size, result)) {
        if (converted != nullptr) {
            *converted = true;
        }
        return result;
    }
    if (converted != nullptr) {
        *converted = false;
    }
    if (strict) {
        return std::wstring();
    }
    return AnsiToWide(data, size);
}

std::string WideToUtf8(const wchar_t* data, std::size_t size) {
    if (data == nullptr || size == 0) {
        return std::string();
    }
    const int length = ClampToInt(size);
    const int required = WideCharToMultiByte(CP_UTF8, 0, data, length, nullptr, 0, nullptr, nullptr);
    if (required <= 0) {
        return std::string();
    }
    std::string result(static_cast<std::size_t>(required), '\0');
    const int written = WideCharToMultiByte(CP_UTF8, 0, data, length, result.data(), required,
                                            nullptr, nullptr);
    if (written <= 0) {
        return std::string();
    }
    result.resize(static_cast<std::size_t>(written));
    return result;
}

std::string WideToUtf8(const std::wstring& text) {
    return WideToUtf8(text.data(), text.size());
}

bool IsValidUtf8(const char* data, std::size_t size, bool allowTruncatedTail) {
    if (data == nullptr) {
        return size == 0;
    }
    std::size_t index = 0;
    while (index < size) {
        const auto lead = static_cast<unsigned char>(data[index]);
        if (lead < 0x80) {
            ++index;
            continue;
        }

        std::size_t extra = 0;
        std::uint32_t code_point = 0;
        if ((lead & 0xE0) == 0xC0) {
            extra = 1;
            code_point = lead & 0x1F;
            if (code_point < 2) {  // overlong
                return false;
            }
        } else if ((lead & 0xF0) == 0xE0) {
            extra = 2;
            code_point = lead & 0x0F;
        } else if ((lead & 0xF8) == 0xF0) {
            extra = 3;
            code_point = lead & 0x07;
        } else {
            return false;
        }

        if (index + extra >= size) {
            return allowTruncatedTail;
        }
        for (std::size_t i = 1; i <= extra; ++i) {
            const auto continuation = static_cast<unsigned char>(data[index + i]);
            if ((continuation & 0xC0) != 0x80) {
                return false;
            }
            code_point = (code_point << 6) | (continuation & 0x3F);
        }

        if ((extra == 1 && code_point < 0x80) || (extra == 2 && code_point < 0x800) ||
            (extra == 3 && code_point < 0x10000)) {
            return false;
        }
        if (code_point > 0x10FFFF || (code_point >= 0xD800 && code_point <= 0xDFFF)) {
            return false;
        }
        index += extra + 1;
    }
    return true;
}

std::wstring Utf16BytesToWide(const char* data, std::size_t size, bool bigEndian) {
    if (data == nullptr || size < 2) {
        return std::wstring();
    }
    const std::size_t units = size / 2;
    std::wstring result;
    result.reserve(units);
    for (std::size_t i = 0; i < units; ++i) {
        const auto lo = static_cast<unsigned char>(data[i * 2]);
        const auto hi = static_cast<unsigned char>(data[i * 2 + 1]);
        const std::uint16_t unit = bigEndian
                                       ? static_cast<std::uint16_t>((lo << 8) | hi)
                                       : static_cast<std::uint16_t>((hi << 8) | lo);
        result.push_back(static_cast<wchar_t>(unit));
    }
    return result;
}

}  // namespace diskdir
