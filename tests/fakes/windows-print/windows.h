#pragma once
// Minimal test-only Win32 declarations. Production Windows builds use the
// platform SDK header; this shim routes calls to the test's in-memory device.
#include <cstdint>
using HDC=void*;using HANDLE=void*;using HWND=void*;using DWORD=std::uint32_t;using WORD=std::uint16_t;using LONG=std::int32_t;
using BOOL=int;using LPWSTR=wchar_t*;
struct DEVMODEW { WORD dmSize;WORD dmDriverExtra;DWORD dmFields;short dmCopies; };
struct DOCINFOW { int cbSize;const wchar_t* lpszDocName;const wchar_t* lpszOutput;const wchar_t* lpszDatatype;DWORD fwType; };
struct BITMAPINFOHEADER { DWORD biSize;LONG biWidth;LONG biHeight;WORD biPlanes;WORD biBitCount;DWORD biCompression;
    DWORD biSizeImage;LONG biXPelsPerMeter;LONG biYPelsPerMeter;DWORD biClrUsed;DWORD biClrImportant; };
struct BITMAPINFO { BITMAPINFOHEADER bmiHeader; };
// Only fields inspected by the fake need names; their order matches Win32's
// BITMAPV5HEADER so the test observes the same input as StretchDIBits.
struct CIEXYZ { LONG ciexyzX,ciexyzY,ciexyzZ; };
struct CIEXYZTRIPLE { CIEXYZ ciexyzRed,ciexyzGreen,ciexyzBlue; };
struct BITMAPV5HEADER {
    DWORD bV5Size;LONG bV5Width,bV5Height;WORD bV5Planes,bV5BitCount;
    DWORD bV5Compression,bV5SizeImage;LONG bV5XPelsPerMeter,bV5YPelsPerMeter;
    DWORD bV5ClrUsed,bV5ClrImportant,bV5RedMask,bV5GreenMask,bV5BlueMask,bV5AlphaMask,bV5CSType;
    CIEXYZTRIPLE bV5Endpoints;DWORD bV5GammaRed,bV5GammaGreen,bV5GammaBlue,bV5Intent,bV5ProfileData,bV5ProfileSize,bV5Reserved;
};
inline constexpr int PHYSICALWIDTH=110,PHYSICALHEIGHT=111,PHYSICALOFFSETX=112,PHYSICALOFFSETY=113;
inline constexpr int HORZRES=8,VERTRES=10,ERROR=0,NULLREGION=1,HALFTONE=4,GDI_ERROR=-1;
inline constexpr int LOGPIXELSX=88,LOGPIXELSY=90,RASTERCAPS=38,RC_STRETCHDIB=0x2000;
inline constexpr DWORD DM_COPIES=0x00000100,DM_IN_BUFFER=8,DM_OUT_BUFFER=2;
inline constexpr int IDOK=1;
inline constexpr DWORD BI_RGB=0,DIB_RGB_COLORS=0,SRCCOPY=0x00cc0020;
inline constexpr DWORD LCS_sRGB=0x73524742;
inline constexpr int ICM_ON=2;
extern "C" {
int GetDeviceCaps(HDC,int);int StartDocW(HDC,const DOCINFOW*);int StartPage(HDC);int SaveDC(HDC);
int SetICMMode(HDC,int);
int IntersectClipRect(HDC,int,int,int,int);int SetStretchBltMode(HDC,int);int SetBrushOrgEx(HDC,int,int,void*);
int StretchDIBits(HDC,int,int,int,int,int,int,int,int,const void*,const BITMAPINFO*,unsigned,DWORD);
int RestoreDC(HDC,int);int EndPage(HDC);int EndDoc(HDC);int AbortDoc(HDC);
BOOL GetDefaultPrinterW(LPWSTR,DWORD*);BOOL OpenPrinterW(LPWSTR,HANDLE*,void*);BOOL ClosePrinter(HANDLE);
LONG DocumentPropertiesW(HWND,HANDLE,LPWSTR,DEVMODEW*,DEVMODEW*,DWORD);
HDC CreateDCW(const wchar_t*,const wchar_t*,const wchar_t*,const DEVMODEW*);BOOL DeleteDC(HDC);
}
