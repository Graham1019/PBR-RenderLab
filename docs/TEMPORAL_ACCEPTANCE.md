# 时域扩展人工验收

## 原 T6 Mac 候选（用户已完成）

源码 `b2cd5080cac2dd3f89760c99278969c90d1ce293`，macOS arm64 Release ZIP SHA-256 为 `db457e2102c83d231fc2cc427dbc51fb091a488814e7fb201949dab412082507`。用户在 T6.1 交接时确认以下十项全部通过。独立运行包的 Temporal、PBR、WaterBottle、Triangle、Escape 退出、系统窗口关闭六个子项均为 PASS，未报告异常。[原候选冻结记录](validation/temporal/T6.md)

| 原验收项目 | 用户结果 |
| --- | --- |
| 1. 启动与构图 | PASS |
| 2. 三种 AA | PASS |
| 3. 速度和有效性 | PASS |
| 4. 连续相机 | PASS |
| 5. 遮挡与显露 | PASS |
| 6. 镜头突变 | PASS |
| 7. 线性历史与显示 | PASS |
| 8. 暂停、冻结和单步 | PASS |
| 9. 窗口与输入 | PASS |
| 10. 迁移与旧入口 | PASS |

## T6.1 新候选（2026-12-03 冻结时的操作清单）

将新 Mac ZIP 解压到仓库外含中文和空格的目录，用包内程序运行 `--version`，核对报告 F 节的冻结 SHA 和 Release 配置。记录系统、窗口尺寸和异常出现时的视图与相位。Windows 真机 GPU 单列待验。M3–M7 的 22 项历史验收沿用原表。[T6.1 报告](validation/temporal/T6.1.md) · [历史验收](USER_REGRESSION.md)

在时域工作树根目录把第一行换为实际解压位置。退出当前窗口后再切换场景。

```sh
app="/实际解压位置/PBR 中文 运行包/pbr_renderlab"
viewer() { python3 tools/with_gpu_lock.py --mode gpu -- "$app" "$@"; }
"$app" --version
viewer --scene temporal
```

| 项目 | 状态 | 操作与预期 |
| --- | --- | --- |
| 1. 启动与构图 | Pending | 打开 temporal，观察背板上的斜边、实体细柱、红色前景、旋转方块和两颗不同粗糙度的金属球。前景与方块随时间运动。 |
| 2. 三种 AA | Pending | 在 Temporal → Antialiasing 依次选 Off、Jitter only、TAA；勾选 Pause simulation 后比较静止斜边。Off 的取样位置固定，Jitter only 的边缘随相位改变，TAA 逐帧重建。记录哪种模式下仍可见闪烁或锐度损失。 |
| 3. 速度和有效性 | Pending | 取消暂停，选 Velocity (8 px)。有效静止表面应为中灰色，前景向右运动时红通道增强。切到 Validity，绿色表示该表面的运动和上一帧投影有效，红色表示无效。新显露表面的上一帧投影仍可能有效，因此可以为绿色。 |
| 4. 连续相机 | Pending | 选 History rejection，在视口内右拖、滚轮缩放，拖动 Continuous FOV；观察 History、Last reset。连续运动中仍有绿色接受区域，年龄继续推进。可勾选 Camera trajectory 重复观察。 |
| 5. 遮挡与显露 | Pending | 前景移过细柱时选 History rejection。切换可能重置历史，请等首帧之后再判断。稳定表面应出现接受绿，新显露边缘可因上一帧深度不匹配出现红色。琥珀色表示运动或查找坐标无效，蓝色表示首次绘制或历史重置。记录可见拖尾。 |
| 6. 镜头突变 | Pending | 在 Lit + TAA 的 History rejection 预览冻结后点击 Camera cut。观察首帧重置蓝色、Last reset 和面板绘制相位 1/8，按一次 N 后应为 2/8，继续等候时相位保持。用 Cut to alternate FOV 和 R 复核显式重置。 |
| 7. 线性历史与显示 | Pending | 用 `viewer --scene pbr --taa` 启动。分别从 48° 和 75° 切入 Single test sphere，在同一窗口尺寸比较取景，再按 R，单球大小和接收板构图应一致。横窗、竖窗各试一次。改变 EV 或显示映射时年龄持续，修改 Roughness、History weight 或 Clamp history to 3x3 RGB 后检查对应重置原因。 |
| 8. 暂停、冻结和单步 | Pending | 在 temporal 勾选 Pause simulation，观察时刻固定、Lit + TAA 相位继续推进。取消暂停，依次选 Lit、Base Color、Direct Diffuse，每次按空格冻结后在视口右拖。UI 应响应，场景画面保持。按一次 N 仅绘制一帧，时刻前进 1/60 秒，等候时画面再次保持。按空格恢复连续绘制。 |
| 9. 窗口与输入 | Pending | 改成窄窗及宽窗，最小化再恢复。观察历史恢复和画面比例。操作 ImGui 滑块时相机保持当前位置，移出面板后右拖正常；切换窗口再返回时不会延续旧拖动。记录系统实际报告的 framebuffer 尺寸。 |
| 10. 迁移与旧入口 | Pending | 从其他工作目录依次启动新包的 temporal、pbr、assets（WaterBottle）、triangle，检查场景和资源已显示。分别用 Escape 和系统关闭按钮退出，记录四个入口与两种退出结果。 |


