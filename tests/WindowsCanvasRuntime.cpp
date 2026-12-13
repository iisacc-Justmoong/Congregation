#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2) {
        std::wcerr << L"A selected canvas DLL is required\n";
        return 1;
    }
    const std::filesystem::path expected(argv[1]);
    const auto module = LoadLibraryW(expected.filename().c_str());
    if (!module) {
        std::cerr << "The canvas DLL could not be loaded: " << GetLastError() << '\n';
        return 1;
    }
    std::array<wchar_t, 32768> buffer{};
    const auto length = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length == buffer.size()) {
        FreeLibrary(module);
        std::cerr << "The loaded canvas DLL path could not be read\n";
        return 1;
    }
    const std::filesystem::path actual(std::wstring(buffer.data(), length));
    FreeLibrary(module);
    std::error_code error;
    if (!std::filesystem::equivalent(actual, expected, error) || error) {
        std::wcerr << L"Loaded canvas DLL does not match the linked package: " << actual.native()
                   << L"; expected " << expected.native() << L'\n';
        return 1;
    }
    std::wcout << L"Loaded selected canvas DLL: " << actual.native() << L'\n';
    return 0;
}
