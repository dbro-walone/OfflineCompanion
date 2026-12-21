# Security Policy & Official Provenance

## Official Domains & Repositories

The **only official websites and download mirrors** for **KuroCat** (open-source, MIT License, created by **chanke17**) are:

- **Official Website (CN / EN)**: https://kurocat.cc/ and https://kurocat.cc/en/ (ICP registered: `京ICP备2025127017号-4`)
- **Official Direct Download Center**: https://kurocat.cc/download/
- **Official Skin Workshop & Plugin Market**: https://workshop.kurocat.cc/
- **Official Source Repositories**: https://github.com/chanke17/KuroCat and https://github.com/chanke17/KuroCat-Workshop

## Disambiguation from Same-Name Projects

`chanke17/KuroCat` (`kurocat.cc`, pure-native Swift / Win32 C++17 / GTK3, ~1.7 MB single binary, zero Electron/Tauri) is **completely independent of and unaffiliated with** other same-name projects on GitHub or the web (such as Rust/Tauri 3D apps at `qianyiai/KuroCat` / `kurocat.org` / `.net` / `.com.cn`). `kurocat.cc` is not an impersonation or repackage site.

## Deterministic CI Builds & SHA-256 Verification (`v1.9.2`)

Every binary distributed on `https://kurocat.cc/download/` is built deterministically by public GitHub Actions workflows from open-source code and matches the official GitHub Release (`https://github.com/chanke17/KuroCat/releases/latest`) and `SHA256SUMS.txt` byte-for-byte:

| Asset | Size (Bytes) | SHA-256 |
| :--- | ---: | :--- |
| `KuroCat-macOS-universal.zip` | 2,162,107 | `99433e7f128f083beffeaa76cdf02911048f499426afbb371113f99e913e46f6` |
| `KuroCat-Windows-x64.exe` | 1,724,928 | `3348fd08e38124f2756b216e1053a632ca71bd1b2011d3cfd255ff7a457ca64c` |
| `KuroCat-Windows-x64.zip` | 851,273 | `e9037cac27ea842095c190e26e50abe3721af5797695d18fa9e22f050fcaa42a` |
| `KuroCat-Linux-amd64.deb` | 511,096 | `8467e8e33a25c9e708866604a916736274097600a5c102009b3b19eb96597119` |
| `KuroCat-Linux-x86_64.tar.gz` | 629,226 | `95220220a65d82f4f0646a5a2aee01ac7e1d9aa790e82ea0f111097e5ec524f3` |
| `KuroCat-Linux-arm64.deb` | 446,820 | `7ec1abc4cc6d2784a19166d03bf31524060ea21b70dde58b3048005f2e8c3e06` |
| `KuroCat-Linux-arm64.tar.gz` | 582,265 | `7a9bd02b3f910ac00e538049652857e584a6f5e10a16df38661af8e8a05488e3` |

Verify on Windows (PowerShell):
```powershell
Get-FileHash .\KuroCat-Windows-x64.exe -Algorithm SHA256
```

## Note on Heuristic Scanner False Positives (e.g. Gridinsoft)

`kurocat.cc` was registered on `2026-11-25` (with ICP filing completed). Automated scanners such as Gridinsoft flagged the young `.cc` domain on `2026-11-30` due to heuristic rules around newly registered domains serving unsigned native `.exe` binaries that use standard desktop-pet keyboard/mouse animation hooks (`SetWindowsHookEx` / `Raw Input` on Windows, `CGEventTap` on macOS, `evdev` on Linux). All input is processed strictly in local RAM with zero keystroke logging or network upload, and password fields automatically pause animation.

## Reporting a Vulnerability

Please report security issues privately via GitHub Security Advisories at https://github.com/chanke17/KuroCat/security/advisories/new.
