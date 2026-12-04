// Smoke test: loads the built WCX DLL and exercises packing, listing,
// extraction, Unicode decoding and long path handling.
#include <windows.h>

#include "wcxhead.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace {

int g_failures = 0;
int g_progress_calls = 0;

void CheckImpl(bool condition, const char* expression, int line) {
    if (!condition) {
        ++g_failures;
        std::fprintf(stderr, "FAIL (line %d): %s\n", line, expression);
    }
}

#define CHECK(expression) CheckImpl((expression), #expression, __LINE__)

void PrintWide(const char* label, const std::wstring& text) {
    const int required = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                             static_cast<int>(text.size()), nullptr, 0, nullptr,
                                             nullptr);
    std::string utf8(static_cast<std::size_t>(required > 0 ? required : 0), '\0');
    if (required > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(),
                            required, nullptr, nullptr);
    }
    std::fprintf(stderr, "%s: %s\n", label, utf8.c_str());
}

void CheckWideEqual(const std::wstring& actual, const std::wstring& expected, int line) {
    if (actual != expected) {
        ++g_failures;
        PrintWide("  actual  ", actual);
        PrintWide("  expected", expected);
        std::fprintf(stderr, "FAIL (line %d): wide string mismatch\n", line);
    }
}

int __stdcall ProgressW(WCHAR* /*name*/, int /*size*/) {
    ++g_progress_calls;
    return 1;
}

std::wstring ExtPath(const std::wstring& path) {
    if (path.size() >= 2 && path[1] == L':') {
        return L"\\\\?\\" + path;
    }
    if (path.size() >= 2 && (path[0] == L'\\' || path[0] == L'/') &&
        (path[1] == L'\\' || path[1] == L'/')) {
        return L"\\\\?\\UNC\\" + path.substr(2);
    }
    return path;
}

std::wstring Join(const std::wstring& directory, const std::wstring& name) {
    std::wstring result = directory;
    if (!result.empty() && result.back() != L'\\' && result.back() != L'/') {
        result.push_back(L'\\');
    }
    result += name;
    return result;
}

bool MakeDirs(const std::wstring& path) {
    std::wstring clean = path;
    while (!clean.empty() && (clean.back() == L'\\' || clean.back() == L'/')) {
        clean.pop_back();
    }
    if (clean.size() < 3) {
        return false;
    }
    for (std::size_t i = 3; i <= clean.size(); ++i) {
        if (i == clean.size() || clean[i] == L'\\' || clean[i] == L'/') {
            const std::wstring part = clean.substr(0, i);
            if (!CreateDirectoryW(ExtPath(part).c_str(), nullptr) &&
                GetLastError() != ERROR_ALREADY_EXISTS) {
                return false;
            }
        }
    }
    return true;
}

bool WriteBytes(const std::wstring& path, const std::vector<std::uint8_t>& data) {
    HANDLE file = CreateFileW(ExtPath(path).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return false;
    }
    std::size_t offset = 0;
    bool ok = true;
    while (offset < data.size()) {
        const DWORD chunk = static_cast<DWORD>(
            (std::min)(data.size() - offset, static_cast<std::size_t>(0x7FFFFFFF)));
        DWORD written = 0;
        if (!WriteFile(file, data.data() + offset, chunk, &written, nullptr) || written == 0) {
            ok = false;
            break;
        }
        offset += written;
    }
    CloseHandle(file);
    return ok;
}

bool WriteBytes(const std::wstring& path, const std::string& data) {
    return WriteBytes(path, std::vector<std::uint8_t>(data.begin(), data.end()));
}

std::vector<std::uint8_t> ReadBytes(const std::wstring& path) {
    std::vector<std::uint8_t> result;
    HANDLE file = CreateFileW(ExtPath(path).c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return result;
    }
    std::uint8_t buffer[16384];
    for (;;) {
        DWORD read = 0;
        if (!ReadFile(file, buffer, sizeof(buffer), &read, nullptr) || read == 0) {
            break;
        }
        result.insert(result.end(), buffer, buffer + read);
    }
    CloseHandle(file);
    return result;
}

