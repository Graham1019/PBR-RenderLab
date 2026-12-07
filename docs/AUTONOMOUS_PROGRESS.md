# M3–M7 连续交付记录

2026-11-30 用户授权从已提交且验证状态明确的上一阶段继续开发，按阶段向同一集成分支正常推送，维护直接指向 main 的累计 Draft PR。用户保留合并与人工验收。原 M3 PR 保留独立。此次授权限 M3–M7；沿用资源所有权、版本锁定、历史回归和真实设备证据约定。

分支 `feat/m3-m7-autonomous` 从 M3 检查点 `59d8f15851b0d4d84646d9b21b701ab254aa090e` 建立。main 检查点 `c09c8153f847882857bbc3ec15831235e13f5305` 包含审核 M2 Head `c6c0037706bcf6fec523745663e302b64ecb58ad`。M7 功能范围已冻结。最近经过完整 Mac Debug/Release、GPU、最低 CMake、sanitizer 和仓库外运行包复核的源码为 `452ede528651ec7c1653b2595598288bcfa59fb5`。M6 源码 `b5942a9`、数据提交 `7386456` 分列。M5 源码 `c0d8896` 和证据提交 `ffa6be4` 的双平台 CI 均成功。M4 源码为 `8604864`，其文档与截图提交 `fa37d1e` 已通过双平台 CI。M3 源码 `38ce072` 与独立交付文档 Head `59d8f15` 对应。

## 2026-12-01 相机裁剪修复

本轮从已审查的 `efde7a821995ccb0381a2faf62bd241ffaaed651` 继续，起点工作区干净，本地、远端累计分支和 Draft PR #5 的 head 一致。修复提交为 `6cc3cf50c66249ce670d04605fdcdc894cad586a`。后续证据提交仅更新 Markdown、读回摘录及四张实机截图。累计分支为 `feat/m3-m7-autonomous`，#5 指向 main，保持 Draft，自动合并关闭。M3 独立 PR #4 单独保留。[累计 PR 和最终 Head](https://github.com/Graham1019/PBR-RenderLab/pull/5)

