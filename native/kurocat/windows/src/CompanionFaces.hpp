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

inline void drawPortrait(Gdiplus::Graphics& g, const CatPhysics& p) {
    using namespace Gdiplus;
    auto state = g.Save();
    g.TranslateTransform(p.headYaw.value*7, p.headPitch.value*5);
    g.ScaleTransform(1.f - 0.10f*std::abs(p.headYaw.value), 1.f);
    SolidBrush bezel(Color(255,106,226,215));
    g.FillEllipse(&bezel,-40.f,-40.f,80.f,80.f);
    GraphicsPath mask;
    mask.AddEllipse(-37.f,-37.f,74.f,74.f);
    g.SetClip(&mask, CombineModeIntersect);
    g.SetInterpolationMode(InterpolationModeBilinear);
    g.DrawImage(portrait.get(),-37.f,-37.f,74.f,74.f);
    g.Restore(state);
}

// The hood turns with the skull. Its loose ties trail behind the head spring.
inline void drawHood(Gdiplus::Graphics& g, const CatPhysics& p, Pt face) {
    using namespace Gdiplus;
    SolidBrush red(Color(255,231,61,78)), shade(Color(255,164,33,62));
    SolidBrush night(Color(255,14,18,32)), moon(Color(255,255,219,138));
    float flow = 4*std::sin(p.time*3.4f) - std::clamp(p.headTilt.velocity*3,-6.f,6.f);
    PointF upper[]={{-36,-25},{-61,-32+flow},{-80,-24+flow},{-69,-23+flow},{-72,-17+flow},{-54,-21+flow},{-36,-16}};
    PointF lower[]={{-37,-20},{-62,-8+flow},{-63,8+flow},{-52,-2+flow},{-36,-13}};
    g.FillPolygon(&shade,lower,5);
    g.FillPolygon(&red,upper,7);
    GraphicsPath band;
    band.AddBezier(-43.f,-27.f,-21.f,-36.f,21.f,-36.f,43.f,-27.f);
    band.AddLine(43.f,-27.f,46.f,-15.f);
    band.AddBezier(46.f,-15.f,12.f,-20.f,-12.f,-20.f,-46.f,-15.f);
    band.CloseFigure();
    g.FillPath(&red,&band);
    const float x = face.x*0.72f;
    g.FillEllipse(&night,x-9,-34.f,18.f,18.f);
    PointF crest[]={{x,-32},{x+2,-27},{x+7,-25},{x+2,-23},{x,-18},{x-2,-23},{x-7,-25},{x-2,-27}};
    g.FillPolygon(&moon,crest,8);
    g.FillEllipse(&night,face.x-34,face.y-13,68.f,26.f);
    Pen seam(Color(255,68,83,118),2.f);
    g.DrawBezier(&seam,-32.f,19.f, -16.f,13.f, 16.f,13.f, 32.f,19.f);
    Pen scarf(Color(255,219,49,76),8.f);
    scarf.SetStartCap(LineCapRound);
    scarf.SetEndCap(LineCapRound);
    g.DrawBezier(&scarf,-32.f,32.f, -12.f,43.f, 14.f,43.f, 32.f,32.f);
}
} // namespace companion
