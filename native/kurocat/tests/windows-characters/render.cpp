// Exercise the production GDI+ renderer without running the input/message loop.
#include "../../windows/src/main.cpp"
#include <cassert>
#include <set>
using namespace Gdiplus;
#include "portrait_bundle.hpp"
static const CLSID pngEncoder = {0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};

static void inputTest(const SkinSpec& skin,bool mouse,CatPhysics& rig,CatSettings& settings) {
    InputEngine input;
    settings.tabletMode=2;
    if(mouse) {
        rig.officeCue.request(OfficeCue::Drink,nowSeconds());
        rig.officeCue.step(nowSeconds(),1.f/60,false);
        assert(rig.officeCue.active());
        rig.triggerMouseClick(0,true,settings);
        assert(!rig.officeCue.active() && rig.officeCue.action==OfficeCue::None);
        input.leftMouseDown=true;
    } else {
        input.activeKeys={PhysicalKey::A,PhysicalKey::L};
        input.pressedOrder={PhysicalKey::A,PhysicalKey::L};
        for(auto k:input.pressedOrder) rig.triggerKeyDown(k,settings);
    }
    for(int frame=0;frame<40;frame++)
        rig.step(1.f/60.f,RECT{0,0,360,320},input,settings,false,false,false,false,false,true);
    auto p=biped::poseFor(rig,skin);
    if(mouse) {
        assert(rig.leftPawOnMouse && rig.mousePressLeft.value>.9f);
        assert(biped::withinRadius(p.limb[0].hand,{78,258},12));
    } else {
        int j=0;
        for(auto k:input.pressedOrder) {
            Pt key=KeyboardLayout::canvasPointForKey(k);
            assert(biped::withinRadius(p.limb[j++].hand,{key.x,key.y},2.f));
        }
    }
    assert(CatRenderer::hitTest({p.head.x,p.head.y},rig,skin)==CatHitZone::Head);
}

static void importTest() {
    SkinLibrary lib;
    wchar_t dir[MAX_PATH]{};
    assert(GetFullPathNameW(L"test-data\\packs",MAX_PATH,dir,nullptr));
    SkinLibrary::customDir()=dir;
    std::string id1,id2,error;
    assert(lib.importFile(L"..\\native\\Roles\\Mint.kurocat",id1,error));
    assert(lib.importFile(L"..\\native\\Roles\\Dawn.kurocat",id2,error));
    lib.reload();
    assert(id1!=id2 && lib.find(id1) && lib.find(id2));
    assert(lib.find(id1)->renderStyle==SkinRenderStyle::Ninja);
    assert(lib.find(id2)->renderStyle==SkinRenderStyle::Pilot);
    assert(lib.remove(id1) && !lib.find(id1) && lib.find(id2));
    SkinLibrary::customDir().clear();
    puts("PASS: installed two character packs, reloaded and removed independently");
}

