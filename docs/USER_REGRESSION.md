# Mac 主设备人工回归

M0、M1 已验收。2026-11-30 用户确认 M2 的十项 Mac 主设备人工验收全部通过。本清单针对累计版本，M3–M7 各项均为 **Pending**，待用户本人逐项记录。Windows/MSVC 的构建、CPU 与安装内容检查另有记录，Windows 真实硬件 GPU 运行状态为 **Not run**。[M2 验证](validation/M2.md) · [阶段进度](AUTONOMOUS_PROGRESS.md)

## 启动

在仓库根目录的同一个终端设置 Release 程序路径并打开第一组检查。后续命令中 `"$app"` 代表这个绝对路径。展示窗口可用 Escape 或系统关闭按钮退出，再从终端切换场景。记录实际 Git SHA、设备、异常步骤和截图，如实保留未执行项。

```sh
repo="$PWD"
app="$repo/build/mac-release/bin/Release/pbr_renderlab"
"$app" --scene pbr
```

若尚无该程序，先按 [构建说明](BUILD.md) 执行 `cmake --preset mac-release` 和 `cmake --build --preset mac-release --parallel`。下载或解压的运行包也可直接使用，将 `app` 设为安装根目录下的 `pbr_renderlab`。

## M3 直接光与 HDR

前八项均从直接光展厅开始。面板以线性 RGB 输入灯色和底色，曝光以 EV 为单位。[直接光模型](PBR_MODEL.md) · [M3 对照截图](validation/M3.md)

| 项目 | 状态 | 操作 | 预期观察 |
| --- | --- | --- | --- |
| 1. 展厅 | Pending | 查看完整阵列。展开 **Inspect grid sphere**，将 Row、Column 分别置于 0、2、4。 | 5 行 × 5 列共 25 球。由左至右 roughness 从 0 到 1，由下至上 metallic 从 0 到 1，每步 0.25。面板数值对应所选行列。 |
| 2. 粗糙度 | Pending | View 选 **Direct Specular**，在同一行横向比较，再右拖相机看高光掠过球面。 | 低粗糙度的峰窄、集中，较粗糙球有较宽的高光。第一列显示 Raw r 0、BRDF r 0.1。 |
| 3. 金属度 | Pending | 固定一列，从下往上比较 **Lit / Combined** 和 **Direct Diffuse**。 | 纯金属行的直接漫反射为黑色，低金属度球仍有底色漫反射。只使用直接光时，纯金属球缺少直接高光的区域可接近黑色。 |
| 4. 单球 | Pending | 勾选 **Single test sphere**，在 Lit 中分别调整 **Linear base RGB**、**Metallic** 和 **Roughness**。 | 单球底色、金属镜面颜色及高光范围随各自输入实时改变。单球与阴影接收板同时启用时的环绕操作见第 16 项。 |
| 5. 方向光 | Pending | 展开 **Direct lights**，选 **All lights off**。在 **Directional light** 中启用灯，逐项改变 **Ray direction**、**Linear RGB** 和 **Intensity**，最后关闭。 | 调整非零方向会移动受光区，颜色与强度生效。关闭最后一盏灯时，无自发光的测试球为黑色。 |
| 6. 点光源 | Pending | 从全关开始，只启用 **Point light 1**。保持 X/Y 不变、Z 在球体前方，调整 **Offset from center (m)** 的 Z，再调 **Intensity / limit**，最后选 **Restore default lights**。 | 正面受光区的位置与亮度随点源变化，增大保护半径外的距离可见衰减。恢复按钮重置该布局的灯位和强度。 |
| 7. BRDF 分量 | Pending | 返回阵列，在 **Direct Diffuse**、**Direct Specular**、**F0 (linear reflectance)** 与 Lit 间切换。 | Diffuse 显示实际漫反射照明，Specular 显示实际镜面照明。F0 在非金属行呈接近 0.04 的线性暗灰，在纯金属行采用线性底色。 |
| 8. 显示映射 | Pending | 在 Lit 中将 **Exposure (EV)** 从 −2 调到 0、+2，切换 **Clamp instead of Reinhard**。分别在不同 EV 下返回 F0。 | 提高 EV 会增亮场景。Clamp 可见高光截断，Reinhard 保留更多亮部层次。ImGui 和 F0 数据视图的显示保持稳定。 |
| 9. 导入材质 | Pending | 关闭展厅并运行 `"$app" --scene assets --view lit`。勾选和取消 **Enable normal map**。在 **Model** 选 diagnostic，再切回 WaterBottle。 | 瓶身局部亮度、高光纹理变化，轮廓稳定。两个模型能正常呈现，切换后相机和灯光按各自尺度取景。 |
| 10. 相机与 UI | Pending | 在面板外右拖、滚轮缩放，按 R 或 **Reset camera**。再在按钮、滑块上操作。 | 环绕与缩放平滑，重置返回初始视角。在面板捕获输入时，操作控件不会误拖相机。 |
| 11. 尺寸与外部路径 | Pending | 改变窗口宽高，观察 **Framebuffer** 与 **HDR**，最小化后恢复。退出后执行 `(cd /tmp && "$app" --scene pbr)`。 | 恢复后完整绘制，HDR 宽高等于实际 framebuffer 像素。仓库外启动仍能加载 Shader。若系统最小化时仍报告正尺寸，可记录实际读数。 |
| 12. 历史入口及退出 | Pending | 依次运行 `"$app" --scene triangle`、`"$app" --scene geometry`、`"$app" --scene assets --view mapped`。交替使用 Escape 和系统关闭按钮。 | 三角形顶点色平滑插值。几何场景可切 Unlit、World Normal、Linear Depth，看到地面、立方体、球、椭球。资产可看贴图法线，三种入口均可正常退出。 |

