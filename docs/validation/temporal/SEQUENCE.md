# 读取时域诊断序列

在启用序列采集的固定时间线上，每个成功的帧在 `frames.ndjson` 中占一行。文件名相对于该目录。读回发生于该帧场景／resolve 绘制完成、历史交换之前。输入来自真实 GL 纹理，捕获在曝光、显示映射、sRGB 与 ImGui 之前。同步读回和文件写入均会影响帧耗时，采集运行只用于质量诊断。[读回实现](../../../src/temporal_capture.cpp)

| 文件或字段 | 含义 |
| --- | --- |
| `color` | 三通道线性浮点 PFM。TAA 使用 canonical resolve 结果，Off 使用零抖动场景采样，Jitter Only 使用本相位 raw 场景采样。 |
| `depth` | 单通道 PFM，内容始终来自本帧 raw 栅格的 R32F 线性深度。单位为观察空间米，背景为 0。 |
| `reason` | Resolve 的 R8 输出，P5 PGM 中的字节原样保存。0 接受、1 首帧／整帧失效、2 当前背景、3 投影／边界／几何或数值无效、4 上一帧深度不符。 |
| `index`、`scene_time` | 本次采集的帧号及模拟时间（秒）。同时记录 `phase`、`history_age`、`jitter_uv`、`aa_mode`、`clip` 与 `reset_reason`。 |
| `width`、`height`、`hdr_format` | 实际 framebuffer 尺寸和当前 HDR 附件格式。PFM 导出统一使用 IEEE 754 binary32。 |
| `peak`、`total` | 导出图像的最大线性通道值和像素总数。采集遇到非有限颜色、非有限或负线性深度会报错。 |
| `accepted`、`rejected`、`reason_counts` | 在实际 reason 纹理上逐像素统计。最后一项按字节十进制字符串列出有出现的类别。未运行 resolve 的帧用 JSON null 表示 reason 文件及其统计量。 |
| `source_sha`、`build_config` | 本次二进制嵌入的源码标识与构建配置。 |

PFM 的前三行依次为 `PF`（RGB）或 `Pf`（深度）、宽高、`-1.0`。紧随其后的像素从**底行**开始，由左至右，均为小端 32 位浮点。每个 RGB 像素按 R、G、B 排列。PGM 遵循 Netpbm 的**顶行**优先约定，最大值 255。将两者送入同一图像库时，只在行序转换处翻转一次。速度与抖动的 Y 方向仍取向上为正。

在不同模式间按场景时间、相机轨迹和尺寸配对。4× 线性尺寸的 Off 参考帧在同一时刻绘制，每个低分辨率像素用对应 4×4 线性 HDR 样本做 box 平均，不跨时间平均。计算遮挡误差时，先区分 depth 的 raw 网格与 resolve 颜色的 canonical 网格。拒绝计数包含天空和有效视口外等原因，检查移动物体时应同时查看该区域的 reason 图。[坐标与取样域](../../TEMPORAL.md)
