**简体中文** · [English](README.en.md)

# Loopwire Auto

面向 Apple 芯片 Mac 的《看门狗》启动器。完整 App 自带运行组件，玩家只需准备自己的 Xbox 360 版游戏文件。首次导入后，每次打开都先显示设置首页，调好画面、帧率和按键，再点「启动游戏」。

> **当前仓库仅供查看启动器源码。** 仓库不提供完整 App、18 个预编译运行组件或游戏文件。只用这里的源码可以构建设置界面。导入游戏和游玩需要带齐运行组件的 App。

![完整 App 的设置首页示例](assets/home-zh.png)

## 用一个 ZIP 导入两张盘

完整 App 支持 Apple 芯片 Mac，要求 macOS 27.2 或更高版本。已在 M2 MacBook Air（8 GB）上测试。以下操作适用于匹配的 Xbox 360 基础版 `0.0.0.6`。

| 你已有的游戏文件 | 在「选择游戏文件」里怎么选 |
| --- | --- |
| 一个 `00007000.zip` | 选整个 ZIP，无需先解压 |
| 解压后的 `00007000` | 选包含两套文件的文件夹 |
| `Watch Dogs.iso` 和 `Watch Dogs Disc 1.iso` | 两份放在一起，选其中一份或所在文件夹 |

ZIP 和文件夹须包含完整的游戏盘与安装盘。游戏盘目录里有 `game.xex`，安装盘目录里有 `installation1` 和 `installation2`。文件名相同也可能是其他格式。只支持普通 ZIP 或 ZIP64 的存储和 Deflate 压缩，不能加密、分卷或混入其他内容包。

首次从 ZIP 或文件夹导入需至少 12 GB 空闲空间。启动器会保留原文件，整理并核对两张盘。已有兼容 ISO 时可直接读取，后续启动无需重复导入。

首页显示「已就绪」后点「启动游戏」。默认键位下，标题页按空格确认。遇到联网提示，可按键盘 **L** 或手柄 **X** 跳过。

<details>
<summary>导入界面和存档位置</summary>

![完整 App 的导入界面示例](assets/import-zh.png)

打开「本机数据」可以更换游戏文件或定位存档。游戏进度保存在当前用户的 `~/Library/Application Support/Loopwire Auto/run/user`。旧版本的进度不会自动迁移。构建脚本不读取或打包个人存档。

</details>

## 源码与构建

[界面和设置](launcher/Main.mm) · [双盘导入](launcher/backend/Import.hpp) · [运行组件检查](launcher/backend/Runtime.hpp) · [启动与退出](launcher/backend/Bridge.hpp) · [组件打包](scripts/RuntimeKit.mm)

使用带 macOS 27.2 或更新 SDK 的 Apple 开发工具，在仓库根目录运行以下命令。测试使用合成数据，不需要游戏。

```sh
./tests/run.sh
./scripts/build.sh
```

默认生成 `build/Loopwire Auto.app`，可查看界面和调整设置。单独下载 GitHub 的源码 ZIP 不会获得运行组件。

<details>
<summary>已有匹配运行组件时，如何在本机构建完整 App</summary>

如果本机已安装匹配的完整 `/Applications/Loopwire Auto.app`，可复用其中的组件。以下命令会重新编译启动器，输出到独立目录。

```sh
mkdir -p build/local
./scripts/build.sh --with-runtime --output-dir build/local
```

也可用 `--runtime-dir DIR` 指定已获授权的本地组件目录。该目录应包含 `Helpers/` 和 `Resources/`，结构与完整 App 的 `Contents/` 一致。两种参数任选一种。

脚本校验 1 个预编译主程序、17 个动态库、应用图标和随附声明，缺失或不匹配时会停止。构建过程不联网，不重新生成主程序和驱动，也不导入游戏。已有同名 App 时请选择新的输出目录。产物采用本机临时签名。

</details>

## 技术来源

启动器使用 Objective-C++、AppKit 与 macOS 自带的 libarchive。运行环境基于 [ReXGlue 0.13.1](https://github.com/rexglue/rexglue-sdk/tree/v0.13.1)、[Xenia](https://xenia.jp/)、[XeniOS](https://github.com/xenios-jp/XeniOS/tree/1c5d5085d5bd5bfa6c710450449379a88377511e)、[WatchDogsiOS](https://github.com/ibuhs/WatchDogsiOS/tree/ce5c35bb8c9ad09f448c467a9a3a48701e707e20) 和 [spirv2air](https://github.com/xenios-jp/spirv2air/tree/58375aecf2ca894055a6fb452d58b8d4cc45cc39)，使用 Metal、MetalFX、SDL 3、Tracy、FFmpeg 和 libmspack。

首页背景使用[育碧《看门狗》官方海报](https://store.ubisoft.com/on/demandware.static/-/Sites-masterCatalog/default/dwc200d182/images/pdpbanner/56c4948d88a7e300458b48a0.jpg)，版权归 Ubisoft 所有。图片随启动器打包，离线可用。

本项目为非官方项目。当前未授予启动器源码的开源许可。第三方组件各自遵循其许可条款，游戏及商标权利归相应权利人所有。