std::string WideToAcp(const std::wstring& text) {
    const int required = WideCharToMultiByte(CP_ACP, 0, text.c_str(),
                                             static_cast<int>(text.size()), nullptr, 0, nullptr,
                                             nullptr);
    std::string result(static_cast<std::size_t>(required > 0 ? required : 0), '\0');
    if (required > 0) {
        WideCharToMultiByte(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), result.data(),
                            required, nullptr, nullptr);
    }
    return result;
}

std::wstring AcpToWide(const std::string& text) {
    const int required = MultiByteToWideChar(CP_ACP, 0, text.c_str(),
                                             static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(required > 0 ? required : 0), L'\0');
    if (required > 0) {
        MultiByteToWideChar(CP_ACP, 0, text.c_str(), static_cast<int>(text.size()), result.data(),
                            required);
    }
    return result;
}

std::string WideToUtf8(const std::wstring& text) {
    const int required = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                             static_cast<int>(text.size()), nullptr, 0, nullptr,
                                             nullptr);
    std::string result(static_cast<std::size_t>(required > 0 ? required : 0), '\0');
    if (required > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), result.data(),
                            required, nullptr, nullptr);
    }
    return result;
}

bool WriteUtf16(const std::wstring& path, const std::wstring& text, bool big_endian) {
    std::vector<std::uint8_t> bytes;
    bytes.push_back(big_endian ? 0xFE : 0xFF);
    bytes.push_back(big_endian ? 0xFF : 0xFE);
    for (const wchar_t ch : text) {
        const auto value = static_cast<std::uint16_t>(ch);
        if (big_endian) {
            bytes.push_back(static_cast<std::uint8_t>(value >> 8));
            bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
        } else {
            bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
            bytes.push_back(static_cast<std::uint8_t>(value >> 8));
        }
    }
    return WriteBytes(path, bytes);
}

std::vector<wchar_t> WideBuffer(const std::wstring& text) {
    std::vector<wchar_t> buffer(text.begin(), text.end());
    buffer.push_back(L'\0');
    return buffer;
}

struct Plugin {
    HMODULE module = nullptr;

    HANDLE(__stdcall* OpenArchiveW)(tOpenArchiveDataW*) = nullptr;
    HANDLE(__stdcall* OpenArchive)(tOpenArchiveData*) = nullptr;
    int(__stdcall* CloseArchive)(HANDLE) = nullptr;
    int(__stdcall* ReadHeader)(HANDLE, tHeaderData*) = nullptr;
    int(__stdcall* ReadHeaderEx)(HANDLE, tHeaderDataEx*) = nullptr;
    int(__stdcall* ReadHeaderExW)(HANDLE, tHeaderDataExW*) = nullptr;
    int(__stdcall* ProcessFile)(HANDLE, int, char*, char*) = nullptr;
    int(__stdcall* ProcessFileW)(HANDLE, int, WCHAR*, WCHAR*) = nullptr;
    int(__stdcall* PackFiles)(char*, char*, char*, char*, int) = nullptr;
    int(__stdcall* PackFilesW)(WCHAR*, WCHAR*, WCHAR*, WCHAR*, int) = nullptr;
    int(__stdcall* DeleteFiles)(char*, char*) = nullptr;
    int(__stdcall* DeleteFilesW)(WCHAR*, WCHAR*) = nullptr;
    int(__stdcall* GetPackerCaps)() = nullptr;
    void(__stdcall* ConfigurePacker)(HWND, HINSTANCE) = nullptr;
    int(__stdcall* SetChangeVolProc)(HANDLE, tChangeVolProc) = nullptr;
    int(__stdcall* SetChangeVolProcW)(HANDLE, tChangeVolProcW) = nullptr;
    int(__stdcall* SetProcessDataProc)(HANDLE, tProcessDataProc) = nullptr;
    int(__stdcall* SetProcessDataProcW)(HANDLE, tProcessDataProcW) = nullptr;
};

template <typename T>
bool Resolve(HMODULE module, const char* name, T& target) {
    target = reinterpret_cast<T>(GetProcAddress(module, name));
    if (target == nullptr) {
        std::fprintf(stderr, "Missing export: %s\n", name);
        return false;
    }
    return true;
}

