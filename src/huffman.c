/*
 * huffman.c - Huffman coding core.
 *
 * Archive layout (all integers little-endian):
 *
 *   offset  size  field
 *   0       4     magic "HUF1"
 *   4       8     original size in bytes
 *   12      4     CRC32 of the original bytes
 *   16      2     number of used byte values (0..256)
 *   18      2     format version (1)
 *   20      2*n   code table: { byte symbol, bit length }
 *   ...           packed, MSB-first bitstream, zero padded to a byte
 *
 * Canonical codes are rebuilt from the bit lengths, so the archive stores
 * only two bytes per symbol.  A fixed 20-byte header keeps tiny files sane
 * while still allowing full integrity checks.
 */
#include "huffman.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* Small utilities                                                           */
/* ------------------------------------------------------------------------- */

static void set_error(char *err, size_t err_size, const char *message)
{
    if (err != NULL && err_size > 0)
        snprintf(err, err_size, "%s", message);
}

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t read_le64(const uint8_t *p)
{
    return (uint64_t)read_le32(p) | ((uint64_t)read_le32(p + 4) << 32);
}

static void write_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void write_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static void write_le64(uint8_t *p, uint64_t v)
{
    write_le32(p, (uint32_t)(v & 0xFFFFFFFFu));
    write_le32(p + 4, (uint32_t)(v >> 32));
}

/* ------------------------------------------------------------------------- */
/* CRC32 (IEEE 802.3, reflected)                                            */
/* ------------------------------------------------------------------------- */

static uint32_t g_crc_table[256];
static int      g_crc_ready = 0;

static void crc_init(void)
{
    uint32_t i, j, c;
    if (g_crc_ready)
        return;
    for (i = 0; i < 256; ++i) {
        c = i;
        for (j = 0; j < 8; ++j)
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        g_crc_table[i] = c;
    }
    g_crc_ready = 1;
}

uint32_t huf_crc32(const uint8_t *data, size_t size)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;

    crc_init();
    for (i = 0; i < size; ++i)
        crc = g_crc_table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

/* ------------------------------------------------------------------------- */
/* Min-heap of tree nodes                                                    */
/* ------------------------------------------------------------------------- */

typedef struct {
    HufNode **items;
    int       count;
} NodeHeap;

static int node_less(const HufNode *a, const HufNode *b)
{
    if (a->weight != b->weight)
        return a->weight < b->weight;
    return a->order < b->order;
}

static void heap_push(NodeHeap *heap, HufNode *node)
{
    int i = heap->count++;
    while (i > 0) {
        int parent = (i - 1) / 2;
        if (!node_less(node, heap->items[parent]))
            break;
        heap->items[i] = heap->items[parent];
        i = parent;
    }
    heap->items[i] = node;
}

static HufNode *heap_pop(NodeHeap *heap)
{
    HufNode *top = heap->items[0];
    HufNode *last = heap->items[--heap->count];
    int i = 0;

    if (heap->count == 0)
        return top;

    for (;;) {
        int left = i * 2 + 1;
        int right = left + 1;
        int best;
        if (left >= heap->count)
            break;
        best = left;
        if (right < heap->count && node_less(heap->items[right], heap->items[left]))
            best = right;
        if (!node_less(heap->items[best], last))
            break;
        heap->items[i] = heap->items[best];
        i = best;
    }
    heap->items[i] = last;
    return top;
}

/* ------------------------------------------------------------------------- */
/* Tree construction and canonical codes                                     */
/* ------------------------------------------------------------------------- */

static void tree_release_storage(HufTree *tree)
{
    free(tree->nodes);
    tree->nodes = NULL;
    tree->root = NULL;
    tree->node_count = 0;
}

void huf_tree_free(HufTree *tree)
{
    if (tree == NULL)
        return;
    tree_release_storage(tree);
    memset(tree, 0, sizeof(*tree));
}

