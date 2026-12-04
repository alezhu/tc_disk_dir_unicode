// Text list reader/writer with BOM detection and long path support.
#pragma once

#include "wcx_plugin.h"

#include <cstddef>
#include <string>

namespace diskdir {

// Reads a diskdir list line by line.
//
// Supported encodings:
//   * UTF-8 with BOM
//   * UTF-8 without BOM (detected by validating a sample)
//   * UTF-16 LE / BE with BOM
//   * the active ANSI code page (legacy lists)
class LineReader {
public:
    LineReader() = default;
    ~LineReader();

    LineReader(const LineReader&) = delete;
    LineReader& operator=(const LineReader&) = delete;

    bool Open(const std::wstring& path, DWORD& error);
    void Close();

    // Returns false at end of file (check Error() to distinguish EOF from a
    // read error).
    bool Next(std::wstring& line);

    bool HasError() const { return error_ != ERROR_SUCCESS; }
    DWORD Error() const { return error_; }

private:
    enum class Encoding {
        Utf8,
        Ansi,
        Utf16Le,
        Utf16Be,
    };

    bool FillBuffer();
    bool NextByteLine(std::wstring& line);
    bool NextWideLine(std::wstring& line);
    bool LoadUtf16(DWORD offset);

    HANDLE file_ = INVALID_HANDLE_VALUE;
    Encoding encoding_ = Encoding::Ansi;
    std::string buffer_;
    std::size_t offset_ = 0;
    bool eof_ = false;
    DWORD error_ = ERROR_SUCCESS;

    std::wstring wide_text_;
    std::size_t wide_offset_ = 0;
};

// Writes a UTF-8 list with BOM and CRLF line endings.
class LineWriter {
public:
    LineWriter() = default;
    ~LineWriter();

    LineWriter(const LineWriter&) = delete;
    LineWriter& operator=(const LineWriter&) = delete;

    bool Create(const std::wstring& path, DWORD& error);
    bool WriteLine(const std::wstring& line);
    bool Close();

    DWORD Error() const { return error_; }

private:
    bool Flush();

    HANDLE file_ = INVALID_HANDLE_VALUE;
    std::string buffer_;
    DWORD error_ = ERROR_SUCCESS;
};

}  // namespace diskdir
