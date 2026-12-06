# Huffman Studio · 哈夫曼压缩工作台

一个用 **C 语言 + Win32 + GDI+** 从零实现的无损压缩桌面工具。  
它把“压缩文件”做成一套完整的工作流：拖入、压缩、观察、校验。中央双任务区负责压缩与解压，文档页展示压缩率、全息哈夫曼树和规范编码表；所有编解码都在本机完成。

![中央工作区](docs/screenshots/01-workbench.png)

## 功能

- **双工作区，拖入即执行**：左侧「压缩文件」、右侧「解压归档」各有一块虚线拖放区。把文件拖进压缩区松开即压缩，把 `.huf` 拖进解压区松开即解压；同时保留「选择文件 / 选择归档」的打开入口。
- **批量队列**：一次可以拖入/多选多个文件，按顺序逐个处理，输出到源文件旁边（重名自动加序号），结束后汇总成功/失败数量。
- **真实可用的压缩/解压**：自定义 `.huf` 归档格式，保存码长表、原始大小与 CRC32；解压后自动校验，损坏文件拒绝输出。
- **后台任务**：打开、压缩、解压都在 worker 线程执行，界面显示进度和取消按钮，256 MB 文件处理时窗口不再假死；保存统一走同目录临时文件 + 原子替换，失败不会破坏旧档。
- **压缩效果验证**：原始大小、归档大小、空间节省、压缩比、香农熵、平均码长、编码效率一次展示。
- **全息哈夫曼树**：根居中的放射状树冠、陶土红到琥珀的渐变枝干、多层导引环与节点描边；TOP 5 字节高亮，悬停叶子查看字符、频率、码长和根到叶子的完整编码，支持缩放、平移与自适应。
- **规范编码表**：按频率降序显示字节、字符、频率、概率、二进制编码与码长，支持滚动和复制为 TSV。
- **关于软件全屏页**：暖白品牌区 + 四张说明卡，讲清项目、能力、技术实现与数据隐私，并署上「HUST光电2607班」；不再使用小弹窗。
- **商业桌面质感**：固定侧栏、统一卡片与间距、Per-Monitor V2 高 DPI、浅色标题栏、圆角窗口、动画指示器、Toast 和快捷键。
- **零第三方运行时**：静态链接为单个 exe，不依赖 EasyX、Qt 或 .NET。

## 构建

环境：Windows 10/11 + MinGW-w64（gcc、windres）。项目在 gcc 16.2 上开发验证。

```powershell
# 在仓库根目录执行（不要照抄作者机器上的绝对路径）
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1          # 生成 dist\huffman_studio.exe
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test    # 额外编译并运行全部回归测试
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Run     # 构建后启动程序
```

