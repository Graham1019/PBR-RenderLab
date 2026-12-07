# 构建与运行

需要 CMake ≥ 3.25、支持 C++20 的 C++ 编译器和 C 编译器。macOS 预设使用 Command Line Tools 提供的 Clang 和 Make。Windows 预设使用 Visual Studio 2022 的 Desktop development with C++（MSVC v143、Windows SDK、x64）。默认测试配置另需 Python 3 解释器，使用标准库即可。运行展示程序和 GPU 回归需要带有 OpenGL 4.1 Core 驱动的图形会话。

## macOS · 单配置生成器

在仓库根目录执行。Debug 和 Release 使用不同的构建树。

```sh
for config in mac-debug mac-release; do
    python3 tools/with_gpu_lock.py --mode cpu -- cmake --preset "$config"
    python3 tools/with_gpu_lock.py --mode cpu -- cmake --build --preset "$config" --parallel 4
    python3 tools/with_gpu_lock.py --mode cpu -- ctest --preset "$config" --output-on-failure
done
python3 tools/with_gpu_lock.py --mode gpu -- build/mac-release/bin/Release/pbr_renderlab --scene temporal
```

### 同机并行的 macOS 运行

本机的工具通过 `~/Library/Caches/GrahamGraphicsLab/` 内的 `host-load.lock` 与 `gpu-validation.lock` 协调三个项目。构建、CTest、离线序列分析使用 `--mode cpu`（共享 host）。图形进程和普通窗口使用 `--mode gpu`（共享 host、独占 GPU），整个计时实验使用 `--mode benchmark`（两把锁均独占）。锁按 host → GPU 非阻塞取得，竞争时启动器返回 75，应稍后重跑。先退出由自己启动的持续渲染窗口，再开启正式计时。以下历史回归命令在共享 Mac 上也由对应模式的启动器运行一次，其子进程沿用该次所有权。[启动器](../tools/with_gpu_lock.py)

从仓库根目录逐条运行。普通演示按 Escape 退出，随后启动下一条。质量实验的分析阶段需要 NumPy 与 Pillow；性能脚本只用 Python 标准库。

```sh
app=build/mac-release/bin/Release/pbr_renderlab
python3 tools/with_gpu_lock.py --mode gpu -- "$app" --scene temporal --aa off
python3 tools/with_gpu_lock.py --mode gpu -- "$app" --scene temporal --aa jitter-only --still
python3 tools/with_gpu_lock.py --mode gpu -- "$app" --scene temporal --motion-view rejection --camera-track
python3 tools/with_gpu_lock.py --mode gpu -- "$app" --scene assets --view lit --ibl --taa
python3 tools/with_gpu_lock.py --mode gpu -- python3 -B tests/run_temporal_checks.py "$app" --output build/temporal-gpu
python3 tools/with_gpu_lock.py --mode gpu -- python3 -B tools/temporal_quality.py "$app" --output build/temporal-quality --step capture
python3 tools/with_gpu_lock.py --mode cpu -- python3 -B tools/temporal_quality.py "$app" --output build/temporal-quality --step analyze
python3 tools/with_gpu_lock.py --mode benchmark -- python3 -B tools/temporal_performance.py "$app" --output build/temporal-performance
```

时域质量采集使用真实 320×200 像素和 1280×800 参考，适用可打开这两种 framebuffer 的桌面。使用新的输出目录，可保留每轮原始数据。短确定性采集可用 `--scene temporal --extent 320x200 --sequence NEW_DIR --run-frames 32 --cut-frame 25`，第 25 帧切镜。常规窗口使用实际 framebuffer 尺寸。定向负例及独立参考见[时域契约](TEMPORAL.md)与[序列说明](validation/temporal/SEQUENCE.md)。

## Windows · 多配置生成器

在安装 VS 2022 的 Windows 主机上，从仓库根目录打开 PowerShell。配置一次便可构建两种配置。

```powershell
cmake --preset windows-vs2022
cmake --build --preset windows-debug --parallel
ctest --preset windows-debug
.\build\windows-vs2022\bin\Debug\pbr_renderlab.exe --scene assets

cmake --build --preset windows-release --parallel
ctest --preset windows-release
.\build\windows-vs2022\bin\Release\pbr_renderlab.exe --scene assets --smoke --frames 5
```