std::uint64_t HeaderSize(const tHeaderDataExW& header) {
    return (static_cast<std::uint64_t>(header.UnpSizeHigh) << 32) | header.UnpSize;
}

bool TestPackingAndExtraction(const Plugin& plugin, const std::wstring& root) {
    const std::wstring source_dir = Join(root, L"src");
    const std::wstring sub_dir = Join(source_dir, L"Подкаталог");
    const std::wstring output_dir = Join(root, L"out");
    const std::wstring archive_path = Join(root, L"catalog.txt");

    CHECK(MakeDirs(sub_dir));
    CHECK(MakeDirs(output_dir));

    std::vector<std::uint8_t> binary(102400);
    for (std::size_t i = 0; i < binary.size(); ++i) {
        binary[i] = static_cast<std::uint8_t>((i * 31 + 7) & 0xFF);
    }
    const std::string text = "Hello, world!\r\nПривет, мир!\r\n";
    CHECK(WriteBytes(Join(sub_dir, L"файл.bin"), binary));
    CHECK(WriteBytes(Join(source_dir, L"тест.txt"), text));
    CHECK(WriteBytes(Join(source_dir, L"empty.txt"), std::vector<std::uint8_t>()));
    CHECK(WriteBytes(Join(source_dir, L"space name.txt"), std::string("space")));

    // Total Commander lists files of the current directory before descending
    // into subdirectories, and emits a directory entry before its files.
    std::vector<wchar_t> add_list;
    const wchar_t* items[] = {L"тест.txt", L"empty.txt", L"space name.txt", L"Подкаталог",
                              L"Подкаталог\\файл.bin"};
    for (const wchar_t* item : items) {
        add_list.insert(add_list.end(), item, item + wcslen(item));
        add_list.push_back(L'\0');
    }
    add_list.push_back(L'\0');

    std::vector<wchar_t> packed = WideBuffer(archive_path);
    std::vector<wchar_t> source_root = WideBuffer(source_dir + L"\\");
    CHECK(plugin.PackFilesW(packed.data(), nullptr, source_root.data(), add_list.data(), 0) == 0);

    const std::vector<std::uint8_t> raw = ReadBytes(archive_path);
    CHECK(raw.size() > 3);
    CHECK(raw.size() >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF);

    // Re-packing an existing archive must fail, just like the original.
    CHECK(plugin.PackFilesW(packed.data(), nullptr, source_root.data(), add_list.data(), 0) ==
          E_NOT_SUPPORTED);

    struct Expected {
        const wchar_t* name;
        std::uint64_t size;
        bool directory;
    };
    const Expected expected[] = {
        {L"тест.txt", text.size(), false},
        {L"empty.txt", 0, false},
        {L"space name.txt", 5, false},
        {L"Подкаталог\\", 0, true},
        {L"Подкаталог\\файл.bin", binary.size(), false},
    };

    tOpenArchiveDataW archive_data{};
    archive_data.ArcName = packed.data();
    archive_data.OpenMode = PK_OM_LIST;
    HANDLE handle = plugin.OpenArchiveW(&archive_data);
    CHECK(handle != nullptr);
    CHECK(archive_data.OpenResult == 0);

    if (handle != nullptr) {
        for (std::size_t index = 0; index < std::size(expected); ++index) {
            tHeaderDataExW header{};
            const int result = plugin.ReadHeaderExW(handle, &header);
            CHECK(result == 0);
            if (result == 0) {
                CheckWideEqual(header.FileName, expected[index].name, __LINE__);
                CHECK(HeaderSize(header) == expected[index].size);
                CHECK(((header.FileAttr & FILE_ATTRIBUTE_DIRECTORY) != 0) ==
                      expected[index].directory);
                CHECK(header.FileTime != -1);
                CheckWideEqual(header.ArcName, archive_path, __LINE__);
            }
        }
        tHeaderDataExW extra{};
        CHECK(plugin.ReadHeaderExW(handle, &extra) == E_END_ARCHIVE);
        CHECK(plugin.CloseArchive(handle) == 0);
    }

    // Extraction.
    archive_data.OpenMode = PK_OM_EXTRACT;
    handle = plugin.OpenArchiveW(&archive_data);
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        g_progress_calls = 0;
        CHECK(plugin.SetProcessDataProcW(handle, &ProgressW) == 0);

        const std::wstring output_with_slash = output_dir + L"\\";
        std::vector<wchar_t> dest_root = WideBuffer(output_with_slash);
        for (;;) {
            tHeaderDataExW header{};
            const int result = plugin.ReadHeaderExW(handle, &header);
            if (result != 0) {
                CHECK(result == E_END_ARCHIVE);
                break;
            }
            const int extracted =
                plugin.ProcessFileW(handle, PK_EXTRACT, dest_root.data(), header.FileName);
            CHECK(extracted == 0);
        }
        CHECK(g_progress_calls > 0);
        CHECK(plugin.CloseArchive(handle) == 0);
    }

    CHECK(ReadBytes(Join(output_dir, L"тест.txt")) ==
          std::vector<std::uint8_t>(text.begin(), text.end()));
    CHECK(ReadBytes(Join(output_dir, L"Подкаталог\\файл.bin")) == binary);
    CHECK(ReadBytes(Join(output_dir, L"empty.txt")).empty());
    CHECK(ReadBytes(Join(output_dir, L"space name.txt")) ==
          std::vector<std::uint8_t>({'s', 'p', 'a', 'c', 'e'}));

    // The ANSI header interface must at least enumerate the same entries.
    tOpenArchiveData ansi_open{};
    const std::string ansi_archive = WideToAcp(archive_path);
    std::vector<char> ansi_archive_buffer(ansi_archive.begin(), ansi_archive.end());
    ansi_archive_buffer.push_back('\0');
    ansi_open.ArcName = ansi_archive_buffer.data();
    ansi_open.OpenMode = PK_OM_LIST;
    HANDLE ansi_handle = plugin.OpenArchive(&ansi_open);
    CHECK(ansi_handle != nullptr);
    if (ansi_handle != nullptr) {
        int count = 0;
        for (;;) {
            tHeaderDataEx ansi_header{};
            const int result = plugin.ReadHeaderEx(ansi_handle, &ansi_header);
            if (result != 0) {
                CHECK(result == E_END_ARCHIVE);
                break;
            }
            ++count;
            CHECK(ansi_header.FileName[0] != '\0');
        }
        CHECK(count == static_cast<int>(std::size(expected)));
        CHECK(plugin.CloseArchive(ansi_handle) == 0);
    }

    // The legacy ReadHeader (ANSI, 260-byte names) must also enumerate.
    ansi_open.OpenMode = PK_OM_LIST;
    ansi_handle = plugin.OpenArchive(&ansi_open);
    CHECK(ansi_handle != nullptr);
    if (ansi_handle != nullptr) {
        int count = 0;
        for (;;) {
            tHeaderData ansi_header{};
            const int result = plugin.ReadHeader(ansi_handle, &ansi_header);
            if (result != 0) {
                CHECK(result == E_END_ARCHIVE);
                break;
            }
            ++count;
        }
        CHECK(count == static_cast<int>(std::size(expected)));
        CHECK(plugin.CloseArchive(ansi_handle) == 0);
    }

    CHECK(plugin.DeleteFilesW(nullptr, nullptr) == E_NOT_SUPPORTED);
    CHECK(plugin.DeleteFiles(nullptr, nullptr) == E_NOT_SUPPORTED);

    return true;
}

