# Onward Glitch + Freeze for macOS

Onward 是一款受 Chase Bliss Onward 启发的独立 macOS 音频效果器。Glitch 把拨弦重新切成节奏重复，Freeze 把抓到的声音延展为 Pad。两边可以单独开，也可以同时演奏。

[下载 0.2.49 · Standalone 和 Audio Unit](https://github.com/Huangjunhaoo/onward-mac/releases/tag/v0.2.49)

## 安装与演奏

本版适用于 Apple Silicon Mac，最低系统为 macOS 15.6。

| 下载 | 安装 | 开始演奏 |
| --- | --- | --- |
| Standalone | 解压，将 `Onward Glitch Blend 0.2.49.app` 拖入「应用程序」 | 打开后在 Options 选择声卡、输入和输出，并允许麦克风访问。点击 Glitch 或 Freeze 开启对应引擎。 |
| AU | 解压，将 `Onward Glitch + Freeze.component` 放入 `~/Library/Audio/Plug-Ins/Components/` | 重新打开宿主或重新扫描 Audio Units，在音轨上加载 Chicken Chukka 的 Onward Glitch + Freeze。 |

MISO 关闭时处理立体声。只接一把吉他时，可以打开 MISO，右键点击开关选择输入 1 或 2。Presets 第二页从 008 开始是参考原机 Field Guide 面板示例制作的预设，共 11 个，最后一个在 018。把鼠标停在 Sensitivity 等控件上可查看说明。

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
