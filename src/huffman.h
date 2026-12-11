/*
 * huffman.h - Huffman coding core for Huffman Studio.
 *
 * The core is deliberately UI-free: it counts byte frequencies, builds an
 * optimal binary tree, derives canonical codes, and reads/writes a small,
 * self-describing archive format.  A GUI or a CLI can both sit on top of it.
 */
#ifndef HUFFMAN_H
#define HUFFMAN_H

#include <stddef.h>
#include <stdint.h>

/* 归档格式（.huf）：
 *   固定头 20 字节：magic "HUF1" + 原始长度 + CRC32 + 符号数 + 格式版本
 *   编码表 used_count * 2 字节：每个符号的字节值 + 码长
 *   负载：MSB-first 的位流，最后一个字节用 0 补齐
 * 这样解码端只凭文件本身就能重建树，不需要任何外部信息。 */
#define HUF_ARCHIVE_MAGIC   "HUF1"
#define HUF_ARCHIVE_VERSION 1u
#define HUF_HEADER_FIXED    20u
#define HUF_MAX_SYMBOLS     256
#define HUF_MAX_CODE_LEN    63

/* 一个字节的编码结果：codes[byte]。
 * code 右对齐，只有低 length 位有效；probability 是出现频率 / 总字节数。 */
typedef struct {
    uint8_t     symbol;
    uint8_t     length;      /* number of meaningful bits in code */
    uint64_t    code;        /* canonical code, right-aligned */
    uint64_t    freq;
    long double probability;
} HufCode;

/* 哈夫曼树的节点。叶子 symbol >= 0，内部节点 symbol = -1。
 * parent 和 bit 用来从叶子反推编码路径；order 是稳定的平局判据，
 * 保证同样的输入每次建出完全相同的树（可复现、可测试）。 */
typedef struct HufNode {
    struct HufNode *left;
    struct HufNode *right;
    struct HufNode *parent;
    uint64_t        weight;
    int             symbol;  /* -1 for an internal node */
    int             depth;
    int             order;   /* deterministic tie-breaker */
    unsigned char   bit;     /* 0 = left branch, 1 = right branch */
} HufNode;

/* 一次编码的全部中间结果：频率表、编码表、节点池、位流统计和三个理论指标。
 * 节点池按 2*used_count-1 一次分配，释放时只需 huf_tree_free。 */
typedef struct {
    uint64_t freq[256];
    HufCode  codes[256];
    int      used_count;
    HufNode *root;
    HufNode *nodes;          /* pool of used_count * 2 - 1 nodes */
    int      node_count;
    uint64_t total_bytes;
    uint64_t bitstream_bits;
    uint64_t bitstream_bytes;
    uint64_t header_bytes;
    uint64_t archive_bytes;
    long double entropy;     /* bits per input byte (theoretical lower bound) */
    long double avg_code_len;/* bits per input byte actually used */
    long double efficiency;  /* entropy / avg_code_len */
    int      max_depth;
} HufTree;

/* 归档头解析结果。只描述头部，不包含解码后的数据；payload_bytes 是
 * 头部之后还剩多少字节，解码时用它做边界检查。 */
typedef struct {
    uint64_t original_size;
    uint32_t crc32;
    uint16_t symbol_count;
    uint16_t version;
    uint8_t  symbols[HUF_MAX_SYMBOLS];
    uint8_t  lengths[HUF_MAX_SYMBOLS];
    uint64_t header_bytes;
    uint64_t payload_bytes;
    uint64_t archive_bytes;
} HufArchive;

/*
 * Build a tree from a byte buffer.  On success returns 0 and fills *tree;
 * call huf_tree_free() when finished.  On failure returns -1 and writes a
 * UTF-8 message into err.
 */
/* 统计频率并建树。成功返回 0；失败返回 -1 并把 UTF-8 原因写进 err。 */
int huf_build(const uint8_t *data, size_t size, HufTree *tree,
              char *err, size_t err_size);

/* 分析成功解压后的数据，沿用已校验归档的码长。只填统计和码表，不构造合并树。 */
int huf_analyze_archive(const uint8_t *decoded, size_t size, const HufArchive *info,
                        HufTree *tree, char *err, size_t err_size);

/* 释放树占用的节点池并清零，可重复调用。 */
void huf_tree_free(HufTree *tree);

/*
 * Encode a buffer with a tree that was built from exactly this buffer.
 * The caller owns *out and frees it with free().
 */
/* 用“正好由这份数据建出的树”编码。调用方负责 free(*out)。 */
int huf_encode(const HufTree *tree, const uint8_t *data, size_t size,
               uint8_t **out, size_t *out_size, char *err, size_t err_size);

/* 一步到位：建树 + 编码 + 释放临时树，适合一次性压缩。 */
int huf_compress(const uint8_t *data, size_t size,
                 uint8_t **out, size_t *out_size, char *err, size_t err_size);

/* 校验归档头（magic、版本、符号数、码长合法性），成功时填 *archive。 */
int huf_archive_parse(const uint8_t *data, size_t size, HufArchive *archive,
                      char *err, size_t err_size);

/*
 * Decode a complete archive.  The output is malloc'ed (never NULL on success,
 * even for an empty output) and verified against the stored CRC32.
 *
 * max_output is a hard upper bound chosen by the caller.  The core checks
 * the header against it *before* allocating memory, so a tiny forged archive
 * cannot make the process reserve a huge buffer.  Pass SIZE_MAX only when the
 * caller really has no limit.
 */
/* 完整解码一个归档，并用头部记录的 CRC32 校验结果。
 * 失败返回 -1，*out 保持 NULL；成功时即使输出为空也会返回一块可 free 的内存。 */
int huf_decompress(const uint8_t *data, size_t size, size_t max_output,
                   uint8_t **out, size_t *out_size,
                   HufArchive *archive, char *err, size_t err_size);

/* 标准 CRC-32（多项式 0xEDB88320），用于归档完整性校验。 */
uint32_t huf_crc32(const uint8_t *data, size_t size);

#endif /* HUFFMAN_H */
