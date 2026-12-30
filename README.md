**简体中文** · [English](README.en.md)

# Loopwire Auto

面向 Apple 芯片 Mac 的《看门狗》启动器。完整 App 自带运行组件，玩家只需准备自己的 Xbox 360 版游戏文件。首次导入后，每次打开都先显示设置首页，调好画面、帧率和按键，再点「启动游戏」。

> **当前仓库仅供查看启动器源码。** 仓库不提供完整 App、18 个预编译运行组件或游戏文件。只用这里的源码可以构建设置界面。导入游戏和游玩需要带齐运行组件的 App。

![完整 App 的设置首页示例](assets/home-zh.png)

[技术突破](#技术突破) · [已知限制](#已知限制) · [历版开发与实测详解](docs/engineering.zh-CN.md) · [源码与构建](#源码与构建)

## 完整 App 如何从一个 ZIP 导入两张盘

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

## 技术突破

**1.1 解决了完整 App 如何接收玩家的双盘文件、校验本机环境和管理游戏进程。** 这些实现可以直接在本仓库查看。

| 问题 | 现在的做法 |
| --- | --- |
| 一个 ZIP 里有两张盘，怎样避免多留一套解压文件？ | [导入器](launcher/backend/Import.hpp)先核对两张盘的 173 + 440 个文件，再把数据直接写入两份临时镜像。两份都通过整盘 SHA-256 和目录检查后才一起移入正式目录。已有兼容 ISO 时原地读取。 |
| 怎么发现混用了旧驱动或缺少运行库？ | [构建脚本](scripts/build.sh)核对架构和签名，[启动预检](launcher/backend/Runtime.hpp)再检查主程序的执行权限，以及全部 18 个文件的名称、可读性、大小和 SHA-256。发现不匹配就停止。 |
| 为什么游戏仍在运行，macOS 却曾提示启动器已无法打开？ | [进程管理](launcher/backend/Bridge.hpp)改用 `posix_spawn`，保留 AppKit 事件循环。游戏进程持有独占锁，启动器可以处理再次打开、正常退出和异常返回。 |

### 图形与性能

以下是 **早期完整运行环境** 在 M2 MacBook Air（8 GB、60 Hz）上的开发记录。图形驱动和预热缓存未随源码发布。

- **城区闪黑**　0.39 将可能清掉当前纹理绑定的回收操作推迟到绘制编码结束。在相同压力测试区间，有效纹理请求落空从 90 次降到 0。这项计数只反映一种故障。
- **Metal 管线缓存**　RC4 重新分组后，原有归档从 340.00 MiB 缩至 313.26 MiB。禁止现场补编时，14,488 条可测历史描述全部命中。随后实玩进入新场景时，仍有一次 200 ms 的画面停顿。
- **快捷菜单**　RC3 连续 20 次开启 F7，记录到 614 个连续的上屏间隔，均约 33.33 ms。等待菜单时背景继续更新，首次按键到看见菜单仍用了约 210 ms。

## 已知限制

- **兼容性**　只验证了上文指定的 Xbox 360 双盘基础版。M1 8 GB 的 1080p30 是待实测目标。其他机型、外接屏、全新 Mac 首装和完整主线尚未全面验证。
- **画质与帧率**　内屏 1440p 指 MetalFX 放大后的有效输出。常用 1× 路径以 1152×648 渲染主场景，再合成至 1280×720。建议从开启垂直同步的 30 FPS 开始。更高档位可能因负载和温度降速，当前版本不插帧。
- **长时间运行**　新管线首次创建、GPU 排队和内存压力仍可能引起卡顿。短测中 Metal 分配趋稳时，进程内存仍可能上涨。尚无两小时同场景循环的稳定性结论。
- **文件与退出**　游戏文件和当前缓存需要实际下载到本机。遇到云端占位提示，可在访达选择「保留下载」后重试。部分旧版退出时记录过线程等待或 GPU 警告，所有退出路径仍需复测。

**[查看历版开发与实测详解](docs/engineering.zh-CN.md)**，了解 30 FPS 基准、833 ms 停顿的定位、未采用的插帧方案、内存回收以及 1.1 导入与启动的验证范围。

## 源码与构建

[界面和设置](launcher/Main.mm) · [双盘导入](launcher/backend/Import.hpp) · [运行组件检查](launcher/backend/Runtime.hpp) · [启动与退出](launcher/backend/Bridge.hpp) · [组件打包](scripts/RuntimeKit.mm)

使用带 macOS 27.2 或更新 SDK 的 Apple 开发工具，在仓库根目录运行以下命令。测试使用合成数据，不需要游戏。

```sh
./tests/run.sh
./scripts/build.sh
```

默认生成 `build/Loopwire Auto.app`，可查看界面和调整设置。预览版和本机完整版共用偏好设置，调整选项会影响下一次打开的完整版。

**预览版仍有文件选择按钮。** 即使选对了游戏文件，缺少运行组件时预检也会停止。重新解压游戏无法补齐这些组件。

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
