# 依赖与生成记录

M0 从上游发布标签解析出 commit，再将源码归档 URL 固定到完整 commit。三个构建依赖由 CMake FetchContent 获取，并在解包前校验 SHA-256。GLAD 的 C 源码、头文件和许可随仓库提交。版本选择与归档校验值见 [cmake/Dependencies.cmake](../cmake/Dependencies.cmake)。

| 组件 | 标签 | commit | M0 用途 | 许可与原始文件 |
| --- | --- | --- | --- | --- |
| GLFW | 3.4 | [`7b6aead9fb88b3623e3b3725ebb42670cbe4c579`](https://github.com/glfw/glfw/tree/7b6aead9fb88b3623e3b3725ebb42670cbe4c579) | 窗口、上下文、事件和 GL 函数地址 | [zlib/libpng](https://github.com/glfw/glfw/blob/7b6aead9fb88b3623e3b3725ebb42670cbe4c579/LICENSE.md) |
| GLM | 1.0.1 | [`0af55ccecd98d4e5a8d1fad7de25ba429d60e863`](https://github.com/g-truc/glm/tree/0af55ccecd98d4e5a8d1fad7de25ba429d60e863) | 顶点数据中的向量，按 header-only 使用 | [Happy Bunny 或 MIT](https://github.com/g-truc/glm/blob/0af55ccecd98d4e5a8d1fad7de25ba429d60e863/copying.txt) |
| Dear ImGui | v1.92.5 | [`6d910d5487d11ca567b61c7824b0c78c569d62f0`](https://github.com/ocornut/imgui/tree/6d910d5487d11ca567b61c7824b0c78c569d62f0) | 核心库及 GLFW、OpenGL3 后端，绘制诊断面板 | [MIT](https://github.com/ocornut/imgui/blob/6d910d5487d11ca567b61c7824b0c78c569d62f0/LICENSE.txt) |
| GLAD 生成器 | v2.0.8 | [`73db193f853e2ee079bf3ca8a64aa2eaf6459043`](https://github.com/Dav1dde/glad/tree/73db193f853e2ee079bf3ca8a64aa2eaf6459043) | 一次性生成 C 加载器，构建时直接编译生成物 | [生成器与 Khronos 输入许可](https://github.com/Dav1dde/glad/blob/73db193f853e2ee079bf3ca8a64aa2eaf6459043/LICENSE) |

可用 `git ls-remote --tags <上游 Git URL> 'refs/tags/<标签>' 'refs/tags/<标签>^{}'` 复核。GLFW 的 3.4 为附注标签，上表使用其剥离后的 commit。离线配置支持显式指定与上述提交一致的已解包源码目录，路径和配置方式见[构建说明](BUILD.md)。设置 `FETCHCONTENT_SOURCE_DIR_*` 后，调用者负责核对源码来源与版本。

## 复现 GLAD

从仓库根目录执行以下命令。这里使用 Python 3.9、Jinja2 3.1.6 和 MarkupSafe 3.0.3。所有操作均在临时构建目录内完成，最后比较生成结果。

```sh
mkdir -p build/glad-repro/source
curl -fL https://codeload.github.com/Dav1dde/glad/tar.gz/73db193f853e2ee079bf3ca8a64aa2eaf6459043 \
  -o build/glad-repro/generator.tar.gz
echo '33dbeae44d8315ece57e14eba4b1b4a02ac5406d1c4f49cd20048c91522a6b9a  build/glad-repro/generator.tar.gz' | shasum -a 256 -c -
tar -xzf build/glad-repro/generator.tar.gz -C build/glad-repro/source --strip-components=1
python3 -m venv build/glad-repro/venv
build/glad-repro/venv/bin/python -m pip install Jinja2==3.1.6 MarkupSafe==3.0.3
PYTHONPATH=build/glad-repro/source build/glad-repro/venv/bin/python -m glad \
  --reproducible --api gl:core=4.1 --extensions GL_KHR_debug,GL_ARB_debug_output \
  --out-path build/glad-repro/output c
diff -ru third_party/glad/include build/glad-repro/output/include
diff -ru third_party/glad/src build/glad-repro/output/src
```

`--reproducible` 使用该提交内的 Khronos XML 和平台头文件。两个扩展仅供运行时选择调试回调。加载器通过 GLFW 提供的地址查询函数初始化。ImGui 的 OpenGL3 后端保留该发布版自带的私有加载器。

| 生成文件 | SHA-256 |
| --- | --- |
| `include/glad/gl.h` | `3f2056ac1b919515c7b2711a449d3e9020119f66b975c7966f1481c7b39b0eb0` |
| `include/KHR/khrplatform.h` | `7b1e01aaa7ad8f6fc34b5c7bdf79ebf5189bb09e2c4d2e79fc5d350623d11e83` |
| `src/gl.c` | `12d75167acdeb32277dce4a7e46311e140d3c1ad90bc7facda92bfe0fa9b107a` |

生成的 `gl.h` 和 `gl.c` 保留上游 SPDX 标识 `(WTFPL OR CC0-1.0) AND Apache-2.0`。平台头文件保留原始 Khronos 声明。仓库内附[上游许可说明](../third_party/glad/LICENSE)、[CC0 1.0 正文](../third_party/glad/CC0-1.0.txt)和 [Apache 2.0 正文](../third_party/glad/Apache-2.0.txt)。生成代码的许可选择见 [GLAD 上游说明](https://github.com/Dav1dde/glad/blob/73db193f853e2ee079bf3ca8a64aa2eaf6459043/README.md#license)。

## M2 导入依赖

以下归档均按完整提交从 GitHub codeload 获取。构建直接使用仓库副本。cgltf 有一份可重放的小补丁，其他上游源码逐字节保留。两个项目自有的 C 翻译单元分别定义一次单头库的 implementation 宏。MikkTSpace 直接编译其 C 源文件。三个组件均由独立的静态目标编译。

| 组件与上游提交 | 归档 SHA-256 | 纳入的文件及许可 |
| --- | --- | --- |
| [cgltf v1.15](https://github.com/jkuhlmann/cgltf/tree/360db1a95480fe102ae9c69b27c5d101167ff5ba)，标签剥离至 `360db1a95480fe102ae9c69b27c5d101167ff5ba` | `445d135cf793232ae6a585ca1404e4ff28d4f4dbca070689034fe780370ac84a` | [cgltf.h 和 MIT 许可](../third_party/cgltf) |
| [stb_image v2.34](https://github.com/nothings/stb/tree/6b5799bae8a1fe3792691ef4b72ae26434c3e799)，版本号见头文件，固定提交 `6b5799bae8a1fe3792691ef4b72ae26434c3e799` | `87e9ecd2d2e0cb8fa35bf5a93ea6ca3999595ea4f0a4738ed1aac0a34cbd4da9` | [stb_image.h 和许可](../third_party/stb)，上游可选 MIT 或公有领域声明，本项目采用 MIT |
| [MikkTSpace](https://github.com/mmikk/MikkTSpace/tree/3e895b49d05ea07e4c2133156cfa94369e19e409)，固定提交 `3e895b49d05ea07e4c2133156cfa94369e19e409` | `aeba65ddee85a679133d510d71d00b108f603752f90b15b9ecf7777033f6e351` | [mikktspace.c 和 mikktspace.h](../third_party/mikktspace)，两文件保留 Morten S. Mikkelsen 的 zlib 许可声明 |

可在上游仓库的 codeload 地址 `https://codeload.github.com/<owner>/<repo>/tar.gz/<commit>` 获取归档，先验证上表 SHA-256，再核对下表的原始文件摘要。cgltf 在源码目录运行 `patch -p1 < /path/to/material-validation.patch`，应用后 cgltf.h 的 SHA-256 为 `0b7a25ef4d3c0cdd3e4a55e736333056148ed50bea5e311f62c1114af05714dd`。补丁在解析时拒绝缺 index 的 textureInfo、非法 alphaMode、显式零过滤器，避免丢失字段存在性后误用缺省值。[项目补丁](../third_party/cgltf/material-validation.patch)

```text
e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec  cgltf/cgltf.h
f619925f80ef862497aaf8e8155ef218fa6a2190055129523ca3df9119a9ba95  cgltf/LICENSE
dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020  stb/stb_image.h
eb36e45c704dd0b59730115523e089b051852625b4db0a6fe76c991900af20e7  stb/LICENSE
de87e74107df766ce68108801262bd8d53899414236b59810509a8fc2a51e288  mikktspace/mikktspace.c
17fc433894f24c73753d548086cc4d8c5c0379f4a6edfb98b5da243e4f0bc3d0  mikktspace/mikktspace.h
```

项目封装用同一固定版本的 stb_image 在内存中解码 glTF 的 PNG/JPEG 和独立环境的 Radiance HDR，设置尺寸与临时分配上限。cgltf 使用带预算的解析分配器，并检查整数语法与可表示范围。[stb_image 配置](../third_party/stb/implementation.c) · [cgltf 配置](../third_party/cgltf/implementation.c)

M7 在 Actions 中固定 upload-artifact v7.0.2 的提交 `cf430e030ddbb5b0abf93d22962f4752f3646cd9` 以交付临时 CI 制品。macOS 包依赖系统框架，Windows x64 Release 按 CMake InstallRequiredSystemLibraries 确认的可再分发 VC 运行库安装。程序在包内以本地文件加载资产。[CI](../.github/workflows/build.yml) · [安装规则](../cmake/Install.cmake)
