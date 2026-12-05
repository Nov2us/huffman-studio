/*
 * benchmark.c - end-to-end archive round-trip and compression report.
 *
 * Build:
 *   gcc -std=c11 -O2 -I src tests\benchmark.c src\huffman.c -o build\benchmark.exe
 * Run:
 *   build\benchmark.exe
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <direct.h>
#include "huffman.h"

#define MAX_INPUT (128u * 1024u * 1024u)

static int read_file(const char *path, uint8_t **out, size_t *out_size)
{
    FILE *f = fopen(path, "rb");
    long n;
    uint8_t *buf;
    if (f == NULL) {
        printf("  cannot open %s\n", path);
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 ||
        (unsigned long)n > MAX_INPUT) {
        fclose(f);
        printf("  cannot size %s\n", path);
        return -1;
    }
    rewind(f);
    buf = (uint8_t *)malloc(n > 0 ? (size_t)n : 1u);
    if (buf == NULL) {
        fclose(f);
        return -1;
    }
    if (n > 0 && fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf);
        fclose(f);
        printf("  cannot read %s\n", path);
        return -1;
    }
    fclose(f);
    *out = buf;
    *out_size = (size_t)n;
    return 0;
}

static int write_file(const char *path, const uint8_t *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
        return -1;
    if (size > 0 && fwrite(data, 1, size, f) != size) {
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static const char *base_name(const char *path)
{
    const char *p = path;
    const char *last = path;
    while (*p) {
        if (*p == '/' || *p == '\\')
            last = p + 1;
        ++p;
    }
    return last;
}

static int run_one(const char *path)
{
    uint8_t *data = NULL, *archive = NULL, *decoded = NULL;
    size_t size = 0, archive_size = 0, decoded_size = 0;
    HufTree tree;
    HufArchive meta;
    char err[256];
    char out_path[512];
    const char *base;
    uint64_t bits;
    double saved, seconds;
    clock_t t0;
    int ok = 0;

    memset(&tree, 0, sizeof(tree));
    if (read_file(path, &data, &size) != 0)
        return -1;
    if (huf_build(data, size, &tree, err, sizeof(err)) != 0) {
        printf("  build failed: %s\n", err);
        free(data);
        return -1;
    }
    t0 = clock();
    if (huf_encode(&tree, data, size, &archive, &archive_size,
                   err, sizeof(err)) != 0) {
        printf("  encode failed: %s\n", err);
        huf_tree_free(&tree);
        free(data);
        return -1;
    }
    seconds = (double)(clock() - t0) / (double)CLOCKS_PER_SEC;

    bits = tree.total_bytes * 8u;
    saved = size > 0
                ? (1.0 - (double)archive_size / (double)size) * 100.0
                : 0.0;
    base = base_name(path);
    snprintf(out_path, sizeof(out_path), "samples/archives/%s.huf", base);
    if (write_file(out_path, archive, archive_size) != 0) {
        printf("  cannot write %s\n", out_path);
        goto done;
    }
    if (huf_archive_parse(archive, archive_size, &meta, err, sizeof(err)) != 0) {
        printf("  parse failed: %s\n", err);
        goto done;
    }
    if (huf_decompress(archive, archive_size, SIZE_MAX,
                       &decoded, &decoded_size,
                       NULL, err, sizeof(err)) != 0) {
        printf("  decode failed: %s\n", err);
        goto done;
    }
    if (decoded_size != size ||
        (size > 0 && memcmp(decoded, data, size) != 0)) {
        printf("  ROUND-TRIP MISMATCH\n");
        goto done;
    }
    printf("%-14s %9llu %9llu %8.2f%% %7.2f %7.2f %7.2f%% %4d %8.2f ms\n",
           base, (unsigned long long)size,
           (unsigned long long)archive_size, saved,
           (double)tree.entropy, (double)tree.avg_code_len,
           (double)tree.efficiency * 100.0, tree.max_depth, seconds * 1000.0);
    printf("               header %llu B, payload %llu B, coded %llu / %llu"
           " bits (%.2f%%) -> %s\n",
           (unsigned long long)meta.header_bytes,
           (unsigned long long)meta.payload_bytes,
           (unsigned long long)tree.bitstream_bits, (unsigned long long)bits,
           bits > 0 ? (double)tree.bitstream_bits * 100.0 / (double)bits : 0.0,
           out_path);
    ok = 1;

done:
    free(decoded);
    free(archive);
    huf_tree_free(&tree);
    free(data);
    return ok ? 0 : -1;
}

int main(void)
{
    static const char *files[] = {
        "samples/chinese.txt",
        "samples/english.txt",
        "samples/repeated.txt",
        "samples/source.c",
        "samples/random.bin",
        "samples/empty.txt",
        "samples/single.txt"
    };
    int i, failed = 0;

    (void)_mkdir("samples/archives");
    printf("Huffman Studio - archive round-trip report\n");
    printf("============================================================\n");
    printf("%-14s %9s %9s %9s %7s %7s %8s %4s %10s\n",
           "file", "input", "archive", "saved", "H", "avg", "eff", "depth",
           "encode");
    for (i = 0; i < (int)(sizeof(files) / sizeof(files[0])); ++i) {
        if (run_one(files[i]) != 0)
            ++failed;
    }
    printf("============================================================\n");
    if (failed == 0)
        printf("ALL ROUND-TRIPS OK - archives are in samples/archives/\n");
    else
        printf("%d file(s) FAILED\n", failed);
    return failed == 0 ? 0 : 1;
}
