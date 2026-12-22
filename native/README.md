# OfflineCompanion Native

这是基于 [chanke17/KuroCat](https://github.com/chanke17/KuroCat/tree/2616cf18339dc21e4f23d9ce878f55c37b75545c) 原生版 v1.9.2 的独立衍生版本。原作 Copyright (c) 2026 chanke17，MIT 许可随源码和安装包一同提供。未经上游签名或背书。

## Windows 使用

解压 Windows x64 构建包，运行 OfflineCompanionNative.exe。右键小猫或托盘图标，可以切换猫咪、调整大小、开关声音、启用鼠标穿透，或者选择退出。不需要安装 Rust、WebView 或服务端。输入反馈由原版 Windows Raw Input 驱动，会在桌面持续响应键鼠活动。共享屏幕前请注意按键可见性，输入敏感信息时建议退出。只导入可信的本地皮肤或声明式插件文件。

用鼠标缓慢环绕小猫，观察头和眼睛。快速晃动观察捕猎和眩晕。拖动再放开，检查抬起和回弹。敲击不同区域的按键和组合键，观察前爪、后脚和尾巴。原生绘制、物理求解、键盘映射、键鼠同步、皮肤、手柄和声音采用上游实现。

本版本删除 Windows 在线更新、更新文件替换、商店和网页入口，保留本地导入。配置在 HKCU\\Software\\OfflineCompanionNative，皮肤与插件在 %APPDATA%\\OfflineCompanionNative。单实例、托盘、启动项和崩溃日志与上游隔离。与原版同时运行时，全局快捷键仍可能被任一实例占用。此程序独立运行，不读写 Rust 版待办及提醒数据库。

## 角色与自主互动

先从托盘退出旧版，再运行新的 EXE。右键桌宠或托盘图标，打开「角色与皮肤」。设置窗口也能切换角色，选择随重启保留。包内 Characters.png 是用程序的绘制代码生成的预览，列依次是黑猫、星夜忍者、比格犬和示例头像，行依次为坐姿、招手、休息。

- 四款原生猫咪继续支持原来的眼睛、键鼠和皮肤设置。
- 星夜忍者使用原生骨架，加入头巾、飘带和面罩，眼睛继续跟踪鼠标。
- 比格犬采用独立的分层动画与敲键动作。该角色沿用原版限制，不支持手柄姿态。
- 在「导入或替换卡通头像」中选择正脸居中的 PNG 或 JPEG。宽高各 32–4096 像素，最大 16 MB。程序将中间正方形缩为 256×256 像素，写入 %APPDATA%\OfflineCompanionNative\portrait.png。支持一个本地头像，替换会覆盖旧副本。选择「清除头像」可删除副本，原图保留。头像跟随头部姿态移动，图片内部的眼睛和嘴保持静态，未提供照片转绘。

右键菜单中的「自主互动」默认开启。关闭后恢复原版动作和休息节奏。设置中的持续捕猎优先，启用该选项时会暂停新增动作。

| 操作 | 预期反应 |
| --- | --- |
| 从头部外侧快速移近 | 身体侧闪，耳朵或头部收起，随后回弹。2.5 秒内不会连续闪躲。窗口留在原位 |
| 开启摸头互动，缓慢来回摸头 | 在原本的闭眼和星光之外，向手边蹭头，每次至少间隔 3 秒 |
| 暂停键鼠输入约 12 秒 | 向前看并抬爪招手，45 秒内最多一次 |
| 继续空闲到约 26 秒 | 伸懒腰，约 29 秒开始打哈欠，32 秒后渐渐趴睡 |
| 招手时打字、按鼠标或拖动 | 停止自主动作，原生弹簧继续过渡到键鼠或拖动姿态 |

## 维护

- [原始基线](https://github.com/dbro-walone/OfflineCompanion/tree/caebc9b4d0a361a2513674e7ca5f9e2eeb9e7158/native/kurocat) 保留 238 个源文件、资源和文档，排除了上游网站与 .github 发布自动化。
- Windows 产品入口为 kurocat/windows/src/main.cpp。可从 x64 Native Tools Command Prompt 运行 native\\kurocat\\windows\\build.bat。独立编译生成 native\\kurocat\\windows\\OfflineCompanionNative.exe。
- 在 Linux 上用 bash native/check-native.sh 跑共享 C++ 回归。在 Windows 开发者终端中用 pwsh -File native/smoke-windows.ps1 检查刚构建的程序。该检查要求没有同名实例，会短暂启动桌宠并退出。导入表检查覆盖常用网络库，不能代替运行时抓包。
- macOS 与 Linux 目录保留上游代码和原有更新行为，尚未适配为此离线发行版。上游说明和脚本以原仓库布局为前提，网站及历史标签相关测试不能直接在本目录执行。
- 后续将办公能力接入原生桌宠时，从 windows/src/main.cpp 的菜单和定时消息接入。保留 CatRenderer、CatPhysics 和 InputEngine 的原有渲染循环。当前没有合并 Rust 业务逻辑。
