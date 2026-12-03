import os, random, textwrap
os.makedirs("samples", exist_ok=True)

zh = """哈夫曼编码是一种经典的无损数据压缩方法。它先统计文件中每个字节出现的次数，再把这些次数当作权重，反复合并权重最小的两棵子树，最终得到一棵带权路径长度最短的二叉树。
在这棵树里，从根节点走向左孩子记作 0，走向右孩子记作 1。于是每个叶子都对应一个二进制编码，出现越频繁的字节越靠近树根，编码也越短。
因为所有有效编码都落在叶子上，任何一个编码都不会是另一个编码的前缀。解码时只要从根开始，按位向下走，走到叶子就输出一个字节，然后回到根继续。
为了让压缩文件能够独立解压，程序还需要保存码表。哈夫曼编码采用规范形式：只记录每个符号的码长，再按符号顺序依次分配编码，这样码表只需要两个字节表示一个符号。
压缩并不总是变小。如果数据接近随机，各个字节频率差不多，平均码长接近八位，再加上文件头，压缩后甚至可能比原文件更大。
因此，一个完整的压缩工具不仅要会建树和编码，还要能识别格式、校验数据、报告压缩率，并把中间过程清楚地展示给使用者。
本课程设计使用 C 语言实现核心算法，使用 Win32 与 GDI+ 绘制界面。界面提供压缩概览、哈夫曼树和编码表三个视图，既可以观察算法，也可以直接完成文件压缩与解压。
理论下界由香农熵给出。熵越小，说明数据分布越集中，可压缩的空间越大；哈夫曼编码的平均码长通常非常接近熵，因此是一种高效的熵编码。
"""
zh = (zh + "\n") * 22

en = """Huffman coding is a lossless compression method that assigns shorter codes to more frequent bytes and longer codes to rarer ones. The encoder counts byte frequencies, builds a binary tree by repeatedly merging the two smallest weights, and reads the path from the root to each leaf as a binary code.
Because every symbol is stored at a leaf, no code is a prefix of another code. A decoder can therefore walk the tree one bit at a time, emit a byte whenever it reaches a leaf, and return to the root for the next symbol.
A practical archive also stores the code lengths. Canonical Huffman coding rebuilds exactly the same codes from those lengths, so the header stays small and the payload remains a compact bit stream.
Compression is not guaranteed. Random data has almost uniform byte frequencies, so its average code length is close to eight bits and the fixed header can make the archive slightly larger.
This course project implements the algorithm in C and presents it through a native Windows interface. The overview explains the result, the tree view shows the structure, and the code table lists every symbol with its frequency and code.
"""
en = (en + "\n") * 18

rep = ("The quick brown fox jumps over the lazy dog. "
       "Pack my box with five dozen liquor jugs. "
       "How vexingly quick daft zebras jump!\n") * 900

with open("samples/chinese.txt", "w", encoding="utf-8", newline="\n") as f:
    f.write(zh)
with open("samples/english.txt", "w", encoding="utf-8", newline="\n") as f:
    f.write(en)
with open("samples/repeated.txt", "w", encoding="utf-8", newline="\n") as f:
    f.write(rep)
with open("samples/source.c", "wb") as f:
    f.write(open("src/huffman.c", "rb").read())
rng = random.Random(20261130)
with open("samples/random.bin", "wb") as f:
    f.write(bytes(rng.randrange(256) for _ in range(32768)))
for name in ["chinese.txt", "english.txt", "repeated.txt", "source.c", "random.bin"]:
    print(name, os.path.getsize(os.path.join("samples", name)))
