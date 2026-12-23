#pragma once
#include <wincrypt.h>
#pragma comment(lib, "crypt32.lib")

// Use only the synthetic PNG created by renderTests. The executable is a
// path, not a running process, so these checks never touch the user profile.
static void portraitPackTest() {
    wchar_t root[MAX_PATH]{};
    assert(GetFullPathNameW(L"test-data",MAX_PATH,root,nullptr));
    const auto folder=std::wstring(root)+L"\\人像 "+std::to_wstring(GetTickCount64());
    const auto roles=folder+L"\\Roles";
    const auto desk=roles+L"\\Desk.role", standing=roles+L"\\Standing.role";
    const auto exe=folder+L"\\Test-PURE.exe", renamed=folder+L"\\Test.exe";
    assert(CreateDirectoryW(folder.c_str(),nullptr));
    assert(CreateDirectoryW(roles.c_str(),nullptr));
    assert(portrait_bundle::requested(exe) && !portrait_bundle::requested(renamed));
    SkinLibrary skins;
    std::string chosen="builtin:0";
    auto load=[&] { return portrait_bundle::load(exe,skins,chosen); };
    assert(!load() && skins.skins.empty());

    std::string png,error;
    assert(SkinLibrary::readFile(L"sample.png",png,error));
    auto encode=[&](DWORD n) {
        const BYTE* src=reinterpret_cast<const BYTE*>(png.data());
        constexpr DWORD flags=CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
        DWORD count=0;
        assert(CryptBinaryToStringA(src,n,flags,nullptr,&count));
        std::string data(count,'\0');
        assert(CryptBinaryToStringA(src,n,flags,data.data(),&count));
        data.resize(count);
        return data;
    };
    const auto image=encode(static_cast<DWORD>(png.size()));
    auto writeRole=[&](const std::wstring& path,bool seated,const std::string& face) {
        std::string json=R"({"formatVersion":2,"renderStyle":"pilot","palette":{"body":"#2185bc"},)";
        json+=seated ? R"("name":"Desk","partTextureOptions":{"deskPose":true},)" : R"("name":"Standing",)";
        json+="\"partTextures\":{\"helmet\":\""+face+"\"";
        for(auto key:{"happy","jacket","upperArm","forearm","glove","wavePalm","press","trouser","boot"})
            json+=",\""+std::string(key)+"\":\""+image+"\"";
        json+="}}";
        SkinSpec parsed;
        assert(SkinSpec::parse(json,parsed,error));
        HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        assert(file!=INVALID_HANDLE_VALUE);
        DWORD written=0;
        assert(WriteFile(file,json.data(),static_cast<DWORD>(json.size()),&written,nullptr));
        assert(CloseHandle(file) && written==json.size());
    };

    writeRole(desk,true,image);
    assert(portrait_bundle::requested(renamed));
    chosen="builtin:0";
    assert(load() && skins.skins.size()==1 && chosen==skins.skins.front().id);
    const auto deskID=chosen;
    assert(skins.skins.front().partTextureOptions.deskPose);
    HICON icon=portrait_bundle::icon(skins.skins.front(),32);
    assert(icon && DestroyIcon(icon));

    writeRole(standing,false,image);
    assert(load() && skins.skins.size()==2 && chosen==deskID);
    const auto standID=skins.skins.back().id;
    assert(standID!=deskID && !skins.skins.back().partTextureOptions.deskPose);
    chosen=standID;
    assert(load() && chosen==standID);
    assert(CopyFileW(L"..\\native\\Roles\\Mint.kurocat",standing.c_str(),FALSE));
    assert(load() && skins.skins.size()==1 && chosen==deskID);

    // Valid PNG signature and IHDR, but no image data. GDI+ must reject it.
    writeRole(desk,true,encode(33));
    assert(!load() && skins.skins.empty());
    writeRole(desk,false,image);
    assert(!load() && skins.skins.empty());
    assert(CopyFileW(L"..\\native\\Roles\\Dawn.kurocat",desk.c_str(),FALSE));
    assert(!load() && skins.skins.empty());
    puts("PASS: portrait-only roles, tray icon, saved choice and failed pack recovery");
}