void TestMissingArchive(const Plugin& plugin, const std::wstring& root) {
    std::wstring missing = Join(root, L"does-not-exist.txt");
    std::vector<wchar_t> buffer = WideBuffer(missing);
    tOpenArchiveDataW data{};
    data.ArcName = buffer.data();
    data.OpenMode = PK_OM_LIST;
    HANDLE handle = plugin.OpenArchiveW(&data);
    CHECK(handle == nullptr);
    CHECK(data.OpenResult == E_EOPEN);
}

void TestLegacyAnsiList(const Plugin& plugin, const std::wstring& root) {
    const std::wstring source_dir = Join(root, L"src");
    const std::wstring legacy_path = Join(root, L"legacy.txt");
    const std::wstring name = L"тест.txt";

    const std::string ansi_name = WideToAcp(name);
    if (AcpToWide(ansi_name) != name) {
        std::printf("Skipping legacy ANSI test: file name is not representable in CP%d\n",
                    GetACP());
        return;
    }

    const std::string content = WideToAcp(source_dir + L"\\") + "\r\n" + ansi_name +
                                "\t123\t2024.1.2\t3:4.5\r\n";
    CHECK(WriteBytes(legacy_path, content));

    std::vector<wchar_t> buffer = WideBuffer(legacy_path);
    tOpenArchiveDataW data{};
    data.ArcName = buffer.data();
    data.OpenMode = PK_OM_LIST;
    HANDLE handle = plugin.OpenArchiveW(&data);
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        tHeaderDataExW header{};
        CHECK(plugin.ReadHeaderExW(handle, &header) == 0);
        CheckWideEqual(header.FileName, name, __LINE__);
        CHECK(HeaderSize(header) == 123);
        CHECK(header.FileAttr == 0);
        CHECK(header.FileTime != -1);
        CHECK(plugin.CloseArchive(handle) == 0);
    }
}

