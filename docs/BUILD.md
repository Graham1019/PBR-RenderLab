# 构建与运行

需要 CMake ≥ 3.25、支持 C++20 的 C++ 编译器和 C 编译器。macOS 预设使用 Command Line Tools 提供的 Clang 和 Make。Windows 预设使用 Visual Studio 2022 的 Desktop development with C++（MSVC v143、Windows SDK、x64）。运行程序需要带有 OpenGL 4.1 Core 驱动的图形会话。

## macOS · 单配置生成器

在仓库根目录执行。Debug 和 Release 使用不同的构建树。

```sh
cmake --preset mac-debug
cmake --build --preset mac-debug --parallel
ctest --preset mac-debug
./build/mac-debug/bin/Debug/pbr_renderlab

cmake --preset mac-release
cmake --build --preset mac-release --parallel
ctest --preset mac-release
./build/mac-release/bin/Release/pbr_renderlab --smoke --frames 5
```

## Windows · 多配置生成器

在安装 VS 2022 的 Windows 主机上，从仓库根目录打开 PowerShell。配置一次便可构建两种配置。

```powershell
cmake --preset windows-vs2022
cmake --build --preset windows-debug --parallel
ctest --preset windows-debug
.\build\windows-vs2022\bin\Debug\pbr_renderlab.exe

cmake --build --preset windows-release --parallel
ctest --preset windows-release
.\build\windows-vs2022\bin\Release\pbr_renderlab.exe --smoke --frames 5
```

`CMakePresets.json` 使用与 CMake 3.25 匹配的格式 6。macOS 通过 `CMAKE_BUILD_TYPE` 选择配置。Visual Studio 通过构建与测试预设中的 `configuration` 选择配置。

## 依赖与离线配置

初次配置会由 FetchContent 下载 GLFW、GLM 与 Dear ImGui 的上游提交归档，并校验 SHA-256。之后可复用同一构建树中的下载。GLAD 的 C 代码、头文件和许可随仓库提供，常规构建无需 Python。版本和归档摘要见 [依赖清单](DEPENDENCIES.md)。

离线时可把预先校验并解压的三个上游源码根目录显式传给 FetchContent。下面的环境变量指向这些源码的共同父目录，子目录分别名为 glfw、glm、imgui。Windows PowerShell 可在同一次 configure 中传入相同的三个 `-D` 参数和带引号的原生绝对路径。

```sh
cmake --preset mac-debug \
  "-DFETCHCONTENT_SOURCE_DIR_GLFW:PATH=$PBR_DEP_SOURCES/glfw" \
  "-DFETCHCONTENT_SOURCE_DIR_GLM:PATH=$PBR_DEP_SOURCES/glm" \
  "-DFETCHCONTENT_SOURCE_DIR_IMGUI:PATH=$PBR_DEP_SOURCES/imgui"
```

## 运行目录与参数

```text
bin/<配置>/
  pbr_renderlab[.exe]
  assets/shaders/triangle.vert
  assets/shaders/triangle.frag
  assets/shaders/geometry.vert
  assets/shaders/geometry.frag
```

默认从操作系统取得当前可执行文件的位置，在同级 assets 目录查找 Shader。复制程序时一起复制 assets。只改动 Shader 后，再次构建应用目标即可同步文件。

```sh
app="$(pwd)/build/mac-debug/bin/Debug/pbr_renderlab"
asset_root="$(pwd)/assets"
(cd /tmp && "$app" --smoke --frames 5)
(cd /tmp && "$app" --assets "$asset_root" --smoke --frames 5)
```

| 参数 | 行为 |
| --- | --- |
| `--scene geometry` | 默认。启动地面、立方体、球体和椭球的交互场景。 |
| `--scene triangle` | M0 彩色三角形。 |
| `--assets DIRECTORY` | 覆盖同级 assets。相对路径从启动目录解析，含空格或中文的路径使用引号。 |
| `--smoke` | 运行真实窗口并在交换前读取默认 framebuffer。geometry 末帧切换到确定性夹具，triangle 检查背景和三个颜色点。 |
| `--frames N` | 与 smoke 一起使用，N 为正整数，默认 3。窗口提前关闭会返回失败。 |
| `--help` | 打印参数并退出。 |

普通 geometry 模式在面板外右键拖动环绕、滚轮缩放，R 或面板按钮重置。用三个单选项切换视图。Escape 与系统关闭按钮均可退出。

### 运行完整实机回归

使用 Python 3 标准库启动独立进程。脚本将程序和相邻资源复制到系统临时目录，目录名含中文和空格。每次运行在独立日志中记录命令、工作目录、驱动输出和退出码。错误着色器只写入临时资源副本。手工运行和程序构建均无需 Python。

```sh
python3 tests/run_gpu_checks.py build/mac-debug/bin/Debug/pbr_renderlab --output build/m1-evidence/debug
python3 tests/run_gpu_checks.py build/mac-release/bin/Release/pbr_renderlab --output build/m1-evidence/release
```

有 OpenGL 4.1 Core 硬件及桌面会话的 Windows 主机可以把第一个参数换成 `build/windows-vs2022/bin/Release/pbr_renderlab.exe`。GitHub Actions 在 macOS 和 Windows 上运行构建与 CPU 测试。实机记录和用户验收入口见 [M1 验证](validation/M1.md)。

## 故障定位

| 现象 | 检查 |
| --- | --- |
| configure 报下载失败或摘要不符 | 查看 CMake 报错中的 URL；核查网络、归档与锁定 SHA。可使用上述已核验源码覆盖重新配置。 |
| GLFW / context 初始化失败 | 在实际图形会话启动，检查显卡驱动对 4.1 Core 的支持。无显示环境可单独运行 CTest 中的 CPU 测试。 |
| Shader 打开、编译或链接失败 | 看日志中的资源根、文件名及驱动日志。根目录下应有 shaders 子目录，目标 GLSL 为 410 core。 |
| 尺寸或帧间隔与预期不同 | 对照逻辑窗口尺寸与 framebuffer 像素尺寸。面板显示相邻绘制帧的墙钟间隔，其中可包含刷新同步与事件处理。遇到最小化或零尺寸时清除上一帧时间点，恢复后的首帧重新计时。 |
| 图形 smoke 失败 | 查看实际 GL/GLSL、错误阶段和采样 RGB。确认驱动、Shader 来源以及渲染窗口未被提前关闭。 |