static void portraitMenuTest() {
    const std::wstring regular=CatSettings::registryPath();
    CatSettings::portraitsOnly=true;
    assert(regular!=CatSettings::registryPath());
    auto instance=std::make_unique<AppState>();
    auto& app=*instance;
    app.settings.purrMode=2;
    app.settings.alwaysHunt=true;
    app.settings.usePortraitControls();
    assert(!app.settings.footEasterEgg && !app.settings.tailEasterEgg && !app.settings.purrMode);
    assert(!app.settings.alwaysHunt && !app.settings.skinSwapAnimation && app.settings.companionEnabled);
    for(bool desk:{true,false}) {
        SkinSpec role;
        role.renderStyle=SkinRenderStyle::Pilot;
        role.id=role.name=desk ? "Desk" : "Standing";
        role.partTextureOptions.deskPose=desk;
        app.skins.skins.push_back(std::move(role));
    }
    for(UINT i:{0u,1u}) {
        app.settings.customSkin=app.skins.skins[i].id;
        HMENU menu=CreatePopupMenu();
        assert(menu);
        appendPortraitMenu(menu,app);
        for(UINT j:{0u,1u}) {
            assert(GetMenuItemID(menu,j)==CMD_SKIN_SELECT_BASE+j);
            const auto flags=GetMenuState(menu,CMD_SKIN_SELECT_BASE+j,MF_BYCOMMAND);
            assert(flags!=UINT(-1) && bool(flags&MF_CHECKED)==(i==j));
        }
        assert(GetMenuState(menu,2,MF_BYPOSITION)&MF_SEPARATOR);
        for(UINT id:{UINT(CMD_COAT_BASE),UINT(CMD_IMPORT_PORTRAIT),UINT(CMD_IMPORT_SKIN),
                     UINT(CMD_PLUGIN_IMPORT),UINT(CMD_OPEN_SETTINGS)})
            assert(GetMenuState(menu,id,MF_BYCOMMAND)==UINT(-1));
        assert(GetMenuState(menu,CMD_TOGGLE_CLICKTHROUGH,MF_BYCOMMAND)!=UINT(-1));
        assert(GetMenuState(menu,CMD_QUIT,MF_BYCOMMAND)!=UINT(-1));
        assert(DestroyMenu(menu));
        wchar_t tip[128]{};
        fillTrayTipText(app,tip,_countof(tip));
        assert(std::wstring(tip)==(i ? L"Standing" : L"Desk"));
    }
    app.settings.customSkin="stale";
    assert(activeSkin(app).id=="Desk");
    CatSettings::portraitsOnly=false;
    puts("PASS: isolated portrait settings, two-pose menu, tray tips and fallback");
}

static void bundleTest() {
    // Isolate all files, including the first-launch marker. No registry writes.
    wchar_t root[MAX_PATH]{};
    assert(GetFullPathNameW(L"test-data",MAX_PATH,root,nullptr));
    const auto folder=std::wstring(root)+L"\\角色 "+std::to_wstring(GetTickCount64());
    assert(CreateDirectoryW(folder.c_str(),nullptr));
    const auto exe=folder+L"\\OfflineCompanionNative.exe";
    const auto primary=folder+L"\\Default.kurocat";
    const auto extra=folder+L"\\Companion.kurocat";
    const auto dawn=L"..\\native\\Roles\\Dawn.kurocat";
    const auto mint=L"..\\native\\Roles\\Mint.kurocat";
    SkinLibrary::customDir()=folder+L"\\installed";
    SkinLibrary skins;
    CatSettings settings;
    selectCharacter(settings,CatCoatTheme::Portrait);
    settings.overrideSkinIris=true;
    auto launch=[&] {
        skins.reload();
        return activateBundledSkin(skins,settings,exe);
    };
    assert(CopyFileW(mint,extra.c_str(),TRUE));
    assert(!launch() && skins.skins.empty());
    assert(CopyFileW(L"sample.png",primary.c_str(),TRUE));
    assert(!launch() && skins.skins.empty());
    assert(settings.customSkin.empty() && settings.overrideSkinIris);
    assert(CopyFileW(dawn,primary.c_str(),FALSE));
    assert(launch() && !settings.overrideSkinIris && skins.skins.size()==2);
    const std::string id=settings.customSkin;
    assert(skins.find(id) && skins.find(id)->renderStyle==SkinRenderStyle::Pilot);
    const auto other=skins.skins[skins.skins[0].id==id?1:0].id;
    assert(skins.find(other)->renderStyle==SkinRenderStyle::Ninja);
    settings.customSkin=other;
    assert(!launch() && settings.customSkin==other && skins.skins.size()==2);
    selectCharacter(settings,CatCoatTheme::Beagle);
    assert(!launch() && settings.customSkin.empty() && settings.coatTheme==CatCoatTheme::Beagle);
    assert(skins.remove(id));
    assert(!launch() && !skins.find(id));

    // A different default can already have been imported by hand. Select it
    // once without duplication, even if the optional companion is invalid.
    assert(CopyFileW(mint,primary.c_str(),FALSE));
    assert(CopyFileW(L"sample.png",extra.c_str(),FALSE));
    assert(launch() && settings.customSkin==other && skins.skins.size()==1);
    assert(!launch());
    SkinLibrary::customDir().clear();
    puts("PASS: bundled startup selection, saved switches, deletion, duplicates and bad or missing packs");
}

