# OfflineCompanion Native

这是基于 [chanke17/KuroCat](https://github.com/chanke17/KuroCat/tree/2616cf18339dc21e4f23d9ce878f55c37b75545c) 原生版 v1.9.2 的独立衍生版本。原作 Copyright (c) 2026 chanke17，MIT 许可随源码和安装包一同提供。未经上游签名或背书。

## Windows 使用

解压 Windows x64 构建包，运行 OfflineCompanionNative.exe。右键小猫或托盘图标，可以切换猫咪、调整大小、开关声音、启用鼠标穿透，或者选择退出。不需要安装 Rust、WebView 或服务端。输入反馈由原版 Windows Raw Input 驱动，会在桌面持续响应键鼠活动。共享屏幕前请注意按键可见性，输入敏感信息时建议退出。只导入可信的本地皮肤或声明式插件文件。

用鼠标缓慢环绕小猫，观察头和眼睛。快速晃动观察捕猎和眩晕。拖动再放开，检查抬起和回弹。敲击不同区域的按键和组合键，观察前爪、后脚和尾巴。原生绘制、物理求解、键盘映射、键鼠同步、皮肤、手柄和声音采用上游实现。

本版本删除 Windows 在线更新、更新文件替换、商店和网页入口，保留本地导入。配置在 HKCU\\Software\\OfflineCompanionNative，皮肤与插件在 %APPDATA%\\OfflineCompanionNative。单实例、托盘、启动项和崩溃日志与上游隔离。与原版同时运行时，全局快捷键仍可能被任一实例占用。此程序独立运行，不读写 Rust 版待办及提醒数据库。

## 维护

- [原始基线](https://github.com/dbro-walone/OfflineCompanion/tree/caebc9b4d0a361a2513674e7ca5f9e2eeb9e7158/native/kurocat) 保留 238 个源文件、资源和文档，排除了上游网站与 .github 发布自动化。
- Windows 产品入口为 kurocat/windows/src/main.cpp。可从 x64 Native Tools Command Prompt 运行 native\\kurocat\\windows\\build.bat。独立编译生成 native\\kurocat\\windows\\OfflineCompanionNative.exe。
- 在 Linux 上用 bash native/check-native.sh 跑共享 C++ 回归。在 Windows 开发者终端中用 pwsh -File native/smoke-windows.ps1 检查刚构建的程序。该检查要求没有同名实例，会短暂启动桌宠并退出。导入表检查覆盖常用网络库，不能代替运行时抓包。
- macOS 与 Linux 目录保留上游代码和原有更新行为，尚未适配为此离线发行版。上游说明和脚本以原仓库布局为前提，网站及历史标签相关测试不能直接在本目录执行。
- 后续将办公能力接入原生桌宠时，从 windows/src/main.cpp 的菜单和定时消息接入。保留 CatRenderer、CatPhysics 和 InputEngine 的原有渲染循环。当前没有合并 Rust 业务逻辑。
