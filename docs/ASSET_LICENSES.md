# M2 模型来源与许可

## WaterBottle

Microsoft 制作的 WaterBottle 通过 Khronos glTF Sample Assets 收录，固定提交为 `e124e8d8d7330a5372bc2b4d00d39a4a9d7997ea`。上游模型记录列出 2017、Public、Microsoft（全部内容）及 CC0 1.0 Universal。CC0 允许复制、修改和再分发，也允许商业使用。仓库随附未经改动的 GLB、上游归属记录和 CC0 法律文本，三个文件均已对照该提交的 Git blob。构建时把整个目录复制到可执行文件旁的 `assets/models/WaterBottle/`。[模型归属](https://github.com/KhronosGroup/glTF-Sample-Assets/blob/e124e8d8d7330a5372bc2b4d00d39a4a9d7997ea/Models/WaterBottle/README.md) · [许可](https://creativecommons.org/publicdomain/zero/1.0/legalcode) · [固定版本模型](https://github.com/KhronosGroup/glTF-Sample-Assets/blob/e124e8d8d7330a5372bc2b4d00d39a4a9d7997ea/Models/WaterBottle/glTF-Binary/WaterBottle.glb)

| 随附文件 | SHA-256 |
| --- | --- |
| `WaterBottle.glb` | `b337e526fd6a162013c2984aeec163f5fbb4f717252724dfc3f3458bd51df94b` |
| `Upstream-README.md` | `4ddb88bb6b835ab1b658041f1c5391b5b2128be65725d1ef84b1e434d818eb1c` |
| `CC0-1.0.txt` | `a43fc2004d1e073f1107a1f6146664d08dae6cea93cb828742a4bec6da828e91` |

8,966,700 字节的 GLB 含一个 node、mesh、primitive 和 material，2,549 个源顶点，13,530 个索引，4,510 个三角形。4 张 2048 × 2048 PNG 分别用于 Base Color、Occlusion/Roughness/Metallic、Normal、Emissive。Metallic-Roughness 和 Occlusion 共用同一图像与采样器。原始 UV 有 80 个退化三角形。导入器为其隔离 82 个顶点，上传 2,631 个顶点，这些三角形使用几何法线。

## 工程测试资产

`assets/models/diagnostic/` 来自本工程的 Python 标准库生成器。几何、嵌套节点、矩阵、PNG 及小型灰阶 JPEG 均由脚本显式构造。重新生成并按字节对照可运行以下命令。[生成源码](../tools/generate_asset_fixtures.py)

```sh
python3 tools/generate_asset_fixtures.py --output build/m2-fixture-check
diff -rq assets/models/diagnostic build/m2-fixture-check
```

| 入口 | 资源及用途 |
| --- | --- |
| `diagnostic.gltf` / `.glb` | 外置版使用 `diagnostic.bin`、`channels.png` 和 `normal.png`。GLB 内嵌相同数据。2 个 primitive 各 4 顶点、2 个三角形，分属 2 种材质。两个节点共用这份 mesh。 |
| `varying.gltf` | `varying.bin`、`diagonal.png`。一个无索引三角形，在非均匀缩放下插值变化的法线与切线。 |
| `seam.gltf` / `.glb` | 外置版使用 `seam.bin`、`flat.png` 和 `gray.jpg`。镜像 UV 共享边的两面使用 32 位索引，导入后共享边的两个端点分别拆开。第二个 primitive 没有 UV、纹理或显式材质。 |

## M4 摄影 HDR 环境

Studio Small 09，作者 Sergej Majboroda，Poly Haven 发布，CC0 1.0。仓库保存上游 1K Radiance RGBE 文件的原始字节，1024×512，SHA-256 为 `e7cfda5f4e98e623db12b8bfd0184e048488e4855d9c83e2751fb44a32e80c45`。运行时从本地解码线性辐亮度，再逐面生成 GPU cubemap。打包时保留环境文件与许可。[资产页](https://polyhaven.com/a/studio_small_09) · [原始 HDR](https://dl.polyhaven.org/file/ph-assets/HDRIs/hdr/1k/studio_small_09_1k.hdr) · [Poly Haven 资产许可](https://polyhaven.com/license) · [随附许可](../assets/environments/CC0-1.0.txt)
