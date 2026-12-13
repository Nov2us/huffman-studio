# Huffman Studio

Huffman Studio 是一款 Windows 本地无损压缩工具，使用规范哈夫曼编码生成和解压 `.huf` 归档。支持拖放、批量处理、压缩率预览和三维编码树。

**[下载浅色版 EXE（Windows x64）](https://github.com/Nov2us/huffman-studio/raw/refs/heads/main/bin/HuffmanStudio.exe)** · [项目结构](docs/项目结构.md) · [使用说明](使用说明.md) · [历史版本](https://github.com/Nov2us/huffman-studio/releases)

下载后双击 `HuffmanStudio.exe` 即可运行。下载整个项目时，解压后打开 `bin/HuffmanStudio.exe`。浅色版保留原有三维树、自动环绕和批量处理功能。

![Huffman Studio 工作台](docs/screenshots/interface-preview/workbench.png)

## 快速使用

1. **压缩**：拖文件到「压缩文件」，或先打开文件查看预计归档大小，再点击「压缩为 .huf」保存。
2. **解压**：拖入或打开 `.huf`，选择还原位置。程序在写出文件前检查格式、尾部补位和 CRC32。
3. **查看编码**：切到「哈夫曼树」，点击叶子可固定根到叶子的编码路径。压缩成功后自动环绕，按空格或拖动可暂停。

默认单文件上限为 256 MiB，可通过 `HUF_MAX_MB` 在启动前调整。所有处理均在本机完成。

[压缩概览](docs/screenshots/interface-preview/overview.png) · [三维哈夫曼树](docs/screenshots/interface-preview/tree.png) · [编码表](docs/screenshots/interface-preview/codebook.png)

## 构建

需要 Windows 10/11 和 MinGW-w64，确保 `gcc` 与 `windres` 可用。在仓库根目录运行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
.\dist\huffman_studio.exe
```

可以通过 `-Gcc` 指定编译器。源码位于 `src/`，示例文件和归档位于 `samples/`。

## 测试

在仓库根目录运行以下命令，重新编译并测试编解码、文件原子写入、延迟加载、后台任务和批量队列。

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1 -Test
```

[HUF1 文件格式](使用说明.md#文件格式) · [MIT 许可证](LICENSE)