`CMakePresets.json` 使用与 CMake 3.25 匹配的格式 6。macOS 通过 `CMAKE_BUILD_TYPE` 选择配置。Visual Studio 通过构建与测试预设中的 `configuration` 选择配置。

## 依赖与离线配置

初次配置会由 FetchContent 下载 GLFW、GLM 与 Dear ImGui 的上游提交归档，并校验 SHA-256。之后可复用同一构建树中的下载。GLAD、cgltf、stb_image、MikkTSpace、WaterBottle 和确定性夹具均已随仓库提供。应用启动与加载模型可离线完成。Python 3 用于测试构造临时 glTF 和驱动回归，运行已构建的应用不需要解释器。版本和归档摘要见 [依赖清单](DEPENDENCIES.md)。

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
  renderlab_window_close        # macOS 测试构建
  assets/
    shaders/                    # 几何、PBR、显示、环境烘焙、阴影、运动诊断和时域 resolve
    environments/               # 摄影 HDR、来源和 CC0 文本
    models/WaterBottle/{WaterBottle.glb,CC0-1.0.txt,Upstream-README.md}
    models/diagnostic/          # glTF、GLB、BIN、PNG、JPEG
    licenses/                   # 链接和编入应用的第三方组件的许可
```

可执行文件通过操作系统查询自身位置，默认在同级 `assets` 中查找资源。复制程序时一起复制整个 `assets`。只改动 Shader、模型、图片或随附许可时，重新构建 `pbr_renderlab` 即会同步运行资源。

```sh
app="$PWD/build/mac-debug/bin/Debug/pbr_renderlab"
asset_root="$PWD/assets"
(cd /tmp && "$app" --scene assets)
(cd /tmp && "$app" --assets "$asset_root" --model "$asset_root/models/diagnostic/diagnostic.glb" --smoke --frames 5)
```

| 参数 | 行为 |
| --- | --- |
| `--scene geometry` | 无参数启动时的默认场景。地面、立方体、球体和椭球，可切换 Unlit、World Normal、Linear Depth。 |
| `--scene pbr` | 固定正视相机下的 5×5 材质球阵列，面板可切换可编辑单球。 |
| `--scene triangle` | M0 彩色三角形。 |
| `--scene assets` | 加载随附的 WaterBottle。Model 下拉菜单可切换至确定性样本。 |
| `--model PATH` | 从文件导入支持子集的 glTF/GLB。相对文件名从当前工作目录解析。自动选择 assets 场景。 |
| `--view MODE` | 指定初始材质视图。支持 `lit`、`diffuse`、`specular`、`f0`、`base`、`metallic`、`roughness`、`ao`、`emissive`、`normal`、`mapped`、`uv`，可与 `--scene pbr` 搭配，省略场景时选择 assets。 |
| `--ev VALUE` | 光照初始曝光，默认 0，范围 [−4,4]。 |
| `--no-normal-map` | 以关闭法线贴图的状态启动 assets 场景，保留面板开关。 |
| `--capture FILE.ppm` | 配合 smoke，在末帧从默认后缓冲保存展示场景，先于 UI 和测试夹具。使用单独的输出文件。 |
| `--ibl` | 启用静态摄影环境、漫反射和 GGX 镜面 IBL；另有 ibl-diffuse / ibl-specular 视图。 |
| `--shadow` | 启用方向光阴影、固定展厅接收面和面板；shadow-depth 视图显示原始深度。 |
| `--shadow-filter` · `--shadow-size` | 选 off / hard / pcf，分辨率可选 256、512、1024、2048。 |
| `--assets DIRECTORY` | 覆盖同级资源目录。相对路径从启动目录解析，含空格或中文的路径使用引号。 |
| `--smoke` | 在真实窗口的最后一帧于交换前采样。triangle 验证插值色，geometry 验证深度和法线，assets 验证展示画面、材质夹具与所有权。 |
| `--frames N` | 指定 smoke 的绘制帧数，默认 3，N 为正整数。提前关窗会报错并返回失败。 |
| `--help` | 打印参数并退出。 |

在 geometry 或 assets 面板外按住右键环绕、滚轮缩放，按 R 或单击 Reset camera 重置。assets 的 View 下拉菜单切换材质与光照视图，Enable normal map 控制贴图参与计算，Material inputs 展开材质因子、贴图尺寸与颜色语义。Escape 和系统关闭按钮均可退出。[运行和人工验收](validation/M2.md)

### 运行 CPU 测试和完整实机回归

`ctest --preset mac-debug` / `mac-release` 或 `windows-debug` / `windows-release` 在无 GL context 下运行 CPU 测试。导入测试解析实际的外置 glTF、内嵌 GLB 和 WaterBottle，校验镜像 UV 拆点、图片、材质及场景层级。负例由 Python 在临时目录生成并启动 CPU 导入器。[资产测试](../tests/asset_tests.cpp) · [输入变体](../tests/asset_rejections.py)

以下脚本要求已完成对应配置的完整构建。它把应用及其资源复制到含空格、中文的系统临时目录，从临时程序目录的父目录启动，逐进程记录命令、设备、像素及退出码。macOS 另外复制同目录下的 `renderlab_window_close`，该探针在自己的真实窗口调用 AppKit 系统关闭流程并检查渲染器提前结束 smoke 时抛出的诊断。

```sh
python3 tests/run_gpu_checks.py build/mac-debug/bin/Debug/pbr_renderlab --output build/m2-evidence/debug
python3 tests/run_gpu_checks.py build/mac-release/bin/Release/pbr_renderlab --output build/m2-evidence/release
```

矩阵显式启动 triangle 与 geometry，包括原有的编译、链接、错误深度及错误世界法线负例。assets 正例分别启动实际模型及确定性 GLB。GLB 使用展示相机的真实透视投影读取六个已知颜色点，再使用固定矩阵检查独立材质像素。其他进程替换临时副本中的 shader，检测 G/B 对调、UV 翻转、忽略手性及过早归一化。报告分别统计进程和进程内断言。[驱动脚本](../tests/run_gpu_checks.py) · [窗口关闭探针](../tests/window_close_macos.mm) · [M2 验证](validation/M2.md)

在有 OpenGL 4.1 Core 桌面和硬件的 Windows 主机上，可把首个参数换成 `build/windows-vs2022/bin/Release/pbr_renderlab.exe`。GitHub Actions 在 macOS 和 Windows 上执行构建与 CPU 测试。Windows 真机 GPU 运行状态为 **Not run**。

## M3 实机回归与画面捕获

在同一桌面图形会话中依次运行以下命令。第一个驱动保留 M0–M2 的全部进程，第二个驱动核对 BRDF、HDR、场景输入和显示像素，并只在临时复制的 Shader 上注入故障。输出目录按配置分开。M3 的 `pbr.math` 随 CTest 在无窗口环境执行。

```sh
for config in Debug Release; do
    preset=$(printf '%s' "$config" | tr '[:upper:]' '[:lower:]')
    exe="build/mac-$preset/bin/$config/pbr_renderlab"
    python3 tests/run_gpu_checks.py "$exe" --output "build/m3-evidence/$preset/history"
    python3 tests/run_pbr_checks.py "$exe" --output "build/m3-evidence/$preset/pbr"