void TestEncodings(const Plugin& plugin, const std::wstring& root) {
    const std::wstring source_dir = Join(root, L"src");
    const std::wstring entry = L"тест.txt";
    const std::wstring text = source_dir + L"\\\r\n" + entry + L"\t42\t2024.1.2\t3:4.5\r\n";

    const std::wstring utf8_path = Join(root, L"list-utf8.txt");
    CHECK(WriteBytes(utf8_path, WideToUtf8(text)));
    std::vector<wchar_t> buffer = WideBuffer(utf8_path);
    tOpenArchiveDataW data{};
    data.ArcName = buffer.data();
    data.OpenMode = PK_OM_LIST;
    HANDLE handle = plugin.OpenArchiveW(&data);
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        tHeaderDataExW header{};
        CHECK(plugin.ReadHeaderExW(handle, &header) == 0);
        CheckWideEqual(header.FileName, entry, __LINE__);
        CHECK(HeaderSize(header) == 42);
        CHECK(plugin.CloseArchive(handle) == 0);
    }

    const std::wstring utf16le_path = Join(root, L"list-utf16le.txt");
    CHECK(WriteUtf16(utf16le_path, text, false));
    buffer = WideBuffer(utf16le_path);
    data = tOpenArchiveDataW{};
    data.ArcName = buffer.data();
    data.OpenMode = PK_OM_LIST;
    handle = plugin.OpenArchiveW(&data);
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        tHeaderDataExW header{};
        CHECK(plugin.ReadHeaderExW(handle, &header) == 0);
        CheckWideEqual(header.FileName, entry, __LINE__);
        CHECK(HeaderSize(header) == 42);
        CHECK(plugin.CloseArchive(handle) == 0);
    }

    const std::wstring utf16be_path = Join(root, L"list-utf16be.txt");
    CHECK(WriteUtf16(utf16be_path, text, true));
    buffer = WideBuffer(utf16be_path);
    data = tOpenArchiveDataW{};
    data.ArcName = buffer.data();
    data.OpenMode = PK_OM_LIST;
    handle = plugin.OpenArchiveW(&data);
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        tHeaderDataExW header{};
        CHECK(plugin.ReadHeaderExW(handle, &header) == 0);
        CheckWideEqual(header.FileName, entry, __LINE__);
        CHECK(HeaderSize(header) == 42);
        CHECK(plugin.CloseArchive(handle) == 0);
    }
}

