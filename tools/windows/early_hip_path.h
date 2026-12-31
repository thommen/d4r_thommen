#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace d4r::win {

enum class HipPathResult
{
    Added,
    AlreadyPresent,
    RuntimeMissing,
    PathTooLong,
    Failed,
};

struct HipPathUpdate
{
    HipPathResult result;
    DWORD error;
};

inline HipPathUpdate add_hip_runtime_directory_to_path(const std::wstring& directory)
{
    std::wstring runtime = directory;
    while (!runtime.empty() && (runtime.back() == L'\\' || runtime.back() == L'/'))
        runtime.pop_back();
    if (runtime.empty() ||
        GetFileAttributesW((runtime + L"\\amdhip64_7.dll").c_str()) == INVALID_FILE_ATTRIBUTES)
        return {HipPathResult::RuntimeMissing, ERROR_FILE_NOT_FOUND};

    const DWORD required = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    std::vector<wchar_t> buffer(required > 0 ? required : 1);
    const DWORD length = GetEnvironmentVariableW(L"PATH", buffer.data(), static_cast<DWORD>(buffer.size()));
    if (required > 0 && length >= static_cast<DWORD>(buffer.size()))
        return {HipPathResult::Failed, ERROR_INSUFFICIENT_BUFFER};

    const std::wstring current(buffer.data(), length);
    for (size_t start = 0; start <= current.size();)
    {
        const size_t end = current.find(L';', start);
        std::wstring entry = current.substr(start, end == std::wstring::npos ? end : end - start);
        if (entry.size() >= 2 && entry.front() == L'"' && entry.back() == L'"')
            entry = entry.substr(1, entry.size() - 2);
        while (!entry.empty() && (entry.back() == L'\\' || entry.back() == L'/'))
            entry.pop_back();
        if (_wcsicmp(entry.c_str(), runtime.c_str()) == 0)
            return {HipPathResult::AlreadyPresent, ERROR_SUCCESS};
        if (end == std::wstring::npos)
            break;
        start = end + 1;
    }

    const std::wstring updated = runtime + (current.empty() ? L"" : L";") + current;
    if (updated.size() >= 32767)
        return {HipPathResult::PathTooLong, ERROR_BUFFER_OVERFLOW};
    if (!SetEnvironmentVariableW(L"PATH", updated.c_str()))
        return {HipPathResult::Failed, GetLastError()};
    const int error = _wputenv_s(L"PATH", updated.c_str());
    if (error != 0)
        return {HipPathResult::Failed, static_cast<DWORD>(error)};
    return {HipPathResult::Added, ERROR_SUCCESS};
}

} // namespace d4r::win
