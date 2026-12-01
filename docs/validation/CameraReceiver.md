# 单球阴影接收板的相机裁剪回归

2026-12-01 在 Apple M5 Pro、macOS 26.7.3 arm64、OpenGL 4.1 Core（Metal 90.5）、GLSL 4.10 上复现并验证。修复源码和本页全部正例对应 `6cc3cf50c66249ce670d04605fdcdc894cad586a`。原审查基线为 `efde7a821995ccb0381a2faf62bd241ffaaed651`。源码提交后的交付提交仅包含文档、读回记录和截图。源码 CI 的 macOS 15 Debug 与 Windows 2022 MSVC Release 均已通过构建、CPU 测试、安装、ZIP 校验和制品上传。原 22 项用户验收均为 **Pending**，Windows 真机 GPU 为 **Not run**。[设备读回摘录](camera-readback.txt) · [源码 CI](https://github.com/Graham1019/PBR-RenderLab/actions/runs/46672360514)

## 复现与修复

启动 `--scene pbr --shadow`，勾选 **Single test sphere** 并按 R，保持默认距离，在面板外按住右键水平向左拖约 150 个逻辑像素。此时 yaw 约 +45°、pitch 约 0°。观察球左上方露出的板边。旧版本只用单位球的包围盒取景，裁剪半径为 √3 m，接收板延伸到 x/y = ±2.3 m、z = −1.6 m。环绕后，一部分仍在画面内的接收板越过远平面。方向光使用的阴影包围盒已经包含接收板。

采用方案 B。球体包围盒决定轨道中心、初始距离和缩放上下限。有接收板时，按可见场景包围盒相对轨道中心各轴的最远距离求向量长度，将它计入裁剪半径。单球带板得到 √(2.3² + 2.3² + 1.6²) ≈ 3.62491 m。在任意环绕方向上，几何沿视线的深度偏移均在该半径内。随当前眼距更新 near/far，并沿用正近面的下限。灯光继续按球体布局设置。历史 M6 计时对应各自源码的投影参数，本轮没有新增性能样本。[布局与板模型](../../src/pbr_layout.cpp) · [相机裁剪与投影](../../src/scene_math.cpp)

单球开关和自动探针共用 `PbrScene::setSingleSphere`。场景持有相机、球网格和可选接收板；布局从这些状态导出球位、板模型和完整范围。每帧的阴影 pass 取该范围，材质 pass 使用相机的 view/projection。CPU 用例直接调用生产布局，并用真实平面网格的变换顶点核对包围盒。GPU 用例从材质 pass 的真实 HDR 附件读数。[场景与交互入口](../../src/pbr_scene.cpp) · [帧调用点](../../src/renderer.cpp) · [CPU 用例](../../tests/pbr_camera_tests.cpp) · [GPU 用例](../../src/shadow_smoke.cpp)

## 同像素对照

先按旧逻辑运行新增 CPU 回归。在 800×600、45° 下，指定点 (−2.2, 2.0, −1.6) 视深为 7.2435031 m，眼距为 4.5564971 m，NDC x/y 为 (−0.098666, 0.620152)。旧 near/far 为 2.391434 / 6.721561 m，NDC z = 1.079591，深度断言失败。修复后的 near/far 为 0.036249 / 9.087640 m，NDC z = 0.997961。眼距、视深与 x/y 匹配旧值。将窗口投影改为 600×900 后，NDC x = −0.197331，y/z 也通过。另在 yaw −40°、pitch +4°、拉近一格时通过指定点投影检查。

GPU 先运行只恢复旧裁剪范围的 Release 副本，再运行修复版本。两种版本各自在相同 800×600 窗口渲染真实单球、接收板和方向光阴影。下表的像素坐标以左下为原点，深度参考取**像素中心**的视线与板的交点，因此和上面指定世界点的深度略有差异。RGB8 取自显示映射后的后缓冲。HDR 为场景的线性 RGB。

| 姿态与像素 | 旧裁剪副本的设备读数 | 修复源码的设备读数 | 修复后的独立颜色参考与投影深度参考 |
| --- | --- | --- | --- |
| yaw +45°、pitch 0°、默认眼距，(360,486) | 深度 1，HDR (.018,.023,.032)，RGB8 (36,41,49) | 深度 .998980582，HDR (.279581,.268554,.251588)，RGB8 (129,127,124) | 深度 .998980696，HDR (.279581,.268554,.251588) |
| yaw −37°、pitch +5°、拉近一格，(468,110) | 深度 1，HDR (.018,.023,.032)，RGB8 (36,41,49) | 深度 .998809814，HDR (.253591,.245565,.233319)，RGB8 (124,123,120) | 深度 .998809867，HDR (.253591,.245565,.233319) |

两点位于板内、朝向相机且在 x/y 视野内。眼睛至板的线段到球心的最短距离分别为 1.24045 m 和 1.13493 m，均超过球半径 1 m。两点也避开了方向光的球影。旧副本的两个预期窗口深度分别为 1.039823、1.032495；两次真实读回均为清屏值，两进程均在 `receiver camera depth` 断言以退出码 1 结束。修复后深度误差均小于 2×10⁻⁵，各线性颜色通道与双精度 BRDF 参考的偏差均小于 0.0005。Debug、Release 每姿态各通过 9 项进程内断言。[双精度光照参考](../../src/brdf_reference.hpp) · [实际输出](camera-readback.txt)

以下为 Release 的 GL_BACK 截图，采于 UI 合成前。由应用输出 PPM，逐像素无损转换为 PNG。第一排可对照球左上方的板边，第二排可对照球右下方的板边。

| 姿态 | 旧裁剪副本 | 修复后 |
| --- | --- | --- |
| +45° | ![45° 旧裁剪](camera-orbit-before.png) | ![45° 修复后](camera-orbit-after.png) |
| −37°，拉近一格 | ![反向环绕旧裁剪](camera-zoom-before.png) | ![反向环绕修复后](camera-zoom-after.png) |

## 覆盖与计数

| 验证 | Debug | Release |
| --- | --- | --- |
| macOS 配置、编译、全部 CTest | 14/14，含 93 个导入子进程 | 14/14，含 93 个导入子进程 |
| 完整画面回归，含预期失败的负例 | 历史 15 + PBR 14 + IBL 9 + 阴影 11 = 49 个 GPU 进程 | 同样 49 个 |
| 阴影套件内部 | 5 个历史正例 × 29 项；2 个相机正例 × 9 项；4 个 Shader 负例 | 相同 |
| 模型切换 | 另 1 个 GPU 进程，15 项断言通过 | 另 1 个 GPU 进程，15 项断言通过 |

- CPU 遍历单球／阵列、有板／无板、横屏／竖屏，并在五个 yaw 下检查缩放后所有包围盒角点的裁剪范围。R 重置后的 view 和 projection 与初始矩阵一致。
- Release 额外在原版和修复版分别启动一次默认阴影阵列。两个 2400×1400 PPM 逐字节相同，SHA-256 均为 `1c4a6e2154893ff170cd37e291fa2317a3b4010208a2d7df96dd895a4ff5b1d6`。旧裁剪负例的两个图形进程也单独计数。
- 无接收板的阵列覆盖 Lit、Metallic 和 Roughness。历史 diagnostic GLB 的 6 个取景像素全部通过；WaterBottle 开关法线贴图时前景均为 390,591 像素，深度哈希相同。AppKit 实际将 framebuffer 调为 1660×1080，再最小化、恢复并调为 1920×1240；HDR 附件同步更新。
- 本机所有真实图形进程和自动窗口操作经共享 `flock` 启动，进程组退出后释放。两配置的本地逐项日志在 `build/camera-fix/{debug,release}/`。本轮未运行大型性能采样。原有打包一致性和延长采样建议仍为非阻断待办。[共享锁启动器](../../tools/with_gpu_lock.py) · [用户手动复验第 16 项](../USER_REGRESSION.md)

## 复跑命令

从仓库根目录执行。锁忙时启动器返回 75，稍后可重试同一条命令。只复验本问题可从下面两次 `--receiver-pose` 开始。

```sh
for cfg in debug release; do
  cmake --preset "mac-$cfg"
  cmake --build --preset "mac-$cfg" --parallel 4
  ctest --preset "mac-$cfg" --output-on-failure --no-tests=error
done

app="$PWD/build/mac-release/bin/Release/pbr_renderlab"
out="$PWD/build/camera-fix/recheck"
mkdir -p "$out"
for pose in orbit zoom; do
  python3 tools/with_gpu_lock.py "$app" --scene pbr --shadow --smoke --frames 2 \
    --receiver-pose "$pose" --capture "$out/$pose.ppm"
done

for config in Debug Release; do
  cfg=$(echo "$config" | tr '[:upper:]' '[:lower:]')
  app="$PWD/build/mac-$cfg/bin/$config/pbr_renderlab"
  "$app" --version
  for suite in gpu pbr ibl shadow; do
    python3 tools/with_gpu_lock.py python3 -B "tests/run_${suite}_checks.py" "$app" --output "$out/$cfg/$suite"
  done
  python3 tools/with_gpu_lock.py "$app" --memory-check
done
```

旧裁剪负例使用独立临时 clone。在上面的源码 SHA 上仅删除 `PbrLayout::frameCamera` 中调用 `includeClipBounds` 的一行。旧副本的 `--version` 为上述源码 SHA 加 `-dirty`。下列命令可复现这一个差异，并检查指定 CPU 和 GPU 断言的失败输出。原工作目录的代码和 Shader 始终用于正例；本次测试结束后临时 clone 的源码也已恢复。

```sh
tmp=$(mktemp -d)
git clone --quiet --no-hardlinks . "$tmp/src"
git -C "$tmp/src" switch --detach 6cc3cf50c66249ce670d04605fdcdc894cad586a
sed -i '' '/if (receiver) camera.includeClipBounds(boundsLow(), boundsHigh());/d' "$tmp/src/src/pbr_layout.cpp"
git -C "$tmp/src" diff -- src/pbr_layout.cpp
deps="$PWD/build/mac-debug/_deps"
cmake -S "$tmp/src" -B "$tmp/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  "-DFETCHCONTENT_SOURCE_DIR_GLFW=$deps/glfw-src" "-DFETCHCONTENT_SOURCE_DIR_GLM=$deps/glm-src" \
  "-DFETCHCONTENT_SOURCE_DIR_IMGUI=$deps/imgui-src"
cmake --build "$tmp/build" --target renderlab_pbr_camera_tests pbr_renderlab --parallel 4
ctest --test-dir "$tmp/build" -V -R '^pbr.camera$'   # 预期 CTest 返回 8
for pose in orbit zoom; do
  python3 tools/with_gpu_lock.py "$tmp/build/bin/Release/pbr_renderlab" --scene pbr --shadow \
    --smoke --frames 2 --receiver-pose "$pose" --capture "$tmp/$pose.ppm"   # 预期程序返回 1
done
git -C "$tmp/src" restore -- src/pbr_layout.cpp
```