## T6.1 R3 人工结果与候选身份（2026-12-07）

Graham 在 Apple M5 Pro 上报告 P01–P12 全部通过，无额外异常。R3 已将这 12 项结果关联到源码 `8fa0b28123833f0422962b79aad490cd081a81d8` 的 macOS arm64 Release ZIP。上方十组 Pending 保留冻结日的历史快照；本次逐项结果及身份依据见 R3 报告。独立机器复审另发现 R2 的预算失败期间切镜恢复缺陷，合并与发布 HOLD。[12 项结果、身份和独立复审](validation/temporal/T6.1-R3.md)

## T6.2 · Graham 的 Mac 补验

T6.1 的 P01–P12 已由 Graham 在旧 Mac 包上完成，12/12 PASS。T6.2 的生产改动仅涉及分配失败时的切镜重置。下列四组针对本次冻结的 macOS arm64 Release 包，当前 0/4，全部 **Pending**。

从本机终端执行下列命令。解压目录由系统新建，后续各项使用同一份程序。保留该终端以便复用变量。

```sh
dir='/Users/grahm/Documents/ChatGPT/PBR_renderlab/out/temporal-worktree/build/t62/dee0c19aa247'
archive="$dir/PBR-RenderLab-T6.2-macos-arm64.zip"
shasum -a 256 "$archive"
dest=$(mktemp -d '/private/tmp/PBR T6.2 人工验收.XXXXXX')
(cd "$dest" && /usr/bin/unzip -q "$archive")
viewer="$dest/pbr_renderlab"
"$viewer" --version
```

| 项目 | 操作与 PASS 判据 |
| --- | --- |
| T01　身份 | 整包 SHA-256 应为 `e2198aed6af4362e1e3efd3aa46a63b404184d5e41e801338b84f11533fbdeac`。版本应逐行显示 `source_sha=dee0c19aa24711b148c4c58e1834b6c3b35d77cb`、`build_config=Release`。 |
| T02　超预算期间切镜 | 执行下方时域命令。在 2× Retina 将内容区调到 640×400（framebuffer 1280×800），待历史累积后用空格冻结。在 **History rejection** 预览中，放大至内容区 1280×800（framebuffer 2560×1600），确认错误面板列出预算和保留的 1280×800 目标。此时点一次 **Camera cut**，直接还原至原尺寸。错误面板消失，首帧场景区域全蓝，面板显示 **camera cut、1/8**，等候时持续持帧。按 N 一次，相位变为 **2/8**，可见绿色接受区域。 |
| T03　正常切镜、切换与累积 | 恢复正常尺寸，在冻结状态再点一次 **Camera cut**。应看到全蓝及 1/8，N 单步后为 2/8。切至 Color，依次选 Off、Jitter only、TAA。Off 显示无采样相位，Jitter only 有抖动相位，回到 TAA 后解除冻结，历史帧数继续增加，采样按八相循环。 |
| T04　基础场景与退出 | 关闭 Temporal 后，依次执行下方三个启动命令。PBR 展厅显示材质、环境与阴影；Assets 的 Lit 视图显示 WaterBottle；Triangle 显示基础三角形。用 Escape 及系统关闭按钮各至少退出一次，确认回到终端且退出码为 0。 |

```sh
"$viewer" --scene temporal --taa --still --motion-view rejection
"$viewer" --scene pbr --ibl --shadow --taa
"$viewer" --scene assets --view lit --taa
"$viewer" --scene triangle
```

T02 检查的是**沿用原附件**的恢复路径。直接还原窗口大小；若逐步拖动产生了中间可分配尺寸、终端再次打印 `HDR …` 或面板显示 `drawable / attachment layout`，请重做该项。可用系统窗口的缩放／还原，或使用下方终端辅助一次设定尺寸。两个角度相差 47°，真实读回数值见 [T6.2 验证报告](validation/temporal/T6.2.md)。

对需要精确设定尺寸的 Retina 窗口，可从同一终端重新启动。辅助命令只改窗口外框；在程序刚启动、默认内容区高度为 700 pt 时记录标题栏高度。macOS 若提示辅助功能权限，按本机设置选择是否使用此方法。切镜、冻结、单步和画面判断仍由 Graham 完成。

```sh
"$viewer" --scene temporal --taa --still --motion-view rejection &
pbr_pid=$!
# 待 Temporal 窗口完整出现后执行
frame_h=$(osascript -e "tell application \"System Events\" to get item 2 of (size of window 1 of (first application process whose unix id is $pbr_pid))")
pbr_chrome=$((frame_h - 700))
pbr_size() {
  osascript -e "tell application \"System Events\" to set size of window 1 of (first application process whose unix id is $pbr_pid) to {$1, $(($2 + pbr_chrome))}"
}
pbr_size 640 400
# 累积、冻结后执行
pbr_size 1280 800
# 观察错误面板，在应用中点击 Camera cut 后执行
pbr_size 640 400
```

反馈时记录 T01–T04 各自的 PASS / FAIL、设备及异常时的 framebuffer、Last reset 和相位。Windows 物理 GPU 验收或对该包的 Owner Waiver 单列于发布条件。
