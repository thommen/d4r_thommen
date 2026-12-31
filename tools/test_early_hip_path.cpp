#include "windows/early_hip_path.h"

#include <cstdio>
#include <string>
#include <vector>

static bool set_path(const wchar_t* path)
{
    if (!SetEnvironmentVariableW(L"PATH", path))
        return false;
    return _wputenv_s(L"PATH", path) == 0;
}

static std::wstring get_path()
{
    const DWORD required = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    std::vector<wchar_t> buffer(required > 0 ? required : 1);
    const DWORD length = GetEnvironmentVariableW(L"PATH", buffer.data(), static_cast<DWORD>(buffer.size()));
    if (required > 0 && length >= static_cast<DWORD>(buffer.size()))
        return {};
    return std::wstring(buffer.data(), length);
}

int main()
{
    wchar_t temp[MAX_PATH] = {};
    if (!GetTempPathW(MAX_PATH, temp))
        return 1;
    wchar_t root[MAX_PATH] = {};
    if (!GetTempFileNameW(temp, L"d4r", 0, root))
        return 1;
    DeleteFileW(root);
    const std::wstring dir = std::wstring(root) + L"\\hip\\bin";
    const std::wstring hip = dir + L"\\amdhip64_7.dll";
    const std::wstring missing = std::wstring(root) + L"\\missing";
    CreateDirectoryW(root, nullptr);
    CreateDirectoryW((std::wstring(root) + L"\\hip").c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    HANDLE file = CreateFileW(hip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return 1;
    CloseHandle(file);

    if (!set_path(L"C:\\existing"))
        return 1;
    auto result = d4r::win::add_hip_runtime_directory_to_path(dir);
    if (result.result != d4r::win::HipPathResult::Added ||
        get_path() != dir + L";C:\\existing")
        return 1;

    result = d4r::win::add_hip_runtime_directory_to_path(dir);
    if (result.result != d4r::win::HipPathResult::AlreadyPresent ||
        get_path() != dir + L";C:\\existing")
        return 1;

    if (!set_path((L"\"" + dir + L"\";C:\\existing").c_str()))
        return 1;
    result = d4r::win::add_hip_runtime_directory_to_path(dir);
    if (result.result != d4r::win::HipPathResult::AlreadyPresent)
        return 1;

    result = d4r::win::add_hip_runtime_directory_to_path(missing);
    if (result.result != d4r::win::HipPathResult::RuntimeMissing)
        return 1;

    DeleteFileW(hip.c_str());
    RemoveDirectoryW(dir.c_str());
    RemoveDirectoryW((std::wstring(root) + L"\\hip").c_str());
    RemoveDirectoryW(root);
    std::puts("early bundled HIP PATH setup: all checks passed");
    return 0;
}