done

app=./build/mac-debug/bin/Debug/pbr_renderlab
"$app" --scene pbr --view specular --ev 0 --smoke --frames 3 --capture /tmp/pbr-specular.ppm
"$app" --scene assets --view lit
```

macOS 测试目录还包含 `renderlab_window_resize`。它调整自身窗口，执行 AppKit 最小化、恢复和系统关闭。各配置记录的进程数、断言数和用户人工验收在 [M3 验证](validation/M3.md)。

## 故障定位

| 现象 | 检查 |
| --- | --- |
| configure 报下载失败或摘要不符 | 查看 CMake 报错中的 URL，核查网络、归档与锁定 SHA。可使用上述已核验源码覆盖重新配置。 |
| GLFW / context 初始化失败 | 在实际图形会话启动，检查显卡驱动对 4.1 Core 的支持。无显示环境可单独运行 CTest 中的 CPU 测试。 |
| Shader 打开、编译或链接失败 | 看日志中的资源根、文件名及驱动日志。根目录下应有 shaders 子目录，目标 GLSL 为 410 core。 |
| 模型或材质加载失败 | 对照错误中模型路径和 node/mesh/primitive/material 索引、资源目录及 [支持子集](ASSET_FORMAT.md)。 |
| 尺寸或帧间隔与预期不同 | 对照逻辑窗口尺寸与 framebuffer 像素尺寸。面板显示相邻绘制帧的墙钟间隔，其中可包含刷新同步与事件处理。遇到最小化或零尺寸时清除上一帧时间点，恢复后的首帧重新计时。 |
| 图形 smoke 失败 | 查看实际 GL/GLSL、错误阶段和采样 RGB。确认驱动、Shader 来源以及渲染窗口未被提前关闭。 |

## 安装、校验与分发

从仓库根目录构建 Release 后执行。新安装目录可以位于仓库外并含空格或中文。打包脚本同时生成可再校验的 JSON 文件清单，并验证 ZIP 解压后的可执行程序、资产、许可及文件哈希。

```sh
dest="/private/tmp/PBR 图形实验 Release"
python3 tools/with_gpu_lock.py --mode cpu -- python3 tools/package_runtime.py --build build/mac-release --config Release --prefix "$dest" --archive build/packages/PBR-RenderLab-mac-release.zip
launcher="$PWD/tools/with_gpu_lock.py"
(cd /tmp && python3 "$launcher" --mode gpu -- "$dest/pbr_renderlab" --scene temporal --run-frames 6)
python3 tools/package_runtime.py --verify "$dest"
```

Windows CI 使用相同脚本，将构建树换为 build/windows-vs2022，配置选 Release。手动安装可用 `cmake --install build/mac-release --config Release --prefix "$dest"`。原生安装不生成 ZIP 或脚本清单。通过 `--version` 可直接核对程序内嵌的实际源码和配置。`--benchmark direct --output result.json` 与 `--memory-check` 分别执行固定实验和独立模型切换。所有生产 Shader 均支持 GLSL 410 core。[性能命令](PERFORMANCE.md) · [运行包说明](RUN_PACKAGE.md)

遇到 OpenGL context 创建失败时，检查图形会话和驱动的 4.1 Core 支持。资源错误包含具体路径，先用 `--version` 核对运行文件，再用包清单定位缺失或修改的文件。资产因取景、变换或预算被拒绝时，根据导入诊断检查尺度、包围盒和旧/新品资源重叠。[资产子集](ASSET_FORMAT.md) · [M7 验证](validation/M7.md)

### T6.1 正式候选的来源校验

在干净的冻结提交上，从空目录配置候选。示例使用 Bash；Windows 以 windows-vs2022 为 preset，构建和打包都指定 Release。本机离线配置可追加 `--archives <目录>`，其中 glfw.tar.gz、glm.tar.gz、imgui.tar.gz 使用 Dependencies.cmake 的上游 SHA-256。

```sh
revision=$(git rev-parse HEAD)
python3 -B tools/configure_candidate.py --preset mac-release --build build/candidate --expect-source "$revision"
cmake --build build/candidate --config Release --parallel
ctest --test-dir build/candidate -C Release --output-on-failure --no-tests=error
python3 -B tools/package_runtime.py --build build/candidate --config Release --expect-source "$revision" \
  --prefix "/tmp/PBR 安装" --archive build/packages/PBR-RenderLab-candidate.zip
