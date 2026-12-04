#include "text_file.h"

#include "path_utils.h"
#include "unicode.h"

#include <algorithm>
#include <cstring>

namespace diskdir {

namespace {

constexpr std::size_t kReadChunk = 64 * 1024;
constexpr std::size_t kWriteChunk = 64 * 1024;
constexpr std::size_t kSampleSize = 64 * 1024;

const unsigned char kUtf8Bom[] = {0xEF, 0xBB, 0xBF};

}  // namespace

LineReader::~LineReader() {
    Close();
}

bool LineReader::Open(const std::wstring& path, DWORD& error) {
    Close();
    error_ = ERROR_SUCCESS;

    const std::wstring extended = ToExtendedPath(path);
    file_ = CreateFileW(extended.c_str(), GENERIC_READ,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                        nullptr);
    if (file_ == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        error_ = error;
        return false;
    }

    unsigned char head[3] = {};
    DWORD read = 0;
    if (!ReadFile(file_, head, sizeof(head), &read, nullptr)) {
        error = GetLastError();
        error_ = error;
        Close();
        return false;
    }

    DWORD data_offset = 0;
    bool bom = false;
    if (read >= 2 && head[0] == 0xFF && head[1] == 0xFE) {
        encoding_ = Encoding::Utf16Le;
        data_offset = 2;
        bom = true;
    } else if (read >= 2 && head[0] == 0xFE && head[1] == 0xFF) {
        encoding_ = Encoding::Utf16Be;
        data_offset = 2;
        bom = true;
    } else if (read >= 3 && head[0] == kUtf8Bom[0] && head[1] == kUtf8Bom[1] &&
               head[2] == kUtf8Bom[2]) {
        encoding_ = Encoding::Utf8;
        data_offset = 3;
        bom = true;
    }

    if (encoding_ == Encoding::Utf16Le || encoding_ == Encoding::Utf16Be) {
        if (!LoadUtf16(data_offset)) {
            error = error_;
            Close();
            return false;
        }
        return true;
    }

    if (!bom) {
        // No BOM: validate a sample.  Valid UTF-8 is preferred; anything else
        // is treated as a legacy ANSI list.
        LARGE_INTEGER zero{};
        if (!SetFilePointerEx(file_, zero, nullptr, FILE_BEGIN)) {
            error = GetLastError();
            error_ = error;
            Close();
            return false;
        }
        std::string sample(kSampleSize, '\0');
        DWORD sample_read = 0;
        if (!ReadFile(file_, sample.data(), static_cast<DWORD>(sample.size()), &sample_read,
                      nullptr)) {
            error = GetLastError();
            error_ = error;
            Close();
            return false;
        }
        sample.resize(sample_read);
        encoding_ = IsValidUtf8(sample.data(), sample.size(), true) ? Encoding::Utf8
                                                                   : Encoding::Ansi;
        if (!SetFilePointerEx(file_, zero, nullptr, FILE_BEGIN)) {
            error = GetLastError();
            error_ = error;
            Close();
            return false;
        }
    } else {
        LARGE_INTEGER position{};
        position.QuadPart = data_offset;
        if (!SetFilePointerEx(file_, position, nullptr, FILE_BEGIN)) {
            error = GetLastError();
            error_ = error;
            Close();
            return false;
        }
    }

    return true;
}

void LineReader::Close() {
    if (file_ != INVALID_HANDLE_VALUE) {
        CloseHandle(file_);
        file_ = INVALID_HANDLE_VALUE;
    }
    buffer_.clear();
    offset_ = 0;
    eof_ = false;
    error_ = ERROR_SUCCESS;
    wide_text_.clear();
    wide_offset_ = 0;
}

bool LineReader::LoadUtf16(DWORD offset) {
    LARGE_INTEGER position{};
    position.QuadPart = offset;
    if (!SetFilePointerEx(file_, position, nullptr, FILE_BEGIN)) {
        error_ = GetLastError();
        return false;
    }

    std::string raw;
    for (;;) {
        std::string chunk(kReadChunk, '\0');
        DWORD read = 0;
        if (!ReadFile(file_, chunk.data(), static_cast<DWORD>(chunk.size()), &read, nullptr)) {
            error_ = GetLastError();
            return false;
        }
        if (read == 0) {
            break;
        }
        raw.append(chunk.data(), read);
    }
    wide_text_ = Utf16BytesToWide(raw.data(), raw.size(), encoding_ == Encoding::Utf16Be);
    wide_offset_ = 0;
    eof_ = true;
    return true;
}

bool LineReader::FillBuffer() {
    if (eof_) {
        return false;
    }
    if (offset_ > 0) {
        buffer_.erase(0, offset_);
        offset_ = 0;
    }
    std::string chunk(kReadChunk, '\0');
    DWORD read = 0;
    if (!ReadFile(file_, chunk.data(), static_cast<DWORD>(chunk.size()), &read, nullptr)) {
        error_ = GetLastError();
        return false;
    }
    if (read == 0) {
        eof_ = true;
        return false;
    }
    buffer_.append(chunk.data(), read);
    return true;
}

bool LineReader::Next(std::wstring& line) {
    line.clear();
    if (file_ == INVALID_HANDLE_VALUE) {
        return false;
    }
    if (encoding_ == Encoding::Utf16Le || encoding_ == Encoding::Utf16Be) {
        return NextWideLine(line);
    }
    return NextByteLine(line);
}

bool LineReader::NextByteLine(std::wstring& line) {
    for (;;) {
        const std::size_t newline = buffer_.find('\n', offset_);
        if (newline != std::string::npos) {
            std::size_t end = newline;
            if (end > offset_ && buffer_[end - 1] == '\r') {
                --end;
            }
            const char* data = buffer_.data() + offset_;
            const std::size_t length = end - offset_;
            offset_ = newline + 1;
            if (encoding_ == Encoding::Utf8) {
                if (!TryUtf8ToWide(data, length, line)) {
                    line = AnsiToWide(data, length);
                }
            } else {
                line = AnsiToWide(data, length);
            }
            return true;
        }

        if (eof_) {
            if (offset_ < buffer_.size()) {
                std::size_t end = buffer_.size();
                if (end > offset_ && buffer_[end - 1] == '\r') {
                    --end;
                }
                const char* data = buffer_.data() + offset_;
                const std::size_t length = end - offset_;
                offset_ = buffer_.size();
                if (encoding_ == Encoding::Utf8) {
                    if (!TryUtf8ToWide(data, length, line)) {
                        line = AnsiToWide(data, length);
                    }
                } else {
                    line = AnsiToWide(data, length);
                }
                return true;
            }
            return false;
        }

        if (!FillBuffer() && HasError()) {
            return false;
        }
    }
}

bool LineReader::NextWideLine(std::wstring& line) {
    if (wide_offset_ >= wide_text_.size()) {
        return false;
    }
    const std::size_t newline = wide_text_.find(L'\n', wide_offset_);
    if (newline == std::wstring::npos) {
        line.assign(wide_text_, wide_offset_, std::wstring::npos);
        wide_offset_ = wide_text_.size();
    } else {
        line.assign(wide_text_, wide_offset_, newline - wide_offset_);
        wide_offset_ = newline + 1;
    }
    if (!line.empty() && line.back() == L'\r') {
        line.pop_back();
    }
    return true;
}

LineWriter::~LineWriter() {
    Close();
}

bool LineWriter::Create(const std::wstring& path, DWORD& error) {
    Close();
    error_ = ERROR_SUCCESS;

    const std::wstring extended = ToExtendedPath(path);
    file_ = CreateFileW(extended.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file_ == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        error_ = error;
        return false;
    }

    DWORD written = 0;
    if (!WriteFile(file_, kUtf8Bom, sizeof(kUtf8Bom), &written, nullptr) ||
        written != sizeof(kUtf8Bom)) {
        error = GetLastError();
        error_ = error;
        Close();
        return false;
    }
    return true;
}

bool LineWriter::WriteLine(const std::wstring& line) {
    if (file_ == INVALID_HANDLE_VALUE) {
        return false;
    }
    const std::string utf8 = WideToUtf8(line);
    buffer_.append(utf8);
    buffer_.append("\r\n");
    if (buffer_.size() >= kWriteChunk) {
        return Flush();
    }
    return true;
}

bool LineWriter::Flush() {
    if (buffer_.empty()) {
        return true;
    }
    if (file_ == INVALID_HANDLE_VALUE) {
        return false;
    }
    std::size_t offset = 0;
    while (offset < buffer_.size()) {
        const DWORD remaining = static_cast<DWORD>(
            std::min<std::size_t>(buffer_.size() - offset, 0x7FFFFFFFu));
        DWORD written = 0;
        if (!WriteFile(file_, buffer_.data() + offset, remaining, &written, nullptr) ||
            written == 0) {
            error_ = GetLastError();
            return false;
        }
        offset += written;
    }
    buffer_.clear();
    return true;
}

bool LineWriter::Close() {
    bool ok = true;
    if (file_ != INVALID_HANDLE_VALUE) {
        if (!Flush()) {
            ok = false;
        }
        if (!CloseHandle(file_)) {
            if (ok) {
                error_ = GetLastError();
            }
            ok = false;
        }
        file_ = INVALID_HANDLE_VALUE;
    }
    return ok;
}

}  // namespace diskdir