// Use a synthetic fixture. Personal character packs never enter the CI workspace.
static void expressiveTest() {
    std::string png,error;
    assert(SkinLibrary::readFile(L"sample.png",png,error));
    SkinSpec skin;
    skin.id="fixture";
    skin.renderStyle=SkinRenderStyle::Pilot;
    for(auto key:{"helmet","happy","sleep","glance","cap","sip","cup","wavePalm","glove","jacket",
                  "smile","blink","focus","press","turn","purse","grip"}) {
        auto& t=skin.partTextures[key];
        t.key=key;
        t.png.assign(png.begin(),png.end());
        t.pixelWidth=128;
        t.pixelHeight=96;
    }
    CatSettings settings;
    for(int i=0;i<11;i++) {
        CatPhysics rig;
        rig.skinSwap.seed(skin);
        assert(!characterAnimating(rig,skin));
        if(i==0) rig.characterCues.look=rig.characterCues.gaze=-1;
        if(i==1) { rig.characterCues.curious=true; rig.characterCues.capBlend=1; }
        if(i==2) rig.greeting.value=rig.waveAmount.value=1;
        if(i==3) rig.characterCues.drink=1;
        if(i==4) rig.sleepiness=rig.lieIntensity.value=1;
        if(i==5 || i==6) {
            rig.characterCues.drink=1;
            inputTest(skin,i==6,rig,settings);
            // These frames use a real clock without a sleep. Check the resolved pose.
            assert(biped::poseFor(rig,skin).sip<.01f);
        }
        if(i==7) rig.characterCues.drink=.5f;
        if(i==8) rig.petHeadIntensity=.20f;
        if(i==9) rig.passwordFieldFocused=true;
        if(i==10) rig.characterCues.drink=.61f;
        if(i==3 || i==7) assert(characterAnimating(rig,skin));
        Bitmap frame(360,320,PixelFormat32bppPARGB);
        Graphics graphics(&frame);
        CatRenderer::draw(graphics,rig,settings,skin);
        if(i==3) {
            rig.wakeForSkinSwap();
            assert(biped::poseFor(rig,skin).sip==0);
        }
    }
    for(auto key:{"glance","cap","happy","sip","wavePalm","sleep","glove","jacket",
                  "smile","blink","focus","press","turn","purse","grip"})
        assert(!skin.partTexture(key)->premulRGBA.empty());
    // A complete set of sleeves alone must not opt older packs into the desk pose.
    for(auto key:{"upperArm","forearm","trouser","boot"}) {
        auto& t=skin.partTextures[key];
        t.key=key;
        t.png.assign(png.begin(),png.end());
        t.pixelWidth=128;
        t.pixelHeight=96;
    }
    assert(!skin.partTextureOptions.deskPose);
    for(bool mouse:{false,true}) {
        CatPhysics rig;
        assert(!biped::poseFor(rig,skin).desk);
        skin.partTextureOptions.deskPose=true;
        rig.skinSwap.seed(skin);
        inputTest(skin,mouse,rig,settings); // Fingertip contacts and head hit zone.
        const auto p=biped::poseFor(rig,skin);
        assert(p.desk);
        for(int i=0;i<(mouse?1:2);++i)
            assert(p.limb[i].cuff.y<p.limb[i].hand.y);
        Bitmap frame(360,320,PixelFormat32bppPARGB);
        {
            Graphics graphics(&frame);
            graphics.Clear(Color(0,0,0,0));
            CatRenderer::draw(graphics,rig,settings,skin);
        }
        Color head;
        assert(frame.GetPixel(int(p.head.x),int(p.head.y),&head)==Ok && head.GetA()>0);
        skin.partTextureOptions.deskPose=false;
        assert(!biped::poseFor(rig,skin).desk);
        {
            Graphics graphics(&frame);
            graphics.Clear(Color(0,0,0,0));
            CatRenderer::draw(graphics,rig,settings,skin);
        }
    }
    for(auto key:{"upperArm","forearm","trouser","boot"})
        assert(!skin.partTexture(key)->premulRGBA.empty());
    // Interrupt a held cup or a raised palm with the far key. Exercise
    // the same event handler, hit poses and GDI+ layers as the window.
    skin.partTextureOptions.deskPose=true;
    for(bool office:{false,true}) for(bool sip:{false,true}) {
        CatPhysics rig;
        rig.skinSwap.seed(skin);
        if(office) {
            // Start the same command as the office window. Seed the peak
            // pose below so timing assertions do not depend on wall time.
            const double now=nowSeconds();
            rig.officeCue.request(sip ? OfficeCue::Drink : OfficeCue::Wave,now);
            rig.officeCue.step(now,1.f/60,false);
            assert(rig.officeCue.active());
        }
        rig.greeting.value=sip?0.f:1.f;
        rig.characterCues.wavePhase=.55f;
        rig.characterCues.drink=sip?1.f:0.f;
        auto prev=biped::poseFor(rig,skin);
        assert(sip ? prev.sip>.99f : prev.lift>.99f);
        InputEngine input;
        const auto key=PhysicalKey::K7;
        const auto target=KeyboardLayout::canvasPointForKey(key);
        input.activeKeys={key};
        input.pressedOrder={key};
        rig.triggerKeyDown(key,settings);
        assert(!rig.officeCue.active() && rig.officeCue.action==OfficeCue::None);
        assert(rig.keyGlow.at(key)>.99f);
        int landed=-1;
        for(int frame=0;frame<24;frame++) {
            rig.step(1.f/60,RECT{0,0,360,320},input,settings,false,false,false,false,false,true);
            const auto p=biped::poseFor(rig,skin);
            if(frame==0) {
                assert(!rig.officeCue.active());
                assert(rig.leftPawTyping && rig.characterCues.hover[0].valid);
                assert(!biped::withinRadius(p.limb[0].cuff,prev.limb[0].cuff,.01f));
            }
            if(landed<0 && biped::withinRadius(p.limb[0].hand,{target.x,target.y},2)) landed=frame;
            assert(biped::withinRadius(p.limb[0].cuff,prev.limb[0].cuff,16));
            assert(biped::withinRadius(p.limb[0].elbow,prev.limb[0].elbow,14));
            if(sip && frame==5) assert(p.parkedCup>.95f && p.gripFade==0);
            Bitmap image(360,320,PixelFormat32bppPARGB);
            Graphics g(&image);
            g.Clear(Color(0,0,0,0));
            CatRenderer::draw(g,rig,settings,skin);
            prev=p;
        }
        assert(landed>=0 && landed<=(sip?9:14));
    }
    skin.partTextureOptions.deskPose=false;
    puts("PASS: native and office wave/refreshment interrupted by a key with immediate feedback");
    skin.partTextures.erase("grip");
    CatPhysics legacy;
    legacy.skinSwap.seed(skin);
    legacy.characterCues.drink=1;
    Bitmap frame(360,320,PixelFormat32bppPARGB);
    Graphics graphics(&frame);
    CatRenderer::draw(graphics,legacy,settings,skin);
    assert(!skin.partTexture("cup")->premulRGBA.empty());
    puts("PASS: expressive layers, action cancellation, native keyboard and mouse contacts");
}

