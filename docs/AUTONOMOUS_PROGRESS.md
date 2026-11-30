# M3–M7 连续交付记录

2026-11-30 用户授权从已提交且验证状态明确的上一阶段继续开发，按阶段向同一集成分支正常推送，维护直接指向 main 的累计 Draft PR。用户保留合并与人工验收。原 M3 PR 保留独立。此次授权限 M3–M7；沿用资源所有权、版本锁定、历史回归和真实设备证据约定。

分支 `feat/m3-m7-autonomous` 从 M3 检查点 `59d8f15851b0d4d84646d9b21b701ab254aa090e` 建立。main 检查点 `c09c8153f847882857bbc3ec15831235e13f5305` 包含审核 M2 Head `c6c0037706bcf6fec523745663e302b64ecb58ad`。当前阶段 M7。最近经过完整 Mac Debug/Release 验证的源码为 M6 的 `b5942a9`。M5 源码 `c0d8896` 和证据提交 `ffa6be4` 的双平台 CI 均成功。M4 源码为 `8604864`，其文档与截图提交 `fa37d1e` 已通过双平台 CI。M3 源码 `38ce072` 与独立交付文档 Head `59d8f15` 对应。

| 阶段 | 实现 | 自动验证 | 用户人工验收 | 合并 |
| --- | --- | --- | --- | --- |
| M3 | 完成 | Mac 两配置各 6 CTest、29 GPU 进程，双平台 CI 成功 | Pending | Draft PR #4 |
| M4 | 完成 | Mac 两配置各 8 CTest、38 GPU 进程 | Pending | 未合并 |
| M5 | 完成 | Mac 两配置各 9 CTest、47 GPU 进程 | Pending | 未合并 |
| M6 | 完成 | 两配置各 12 CTest、47 历史 GPU；Release 另 16 个测量/资源进程，Debug 另 6 个 | Pending | 未合并 |
| M7 | 实现中 | 待运行 | Pending | 未合并 |

M1/M2 用户已报告分别完成八项和十项人工验收。Windows 真机 GPU 和系统上报的零尺寸 Mac framebuffer 仍待实测。GPU 窗口在主机串行运行。默认配置保留 M3 直接光，使用可选 IBL 入口验证新路径。恢复时先核对实际 HEAD、远端和工作区，接续当前阶段的下一项检查。

[M3 证据](validation/M3.md) · [独立 M3 PR](https://github.com/Graham1019/PBR-RenderLab/pull/4) · [M3 最终 CI](https://github.com/Graham1019/PBR-RenderLab/actions/runs/46421849518)

M4 采用摄影 HDR、一次性逐面逐 mip 卷积和相关 Smith LUT。阶段代码与后续画面记录分开提交。接续 M5 时先验证 depth-only map、方向光单项遮挡及视口恢复，再复跑累计套件。[M4 数值、图片与命令](validation/M4.md) · [累计 Draft PR #5](https://github.com/Graham1019/PBR-RenderLab/pull/5)

M5 深度图、PCF、其他光照隔离、移交所有权和四个反例均完成验证。M6 从固定 800×600、无读回采样开始，另行验证 WaterBottle 切换前后的逻辑存储与失败恢复。[M5 实测](validation/M5.md) · [M4 证据版本 CI](https://github.com/Graham1019/PBR-RenderLab/actions/runs/46424337508)

M6 正式实验 1440 个有效 GPU 区间，CPU 内存及切换预算另行验证。M7 从源码安装 Shader/资产/许可，下一步为仓库外安装、完整复核、最终双平台制品检查。[M6 数值与复现](validation/M6.md)
