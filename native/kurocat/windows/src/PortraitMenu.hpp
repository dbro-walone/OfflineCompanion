#pragma once

// The two approved poses are directly selectable. The installed library,
// plugins and general skin editor are deliberately outside this menu.
static constexpr int portraitSizes[]={75,100,125,150,200};

static void officeUnavailable(AppState& app) {
    showTrayBalloon(app,L"办公浮窗暂不可用",L"请完整解压 Office 文件夹，并确认已安装 WebView2。双击可重试。");
}

static void appendPortraitMenu(HMENU menu,const AppState& app) {
    auto item=[](HMENU target,UINT id,const wchar_t* label,bool checked) {
        AppendMenuW(target,MF_STRING | (checked ? MF_CHECKED : 0),id,label);
    };
    if (app.office.installed()) {
        AppendMenuW(menu,MF_STRING,CMD_OFFICE_SHOW,L"快捷办公\tAlt+W");
        AppendMenuW(menu,MF_STRING,CMD_OFFICE_ADDRESS,L"称呼设置…");
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    }
    const auto& cfg=app.settings;
    for(size_t i=0;i<app.skins.skins.size();++i) {
        const auto& s=app.skins.skins[i];
        const wchar_t* label=s.partTextureOptions.deskPose ? L"伏案版" : L"全身版";
        item(menu,CMD_SKIN_SELECT_BASE+UINT(i),label,s.id==cfg.customSkin);
    }
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    HMENU sizes=CreatePopupMenu();
    int pct=int(std::lround(100.f*cfg.scale));
    for(UINT i=0;i<_countof(portraitSizes);++i) {
        const int size=portraitSizes[i];
        item(sizes,CMD_PORTRAIT_SIZE+i,(std::to_wstring(size)+L"%").c_str(),pct==size);
    }
    const auto sizeLabel=L"大小    "+std::to_wstring(pct)+L"%";
    AppendMenuW(menu,MF_POPUP,UINT_PTR(sizes),sizeLabel.c_str());
    HMENU options=CreatePopupMenu();
    item(options,CMD_COMPANION_MOTION,L"自主互动",cfg.companionEnabled);
    item(options,CMD_PORTRAIT_PET,L"摸头回应",cfg.petInteraction);
    item(options,CMD_PORTRAIT_HINTS,L"键鼠提示气泡",cfg.showKeyBadges);
    item(options,CMD_PORTRAIT_SOUND,L"按键音效",cfg.keySoundProfile!=0);
    item(options,CMD_PORTRAIT_OUTLINE,L"白色描边",cfg.whiteOutline);
    item(options,CMD_PORTRAIT_TOPMOST,L"始终置顶",cfg.alwaysOnTop);
    AppendMenuW(menu,MF_POPUP,UINT_PTR(options),L"互动与显示");
    item(menu,CMD_TOGGLE_CLICKTHROUGH,L"鼠标穿透\tCtrl+Alt+Shift+P",cfg.fullClickThrough);
    AppendMenuW(menu,MF_STRING,CMD_TOGGLE_VISIBLE,app.isVisible ? L"隐藏" : L"显示");
    if(!app.isVisible) SetMenuDefaultItem(menu,CMD_TOGGLE_VISIBLE,FALSE);
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,CMD_QUIT,L"退出");
}

// Pass shared commands back to the existing handler, including native
// click-through, visibility, gesture cancellation and character changes.
static bool handlePortraitOption(AppState& app,UINT cmd) {
    auto& cfg=app.settings;
    if(cmd>=CMD_PORTRAIT_SIZE && cmd<CMD_PORTRAIT_SIZE+_countof(portraitSizes)) {
        cfg.scale=portraitSizes[cmd-CMD_PORTRAIT_SIZE]/100.f;
        applyWindowScaleAndPosition(app,true);
    } else {
        switch(cmd) {
            case CMD_OFFICE_SHOW:
            case CMD_OFFICE_ADDRESS:
                if (!app.office.request(app.hwnd,cmd==CMD_OFFICE_SHOW ? OfficeBridge::Show : OfficeBridge::Address))
                    officeUnavailable(app);
                return true;
            case CMD_PORTRAIT_TOPMOST:
                cfg.alwaysOnTop=!cfg.alwaysOnTop;
                applyWindowScaleAndPosition(app,false);
                break;
            case CMD_PORTRAIT_OUTLINE: cfg.whiteOutline=!cfg.whiteOutline; break;
            case CMD_PORTRAIT_HINTS: cfg.showMouseBadges=cfg.showKeyBadges=!cfg.showKeyBadges; break;
            case CMD_PORTRAIT_PET: cfg.petInteraction=!cfg.petInteraction; break;
            case CMD_PORTRAIT_SOUND:
                cfg.keySoundProfile=cfg.keySoundProfile ? 0 : 1;
                app.keySound.configure(cfg.keySoundProfile,cfg.keySoundVolume);
                break;
            default: return false;
        }
        if(cmd!=CMD_PORTRAIT_TOPMOST) cfg.saveToRegistry();
    }
    app.forceRedraw=true;
    wakeFrameLoop(app);
    return true;
}