static void renderTests() {
    // Test image lives in the runner's empty test folder, never the user profile.
    Bitmap sample(128,96,PixelFormat32bppPARGB);
    {
        Graphics g(&sample);
        g.Clear(Color(255,240,190,90));
        SolidBrush eyes(Color(255,24,32,48));
        for (int x : {40,76}) g.FillEllipse(&eyes,x,35,12,20);
        Pen smile(Color(255,24,32,48),4.f);
        g.DrawArc(&smile,48,44,32,24,20.f,140.f);
    }
    assert(sample.Save(L"sample.png",&pngEncoder,nullptr)==Ok);
    assert(availableCoats()==7);
    assert(companion::importPortrait(L"sample.png",L"test-data"));
    assert(availableCoats()==7);
    auto* previous=companion::portrait.get();
    assert(!companion::importPortrait(L"missing.png",L"test-data"));
    assert(companion::portrait.get()==previous);
    companion::portrait=companion::cropPortrait(L"test-data\\portrait.png");
    assert(companion::portrait && companion::portrait->GetWidth()==256);

    importTest();
    bundleTest();
    portraitPackTest();
    portraitMenuTest();
    expressiveTest();
    std::set<unsigned long long> hashes;
    Bitmap sheet(4*360,3*320,PixelFormat32bppPARGB);
    Bitmap actions(3*360,2*320,PixelFormat32bppPARGB);
    Graphics interaction(&actions);
    interaction.Clear(Color(255,235,240,248));
    {
        Graphics grid(&sheet);
        grid.Clear(Color(255,235,240,248));
        int column=0;
        for(int i=0;i<availableCoats();++i) {
            CatSettings settings;
            selectCharacter(settings,CatCoatTheme(i));
            const auto& skin=builtInSkin(settings.coatTheme);
            assert(skin.id=="builtin:"+std::to_string(i));
            bool show=i==0 || i>=4;
            std::set<unsigned long long> poses;
            for(int pose=0;pose<(skin.isBiped()?6:4);++pose) {
                CatPhysics rig;
                rig.skinSwap.seed(skin,int(settings.eyeTheme),false);
                if(pose==1) {
                    rig.headTilt.value=-0.16f;
                    rig.rightPaw.x.value=243; rig.rightPaw.y.value=161;
                    rig.douniRightRaise.value=1;
                    rig.greeting.value=rig.waveAmount.value=1;
                }
                if(pose==2) rig.lieIntensity.value=rig.sleepiness=1;
                if(pose==3) rig.scruffDrag.value=1;
                if(pose>=4) inputTest(skin,pose==5,rig,settings);
                Bitmap frame(360,320,PixelFormat32bppPARGB);
                {
                    Graphics g(&frame);
                    g.Clear(Color(0,0,0,0));
                    CatRenderer::draw(g,rig,settings,skin);
                }
                int drawn=0;
                unsigned long long hash=0;
                for(int y=10;y<310;y+=3) for(int x=10;x<350;x+=3) {
                    Color pixel;
                    assert(frame.GetPixel(x,y,&pixel)==Ok);
                    if(pixel.GetA()>128 && y<165) ++drawn;
                    hash=hash*131+pixel.GetValue();
                }
                if(pose==0) {
                    assert(drawn>200);
                    assert(hashes.insert(hash).second);
                }
                assert(poses.insert(hash).second);
                if(pose>=3 && skin.isBiped())
                    interaction.DrawImage(&frame,(pose-3)*360,i==4?0:320,360,320);
                if(show && pose<3) grid.DrawImage(&frame,column*360,pose*320,360,320);
            }
            if(skin.isBiped()) puts("PASS: biped A+L contacts, mouse click and hit zone");
            if(show) ++column;
            printf("PASS: %s idle, greeting, sleep, drag\n",skin.id.c_str());
        }
    }
    interaction.Flush(FlushIntentionSync);
    assert(actions.Save(L"Interactions.png",&pngEncoder,nullptr)==Ok);
    assert(sheet.Save(L"Characters.png",&pngEncoder,nullptr)==Ok);
}
int main() {
    SetErrorMode(SEM_NOGPFAULTERRORBOX);
    _set_abort_behavior(0,_WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    GdiplusStartupInput input;
    ULONG_PTR token=0;
    if(GdiplusStartup(&token,&input,nullptr)!=Ok) return 1;
    renderTests();
    companion::portrait.reset();
    CatRenderer::cleanupGdiplusCaches();
    GdiplusShutdown(token);
}
