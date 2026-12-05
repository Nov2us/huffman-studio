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

#define HUF_ARCHIVE_MAGIC   "HUF1"
#define HUF_ARCHIVE_VERSION 1u
#define HUF_HEADER_FIXED    20u
#define HUF_MAX_SYMBOLS     256
#define HUF_MAX_CODE_LEN    63

/* One leaf of the Huffman tree, indexed by byte value. */
typedef struct {
    uint8_t     symbol;
    uint8_t     length;      /* number of meaningful bits in code */
    uint64_t    code;        /* canonical code, right-aligned */
    uint64_t    freq;
    long double probability;
} HufCode;

/* A node in the Huffman tree.  Leaf nodes have symbol >= 0. */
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

/* Everything needed to display, encode and explain one input. */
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

/* Parsed archive metadata; no payload is decoded here. */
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
int huf_build(const uint8_t *data, size_t size, HufTree *tree,
              char *err, size_t err_size);

void huf_tree_free(HufTree *tree);

/*
 * Encode a buffer with a tree that was built from exactly this buffer.
 * The caller owns *out and frees it with free().
 */
int huf_encode(const HufTree *tree, const uint8_t *data, size_t size,
               uint8_t **out, size_t *out_size, char *err, size_t err_size);

/* Convenience: build + encode + free the temporary tree. */
int huf_compress(const uint8_t *data, size_t size,
                 uint8_t **out, size_t *out_size, char *err, size_t err_size);

/* Validate an archive header and report its metadata. */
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
int huf_decompress(const uint8_t *data, size_t size, size_t max_output,
                   uint8_t **out, size_t *out_size,
                   HufArchive *archive, char *err, size_t err_size);

uint32_t huf_crc32(const uint8_t *data, size_t size);

#endif /* HUFFMAN_H */
