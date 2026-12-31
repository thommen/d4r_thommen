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

inline std::wstring hip_path_root()
{
    const DWORD required = GetEnvironmentVariableW(L"HIP_PATH", nullptr, 0);
    if (required == 0)
        return {};
    std::vector<wchar_t> buffer(required);
    const DWORD length = GetEnvironmentVariableW(L"HIP_PATH", buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= static_cast<DWORD>(buffer.size()))
        return {};
    return std::wstring(buffer.data(), length);
}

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

inline HipPathUpdate add_hip_runtime_root_to_path(const std::wstring& root, std::wstring* selectedDirectory = nullptr)
{
    std::wstring normalized = root;
    while (!normalized.empty() && (normalized.back() == L'\\' || normalized.back() == L'/'))
        normalized.pop_back();
    if (normalized.empty())
        return {HipPathResult::RuntimeMissing, ERROR_FILE_NOT_FOUND};

    const std::wstring candidates[] = {normalized + L"\\bin", normalized};
    for (const auto& candidate : candidates)
    {
        const auto update = add_hip_runtime_directory_to_path(candidate);
        if (update.result == HipPathResult::RuntimeMissing)
            continue;
        if (selectedDirectory != nullptr)
            *selectedDirectory = candidate;
        return update;
    }
    return {HipPathResult::RuntimeMissing, ERROR_FILE_NOT_FOUND};
}

inline HipPathUpdate add_hip_runtime_to_path(const std::wstring& fallbackDirectory,
                                            std::wstring* selectedDirectory = nullptr)
{
    if (selectedDirectory != nullptr)
        selectedDirectory->clear();
    auto update = add_hip_runtime_root_to_path(hip_path_root(), selectedDirectory);
    if (update.result != HipPathResult::RuntimeMissing)
        return update;

    update = add_hip_runtime_directory_to_path(fallbackDirectory);
    if (update.result != HipPathResult::RuntimeMissing && selectedDirectory != nullptr)
        *selectedDirectory = fallbackDirectory;
    return update;
}

} // namespace d4r::win
