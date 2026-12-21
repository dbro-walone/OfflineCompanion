// UiLanguage.hpp — UI language shared by the Windows & Linux ports and the shared skin parsers.
//
// 0 = 简体中文 (default), 1 = English, 2 = Русский. The macOS port has the same three languages
// (AppLanguage / L() in Sources/CatPhysics.swift).
//
// Each port stores the user's choice in its own settings and mirrors it into currentLanguage()
// on load and whenever it changes, so header-only code (SkinSpec.hpp, KeyboardSkinSpec.hpp,
// SkinLibrary.hpp) can localise its error messages without access to the app state.
#pragma once

namespace kuro_i18n {

enum : int { LANG_ZH = 0, LANG_EN = 1, LANG_RU = 2, LANG_COUNT = 3 };

inline int clampLanguage(int lang) { return (lang >= 0 && lang < LANG_COUNT) ? lang : LANG_ZH; }

/// The language header-only code should use. Defaults to Chinese (tests rely on this).
inline int& currentLanguage() {
    static int lang = LANG_ZH;
    return lang;
}

/// Picks one of three strings (any character type) for `lang`.
template <typename CharT>
inline const CharT* pick(int lang, const CharT* zh, const CharT* en, const CharT* ru) {
    switch (clampLanguage(lang)) {
        case LANG_EN: return en;
        case LANG_RU: return ru;
        default: return zh;
    }
}

/// Same as pick(currentLanguage(), ...).
template <typename CharT>
inline const CharT* tr(const CharT* zh, const CharT* en, const CharT* ru) {
    return pick(currentLanguage(), zh, en, ru);
}

} // namespace kuro_i18n