static int assign_canonical_codes(HufTree *tree, char *err, size_t err_size)
{
    int count[HUF_MAX_CODE_LEN + 1];
    uint64_t next[HUF_MAX_CODE_LEN + 1];
    uint64_t code = 0;
    int len, sym;
    int used = tree->used_count;

    memset(count, 0, sizeof(count));
    memset(next, 0, sizeof(next));

    if (used == 1) {
        for (sym = 0; sym < 256; ++sym) {
            if (tree->codes[sym].freq != 0) {
                tree->codes[sym].length = 1;
                tree->codes[sym].code = 0;
                tree->max_depth = 1;
                break;
            }
        }
        return 0;
    }

    for (sym = 0; sym < 256; ++sym) {
        len = tree->codes[sym].length;
        if (len > HUF_MAX_CODE_LEN) {
            set_error(err, err_size, "频率分布过于极端，码长超过 63 位");
            return -1;
        }
        if (len > 0)
            ++count[len];
    }

    for (len = 1; len <= HUF_MAX_CODE_LEN; ++len) {
        code = (code + (uint64_t)count[len - 1]) << 1;
        next[len] = code;
    }

    for (len = 1; len <= HUF_MAX_CODE_LEN; ++len) {
        for (sym = 0; sym < 256; ++sym) {
            uint64_t limit;
            if (tree->codes[sym].length != len)
                continue;
            tree->codes[sym].code = next[len];
            limit = 1ULL << len;
            if (next[len] >= limit) {
                set_error(err, err_size, "码表构建失败：前缀码溢出");
                return -1;
            }
            ++next[len];
        }
    }
    return 0;
}

