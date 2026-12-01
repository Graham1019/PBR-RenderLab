# 时域扩展人工验收

以下十项由用户在自己的桌面上操作并填写结果。建议记录设备、`--version`、使用的窗口尺寸及异常出现时的预览模式和相位。M3–M7 的 22 项历史验收继续使用原有清单。Windows 真机 GPU 的本轮状态为 Not run。[历史验收](USER_REGRESSION.md) · [自动质量对照](validation/temporal/QUALITY.md)

在 Mac 工作树根目录定义启动命令，退出当前窗口后再切换至另一场景。解压包可将 `app` 改为包内可执行文件的绝对路径。

```sh
app="$PWD/build/mac-release/bin/Release/pbr_renderlab"
viewer() { python3 tools/with_gpu_lock.py --mode gpu -- "$app" "$@"; }
viewer --scene temporal
```

| 项目 | 状态 | 操作与预期 |
| --- | --- | --- |
| 1. 启动与构图 | Pending | 打开 temporal，观察背板上的斜边、实体细柱、红色前景、旋转方块和两颗不同粗糙度的金属球。前景与方块随时间运动。 |
| 2. 三种 AA | Pending | 在 Temporal → Antialiasing 依次选 Off、Jitter only、TAA；勾选 Pause simulation 后比较静止斜边。Off 的取样位置固定，Jitter only 的边缘随相位改变，TAA 逐帧重建。记录哪种模式下仍可见闪烁或锐度损失。 |
| 3. 速度和有效性 | Pending | 取消暂停，从 Preview 选 Velocity (8 px)，再选 Validity。静止有效表面呈灰色，前景向右运动时红通道上升；首次、背景或上一帧不可见表面呈无效色。 |
| 4. 连续相机 | Pending | 选 History rejection，在视口内右拖、滚轮缩放，拖动 Continuous FOV；观察 History、Last reset。连续运动中仍有绿色接受区域，年龄继续推进。可勾选 Camera trajectory 重复观察。 |
| 5. 遮挡与显露 | Pending | 从正面观看红色前景移过细柱；在 Color 与 History rejection 间切换，等待切换后的首帧。显露边缘可见深度拒绝，远离边界的稳定区域仍接受。记录可见拖尾。 |
| 6. 镜头突变 | Pending | 在 Rejection 预览按 Camera cut、Cut to alternate FOV 或 R。切镜时年龄重新开始，Last reset 更新，整帧拒绝后重新建立可用区域。若首帧过快，冻结后在面板点击切镜按钮观察。 |
| 7. 线性历史与显示 | Pending | 退出后用 `viewer --scene pbr --taa`，选 Single test sphere。改变 EV 或显示映射，亮度立即变化，history 持续。改变 Roughness、History weight 或 Clamp history to 3x3 RGB 时，历史重新开始且显示对应原因。 |
| 8. 暂停、冻结和单步 | Pending | 回到 temporal。Pause simulation 固定场景时刻，相位仍推进；取消暂停后按空格冻结，等待时刻和年龄固定，再按 N 一次。单步推进 1/60 秒且只增加一个渲染样本，空格恢复播放。 |
| 9. 窗口与输入 | Pending | 改成窄窗及宽窗，最小化再恢复。观察历史恢复和画面比例。操作 ImGui 滑块时相机保持当前位置，移出面板后右拖正常；切换窗口再返回时不会延续旧拖动。记录系统实际报告的 framebuffer 尺寸。 |
| 10. 迁移与旧入口 | Pending | 解压完整运行包到带空格或中文的目录，从另一工作目录以绝对路径运行 temporal、pbr、assets、triangle。确认包内资源可加载，Escape 与系统关闭按钮均能退出。 |
