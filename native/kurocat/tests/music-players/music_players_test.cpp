// Build & run:
//   c++ -std=c++17 -O2 -I shared tests/music-players/music_players_test.cpp -o /tmp/music_players_test && /tmp/music_players_test
// Windows fallback list (generated from shared/music-players.json). Browsers are deliberately not
// listed: they are covered by SMTC, not by exe name.
#include "MusicPlayers.hpp"

#include <cstdio>

static int failures = 0;
static void check(bool ok, const char* what) {
    if (!ok) { std::printf("FAIL: %s\n", what); ++failures; }
}

int main() {
    using kuro_music::isFallbackMusicExe;
    check(isFallbackMusicExe("cloudmusic.exe"), "NetEase Cloud Music matches");
    check(isFallbackMusicExe("AppleMusic.EXE"), "match is case-insensitive");
    check(isFallbackMusicExe("YouTube Music.exe"), "names with spaces match");
    check(!isFallbackMusicExe("KuroCat.exe"), "KuroCat never matches");
    check(!isFallbackMusicExe("chrome.exe"), "browsers are not in the list");
    check(!isFallbackMusicExe("spotify"), "no partial matches");
    check(!isFallbackMusicExe(""), "empty name never matches");
    if (failures == 0) std::printf("PASS: music-player fallback list\n");
    return failures == 0 ? 0 : 1;
}