单球的构图半径曾同时限制远平面。修复使相机裁剪范围覆盖接收板，保留原轨道中心和默认距离。Mac 实机在 +45° 和反向拉近两个姿态复现旧远面切掉板内像素；修复后相同像素的深度及线性 HDR 均通过。两配置各通过 14/14 CTest、49 个画面回归进程及另 1 个模型切换进程。默认阴影阵列修复前后的完整后缓冲 RGB 字节一致。实测源码已通过 macOS Debug 与 Windows MSVC Release CI。Windows 真机 GPU 为 **Not run**，22 项用户验收仍为 **Pending**。本轮未重采性能数据。[复现、命令与截图](validation/CameraReceiver.md) · [源码 CI](https://github.com/Graham1019/PBR-RenderLab/actions/runs/46672360514) · [用户复验第 16 项](USER_REGRESSION.md)

## M3–M7 阶段记录

| 阶段 | 实现 | 自动验证 | 用户人工验收 | 合并 |
| --- | --- | --- | --- | --- |
| M3 | 完成 | Mac 两配置各 6 CTest、29 GPU 进程，双平台 CI 成功 | Pending | Draft PR #4 |
| M4 | 完成 | Mac 两配置各 8 CTest、38 GPU 进程 | Pending | 未合并 |
| M5 | 完成 | Mac 两配置各 9 CTest、47 GPU 进程 | Pending | 未合并 |
| M6 | 完成 | 两配置各 12 CTest、47 历史 GPU；Release 另 16 个测量/资源进程，Debug 另 6 个 | Pending | 未合并 |
| M7 | 冻结 | Mac 两配置各 13 CTest；53/63 个 GPU 进程；Release 解压包另 4 个窗口。Windows CI 构建/CPU/安装/制品通过 | Pending | 累计 Draft PR #5 |

M1/M2 用户已报告分别完成八项和十项人工验收。Windows 真机 GPU 和系统上报的零尺寸 Mac framebuffer 仍待实测。GPU 窗口在主机串行运行。默认配置保留 M3 直接光，使用可选 IBL 入口验证新路径。恢复时先核对实际 HEAD、远端和 PR 的 Checks；用户验收从有序清单第一项开始。

[M3 证据](validation/M3.md) · [独立 M3 PR](https://github.com/Graham1019/PBR-RenderLab/pull/4) · [M3 最终 CI](https://github.com/Graham1019/PBR-RenderLab/actions/runs/46421849518)

M4 采用摄影 HDR、一次性逐面逐 mip 卷积和相关 Smith LUT。阶段代码与后续画面记录分开提交。接续 M5 时先验证 depth-only map、方向光单项遮挡及视口恢复，再复跑累计套件。[M4 数值、图片与命令](validation/M4.md) · [累计 Draft PR #5](https://github.com/Graham1019/PBR-RenderLab/pull/5)

M5 深度图、PCF、其他光照隔离、移交所有权和四个反例均完成验证。M6 从固定 800×600、无读回采样开始，另行验证 WaterBottle 切换前后的逻辑存储与失败恢复。[M5 实测](validation/M5.md) · [M4 证据版本 CI](https://github.com/Graham1019/PBR-RenderLab/actions/runs/46424337508)

M6 正式实验 1440 个有效 GPU 区间，CPU 内存及切换预算另行验证。M7 从源码安装 Shader/资产/许可，下一步为仓库外安装、完整复核、最终双平台制品检查。[M6 数值与复现](validation/M6.md)

## 最终交接

| 阶段 | 功能源码 | 后续证据提交或位置 |
| --- | --- | --- |
| M3 | `38ce072` | 独立 PR #4 的 `59d8f15`，保留原始验收范围 |
| M4 | `8604864` | `fa37d1e`，仅文档与两张 JPEG |
| M5 | `c0d8896` | `ffa6be4`，仅文档与三张 JPEG |
| M6 | `b5942a9` | `7386456`，仅文档与逐帧 CSV 压缩文件 |
| M7 | `452ede5` | 后续证据提交提供 M7.md，最终 Head、对应 ZIP 与 CI 结果登记于累计 PR 正文 |

M7 最终修正自定义 RGBE 截断检测。M6 另已修正 M4 环境直接光控件与灯光折叠面板重复的 ImGui ID；M4 的原始场景数据仍可独立复现。M3 的 BRDF、HDR 及边界公式继续使用。M2-R3 已测量并减少模型载入后的 CPU 驻留，受控预算覆盖切换重叠；M0-R3 已将逐帧错误检查、同步读回和计时运行分开。

本地测试及运行包步骤完成，Windows 打包制品可查。托管 macOS arm64 曾发生 runner 容量不足；M4 初次作业未执行，随后的同源码证据 Head 已通过。以最终 Head 的 Checks 判定最终 CI。最终评审从 [M7 复核和安装证据](validation/M7.md)、[22 项人工回归](USER_REGRESSION.md) 进入。全部代码停在累计 Draft，用户保留 main 的合并决定。[累计 Draft 与最终登记](https://github.com/Graham1019/PBR-RenderLab/pull/5)

## T0–T6 时域开发线（2026-12-02）

本线从已经合并 #5 的 main `e2bcbaa852ac703f456ada0c71b596d4c489ee17` 建立。#5 head `9b63354b1119b0151906f29338e511f61ba654f7` 与该 main 树均为 `fbe28cfb69d70093776798d33257250e8e67b102`，接收板修复在两者历史中。原工作树干净且保留在前置分支。时域开发采用独立工作树、构建和资产目录。旧阶段人工项沿用原记录。

**T0** 加入真实 HDR temporal 场景和双锁启动器。Mac Debug 基线 CTest 14/14。PBR+IBL+shadow、WaterBottle、orbit/zoom 接收板、resize/最小化/恢复、系统关闭共六个独立设备进程均成功。接收板两姿态各 9 条断言；WaterBottle 前景 390591 像素、HDR 峰值 8.86878。新场景另起一进程渲染 4 帧，实际窗口 1200×700、帧缓冲 2400×1400。Apple M5 Pro，macOS 26.7.3 (25G342)，Apple clang 21，CMake 4.4.3，OpenGL 4.1 Metal 90.5，GLSL 4.10。独立构建用 SHA-256 核对原归档后重新解压 GLFW、ImGui、GLM，版本见 DEPENDENCIES.md。未观测到零尺寸帧缓冲。CLI 入口 `--scene temporal`，照明和阴影共享 PbrScene 实例。后续门槛为真实非抖动运动向量的数值读回。[采样契约](TEMPORAL.md) · [T0 窗口截图（等比缩小）](validation/temporal/T0.jpg)

**T1** 从 T0 `85cebeb32b3ed43a51b98bf75265f267b0f6369d` 接续。刚体模型按实例 ID 双缓冲，颜色和阴影共用同一时刻的姿态。场景与相机在完整帧后提交，烟雾测试固定步长 1/60 秒。独立 GPU 夹具测得横移 (+0.0625,−0.03125) UV/帧，静止 (0,0)，dolly 的当前/预期旧深度分别为 4/5 m。临时反号 shader 在 rigid x UV 数值断言返回 1；正常进程返回 0。Mac Debug 开启轨迹与速度预览的普通窗口 16 帧通过；旧 PBR+IBL+shadow 截图与冻结基线逐字节一致。目标大小为 32/40 B/px（16F/32F HDR）。入口为 `tests/run_temporal_checks.py`，下一阶段加入 canonical 历史、相位和 resolve。[真实浮点读回](validation/temporal/T1-readback.txt)

**T2** 从 T1 `9dcab29` 接续。8 相 Halton 移动栅格、静止表面的速度仍为零。颜色在 canonical 网格重建，独立 HDR 与 raw 深度各自双缓冲，整套 53/77 B/px，候选一次性交换。曝光位于 resolve 之后。Mac Debug 驱动在两相的线性斜坡均重建到 24，100000 HDR 经历史保持，输入 5→9 且历史占比 .75 时实际输出 6，显式 reset 后输出当前值 2。普通 PBR 和 WaterBottle Lit 两条路径各运行 8 帧；静态 temporal 的 off、jitter-only 和 taa 在 480×320 各运行 16 帧并从窗口保存 PPM。下一阶段把上一 raw 深度用于遮挡判断。[设备读回](validation/temporal/T2-readback.txt)

**T3** 从 T2 `0f47c56` 接续。resolve 从同一个 raw 几何样本重投影旧 raw 深度，以 expected previous view depth 对照 nearest 深度。R8 记录首帧、背景、无效投影、深度不符、接受。试验相机前移时当前/上帧深度 4/5 m，像素接受；遮挡物移开时深度从 2 到 4 m，像素拒绝。禁用 depth、漏掉 jitter compensation 分别在对应 R8 数值断言失败。320×200 动态轨迹 24 帧，除首帧和切镜帧，所有帧有接受像素；第 2 帧接受 8055，深度拒绝 1317，第 13 帧切镜后 64000 个像素全用当前颜色。生产帧循环允许连续 FOV、轨道和滚轮变化。下一阶段测量邻域约束及独立空间参考。[读回和负例](validation/temporal/T3-readback.txt) · [拒绝原因图](validation/temporal/T3-rejection.png)

**T4** 实测源码 `2ff73aede08008819f96d8408b8bfdab7618c180`。线性 RGB 3×3 约束、边缘边界、零范围和 HDR 常量通过实际附件检查。Apple M5 Pro 的 Debug 程序采集 8×32 帧；4×4 box 参考逐场景时刻独立渲染。斜边 MAE .08002→.05721，细栏 MAE .10037→.07232；细栏时域误差和尖锐高光误差上升。原始文件清单、命令和逐帧数据保留在工作树 build/t4/quality。下一阶段验证生命周期与独占分轮计时。[质量实验及真实对照图](validation/temporal/QUALITY.md)

**T5** 计时源码 `91de5cb7287c06374664e27ac5607249eadacaff`。真实 AppKit 窗口在瘦窗、最小化恢复、失去／恢复焦点后通过 Escape 和系统关闭；可绘制帧冻结期间 age、场景时间和相位保持，N 恰好推进一个 1/60 s 步长。相同滚轮在 ImGui 上保持距离 11.5206，在视口使距离变为 10.0156。真实 UI 编辑 EV 0→−3.29、Clamp 0→1 均保留历史；法线贴图、diffuse IBL 和模型（2631→8 个顶点）分别触发失效并恢复。GPU 的 11 项资源检查覆盖七个纹理、三个 FBO、深度所有权、整数预算、零尺寸和故意损坏的第二个 shader 程序。原生 macOS 仍未报告零尺寸，代码路径有独立测试。Debug / Release 的 16 项 CPU 测试通过。后续修正跨零尺寸恢复宽高比、停用轨迹时相位跟踪、分配失败 GL 错误清理和提前关闭序列的检查。完整计时在独占锁下分轮，各区间分别独立采样。[人工验收](TEMPORAL_ACCEPTANCE.md)

T5 分配失败复核将 R8 候选的最后一次 glTexImage2D 定向转发为非法 target，实际驱动产生 0x500。日志含错误码，旧目标收到并读回 7，候选的 3 FBO 和纹理均释放，错误队列清空后继续 resolve；T5 资源断言合计 15 项。独占双锁下完成桌面负载组 24 进程、2304 帧。采样前其他桌面活动对应 GPU 利用率 16%；分项显示 pass 有大量无效读数，独立分轮结果不可相加。[资源实际读回](validation/temporal/T5-resource.txt)

**T6** 冻结源码 `b2cd5080cac2dd3f89760c99278969c90d1ce293`。本机 Debug 和 Release 各 16/16 CTest、57 个 GPU／窗口／内存进程通过。Release 重新采集了全部 256 个质量参考与对照帧，三项微小浮点差异均低于报告显示精度。macOS arm64、Windows MSVC x64 Release 两个包均有逐文件清单并嵌入同一冻结源码；Mac ZIP 在仓库外中文空格目录从四个代表入口成功启动。Windows 真机 GPU、原生零尺寸和安静桌面补测仍待实测，十项时域人工验收均 Pending。阶段检查点依次为 T0 `85cebeb`、T1 `9dcab29`、T2 `0f47c56`、T3 `3d20811`、T4 `2ff73ae`、T5 `91de5cb`／`05524a5`／`c8188d7`、T6 `b2cd508`。源码之后的证据提交和最新 CI 登记在 Draft PR。下一步由用户打开运行包并填写十项实际体验。[冻结、SHA、平台与复现](validation/temporal/T6.md) · [T5 原始计时](validation/temporal/T5-timings.md) · [Draft PR #6](https://github.com/Graham1019/PBR-RenderLab/pull/6)

## T6.1 审查修复与候选（2026-12-03）

本轮 fetch 后确认 main 为 `e2bcbaa`，原 Draft PR #6 head 为 `89d1f40`。在原功能分支修复 4 项 P2 和 2 项 P3，最终运行源码冻结于 `8fa0b28123833f0422962b79aad490cd081a81d8`。Mac Debug、Release 各通过 17 项 CTest、61 个图形／窗口／内存进程；640 个质量图像与原候选逐字节相同。冻结 PR CI 的 macOS Debug 和 Windows MSVC Release 均通过，两个新 Release ZIP 已核对来源、逐文件清单、整包 SHA-256 和迁移运行。Windows 四场景使用 llvmpipe，真机 GPU 待验。[六项修复、提交与制品](validation/temporal/T6.1.md)

原 `b2cd508` Mac 候选十项人工验收和独立包六个子项均由用户确认 PASS。新候选十项均 Pending。合并状态 HOLD，等待独立复审与新候选验收。[人工记录](TEMPORAL_ACCEPTANCE.md) · [Draft PR #6](https://github.com/Graham1019/PBR-RenderLab/pull/6)


## T6.1 R3 独立复审（2026-12-07）

远端 main `e2bcbaa`、PR #6 head `ddd9483`，冻结源码 `8fa0b28` 到 head 仅有六个文档或验证数据文件变化。两份冻结 ZIP 的 SHA-256 和清单复核通过，Mac 验收进程的历史映像与解压包相符，Graham 的 12/12 PASS 已归属该候选。head 的 PR 与 push 共四个 CI 作业通过。另在 Apple M5 Pro 的真实预算失败路径发现未关闭的 R2 / P2，切镜后恢复首帧接受 87,753 个旧历史像素。源码复审五项通过、一项失败，合并与发布 HOLD；Windows 真机 GPU 待验。封版方案、最小修复及重新冻结条件见报告。[R3 完整复审](validation/temporal/T6.1-R3.md)

## T6.2 R2 修复与候选冻结（2026-12-07）

PR #6 的起始 head 为 `ddd9483`，base 为 `main`（`e2bcbaa`）。R3 留存文件已原样归档。冻结源码 `dee0c19aa24711b148c4c58e1834b6c3b35d77cb` 在 M5 Pro 上将预算失败中切镜的恢复首帧从接受 87,753 像素、6/8 改为接受 0 像素、1/8；后一帧恢复累积。B01–B08、定向独立 R4、两平台 Release 包身份及冻结源码 PR CI 均通过。T6.1 的人工 12/12 保留为旧包结果。Graham 的 T6.2 补验 T01–T04 和 Windows 真机 GPU／Owner Waiver 待完成，合并及发布保持 HOLD。[T6.2 交付报告](validation/temporal/T6.2.md) · [人工补验](TEMPORAL_ACCEPTANCE.md#t62--graham-的-mac-补验)
