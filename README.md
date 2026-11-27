# 证件照尺寸调整

[![Release](https://img.shields.io/github/v/release/Yang-Jia/id-photo-size-tool?label=release)](https://github.com/Yang-Jia/id-photo-size-tool/releases/latest)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-Windows%20XP%20~%2011-0078D4)](#系统要求)
[![Download](https://img.shields.io/badge/download-exe-2ea44f)](https://github.com/Yang-Jia/id-photo-size-tool/releases/latest)

Windows 平台的证件照尺寸批量处理工具：把照片拖进窗口，按 300 DPI 规格中心裁剪，输出标准一寸 / 二寸 JPG。绿色单文件，32 位，**免安装、免运行库**，可在 Windows XP SP3 至 Windows 11 上直接运行。

## 界面

![主界面](docs/screenshots/main.png)

![处理完成](docs/screenshots/result.png)

## 功能

- 整窗拖拽或“选择文件…”批量添加，支持 JPG / PNG / BMP / GIF / TIFF
- **支持直接拖入文件夹**，自动递归查找所有图片（自动跳过“处理后的照片”）
- **结果平铺输出**到同一个文件夹，不保留原目录结构；重名自动编号
- **多线程并行处理**，线程数按 CPU 与图片大小自动调节（1–8）
- 一寸、二寸、大二寸，或自定义像素（1–2000）
- 输出统一为 300 DPI；按中心点裁剪；小图高质量放大
- 自动读取 EXIF 方向，手机竖拍照片不再横躺
- 大图缩小使用纯 C++ 面积平均重采样，速度快且无边缘白边
- 进度条、随时取消、失败原因汇总，可右键删除或打开所在位置
- 已完成项自动跳过；修改尺寸 / 输出目录或删除输出后自动重做
- 记住输出目录、尺寸与自定义像素
- 全部在本机完成，不联网、不上传照片

## 系统要求

| 项目 | 说明 |
| --- | --- |
| 系统 | Windows XP SP3 / Vista / 7 / 8 / 8.1 / 10 / 11 |
| 架构 | 32 位 exe，64 位系统可直接运行 |
| 运行库 | 不需要 .NET / VC++ / Python 等任何环境 |
| 体积 | 单文件约 660 KB |

> 程序只使用系统自带的 `gdiplus` / `comctl32` / `msvcrt` 等 DLL，PE 子系统版本 5.01，导入表不含 Vista+ API。XP 环境为静态兼容性验证，建议首次在 XP 上试处理一张照片。

## 下载与使用

1. 前往 [Releases](https://github.com/Yang-Jia/id-photo-size-tool/releases/latest) 下载 `id-photo-size-tool.exe`
2. 双击运行，无需安装（窗口标题为“证件照尺寸调整”）
3. 把 1 张或多张照片、整个文件夹拖进窗口，或点击“选择文件…”/“选择文件夹…”
4. 选择尺寸（一寸 / 二寸 / 大二寸，或填写自定义像素）
5. 选择输出方式：勾选“存到源文件夹”则输出到源文件夹下的 `处理后的照片`，或指定其他输出目录
6. 点击“开始处理”

输出命名为 `原名_1寸.jpg`、`原名_2寸.jpg`、`原名_大2寸.jpg`、`原名_800x600.jpg`；重名时自动追加 `(2)`、`(3)`。JPG 质量固定 95。

## 尺寸规格

| 名称 | 物理尺寸 | 300 DPI 像素 |
| --- | --- | --- |
| 一寸 | 25 × 35 mm | 295 × 413 |
| 二寸 | 35 × 49 mm | 413 × 579 |
| 大二寸 | 35 × 53 mm | 413 × 626 |
| 自定义 | — | 1–2000 px 任意宽高 |

## 输出与跳过规则

- 拖入文件夹时会递归收集所有图片，**所有结果平铺在同一个输出目录**，不重建子目录。
- 勾选“存到源文件夹”：输出到来源文件夹（拖入的文件夹或首个文件的目录）下的 `处理后的照片`。
- 自定义输出目录：直接输出到该目录；若该目录恰好是来源文件夹，也会自动加一层 `处理后的照片`。
- 再次点击“开始处理”时，状态为“完成”的照片会被跳过，不会重复生成文件。
- 修改尺寸、自定义像素或输出目录后，完成项会自动重新处理。
- 输出文件被手动删除后，下次处理会重新生成。
- 想强制全部重做：清空列表后重新拖入，或切换一次尺寸再切回。

## 常见问题

**第二次点“开始处理”为什么没有反应？**
已完成且参数未变的照片会自动跳过，状态栏会显示“跳过 N 张”。切换尺寸或清空列表即可重做。

**处理上千张要多久？**
在 i5-1135G7 / 16GB 的笔记本上，1000 张 4000×3000 照片约 26 秒（8 线程，输出一寸）。实际速度取决于 CPU、原图大小与磁盘；带旋转 EXIF 的照片会慢一些。

**照片四周有细白边？**
v1.0.0 已修复边缘复制填充；v1.1.0 的缩小路径改为面积平均重采样，不会再从图像外取样。请使用最新 Release。

**支持 HEIC / RAW / 动图吗？**
暂不支持。请先转换为 JPG / PNG / BMP / TIFF 等常见格式。

**超大图片？**
单边超过 20000 px 或总像素超过 9000 万会被拒绝，避免 32 位进程内存不足。

**路径过长？**
受 Win32 MAX_PATH 限制，建议完整路径长度小于 260 个字符。

## 从源码构建

环境：Windows + PowerShell 5.1，无需 Visual Studio。

```powershell
git clone https://github.com/Yang-Jia/id-photo-size-tool.git
cd id-photo-size-tool
.\build.ps1
```

首次构建会自动下载 i686 MinGW-w64 GCC 13.2（msvcrt 运行时，约 86 MB）到 `%TEMP%\opencode\mingw-i686`，之后复用缓存。产物为 `dist\证件照尺寸调整.exe`。

可用参数：

- `.\build.ps1 -Clean`：清理后重建
- `.\build.ps1 -RebuildToolchain`：删除并重新下载工具链

若构建脚本使用的代理不可用，可自行下载并解压到上述目录：

- 下载页：<https://github.com/niXman/mingw-builds-binaries/releases>
- 文件名：`i686-13.2.0-release-win32-dwarf-msvcrt-rt_v11-rev1.7z`（解压后为 `mingw32\bin\i686-w64-mingw32-g++.exe`）

## 项目结构

```text
.
├─ src/
│  ├─ main.cpp              # 窗口、拖放、列表、进度、自绘界面
│  ├─ photo.cpp / photo.h   # 解码、EXIF、裁剪、缩放、300DPI、JPEG 保存
│  ├─ xp_compat.cpp         # GetThreadId 的 XP 兼容层
│  ├─ app.rc                # 图标、manifest、版本信息
│  ├─ app.manifest          # comctl32 v6、DPI 感知
│  └─ res/app.ico
├─ tests/
│  ├─ test_photo.cpp        # 功能测试：尺寸/DPI/裁剪/EXIF/重名/路径
│  ├─ test_edge.cpp         # 白边检测：逐像素扫描输出四周
│  ├─ build_tests.ps1       # 编译测试程序
│  ├─ ui_flow.ps1           # UI 端到端：批量、自定义、跳过、持久化
│  ├─ ui_folder.ps1         # 文件夹递归、平铺输出、重名编号、多线程
│  └─ ui_smoke.ps1          # 启动与处理冒烟测试
├─ tools/make_icon.ps1      # 生成多尺寸 ico
├─ docs/screenshots/        # 界面截图
├─ build.ps1                # 一键构建
└─ README.md
```

## 技术要点

- C++17 + 原生 Win32 + GDI+，静态链接 libgcc / libstdc++，只依赖系统 DLL
- `-D_WIN32_WINNT=0x0501`，链接器子系统版本 5.01，不使用 UCRT
- 用本地 `__imp__GetThreadId@4` 兼容层消除 GCC 运行库的 Vista+ 导入，保证 XP 可启动
- 先按目标比例取最大内接矩形并居中裁剪
- 缩小走纯 C++ 面积平均（box filter，直接锁定像素内存），4000×3000 缩到一寸仅需数十毫秒；放大或横纵比混合时回退 GDI+ 双三次（4px 边缘复制 + `WrapModeClamp`），两种路径都不会产生白边
- 线程池 1–8 线程，按待处理图片的最大像素数估算内存并自动限制并发，避免 32 位进程内存不足
- 输出文件名用 `CreateFile(CREATE_NEW)` 原子预留，多线程重名也不会互相覆盖
- 读取 EXIF `Orientation (0x0112)`，应用 8 种旋转 / 镜像组合；方向正常时直接锁定源图，省去整图拷贝
- 输出前 `SetResolution(300, 300)`，JPEG 质量 95

## 测试

```powershell
# 编译测试程序（需要先运行过 build.ps1 以取得工具链）
.\tests\build_tests.ps1

# 功能测试：尺寸、300 DPI、中心裁剪、EXIF、重名、中文路径、异常文件
.\build\test_photo.exe

# 白边检测：纯色图逐像素扫描输出最外圈
.\build\test_edge.exe

# UI 端到端（需已构建 dist\证件照尺寸调整.exe）
powershell -ExecutionPolicy Bypass -File .\tests\ui_flow.ps1

# 文件夹递归 + 平铺输出 + 重名编号 + 多线程
powershell -ExecutionPolicy Bypass -File .\tests\ui_folder.ps1
```

## 已知限制

- 仅输出 JPG（质量 95），不提供 PNG 输出
- 不支持 HEIC / RAW / 多帧动图
- 平铺输出时同名文件会自动编号，编号顺序取决于文件夹遍历顺序
- 受 Win32 长路径限制
- 单边 > 20000 px 或总像素 > 9000 万的图片会被拒绝
- 未在真实 XP 机器上跑过，仅做静态兼容性校验

## 隐私

所有处理均在本机完成，程序不发起任何网络请求，也不会上传或收集照片。

## 许可证

[MIT License](LICENSE) © 2026 Yang-Jia

构建使用 [MinGW-w64](https://www.mingw-w64.org/) / GCC（仅在构建期使用，不随程序分发）；图像处理依赖 Windows 自带的 GDI+。
