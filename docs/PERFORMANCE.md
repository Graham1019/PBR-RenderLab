# 固定展示实验与内存预算

五种预设使用相同的 25 个材质球与接收板、固定正视相机、默认方向光和前两盏点光、原始金属度和粗糙度阵列、EV 0、Reinhard、800×600 实际 framebuffer。直接光是基准；ibl 加入 Studio Small 09，后面三项均保留 IBL，分别开启 512² 硬阴影、512² 的 3×3 PCF 和 2048² 的 3×3 PCF。报告中的 parameters 记录相机、灯光布局、环境与材质参数，并给出驱动是否接受 interval 0 请求。GLFW 无法直接回读有效交换间隔。

```sh
app=./build/mac-release/bin/Release/pbr_renderlab
"$app" --benchmark direct --warmup 24 --samples 96 --output direct.json
python3 tests/run_benchmark_checks.py "$app" --output build/experiments/release
```

脚本每个进程只跑一个预设，轮换五种预设的顺序，做三次独立运行。每次输出同名 JSON/CSV，再检查二者数据、配置、独立统计与缺样率。均值、中位数和最近秩 P95 都只计算有效样本。预热期间完成编译、资源分配等一次性工作。窗口和输入不会改变固定条件。分辨率变化、最小化或过早关闭将使实验报错。

| 范围 | 计时边界 |
| --- | --- |
| CPU 提交耗时 | steady_clock 围住生产 shadow/HDR/presentation 的命令提交。query 管理、事件、UI、交换及结果写盘均在区间外。驱动在提交中引起的等待计在内。 |
| GPU 耗时 | 首选 GL_TIME_ELAPSED，必要时选择两个 GL_TIMESTAMP。只测所有渲染 pass 的总区间。查询实际精度，计数位数均为零时报告 unavailable。 |
| 墙钟帧间隔 | 相邻两次 drawable 帧起点的时间差，包含事件调度、命令提交与交换。 |

八槽 query ring 以至少三个 poll 时隙的延迟读取，先查 GL_QUERY_RESULT_AVAILABLE，再请求 64 位结果。所有槽未就绪时跳过该帧 GPU 计时，保留 CPU 数据。末尾最多追加 16 帧有限排空；未完成、环满或超出计数域的样本保留空值与状态。普通交互/数值验证继续运行 GL 检查，采样期间关闭逐帧 glGetError、debug 回调、ImGui、像素读回、截图与强制同步。[实现](../src/benchmark.cpp) · [规范](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_timer_query.txt) · [实机测量](validation/M6.md)

上传计划按 GPU 网格、纹理颜色域、sampler 组合与各 mip 大小计算逻辑字节。单资产纹理上限 512 MiB，新旧模型的几何和纹理在切换时合计上限 640 MiB。候选与旧模型同时存在以支持失败恢复，只有新上传和取景均成功才切换。成功上传后保留 GPU 网格、节点绘制矩阵以及 UI 使用的材质和图像元数据；CPU 解码图像、顶点和索引释放。驱动内部对象、静态 IBL/阴影/HDR 附件、解码器工作区和进程 RSS 分别计量。[上传计划与元数据](../src/asset_memory.cpp) · [真实切换夹具](../src/memory_smoke.cpp)

## T5 时域成本

时域场景采用 24 个不透明刚体，固定 800×600、正视相机和逐帧 1/60 s 的运动轨迹。Off、零抖动 Motion MRT 与完整 TAA 按同一轨迹各自完成渲染。以独立进程测量总绘制、场景、时域 resolve 和最后的显示映射，GPU 查询不嵌套。一次本机共享桌面测量记录 2304 帧，1797 个有效 GPU 值。完整 TAA 与 Off 的 GPU P50/P95 分别为 0.1990/0.3371 ms 和 0.1956/0.2632 ms。TAA 的 resolve 为 0.0448/0.0656 ms。显示映射短区间大量计数失效，逐轮数据与实际后台负载见记录。[T5 测量与命令](validation/temporal/T5-timings.md) · [图像质量对照](validation/temporal/QUALITY.md)