如果 `gcc` 不在 PATH：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Gcc "C:\w64devkit\bin\gcc.exe"
```

`-Test` 现在会运行三组测试：Huffman 核心正确性、`file_io` 原子写失败回归、
以及“打开文件不提前编码”的 headless 懒加载回归。

## 使用

双击 `dist\huffman_studio.exe`，或：

```powershell
.\dist\huffman_studio.exe
```

1. 把普通文件拖入左侧「压缩文件」虚线框，松开后选择保存位置，得到 `.huf`；也可以点击「选择文件」。一次拖入多个文件时进入批量模式，自动写 `源文件名.huf`，不再逐个弹保存框。
2. 把 `.huf` 拖入右侧「解压归档」虚线框，松开后选择输出位置；程序校验 CRC32 后还原原始文件。批量拖入多个 `.huf` 时自动还原到同目录。
3. 文档打开后，在「压缩概览 / 哈夫曼树 / 编码表」之间切换，观察统计与编码；右上角的上下文按钮可再次压缩或解压。
4. 侧栏「关于软件」打开全窗口介绍页，`Esc` 或左上角按钮返回。

常用快捷键：

| 快捷键 | 功能 |
| --- | --- |
| `Ctrl+O` | 打开文件 |
| `Ctrl+S` | 保存/导出 |
| `Ctrl+D` | 解压归档 |
| `Ctrl+C` | 在编码表页复制 TSV |
| `Ctrl+1/2/3` | 切换概览、树、编码表 |
| `F1` | 关于软件 |
| `Esc` | 关闭弹窗 / 返回工作台 |

文件大小默认上限为 **256 MB**（超过会在分配内存前拒绝，避免一次性读入造成内存压力）。如需处理更大的本地文件，可在启动前设置环境变量 `HUF_MAX_MB`（1–4096），例如：

```powershell
$env:HUF_MAX_MB = "512"
.\dist\huffman_studio.exe
```

## 设计与实现文档

- [设计报告（Word）](docs/课程设计报告.docx)
- [设计报告（PDF）](docs/课程设计报告.pdf)
- [本次任务实现说明（中文，含代码标注索引）](docs/任务实现说明.md)

报告包含需求分析、算法原理、数据结构、归档格式、界面设计、测试结果与截图。

## 截图

| 中央工作区 | 全息哈夫曼树 |
| --- | --- |
| ![](docs/screenshots/01-workbench.png) | ![](docs/screenshots/03-tree.png) |

| 压缩概览 | 关于软件 |
| --- | --- |
| ![](docs/screenshots/02-overview.png) | ![](docs/screenshots/06-about.png) |

## 压缩效果

测试样本位于 `samples/`，`tests/benchmark.c` 会对每个文件执行 **压缩 → 解析归档 → 解压 → memcmp 校验**，全部通过。

| 文件 | 原始大小 | 归档大小 | 节省 | 熵 H | 平均码长 | 编码效率 | 树深 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `chinese.txt` | 36,278 B | 26,340 B | 27.39% | 5.73 | 5.77 | 99.43% | 11 |
| `english.txt` | 20,646 B | 11,102 B | 46.23% | 4.24 | 4.27 | 99.33% | 10 |
| `repeated.txt` | 110,700 B | 65,111 B | 41.18% | 4.64 | 4.70 | 98.76% | 7 |
| `source.c` | 24,633 B | 15,663 B | 36.41% | 4.96 | 4.98 | 99.54% | 14 |
| `random.bin` | 32,768 B | 33,300 B | −1.62% | 7.99 | 8.00 | 99.93% | 8 |
| `empty.txt` | 0 B | 20 B | — | 0 | 0 | — | 0 |
| `single.txt` | 1 B | 23 B | — | 0 | 1.00 | — | 1 |

结论：

- 文本类文件有明显压缩收益；重复模式越多，收益越大。
- 随机字节接近均匀分布，熵约为 8 bit/byte，哈夫曼编码无法进一步压缩，加上文件头后会略微变大——这正是“熵编码”的理论边界。
- 极小文件的固定 20 字节文件头会带来明显开销，因此界面会在统计中单独列出文件头大小。

运行基准测试：

```powershell
gcc -std=c11 -O2 -I src tests\benchmark.c src\huffman.c -o build\benchmark.exe
.\build\benchmark.exe
```

## 归档格式 `.huf`

所有整数均为小端序。

| 偏移 | 长度 | 字段 |
| ---: | ---: | --- |
| 0 | 4 | 魔数 `HUF1` |
| 4 | 8 | 原始文件字节数 |
| 12 | 4 | 原始数据的 CRC32 |
| 16 | 2 | 实际使用的符号数 `n`（0–256） |
| 18 | 2 | 版本号，当前为 1 |
| 20 | `2n` | 每个符号 `{ uint8 symbol, uint8 code_length }` |
| `20+2n` | 变长 | 按 MSB-first 打包的哈夫曼位流，末尾补 0 |

解码端仅凭码长表重建**规范哈夫曼编码**，不需要保存树结构：

1. 统计每个码长的数量；
2. 按码长从小到大分配连续码字；
3. 用码长和规范码重建解码 Trie；
4. 解出 `original_size` 个字节后检查补位必须为 0、不得有多余字节，并校验 CRC32。

单符号文件使用 1 bit 编码；空文件只写 20 字节文件头。

## 算法与数据结构

- 频率统计：一次扫描，`O(N)`。
- 建树：最小堆，`m` 个不同字节，`O(m log m)`；权重相同时用符号顺序稳定打破平局，保证结果可复现。
- 码长：迭代 DFS，避免深树递归栈溢出；最大码长限制 63 bit。
- 编码：64 位累加器按位写入，`O(N + 输出位数)`。
- 解码：规范码重建 + 二进制 Trie，`O(输出位数)`。
- 复杂度：时间 `O(N + m log m)`，空间 `O(N + m)`；`m ≤ 256`。

核心代码与界面完全分离：

```
src/huffman.h / huffman.c   纯 C 压缩核心（无 Windows 依赖）
src/ui.h / ui.c             GDI+ 绘图工具、字体、图标
src/app.h / app_internal.h  应用状态与公开接口
src/app.c                   文件、压缩、解压、对话框、交互
src/app_ui.c                全部界面绘制
src/main.c                  Win32 窗口、DPI、拖放、headless 渲染
```

## 测试

> 说明：本次交付版按要求移除了 `tests/` 目录，只保留运行所需的文件；
> 若你的副本里仍有 `tests/`，下面的命令会自动编译并运行全部回归测试，
> 否则构建脚本会打印一行提示并跳过。

```powershell
.\build.ps1 -Test
```

覆盖：

- CRC32 已知向量；
- 空文件、单字节、全 0、全部 256 种字节；
- 前缀码、规范码、Kraft 等式、树的最优性；
- 已知文本压缩率与熵/平均码长关系；
- 300 组随机频率分布 fuzz；
- 每一个单 bit 损坏、每一种截断、尾部多余字节；
- 8 MiB 数据性能测试；
- 压缩 → 归档 → 解压 → 逐字节比对；
- 原子写失败注入：目标已存在时写到第 0/1/中间字节失败，旧档必须不变；
- 打开普通文件时不提前生成位流（懒加载）；
- 后台线程：打开、压缩、解压、进度到 100、join 后状态复位；
- 批量队列：3 个文件一次拖入，逐个生成 `.huf`。

当前结果：**2219 项核心检查 + 30 项原子写检查 + headless 懒加载/后台任务/批量队列 smoke test，全部通过**；8 MiB 数据压缩约 130–150 MiB/s、解压约 80–90 MiB/s（本机 `-O2` 构建；不同机器/编译器版本会有差异）。

## 无界面截图（用于文档）

```powershell
.\dist\huffman_studio.exe --render out.png
.\dist\huffman_studio.exe --render out.png --open samples\chinese.txt --tab 2
.\dist\huffman_studio.exe --render out.png --open samples\archives\chinese.txt.huf --tab 0
.\dist\huffman_studio.exe --render about.png --modal 2
```

可选参数：`--demo`、`--width`、`--height`、`--modal N`。该模式不创建窗口，直接输出与界面一致的 PNG，方便批量生成界面插图。

## 目录结构

```
huffman-studio/
├─ huffman_studio.exe    可执行文件（双击运行）
├─ 使用说明.md            使用与构建说明
├─ src/                  C 源码、资源、清单、图标
├─ samples/              测试文本、二进制样本与 .huf 归档
├─ tools/                图标、样本与报告生成脚本
├─ docs/screenshots/     界面截图
└─ build.ps1             一键构建脚本（输出到 dist/）
```
