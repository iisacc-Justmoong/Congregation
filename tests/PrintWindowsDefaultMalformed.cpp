#include <Print/PrintWindowsPrinter.h>
#include <windows.h>
#include <iostream>

// A link-time operating-system fake deliberately reports one returned
// character while leaving a terminator outside that range. No device is opened.
extern "C" {
BOOL GetDefaultPrinterW(LPWSTR output,DWORD* size) {
    if (!output) { *size=4;return 0; }
    output[0]=L'a';output[1]=L'b';output[2]=L'\0';*size=1;return 1;
}
BOOL OpenPrinterW(LPWSTR,HANDLE*,void*) { return 0; }
BOOL ClosePrinter(HANDLE) { return 1; }
LONG DocumentPropertiesW(HWND,HANDLE,LPWSTR,DEVMODEW*,DEVMODEW*,DWORD) { return 0; }
HDC CreateDCW(const wchar_t*,const wchar_t*,const wchar_t*,const DEVMODEW*) { return nullptr; }
BOOL DeleteDC(HDC) { return 1; }
int GetDeviceCaps(HDC,int) { return 0; }
}
int main() {
    if (congregation::native::default_windows_printer({true})) {
        std::cerr << "A truncated default printer name was accepted\n";return 1;
    }
    std::cout << "PRINT_WINDOWS_DEFAULT_MALFORMED_OK\n";return 0;
}
