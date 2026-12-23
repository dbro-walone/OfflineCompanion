#pragma once

// Read-only, executable-relative character set for the portrait-only player.
// No enumeration, installation, or dependency on the regular skin library.
namespace portrait_bundle {
inline std::wstring roleDirectory(const std::wstring& exe) {
    const auto slash=exe.find_last_of(L"\\/");
    return slash==std::wstring::npos ? std::wstring{} : exe.substr(0,slash+1)+L"Roles";
}

inline bool requested(const std::wstring& exe) {
    constexpr wchar_t suffix[]=L"-Pure.exe";
    constexpr size_t n=_countof(suffix)-1;
    if(exe.size()>=n && !_wcsicmp(exe.c_str()+exe.size()-n,suffix)) return true;
    const auto dir=roleDirectory(exe);
    return !dir.empty() && GetFileAttributesW((dir+L"\\Desk.role").c_str())!=INVALID_FILE_ATTRIBUTES;
}

// Keep the stream alive through bitmap destruction. Drawing the whole image
// also checks pixel data which the pack parser's PNG header check cannot see.
inline bool drawPart(const SkinPartTexture& part,Gdiplus::Bitmap& target) {
    using namespace Gdiplus;
    if(part.png.empty() || target.GetLastStatus()!=Ok) return false;
    IStream* raw=nullptr;
    if(FAILED(CreateStreamOnHGlobal(nullptr,TRUE,&raw))) return false;
    auto release=[](IStream* s){s->Release();};
    std::unique_ptr<IStream,decltype(release)> stream(raw,release);
    ULONG written=0;
    if(FAILED(stream->Write(part.png.data(),static_cast<ULONG>(part.png.size()),&written)) ||
       written!=part.png.size() || FAILED(stream->Seek(LARGE_INTEGER{},STREAM_SEEK_SET,nullptr))) return false;
    Bitmap image(stream.get());
    GUID format{};
    if(image.GetLastStatus()!=Ok || image.GetRawFormat(&format)!=Ok ||
       !IsEqualGUID(format,ImageFormatPNG) || image.GetWidth()!=UINT(part.pixelWidth) ||
       image.GetHeight()!=UINT(part.pixelHeight)) return false;
    const int width=int(target.GetWidth()), height=int(target.GetHeight());
    Graphics g(&target);
    if(g.Clear(Color(0,0,0,0))!=Ok) return false;
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    return g.DrawImage(&image,Rect(0,0,width,height),0,0,part.pixelWidth,part.pixelHeight,UnitPixel)==Ok;
}

inline bool readRole(const std::wstring& path,bool desk,SkinSpec& role) {
    const DWORD attr=GetFileAttributesW(path.c_str());
    if(attr==INVALID_FILE_ATTRIBUTES || (attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    std::string bytes,error;
    if(!SkinLibrary::readFile(path,bytes,error) || !SkinSpec::parse(bytes,role,error) ||
       role.renderStyle!=SkinRenderStyle::Pilot || role.partTextureOptions.deskPose!=desk) return false;
    for(auto key:{"helmet","jacket","upperArm","forearm","glove","wavePalm","press"})
        if(!role.hasPartTexture(key)) return false;
    if(!desk && (!role.hasPartTexture("trouser") || !role.hasPartTexture("boot"))) return false;
    if(desk && role.hasPartTexture("sip") && role.hasPartTexture("cup") && !role.hasPartTexture("grip"))
        return false;
    for(const auto& item:role.partTextures) {
        const auto& part=item.second;
        Gdiplus::Bitmap test(part.pixelWidth,part.pixelHeight,PixelFormat32bppPARGB);
        if(!drawPart(part,test)) return false;
    }
    return true;
}

// Call after GDI+ startup. An invalid desk role is a packaging error. The
// optional standing role can be absent without making the desk role unusable.
inline bool load(const std::wstring& exe,SkinLibrary& skins,std::string& chosen) {
    skins.skins.clear();
    const auto dir=roleDirectory(exe);
    SkinSpec desk,standing;
    if(dir.empty() || !readRole(dir+L"\\Desk.role",true,desk)) {
        chosen.clear();
        return false;
    }
    skins.skins.push_back(std::move(desk));
    if(readRole(dir+L"\\Standing.role",false,standing))
        skins.skins.push_back(std::move(standing));
    if(!skins.find(chosen)) chosen=skins.skins.front().id;
    return true;
}

// The caller owns the icon and releases it with DestroyIcon.
inline HICON icon(const SkinSpec& skin,int size) {
    if(size<1 || size>512) return nullptr;
    for(auto key:{"happy","helmet"}) {
        const auto* part=skin.partTexture(key);
        if(!part) continue;
        Gdiplus::Bitmap bmp(size,size,PixelFormat32bppPARGB);
        HICON result=nullptr;
        if(drawPart(*part,bmp) && bmp.GetHICON(&result)==Gdiplus::Ok && result) return result;
        if(result) DestroyIcon(result);
    }
    return nullptr;
}
} // namespace portrait_bundle