void TestPackOrdering(const Plugin& plugin, const std::wstring& root) {
    // Total Commander passes a directory before its contents; a root-level
    // file after that block must still be listed and extracted at the root.
    const std::wstring source_dir = Join(root, L"order");
    const std::wstring sub_dir = Join(source_dir, L"a_sub");
    CHECK(MakeDirs(sub_dir));
    CHECK(WriteBytes(Join(sub_dir, L"inner.txt"), std::string("inner")));
    CHECK(WriteBytes(Join(source_dir, L"zzz.txt"), std::string("root")));

    const std::wstring archive_path = Join(root, L"order.txt");
    std::vector<wchar_t> packed = WideBuffer(archive_path);
    std::vector<wchar_t> source_root = WideBuffer(source_dir + L"\\");
    std::vector<wchar_t> add_list;
    const wchar_t* items[] = {L"a_sub\\", L"a_sub\\inner.txt", L"zzz.txt"};
    for (const wchar_t* item : items) {
        add_list.insert(add_list.end(), item, item + wcslen(item));
        add_list.push_back(L'\0');
    }
    add_list.push_back(L'\0');

    CHECK(plugin.PackFilesW(packed.data(), nullptr, source_root.data(), add_list.data(), 0) == 0);

    tOpenArchiveDataW data{};
    data.ArcName = packed.data();
    data.OpenMode = PK_OM_LIST;
    HANDLE handle = plugin.OpenArchiveW(&data);
    CHECK(handle != nullptr);
    if (handle == nullptr) {
        return;
    }

    // Root files are stored first, before any directory line.
    const wchar_t* expected[] = {L"zzz.txt", L"a_sub\\", L"a_sub\\inner.txt"};
    const std::uint64_t sizes[] = {4, 0, 5};
    for (std::size_t index = 0; index < std::size(expected); ++index) {
        tHeaderDataExW header{};
        CHECK(plugin.ReadHeaderExW(handle, &header) == 0);
        CheckWideEqual(header.FileName, expected[index], __LINE__);
        CHECK(HeaderSize(header) == sizes[index]);
    }
    CHECK(plugin.ReadHeaderExW(handle, nullptr) == E_BAD_DATA);
    tHeaderDataExW extra{};
    CHECK(plugin.ReadHeaderExW(handle, &extra) == E_END_ARCHIVE);

    const std::wstring output_dir = Join(root, L"orderout");
    CHECK(MakeDirs(output_dir));
    std::vector<wchar_t> dest_root = WideBuffer(output_dir + L"\\");
    CHECK(plugin.CloseArchive(handle) == 0);

    data.OpenMode = PK_OM_EXTRACT;
    handle = plugin.OpenArchiveW(&data);
    CHECK(handle != nullptr);
    if (handle != nullptr) {
        tHeaderDataExW header{};
        CHECK(plugin.ReadHeaderExW(handle, &header) == 0);
        CheckWideEqual(header.FileName, L"zzz.txt", __LINE__);
        CHECK(plugin.ProcessFileW(handle, PK_EXTRACT, dest_root.data(), header.FileName) == 0);
        CHECK(plugin.CloseArchive(handle) == 0);
    }
    CHECK(ReadBytes(Join(output_dir, L"zzz.txt")) ==
          std::vector<std::uint8_t>({'r', 'o', 'o', 't'}));
}

void TestLongPaths(const Plugin& plugin, const std::wstring& root) {
    std::wstring long_dir = Join(root, L"long");
    for (int i = 0; i < 14; ++i) {
        long_dir += L"\\0123456789abcdefghij";
    }
    CHECK(MakeDirs(long_dir));
    const std::vector<std::uint8_t> payload = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    const std::wstring long_file = Join(long_dir, L"файл.txt");
    CHECK(WriteBytes(long_file, payload));
    CHECK(long_file.size() > MAX_PATH);

    const std::wstring archive_path = Join(root, L"longlist.txt");
    std::vector<wchar_t> packed = WideBuffer(archive_path);
    std::vector<wchar_t> source_root = WideBuffer(long_dir + L"\\");
    std::vector<wchar_t> add_list;
    const wchar_t* item = L"файл.txt";
    add_list.insert(add_list.end(), item, item + wcslen(item));
    add_list.push_back(L'\0');
    add_list.push_back(L'\0');

    CHECK(plugin.PackFilesW(packed.data(), nullptr, source_root.data(), add_list.data(), 0) == 0);

    tOpenArchiveDataW data{};
    data.ArcName = packed.data();
    data.OpenMode = PK_OM_LIST;
    HANDLE handle = plugin.OpenArchiveW(&data);
    CHECK(handle != nullptr);
    if (handle == nullptr) {
        return;
    }

    tHeaderDataExW header{};
    CHECK(plugin.ReadHeaderExW(handle, &header) == 0);
    CheckWideEqual(header.FileName, L"файл.txt", __LINE__);
    CHECK(HeaderSize(header) == payload.size());

    const std::wstring output_dir = Join(root, L"longout");
    std::wstring deep_output = output_dir;
    for (int i = 0; i < 10; ++i) {
        deep_output += L"\\0123456789abcdefghij";
    }
    CHECK(MakeDirs(deep_output));
    std::vector<wchar_t> dest_root = WideBuffer(deep_output + L"\\");
    CHECK(plugin.ProcessFileW(handle, PK_EXTRACT, dest_root.data(), header.FileName) == 0);
    CHECK(ReadBytes(Join(deep_output, L"файл.txt")) == payload);

    CHECK(plugin.CloseArchive(handle) == 0);
}

}  // namespace

