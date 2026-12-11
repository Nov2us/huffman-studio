# Huffman Studio v2.1

华中科技大学软件课程设计项目。Huffman Studio 是一个用 C11 和 Win32/GDI+ 实现的 Windows 无损压缩工具，可以查看字节频率、规范编码表和可旋转的三维哈夫曼树。

[下载 Windows 程序和演示样本](https://github.com/Nov2us/huffman-studio/releases/tag/v2.1) · [答辩 PPT](docs/defense/HuffmanStudio-v2.1-Defense.pptx) · [使用说明](使用说明.md) · [现场演示提纲](docs/defense/答辩演示提纲.md)

![Huffman Studio 深色工作台](docs/screenshots/interface-preview/workbench.png)

## 五分钟演示

1. 在 Windows 10/11 打开程序，点击「体验示例」。程序在后台生成 **32 MiB** 的二进制样本，分析 **152 种字节**后打开树图。
2. 按 **F11** 展开演示模式，拖动旋转。点击一片叶子，沿 0 / 1 高亮路径从底部根节点读出规范码。右侧会显示完整码字和频率。
3. 按 **Esc** 退出演示，切换到「压缩概览」。样本的平均码长为 **5.59 bit/字节**，预计生成 **22.35 MiB** 的归档，节省 **30.2%**。
4. 点击「压缩为 .huf」并保存。保存成功后程序会切到三维树，自动开始环绕。按空格或拖动可暂停。打开生成的归档，再解压到其他目录。程序在写出还原文件前检查 CRC32。

| 操作 | 快捷方式 |
| --- | --- |
| 展开或退出树图演示 | F11 |
| 开始或暂停自动环绕 | 空格 |
| 旋转、平移、缩放 | 拖动、Shift + 拖动、滚轮 |
| 复位视角 | Home |
| 复制当前码字或编码表 | Ctrl+C |

[观看大样本环绕预览](docs/screenshots/tree-demo32-orbit.mp4) · [查看三维树](docs/screenshots/interface-preview/tree.png) · [查看压缩概览](docs/screenshots/interface-preview/overview.png)

## 算法与实现

- 编码统计 256 种可能的字节值，用最小堆合并频率最低的两个节点，从合并树取得码长，再按码长及字节值分配规范码。
- 压缩器将码字按高位在前的顺序写入位流。解码器从归档码长表重建同一套规范码，并检查长度、尾部补位和 CRC32。
- 三维视图按实际规范码生成分支，根在底部。根到叶子的边依次给出该字节的 0 / 1 编码。视图可旋转、缩放、预览及固定路径。
- 文件分析与写入在后台执行。输出先写入同目录临时文件，成功后再替换目标。默认文件大小上限为 256 MiB，可用 `HUF_MAX_MB` 调整。

### HUF1 归档格式

归档格式版本仍为 **1**，与应用版本 **v2.1** 分开。多字节整数字段采用小端序。

| 偏移 | 长度 | 内容 |
| ---: | ---: | --- |
| 0 | 4 | 魔数 `HUF1` |
| 4 | 8 | 原始数据长度 |
| 12 | 4 | 原始数据 CRC32 |
| 16 | 2 | 符号数 `n` |
| 18 | 2 | 归档格式版本 |
| 20 | `2n` | 字节值和码长，每个符号各占 1 字节 |
| `20 + 2n` | 变长 | 位流，高位在前，末字节不足时补 0 |

### 示例结果

节省率 = 1 − 归档大小 / 原始大小。小文件可能因头部开销变大。分布接近均匀的随机数据也可能变大。

| 输入 | 原始大小 | 归档大小 | 空间节省 |
| --- | ---: | ---: | ---: |
| 英文文本 | 20,646 B | 11,102 B | 46.23% |
| 重复文本 | 110,700 B | 65,111 B | 41.18% |
| C 源码 | 24,633 B | 15,663 B | 36.41% |
| 32 MiB 合成演示 | 33,554,432 B | 23,431,812 B（预计） | 30.17% |
| 中文文本 | 36,278 B | 26,340 B | 27.39% |
| 随机数据 | 32,768 B | 33,300 B | −1.62% |

文本、源码和随机数据的数值取自仓库的 `samples/` 和 `samples/archives/`。合成演示的归档大小是当前程序按码长和文件头计算出的写盘前预览。

## 从源码构建

需要 Windows 10/11 和 MinGW-w64，确保 `gcc` 与 `windres` 可用。在仓库根目录运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
.\dist\huffman_studio.exe
```

也可以用 `-Gcc` 指定编译器路径。如果旧程序还开着，可以通过 `-OutputName HuffmanStudio-v2.1.exe` 生成另一个可执行文件。

```powershell
.\dist\huffman_studio.exe --render demo.png --demo --tab 1 --present --select-byte 1B
```

| 路径 | 用途 |
| --- | --- |
| `src/huffman.c` | 频率、最小堆、规范码、归档与 CRC32 |
| `src/app.c` / `src/file_io.c` | 后台任务、文件分析与原子写入 |
| `src/app_tree.c` | 三维布局、透视相机、拖动与路径预览 |
| `src/demo_data.h` | 可复现的演示样本字节分布 |
| `samples/` | 示例输入与归档 |
| `docs/defense/` | v2.1 答辩材料 |

[MIT 许可证](LICENSE)