## M4 环境光

运行 `"$app" --scene pbr --ibl`，在 **Environment lighting** 中逐项操作。初次启动会在当前 context 中预计算静态环境。[IBL 方向和积分约定](IBL.md)

| 项目 | 状态 | 操作与预期 |
| --- | --- | --- |
| 13. 分量隔离 | Pending | 关闭 **Direct lights**，保持 **Diffuse IBL** 和 **Specular IBL** 开启。分别选择同名分量视图观察，再逐个关闭相应开关。各分量能单独归零，纯金属行的漫反射 IBL 为黑色。回到 Lit，三种照明皆关时测试球为黑，背景仍受独立开关控制。 |
| 14. 朝向与强度 | Pending | 在 Lit 中开启两种 IBL、背景，将 **Environment yaw (deg)** 从 0 调到 90，观察背景中亮区及球上反射的移动。固定相机方向滚轮缩放，背景远景方向稳定。将 **Environment intensity** 归零再恢复，环境照明和背景随之减弱再恢复。 |
| 15. 真实材质 | Pending | 运行 `"$app" --scene assets --view lit --ibl`。在固定相机下比较单独直接光、单独 IBL、两者合成，并切换法线贴图。水瓶的金属部分能反射摄影环境，法线贴图改变局部反射方向。关闭所有灯与 IBL 后，带 emissive 的材质仍显示其自发光输入。 |

## M5 方向光阴影

运行 `"$app" --scene pbr --ibl --shadow --shadow-filter hard --shadow-size 256`。在 **Directional shadows** 展开控制。低分辨率便于辨认过滤差异。[阴影模型与 bias](SHADOWS.md)

| 项目 | 状态 | 操作与预期 |
| --- | --- | --- |
| 16. 硬阴影与 PCF | Pending | 在 Lit 中查看球后接收板，开关 **Enable directional shadow**。板与球的位置不变，开启时出现投影。切换 **3 x 3 PCF** 并比较同一条边，再提高 **Shadow resolution**。PCF 平滑局部锯齿，更高分辨率使阴影 texel 变小。再勾选 **Single test sphere**，按 R，保持默认距离，在面板外按住右键水平向左拖约 150 个逻辑像素（yaw +45°）。观察球后上方的板面。接收板左边缘应从球左上方露出，缓慢环绕时可见板面应一直延伸到板边。反向环绕并轻滚缩放，再按 R，应返回原正面单球构图。 |
| 17. 深度图与 bias | Pending | 开启 **Preview shadow depth**，改变方向光的 **Ray direction**。能看到随光向变化的深度轮廓。关闭预览后恢复正常彩色场景。把 **Depth bias** 在接近 0 与较大值之间调节，观察贴面条纹或阴影贴合度，再恢复 0.001。 |
| 18. 其他光源 | Pending | 保持点光源或环境光开启，只关闭面板中 **Directional light** 的 **Enabled**，再切换阴影。比较同一块接收面或金属球，点光与环境贡献应保持稳定。打开方向光后投影重新可见。 |

## M6 实验与模型切换

在图形会话中运行以下命令。脚本为每个预设创建独立结果文件。采样时保持窗口可见。固定预热后只测量指定帧数。

```sh
results="$(mktemp -d)"
for preset in direct ibl shadow-hard shadow-pcf shadow-high; do
  "$app" --benchmark "$preset" --warmup 30 --samples 60 --output "$results/$preset.json"
done
"$app" --memory-check
```

| 项目 | 状态 | 操作与预期 |
| --- | --- | --- |
| 19. 实验输出 | Pending | 各预设窗口完成后退出。打开对应 JSON、CSV，核对 SHA、构建配置、设备、800×600 实际尺寸、预热数、采样数及有效样本。比较相邻预设的 `cpu_submit_ms`、`gpu_ms`、`wall_interval_ms` 及各自均值、中位数、p95。GPU 无有效样本时保存原始状态及计数。 |
| 20. 切换和恢复 | Pending | 查看 `--memory-check` 的模型字节、重叠用量和 `M6 memory assertions=… PASS`。另以普通 WaterBottle Lit 窗口在 Model 菜单来回切换，检查材质输入尺寸、取景、灯光和轮廓。程序内负例的执行结果与本人对窗口的观察分别记录。 |

## M7 可移动运行包

从仓库根目录安装到一个新的临时目录。这里故意同时使用中文、空格和新的工作目录。

```sh
parent="$(mktemp -d)"
dest="$parent/材质 实验室"
cmake --install "$repo/build/mac-release" --config Release --prefix "$dest"
(cd /tmp && "$dest/pbr_renderlab" --help)
(cd /tmp && "$dest/pbr_renderlab" --scene assets --view lit --ibl --shadow)
(cd /tmp && "$dest/pbr_renderlab" --scene pbr --shadow --smoke --frames 3 --capture "$parent/gallery.ppm")
```

| 项目 | 状态 | 操作与预期 |
| --- | --- | --- |
| 21. 离线资源与许可 | Pending | 检查可执行文件旁的 `assets/`，核对 Shader、WaterBottle、diagnostic、摄影环境和许可。外部工作目录中的 WaterBottle 能显示环境反射与直接光，可正常关闭。最后一条命令退出码为 0，并保存展示帧 `gallery.ppm`。 |
| 22. 整包移动 | Pending | 将整个安装目录移到另一个目录，从新位置再次启动程序并切换模型、视图和窗口尺寸。程序应能找到随包移动的资源，独立完成启动与退出。 |

验收时逐项填写结果、日期、设备及异常复现步骤。自动数值验证、截图与 CI 记录在各阶段验证文档中。[验证目录](validation) · [构建与安装](BUILD.md) · [运行包说明](RUN_PACKAGE.md)
