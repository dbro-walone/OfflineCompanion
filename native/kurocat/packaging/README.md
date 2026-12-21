# KuroCat 包管理器分发资产（Homebrew Cask & Winget）

本目录维护 KuroCat 官方包管理器分发清单，作为向 `Homebrew/homebrew-cask` 与 `microsoft/winget-pkgs` 提交版本更新的单一来源（Single Source of Truth）：

```text
packaging/
├── homebrew/
│   └── Casks/
│       └── kurocat.rb
└── winget/
    └── manifests/
        └── c/chanke17/KuroCat/<version>/
            ├── chanke17.KuroCat.yaml
            ├── chanke17.KuroCat.locale.en-US.yaml
            ├── chanke17.KuroCat.locale.zh-CN.yaml
            └── chanke17.KuroCat.installer.yaml
```

---

## 一、发版同步与本地校验

每次发布新版本并更新 `scripts/homepage/release.json`（或获取官方 GitHub Release `SHA256SUMS.txt`）后，在仓库根目录运行：

```bash
# 方式 1：直接从 scripts/homepage/release.json 同步（推荐）
python3 scripts/update-package-manifests.py --release-json scripts/homepage/release.json

# 方式 2：从官方 GitHub Release 的 SHA256SUMS.txt 同步
python3 scripts/update-package-manifests.py --version 1.8.3 --sha256sums SHA256SUMS.txt

# 方式 3：显式指定版本与校验和
python3 scripts/update-package-manifests.py \
  --version 1.8.3 \
  --macos-sha256 <64位十六进制> \
  --win-sha256 <64位十六进制>
```

提交 PR 前执行全量校验与单元测试（零第三方依赖，仅需 Python 3 标准库）：

```bash
python3 scripts/update-package-manifests.py --check
python3 -m unittest discover -s tests/packaging -v
```

---

## 二、Homebrew Cask（macOS）

### 1. 官方 Homebrew Tap（立即可用）

通过官方 tap `chanke17/homebrew-tap` 即可一键安装（无需等待合入上游 `Homebrew/homebrew-cask`）：

```bash
brew install --cask chanke17/tap/kurocat
```

或在克隆本仓库后从本地文件直接安装：

```bash
brew install --cask ./packaging/homebrew/Casks/kurocat.rb
```

卸载并清理偏好设置、LaunchAgent 与 `~/Library/Application Support/KuroCat`：

```bash
brew uninstall --zap --cask kurocat
```

### 2. 提交上游 `Homebrew/homebrew-cask`

- **系统版本说明**：`Resources/Info.plist` 中 `LSMinimumSystemVersion` 为 `11.0`（macOS Big Sur），已等于 Homebrew 当前支持的最低 macOS 基线；按 `Homebrew/OSDependsOn` 规范，`kurocat.rb` 使用 `depends_on :macos`（避免 `brew style` 报冗余最低版本告警）。
- **前置条件（Notability & 审核门槛）**：
  - 仓库满足 Homebrew Cask 知名度要求（通常为 GitHub Stars ≥ 75、Forks ≥ 30 或 Watchers ≥ 30，且有稳定非预发布版本、持续维护）；
  - `KuroCat-macOS-universal.zip` 下载链接与 `SHA-256` 来自官方 GitHub Release，且与 `livecheck`（`strategy :github_latest`）一致；
  - `Homebrew/homebrew-cask` 当前对新 Cask 强制执行两项在线审计要求：① 通过 Apple Developer ID 签名与公证（Gatekeeper 校验，自签名应用会被 `brew audit --new --online` 拒绝）；② GitHub 仓库创建时间不少于 30 天。满足上述两项前置条件前，macOS 用户优先通过官方 tap `chanke17/tap/kurocat` 安装。
- **本地校验与 PR 流程**：
  1. Fork 并克隆 `Homebrew/homebrew-cask`，将 `packaging/homebrew/Casks/kurocat.rb` 复制到 `Casks/k/kurocat.rb`；
  2. 运行 Homebrew 官方风格与审计检查：
     ```bash
     ruby -c Casks/k/kurocat.rb
     brew style --fix Casks/k/kurocat.rb
     brew audit --new --cask kurocat
     ```
  3. 验证本地安装与完全卸载无报错：
     ```bash
     brew install --cask Casks/k/kurocat.rb
     brew uninstall --zap --cask kurocat
     ```
  4. 提交 commit（`kurocat 1.8.3 (new cask)` 或 `kurocat 1.8.4`）并向 `Homebrew/homebrew-cask` 发起 PR。

---

## 三、Winget（Windows）

本目录中的多文件清单严格遵循微软官方 Winget Manifest Schema `1.28.0`（`InstallerType: portable`、`Commands: [kurocat]`、`Architecture: x64`）。

### 1. 本地校验与测试安装（Windows）

在 Windows 上可使用系统自带 `winget` 直接校验清单与本地试装：

```powershell
winget validate --manifest packaging\winget\manifests\c\chanke17\KuroCat\1.8.3

# 可选：启用本地清单安装后进行实机验证
winget settings --enable LocalManifestFiles
winget install --manifest packaging\winget\manifests\c\chanke17\KuroCat\1.8.3
```

### 2. 提交上游 `microsoft/winget-pkgs`

可选以下任意一种官方推荐方式提交：

- **方式 A：直接提 PR 到 `microsoft/winget-pkgs`（复用本仓已校验的多文件清单）**
  1. Fork `microsoft/winget-pkgs`；
  2. 将 `packaging/winget/manifests/c/chanke17/KuroCat/<version>/` 完整复制到上游仓库的 `manifests/c/chanke17/KuroCat/<version>/`；
  3. 在 Windows 上运行 `winget validate --manifest manifests\c\chanke17\KuroCat\<version>` 通过后发起 PR（标题示例：`New package: chanke17.KuroCat version 1.8.3` 或 `New version: chanke17.KuroCat version 1.8.4`）。

- **方式 B：使用 `komac`（社区推荐的自动发版 CLI）**
  ```powershell
  # 首次上架或发版更新
  komac update chanke17.KuroCat `
    --version 1.8.3 `
    --urls https://github.com/chanke17/KuroCat/releases/download/v1.8.3/KuroCat-Windows-x64.exe `
    --submit
  ```

- **方式 C：使用微软官方 `wingetcreate`**
  ```powershell
  # 首次上架
  wingetcreate new https://github.com/chanke17/KuroCat/releases/download/v1.8.3/KuroCat-Windows-x64.exe

  # 后续版本更新
  wingetcreate update chanke17.KuroCat `
    --version 1.8.3 `
    --urls https://github.com/chanke17/KuroCat/releases/download/v1.8.3/KuroCat-Windows-x64.exe `
    --submit
  ```