python3 -B tools/package_runtime.py --verify "/tmp/PBR 安装" --expect-source "$revision" --build build/candidate
```

正式路径在配置时确定提交，在新构建树中编译，从 CMake 验证过的上游归档中私有解包外部依赖，并在链接后复核依赖目录摘要。链接后记录可执行文件字节、配置和编译器。生成的版本头写入程序，打包时运行 `--version` 并检查 Mach-O arm64 或 PE x64 文件头。Windows 安装规则从 MSVC x64 CRT 目录选择再分发库，在配置时记录各 DLL 的 SHA-256。

打包器独立读取指定 Git 提交中的全部 assets、使用说明与随仓库提供的许可，对照真实安装目录和再次解压出的 ZIP。Shader、模型、HDR、纹理按原始字节比较；说明和许可文本允许 LF/CRLF 差异。三份外部依赖许可校验已固定的上游文本摘要。包内 schema 2 清单逐文件记录实际字节数和 SHA-256，并保留编译配置、来源文件及比较口径。`--verify` 可在本机离线验证提取目录与随包清单；追加上述 `--expect-source` 和 `--build` 可独立对照 Git 对象与本次构建记录。整包 SHA-256 用于分发后的核对。这套检查依赖可信的 Git 对象、构建主机、工具链及构建记录，二进制的字节级可复现性尚未验证。

Windows CI 从已校验 ZIP 的独立中文空格目录运行四个场景；仅给该临时副本附加固定版本的 Mesa WGL 软件驱动并验证 llvmpipe 渲染器名。用户收到的 Windows ZIP 使用系统图形驱动，真机 GPU 另行验收。