int wmain(int argc, wchar_t* argv[]) {
    if (argc < 2) {
        std::fprintf(stderr, "Usage: diskdir_tests <path-to-diskdir.wcx>\n");
        return 2;
    }

    Plugin plugin;
    plugin.module = LoadLibraryW(argv[1]);
    if (plugin.module == nullptr) {
        std::fprintf(stderr, "LoadLibraryW failed: %lu\n", GetLastError());
        return 2;
    }

    bool ok = true;
    ok &= Resolve(plugin.module, "OpenArchive", plugin.OpenArchive);
    ok &= Resolve(plugin.module, "OpenArchiveW", plugin.OpenArchiveW);
    ok &= Resolve(plugin.module, "CloseArchive", plugin.CloseArchive);
    ok &= Resolve(plugin.module, "ReadHeader", plugin.ReadHeader);
    ok &= Resolve(plugin.module, "ReadHeaderEx", plugin.ReadHeaderEx);
    ok &= Resolve(plugin.module, "ReadHeaderExW", plugin.ReadHeaderExW);
    ok &= Resolve(plugin.module, "ProcessFile", plugin.ProcessFile);
    ok &= Resolve(plugin.module, "ProcessFileW", plugin.ProcessFileW);
    ok &= Resolve(plugin.module, "PackFiles", plugin.PackFiles);
    ok &= Resolve(plugin.module, "PackFilesW", plugin.PackFilesW);
    ok &= Resolve(plugin.module, "DeleteFiles", plugin.DeleteFiles);
    ok &= Resolve(plugin.module, "DeleteFilesW", plugin.DeleteFilesW);
    ok &= Resolve(plugin.module, "GetPackerCaps", plugin.GetPackerCaps);
    ok &= Resolve(plugin.module, "ConfigurePacker", plugin.ConfigurePacker);
    ok &= Resolve(plugin.module, "SetChangeVolProc", plugin.SetChangeVolProc);
    ok &= Resolve(plugin.module, "SetChangeVolProcW", plugin.SetChangeVolProcW);
    ok &= Resolve(plugin.module, "SetProcessDataProc", plugin.SetProcessDataProc);
    ok &= Resolve(plugin.module, "SetProcessDataProcW", plugin.SetProcessDataProcW);

    if (!ok) {
        FreeLibrary(plugin.module);
        return 2;
    }

    CHECK(plugin.GetPackerCaps() == (PK_CAPS_NEW | PK_CAPS_MULTIPLE | PK_CAPS_OPTIONS));

    wchar_t temp_path[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, temp_path) == 0) {
        std::fprintf(stderr, "GetTempPathW failed\n");
        FreeLibrary(plugin.module);
        return 2;
    }
    wchar_t suffix[64] = {};
    swprintf_s(suffix, L"DiskDirTest_%lu_%llu", GetCurrentProcessId(),
               static_cast<unsigned long long>(GetTickCount64()));
    const std::wstring root = Join(temp_path, suffix);
    if (!MakeDirs(root)) {
        std::fprintf(stderr, "Cannot create test directory\n");
        FreeLibrary(plugin.module);
        return 2;
    }

    TestPackingAndExtraction(plugin, root);
    TestMissingArchive(plugin, root);
    TestLegacyAnsiList(plugin, root);
    TestEncodings(plugin, root);
    TestPackOrdering(plugin, root);
    TestLongPaths(plugin, root);

    std::error_code error;
    std::filesystem::remove_all(root, error);

    FreeLibrary(plugin.module);

    if (g_failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("All DiskDir tests passed\n");
    return 0;
}
