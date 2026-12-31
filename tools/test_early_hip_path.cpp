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
    const std::wstring hipRoot = std::wstring(root) + L"\\hip";
    const std::wstring dir = hipRoot + L"\\bin";
    const std::wstring hip = dir + L"\\amdhip64_7.dll";
    const std::wstring directRoot = std::wstring(root) + L"\\direct";
    const std::wstring rootHip = directRoot + L"\\amdhip64_7.dll";
    const std::wstring missing = std::wstring(root) + L"\\missing";
    CreateDirectoryW(root, nullptr);
    CreateDirectoryW(hipRoot.c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    CreateDirectoryW(directRoot.c_str(), nullptr);
    HANDLE file = CreateFileW(hip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return 1;
    CloseHandle(file);
    HANDLE directFile = CreateFileW(rootHip.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (directFile == INVALID_HANDLE_VALUE)
        return 1;
    CloseHandle(directFile);

    if (!set_path(L"C:\\existing"))
        return 1;
    if (!SetEnvironmentVariableW(L"HIP_PATH", hipRoot.c_str()) ||
        d4r::win::hip_path_root() != hipRoot)
        return 1;
    std::wstring selected;
    auto result = d4r::win::add_hip_runtime_to_path(directRoot, &selected);
    if (result.result != d4r::win::HipPathResult::Added ||
        selected != dir ||
        get_path() != dir + L";C:\\existing")
        return 1;

    result = d4r::win::add_hip_runtime_to_path(directRoot, &selected);
    if (result.result != d4r::win::HipPathResult::AlreadyPresent ||
        get_path() != dir + L";C:\\existing")
        return 1;

    if (!set_path((L"\"" + dir + L"\";C:\\existing").c_str()))
        return 1;
    result = d4r::win::add_hip_runtime_to_path(directRoot, &selected);
    if (result.result != d4r::win::HipPathResult::AlreadyPresent)
        return 1;

    if (!set_path(L"C:\\existing"))
        return 1;
    if (!SetEnvironmentVariableW(L"HIP_PATH", directRoot.c_str()) ||
        d4r::win::hip_path_root() != directRoot)
        return 1;
    result = d4r::win::add_hip_runtime_to_path(missing, &selected);
    if (result.result != d4r::win::HipPathResult::Added ||
        selected != directRoot ||
        get_path() != directRoot + L";C:\\existing")
        return 1;

    if (!SetEnvironmentVariableW(L"HIP_PATH", missing.c_str()))
        return 1;
    if (!set_path(L"C:\\existing"))
        return 1;
    result = d4r::win::add_hip_runtime_to_path(missing, &selected);
    if (result.result != d4r::win::HipPathResult::RuntimeMissing)
        return 1;

    result = d4r::win::add_hip_runtime_to_path(directRoot, &selected);
    if (result.result != d4r::win::HipPathResult::Added ||
        selected != directRoot ||
        get_path() != directRoot + L";C:\\existing")
        return 1;

    DeleteFileW(hip.c_str());
    DeleteFileW(rootHip.c_str());
    RemoveDirectoryW(dir.c_str());
    RemoveDirectoryW(hipRoot.c_str());
    RemoveDirectoryW(directRoot.c_str());
    RemoveDirectoryW(root);
    std::puts("early HIP PATH setup: all checks passed");
    return 0;
}