int huf_build(const uint8_t *data, size_t size, HufTree *tree,
              char *err, size_t err_size)
{
    HufNode **heap_storage = NULL;
    HufNode **stack = NULL;
    NodeHeap heap;
    int used = 0;
    int sym;
    int i;

    if (tree == NULL) {
        set_error(err, err_size, "内部错误：空的编码树指针");
        return -1;
    }
    memset(tree, 0, sizeof(*tree));

    if (size > 0 && data == NULL) {
        set_error(err, err_size, "内部错误：输入数据为空");
        return -1;
    }

    for (size_t pos = 0; pos < size; ++pos)
        ++tree->freq[data[pos]];
    tree->total_bytes = (uint64_t)size;

    for (sym = 0; sym < 256; ++sym) {
        if (tree->freq[sym] != 0) {
            ++used;
            tree->codes[sym].symbol = (uint8_t)sym;
            tree->codes[sym].freq = tree->freq[sym];
        }
    }
    tree->used_count = used;
    tree->header_bytes = HUF_HEADER_FIXED + (uint64_t)used * 2u;

    if (used == 0) {
        tree->archive_bytes = tree->header_bytes;
        tree->entropy = 0.0L;
        tree->avg_code_len = 0.0L;
        tree->efficiency = 0.0L;
        tree->max_depth = 0;
        return 0;
    }

    tree->nodes = (HufNode *)calloc((size_t)used * 2u - 1u, sizeof(HufNode));
    heap_storage = (HufNode **)calloc((size_t)used * 2u, sizeof(HufNode *));
    stack = (HufNode **)calloc((size_t)used * 2u, sizeof(HufNode *));
    if (tree->nodes == NULL || heap_storage == NULL || stack == NULL) {
        set_error(err, err_size, "内存不足，无法构建哈夫曼树");
        free(heap_storage);
        free(stack);
        tree_release_storage(tree);
        return -1;
    }

    heap.items = heap_storage;
    heap.count = 0;

    for (sym = 0; sym < 256; ++sym) {
        if (tree->freq[sym] != 0) {
            HufNode *leaf = &tree->nodes[heap.count];
            leaf->symbol = sym;
            leaf->weight = tree->freq[sym];
            leaf->order = sym;
            leaf->left = leaf->right = leaf->parent = NULL;
            leaf->bit = 0;
            heap_push(&heap, leaf);
        }
    }

    i = used; /* next free node in the pool */
    while (heap.count > 1) {
        HufNode *a = heap_pop(&heap);
        HufNode *b = heap_pop(&heap);
        HufNode *parent = &tree->nodes[i];
        parent->left = a;
        parent->right = b;
        parent->parent = NULL;
        parent->weight = a->weight + b->weight;
        parent->symbol = -1;
        parent->order = 256 + i;
        parent->bit = 0;
        a->parent = parent;
        a->bit = 0;
        b->parent = parent;
        b->bit = 1;
        ++i;
        heap_push(&heap, parent);
    }

    tree->root = heap.items[0];
    tree->node_count = i;

    /* Assign depths (and therefore code lengths) with an iterative DFS. */
    {
        int top = 0;
        stack[top++] = tree->root;
        tree->root->depth = 0;
        tree->max_depth = 0;
        while (top > 0) {
            HufNode *node = stack[--top];
            if (node->depth > tree->max_depth)
                tree->max_depth = node->depth;
            if (node->symbol >= 0) {
                if (used == 1)
                    tree->codes[node->symbol].length = 1;
                else
                    tree->codes[node->symbol].length = (uint8_t)node->depth;
                if (node->depth > HUF_MAX_CODE_LEN) {
                    set_error(err, err_size, "频率分布过于极端，码长超过 63 位");
                    free(heap_storage);
                    free(stack);
                    tree_release_storage(tree);
                    return -1;
                }
            } else {
                node->left->depth = node->depth + 1;
                node->right->depth = node->depth + 1;
                stack[top++] = node->left;
                stack[top++] = node->right;
            }
        }
    }

    if (assign_canonical_codes(tree, err, err_size) != 0) {
        free(heap_storage);
        free(stack);
        tree_release_storage(tree);
        return -1;
    }

    /* Statistics + exact encoded size. */
    {
        long double entropy = 0.0L;
        long double avg = 0.0L;
        uint64_t bits = 0;
        for (sym = 0; sym < 256; ++sym) {
            HufCode *c = &tree->codes[sym];
            if (c->freq == 0)
                continue;
            c->probability = (long double)c->freq / (long double)size;
            if (size > 0)
                entropy -= c->probability * log2l(c->probability);
            avg += c->probability * (long double)c->length;
            bits += c->freq * (uint64_t)c->length;
        }
        tree->entropy = entropy;
        tree->avg_code_len = avg;
        tree->efficiency = (avg > 0.0L) ? (entropy / avg) : 0.0L;
        tree->bitstream_bits = bits;
        tree->bitstream_bytes = (bits + 7u) / 8u;
        tree->archive_bytes = tree->header_bytes + tree->bitstream_bytes;
    }

    free(heap_storage);
    free(stack);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Encoding                                                                  */
/* ------------------------------------------------------------------------- */

typedef struct {
    uint8_t *data;
    size_t   capacity;
    size_t   pos;
    uint64_t acc;
    int      bits;
} BitWriter;

static void bw_put(BitWriter *w, uint64_t code, int length)
{
    while (length > 0) {
        int space = 64 - w->bits;
        int take = (length < space) ? length : space;
        uint64_t mask = (take >= 64) ? ~(uint64_t)0 : ((1ULL << take) - 1ULL);
        uint64_t part = (code >> (length - take)) & mask;

        w->acc = (w->acc << take) | part;
        w->bits += take;
        length -= take;

        while (w->bits >= 8) {
            w->data[w->pos++] = (uint8_t)(w->acc >> (w->bits - 8));
            w->bits -= 8;
        }
    }
}

int huf_encode(const HufTree *tree, const uint8_t *data, size_t size,
               uint8_t **out, size_t *out_size, char *err, size_t err_size)
{
    uint64_t bits = 0;
    uint64_t payload;
    uint64_t total;
    uint64_t header;
    uint8_t *buffer;
    uint8_t *p;
    size_t i;
    BitWriter writer;

    if (out == NULL || out_size == NULL || tree == NULL) {
        set_error(err, err_size, "内部错误：无效的输出参数");
        return -1;
    }
    *out = NULL;
    *out_size = 0;

    if (size != (size_t)tree->total_bytes) {
        set_error(err, err_size, "内部错误：编码树与输入数据不一致");
        return -1;
    }
    if (size > 0 && data == NULL) {
        set_error(err, err_size, "内部错误：输入数据为空");
        return -1;
    }

    header = HUF_HEADER_FIXED + (uint64_t)tree->used_count * 2u;
    for (i = 0; i < size; ++i) {
        uint8_t length = tree->codes[data[i]].length;
        if (length == 0) {
            set_error(err, err_size, "内部错误：存在没有编码的字节");
            return -1;
        }
        bits += (uint64_t)length;
    }
    payload = (bits + 7u) / 8u;
    total = header + payload;
    if (total > (uint64_t)SIZE_MAX) {
        set_error(err, err_size, "压缩结果超出可表示范围");
        return -1;
    }

    buffer = (uint8_t *)malloc((size_t)total);
    if (buffer == NULL) {
        set_error(err, err_size, "内存不足，无法生成压缩文件");
        return -1;
    }

    p = buffer;
    memcpy(p, HUF_ARCHIVE_MAGIC, 4);
    write_le64(p + 4, (uint64_t)size);
    write_le32(p + 12, huf_crc32(data, size));
    write_le16(p + 16, (uint16_t)tree->used_count);
    write_le16(p + 18, (uint16_t)HUF_ARCHIVE_VERSION);
    p += HUF_HEADER_FIXED;

    for (i = 0; i < 256; ++i) {
        if (tree->codes[i].length != 0) {
            *p++ = (uint8_t)i;
            *p++ = tree->codes[i].length;
        }
    }

    writer.data = p;
    writer.capacity = (size_t)payload;
    writer.pos = 0;
    writer.acc = 0;
    writer.bits = 0;
    for (i = 0; i < size; ++i) {
        const HufCode *c = &tree->codes[data[i]];
        bw_put(&writer, c->code, c->length);
    }
    if (writer.bits > 0)
        writer.data[writer.pos++] = (uint8_t)(writer.acc << (8 - writer.bits));
    if ((uint64_t)writer.pos != payload) {
        free(buffer);
        set_error(err, err_size, "内部错误：编码长度计算不一致");
        return -1;
    }

    *out = buffer;
    *out_size = (size_t)total;
    return 0;
}

int huf_compress(const uint8_t *data, size_t size,
                 uint8_t **out, size_t *out_size, char *err, size_t err_size)
{
    HufTree tree;
    int rc;

    rc = huf_build(data, size, &tree, err, err_size);
    if (rc != 0)
        return rc;
    rc = huf_encode(&tree, data, size, out, out_size, err, err_size);
    huf_tree_free(&tree);
    return rc;
}

/* ------------------------------------------------------------------------- */
/* Archive parsing                                                           */
/* ------------------------------------------------------------------------- */

int huf_archive_parse(const uint8_t *data, size_t size, HufArchive *archive,
                      char *err, size_t err_size)
{
    uint64_t header;
    uint16_t count;
    uint16_t version;
    uint8_t seen[256];
    int i;
    int max_len = 0;
    uint64_t units = 0;
    uint64_t whole;

    if (archive == NULL) {
        set_error(err, err_size, "内部错误：空的归档信息指针");
        return -1;
    }
    memset(archive, 0, sizeof(*archive));
    if (data == NULL || size < HUF_HEADER_FIXED) {
        set_error(err, err_size, "压缩文件头不完整");
        return -1;
    }
    if (memcmp(data, HUF_ARCHIVE_MAGIC, 4) != 0) {
        set_error(err, err_size, "不是有效的 Huffman 压缩文件");
        return -1;
    }

    version = read_le16(data + 18);
    if (version != HUF_ARCHIVE_VERSION) {
        set_error(err, err_size, "不支持的压缩文件版本");
        return -1;
    }
    count = read_le16(data + 16);
    if (count > HUF_MAX_SYMBOLS) {
        set_error(err, err_size, "码表损坏：符号数量无效");
        return -1;
    }
    header = HUF_HEADER_FIXED + (uint64_t)count * 2u;
    if (header > (uint64_t)size) {
        set_error(err, err_size, "码表损坏：文件被截断");
        return -1;
    }

    archive->original_size = read_le64(data + 4);
    archive->crc32 = read_le32(data + 12);
    archive->symbol_count = count;
    archive->version = version;
    archive->header_bytes = header;
    archive->payload_bytes = (uint64_t)size - header;
    archive->archive_bytes = (uint64_t)size;

    memset(seen, 0, sizeof(seen));
    for (i = 0; i < (int)count; ++i) {
        uint8_t symbol = data[HUF_HEADER_FIXED + (size_t)i * 2];
        uint8_t length = data[HUF_HEADER_FIXED + (size_t)i * 2 + 1];
        if (seen[symbol]) {
            set_error(err, err_size, "码表损坏：符号重复");
            return -1;
        }
        seen[symbol] = 1;
        if (length == 0 || length > HUF_MAX_CODE_LEN) {
            set_error(err, err_size, "码表损坏：码长无效");
            return -1;
        }
        archive->symbols[i] = symbol;
        archive->lengths[i] = length;
        if (length > max_len)
            max_len = length;
    }

    if (count == 0) {
        if (archive->original_size != 0 || archive->payload_bytes != 0) {
            set_error(err, err_size, "归档信息不一致：空码表却有数据");
            return -1;
        }
        return 0;
    }

    if (archive->original_size == 0) {
        set_error(err, err_size, "归档信息不一致：有码表却没有原始数据");
        return -1;
    }

    if (count == 1) {
        if (max_len != 1) {
            set_error(err, err_size, "码表损坏：单符号码长必须为 1");
            return -1;
        }
        if (archive->payload_bytes != (archive->original_size + 7u) / 8u) {
            set_error(err, err_size, "压缩数据长度与文件头不一致");
            return -1;
        }
        return 0;
    }

    /* Kraft equality: a complete prefix code has exactly one unit at depth. */
    whole = 1ULL << max_len;
    for (i = 0; i < (int)count; ++i) {
        uint64_t unit = 1ULL << (max_len - archive->lengths[i]);
        if (units > whole - unit) {
            set_error(err, err_size, "码表损坏：不是完整的前缀码");
            return -1;
        }
        units += unit;
    }
    if (units != whole) {
        set_error(err, err_size, "码表损坏：不是完整的前缀码");
        return -1;
    }

    return 0;
}

/* ------------------------------------------------------------------------- */
/* Decoding                                                                  */
/* ------------------------------------------------------------------------- */

int huf_decompress(const uint8_t *data, size_t size, size_t max_output,
                   uint8_t **out, size_t *out_size,
                   HufArchive *archive, char *err, size_t err_size)
{
    HufArchive local;
    HufArchive *info = archive ? archive : &local;
    uint8_t length_by_symbol[256];
    uint64_t code_by_symbol[256];
    int count_by_length[HUF_MAX_CODE_LEN + 1];
    int *child0 = NULL;
    int *child1 = NULL;
    int *node_symbol = NULL;
    int max_nodes = 1;
    int node_count = 1;
    int len, sym, i;
    uint8_t *buffer = NULL;
    uint64_t total_bits;
    uint64_t bit_pos = 0;
    const uint8_t *payload;
    int rc = -1;

    if (out == NULL || out_size == NULL) {
        set_error(err, err_size, "内部错误：无效的输出参数");
        return -1;
    }
    *out = NULL;
    *out_size = 0;

    if (huf_archive_parse(data, size, info, err, err_size) != 0)
        return -1;

    /*
     * 任务 P1-6：先看调用方给的上限，再决定是否 malloc。
     * 一个只有几十字节、头部却声称 256 MB 的坏归档会在这里被拒绝，
     * 不会先分配一大块内存再失败。
     */
    if (info->original_size > (uint64_t)max_output) {
        set_error(err, err_size, "解压结果超过允许的大小上限");
        return -1;
    }
    if (info->original_size > (uint64_t)SIZE_MAX) {
        set_error(err, err_size, "原始数据过大，当前平台无法解压");
        return -1;
    }
    if (info->original_size == 0) {
        buffer = (uint8_t *)malloc(1);
        if (buffer == NULL) {
            set_error(err, err_size, "内存不足");
            return -1;
        }
        *out = buffer;
        *out_size = 0;
        return 0;
    }

    buffer = (uint8_t *)malloc((size_t)info->original_size);
    if (buffer == NULL) {
        set_error(err, err_size, "内存不足，无法还原文件");
        return -1;
    }

    memset(length_by_symbol, 0, sizeof(length_by_symbol));
    memset(code_by_symbol, 0, sizeof(code_by_symbol));
    memset(count_by_length, 0, sizeof(count_by_length));

    for (i = 0; i < (int)info->symbol_count; ++i) {
        sym = info->symbols[i];
        len = info->lengths[i];
        length_by_symbol[sym] = (uint8_t)len;
        ++count_by_length[len];
        max_nodes += len;
    }

    /* Rebuild exactly the same canonical codes as the encoder. */
    {
        uint64_t code = 0;
        uint64_t next[HUF_MAX_CODE_LEN + 1];
        memset(next, 0, sizeof(next));
        for (len = 1; len <= HUF_MAX_CODE_LEN; ++len) {
            code = (code + (uint64_t)count_by_length[len - 1]) << 1;
            next[len] = code;
        }
        for (len = 1; len <= HUF_MAX_CODE_LEN; ++len) {
            for (sym = 0; sym < 256; ++sym) {
                if (length_by_symbol[sym] != len)
                    continue;
                code_by_symbol[sym] = next[len]++;
            }
        }
    }

    child0 = (int *)malloc((size_t)max_nodes * sizeof(int));
    child1 = (int *)malloc((size_t)max_nodes * sizeof(int));
    node_symbol = (int *)malloc((size_t)max_nodes * sizeof(int));
    if (child0 == NULL || child1 == NULL || node_symbol == NULL) {
        set_error(err, err_size, "内存不足，无法建立解码表");
        goto cleanup;
    }
    child0[0] = child1[0] = -1;
    node_symbol[0] = -1;

    for (sym = 0; sym < 256; ++sym) {
        int node;
        if (length_by_symbol[sym] == 0)
            continue;
        node = 0;
        for (i = (int)length_by_symbol[sym] - 1; i >= 0; --i) {
            int bit = (int)((code_by_symbol[sym] >> i) & 1u);
            int *child = bit ? &child1[node] : &child0[node];
            if (*child < 0) {
                if (node_count >= max_nodes) {
                    set_error(err, err_size, "码表损坏：解码树过大");
                    goto cleanup;
                }
                *child = node_count;
                child0[node_count] = child1[node_count] = -1;
                node_symbol[node_count] = -1;
                ++node_count;
            }
            node = *child;
        }
        if (node_symbol[node] >= 0) {
            set_error(err, err_size, "码表损坏：存在重复编码");
            goto cleanup;
        }
        node_symbol[node] = sym;
    }

    payload = data + info->header_bytes;
    total_bits = info->payload_bytes * 8u;

    for (uint64_t produced = 0; produced < info->original_size; ++produced) {
        int node = 0;
        while (node_symbol[node] < 0) {
            int bit;
            if (bit_pos >= total_bits) {
                set_error(err, err_size, "压缩数据被截断");
                goto cleanup;
            }
            bit = (payload[bit_pos >> 3] >> (7 - (bit_pos & 7u))) & 1u;
            ++bit_pos;
            node = bit ? child1[node] : child0[node];
            if (node < 0) {
                set_error(err, err_size, "压缩数据损坏：出现无效编码");
                goto cleanup;
            }
        }
        buffer[produced] = (uint8_t)node_symbol[node];
    }

    if (total_bits - bit_pos >= 8u) {
        set_error(err, err_size, "压缩数据末尾存在多余字节");
        goto cleanup;
    }
    while (bit_pos < total_bits) {
        int bit = (payload[bit_pos >> 3] >> (7 - (bit_pos & 7u))) & 1u;
        if (bit != 0) {
            set_error(err, err_size, "压缩数据填充位异常");
            goto cleanup;
        }
        ++bit_pos;
    }

    if (huf_crc32(buffer, (size_t)info->original_size) != info->crc32) {
        set_error(err, err_size, "CRC32 校验失败，文件可能已损坏");
        goto cleanup;
    }

    *out = buffer;
    *out_size = (size_t)info->original_size;
    buffer = NULL;
    rc = 0;

cleanup:
    free(child0);
    free(child1);
    free(node_symbol);
    free(buffer);
    return rc;
}
