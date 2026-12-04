// Reading and extraction logic for a diskdir list ("archive").
#pragma once

#include "path_utils.h"
#include "text_file.h"
#include "wcx_plugin.h"

#include <cstdint>
#include <functional>
#include <string>

namespace diskdir {

struct EntryInfo {
    std::wstring displayName;         // path shown by Total Commander
    std::uint64_t size = UINT64_MAX;  // UINT64_MAX == unknown
    std::uint32_t fatTime = kUnknownFatTime;
    bool isDirectory = false;
};

using ChangeVolCallback = std::function<int(std::wstring& path, int mode)>;
using ProgressCallback = std::function<bool(const std::wstring& name, int size)>;

class Archive {
public:
    Archive() = default;
    ~Archive();

    Archive(const Archive&) = delete;
    Archive& operator=(const Archive&) = delete;

    // Returns 0 on success or one of the WCX error codes.
    int Open(const std::wstring& archiveName, int openMode, std::uint32_t& openResult);
    void Close();

    // Fills 'info' with the next entry.  Returns 0, E_END_ARCHIVE or an error.
    int ReadHeader(EntryInfo& info);

    int ProcessFile(int operation, const wchar_t* destPath, const wchar_t* destName);

    void SetChangeVolProc(ChangeVolCallback proc) { changeVol_ = std::move(proc); }
    void SetProcessDataProc(ProgressCallback proc) { processData_ = std::move(proc); }

    bool IsActive() const { return active_; }
    const std::wstring& Name() const { return archiveName_; }

private:
    int OpenSource(HANDLE& source);
    int CreateDestination(const std::wstring& target, HANDLE& destination);
    void ApplyFileTime(HANDLE file) const;

    bool active_ = false;
    std::wstring archiveName_;
    std::wstring sourceDir_;
    std::wstring lastDir_;
    bool firstLine_ = true;

    LineReader reader_;

    EntryInfo current_;
    std::wstring currentSource_;

    ChangeVolCallback changeVol_;
    ProgressCallback processData_;
};

}  // namespace diskdir
