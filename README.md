# Onward for Mac

**Standalone 0.4.613 · Audio Unit 0.4.614**

[下载 Mac 分享包](https://github.com/Huangjunhaoo/onward-mac/releases/download/v0.4.614/Onward-Standalone-0.4.613-AU-0.4.614-Mac.zip) · [SHA-256 校验文件](https://github.com/Huangjunhaoo/onward-mac/releases/download/v0.4.614/Onward-Standalone-0.4.613-AU-0.4.614-Mac.zip.sha256) · [发布说明](https://github.com/Huangjunhaoo/onward-mac/releases/tag/v0.4.614) · [旧版 0.2.54](https://github.com/Huangjunhaoo/onward-mac/releases/tag/v0.2.54)

Glitch 把演奏片段切成循环，Freeze 把抓取的声音延展为持续音。两路可以独立使用，也可以同时开启。新版将主参数、隐藏参数和路由放在同一页，独立版与 AU 共用声音引擎。

## 安装

适用于 Apple Silicon Mac，需 macOS 15.6 或更高版本。支持 44.1、48 和 96 kHz。

1. 如果从 0.2.54 升级，建议先备份工程。AU 保留原插件身份和自动化编号，新声音引擎可能改变旧工程的听感。
2. 退出 Onward 和音频宿主，完整解压分享包，双击 `Install.command`。安装器会备份原程序，保留预设和设置。程序采用本地签名，未经 Apple 公证。
3. 独立版在右上角 I/O 中选择声卡和通道。AU 由宿主管理音频设备，重新打开宿主后搜索 Onward。

手动安装、回退和预设管理见包内《安装与分享说明》。

## 源码与构建

| 工程 | 入口 | 源码 |
| --- | --- | --- |
| Standalone 0.4.613 | [CMake](Source/Standalone/CMakeLists.txt) | [声音引擎](Source/Standalone/include/) · [面板与控制](Source/Standalone/panel/) |
| Audio Unit 0.4.614 | [CMake](Source/AU/CMakeLists.txt) | [声音引擎](Source/AU/include/) · [面板与宿主适配](Source/AU/panel/) |

从 main 分支打开 [Source/BUILD.md](Source/BUILD.md)，按说明准备 JUCE 8.0.6、CMake 3.22 或更高版本及支持 C++20 的 Apple Clang。两种格式使用独立构建目录。在仓库根目录运行 `cd Source` 后即可执行构建命令。

[源码校验清单](Source/source-sha256.json) 沿用 v0.4.614 分享包的 SHA-256，路径相对于 `Source/`。从 [v0.4.614 发布页](https://github.com/Huangjunhaoo/onward-mac/releases/tag/v0.4.614) 下载 Source code（zip 或 tar.gz），解压后打开 `Source/` 即可查看两个工程。

原 `src/` 下的 0.2.53 实现及 `validation/` 下的测试保留供历史对照。使用 `cmake -S src` 配置新构建时会选择上表中的独立版工程，添加 `-DONWARD_BUILD_AU=ON` 可选择 AU。

<details>
<summary>历史项目说明（其中的版本及下载链接可能已过期）</summary>

# Onward for macOS

Onward 是一款受 Chase Bliss Onward 启发的独立 macOS 音频效果器。Glitch 把拨弦重新切成节奏重复，Freeze 把抓到的声音延展为 Pad。两边可以单独开，也可以同时演奏。

[下载 0.2.53 · 图标更新版 · Standalone 和 Audio Unit](https://github.com/Huangjunhaoo/onward-mac/releases/tag/v0.2.53-icon.1)

[中文说明书（PDF）](https://github.com/Huangjunhaoo/onward-mac/releases/download/v0.2.53-icon.1/Onward-0.2.53-Manual-zh-CN.pdf) 包含安装教程、完整 CC 表、PC 槽位和 Ableton Live 的 MIDI 映射步骤。

![Onward App 图标](docs/app-icon.png)

[完整分享包：Standalone、AU、中文说明书](https://github.com/Huangjunhaoo/onward-mac/releases/download/v0.2.53-icon.1/Onward-0.2.53-Share-20261128-macOS-arm64.zip)

2026-11-28 更新 Standalone 图标：使用原机字标和网格图形，放大居中的 ONWARD，不带下方 CBA 标记。软件版本保持 0.2.53，音频功能不变。

## 安装与演奏

本版适用于 Apple Silicon Mac，最低系统为 macOS 15.6。

| 下载 | 安装 | 开始演奏 |
| --- | --- | --- |
| Standalone | 解压，将 `Onward.app` 拖入「应用程序」 | 打开后在 Options 选择声卡、输入和输出，并允许麦克风访问。点击 Glitch 或 Freeze 开启对应引擎。 |
| AU | 解压，将 `Onward.component` 放入 `~/Library/Audio/Plug-Ins/Components/` | 重新打开宿主或重新扫描 Audio Units，在音轨上加载 Chicken Chukka 的 Onward。 |

MISO 关闭时处理立体声。只接一把吉他时，可以打开 MISO，右键点击开关选择输入 1 或 2。Presets 第二页从 008 开始是参考原机 Field Guide 面板示例制作的预设，共 11 个，最后一个在 018。把鼠标停在 Sensitivity 等控件上可查看说明。

升级 0.2.49 时，请先退出宿主，将旧的 `Onward Glitch + Freeze.component` 移出 Components 文件夹，再安装 `Onward.component`。两版沿用同一个 AU 标识。用户预设继续使用原来的目录。

PC 0–127 对应预设槽 000–127。通过原始 MIDI 控制时，CC 105 控制 Glitch HOLD，CC 106 控制 Freeze HOLD，发送 127 锁住、0 释放。使用 Live 的 Configure 和 MIDI Map 时，两个 HOLD 也可以分别绑定到自己选择的 CC。

![预设与双引擎面板](docs/presets.png)

## 从源码构建

需要 Xcode 命令行开发工具、CMake 3.22 或更新版本，以及本地 JUCE 8.0.6 源码。将下面的 JUCE 路径替换为自己的位置。两个格式使用独立的构建目录。

```sh
cmake -S src -B build-standalone -DJUCE_DIR=/path/to/JUCE -DCMAKE_BUILD_TYPE=Release
cmake --build build-standalone --config Release --target Onward_Standalone
cmake -S src -B build-au -DJUCE_DIR=/path/to/JUCE -DCMAKE_BUILD_TYPE=Release -DONWARD_BUILD_AU=ON
cmake --build build-au --config Release --target Onward_AU
```

发布版通过了 Apple 的 AU 验证。Release 中的 SHA256SUMS.txt 可用于校验下载的压缩包。


</details>
