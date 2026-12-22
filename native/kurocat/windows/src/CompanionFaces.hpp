#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <memory>
#include <string>
#include "CatPhysics.hpp"

namespace companion {
// One pre-rasterized face per process, released before GDI+ shuts down.
// Never keep a handle to the user's image or save the original metadata.
inline std::unique_ptr<Gdiplus::Bitmap> portrait;

inline std::unique_ptr<Gdiplus::Bitmap> cropPortrait(const std::wstring& path) {
    using namespace Gdiplus;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &info) ||
        info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow > 16*1024*1024) return {};
    Bitmap source(path.c_str());
    GUID fmt{};
    if (source.GetLastStatus() != Ok || source.GetRawFormat(&fmt) != Ok ||
        (!IsEqualGUID(fmt, ImageFormatPNG) && !IsEqualGUID(fmt, ImageFormatJPEG))) return {};
    const UINT w = source.GetWidth(), h = source.GetHeight();
    const UINT side = std::min(w,h);
    if (side < 32 || std::max(w,h) > 4096) return {};
    auto result = std::make_unique<Bitmap>(256,256,PixelFormat32bppPARGB);
    Graphics g(result.get());
    g.Clear(Color(255,235,244,253));
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    if (g.DrawImage(&source, Rect(0,0,256,256), int((w-side)/2), int((h-side)/2),
                    int(side), int(side), UnitPixel) != Ok) return {};
    return result;
}

inline bool importPortrait(const std::wstring& source, const std::wstring& dir) {
    auto image = cropPortrait(source);
    if (!image || (!CreateDirectoryW(dir.c_str(), nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS))
        return false;
    const auto path = dir + L"\\portrait.png";
    const auto temp = path + L".tmp";
    // Windows GDI+ PNG encoder.
    const CLSID encoder = {0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
    if (image->Save(temp.c_str(), &encoder, nullptr) != Gdiplus::Ok ||
        !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    portrait = std::move(image);
    return true;
}

} // namespace companion
