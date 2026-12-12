/*
 * test_huffman.c - correctness and robustness tests for the Huffman core.
 *
 * Build: see build.ps1 (or the command printed in README.md).
 * The tests use only the public API, so they also serve as a usage example.
 */
#include "../src/huffman.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            printf("  [FAIL] %s:%d  ", __FILE__, __LINE__);                    \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
        }                                                                      \
    } while (0)

static uint64_t rng_state = 0x9E3779B97F4A7C15ull;

static uint32_t rng_next(void)
{
    rng_state ^= rng_state >> 12;
    rng_state ^= rng_state << 25;
    rng_state ^= rng_state >> 27;
    return (uint32_t)((rng_state * 0x2545F4914F6CDD1Dull) >> 32);
}

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    long length;
    uint8_t *data;

    if (f == NULL)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (length = ftell(f)) < 0 ||
        fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (uint8_t *)malloc((size_t)length + 1);
    if (data == NULL) {
        fclose(f);
        return NULL;
    }
    if (length > 0 && fread(data, 1, (size_t)length, f) != (size_t)length) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)length;
    return data;
}

static int write_file(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
        return -1;
    if (size > 0 && fwrite(data, 1, size, f) != size) {
        fclose(f);
        return -1;
    }
    return fclose(f) == 0 ? 0 : -1;
}

/* Compress, decompress, and compare; returns archive size via out. */
static int roundtrip(const uint8_t *data, size_t size, const char *label,
                     size_t *archive_size)
{
    uint8_t *packed = NULL;
    uint8_t *restored = NULL;
    size_t packed_size = 0;
    size_t restored_size = 0;
    char err[256] = {0};
    int rc;

    rc = huf_compress(data, size, &packed, &packed_size, err, sizeof(err));
    CHECK(rc == 0, "%s: compress failed: %s", label, err);
    if (rc != 0)
        return -1;

    CHECK(packed_size >= HUF_HEADER_FIXED, "%s: archive too small", label);
    CHECK(memcmp(packed, "HUF1", 4) == 0, "%s: magic mismatch", label);

    rc = huf_decompress(packed, packed_size, SIZE_MAX,
                        &restored, &restored_size,
                        NULL, err, sizeof(err));
    CHECK(rc == 0, "%s: decompress failed: %s", label, err);
    if (rc == 0) {
        CHECK(restored_size == size, "%s: size %llu != %llu", label,
              (unsigned long long)restored_size, (unsigned long long)size);
        CHECK(size == 0 || memcmp(data, restored, size) == 0,
              "%s: payload mismatch", label);
    }

    if (archive_size != NULL)
        *archive_size = packed_size;
    free(packed);
    free(restored);
    return rc == 0 ? 0 : -1;
}

static void test_crc32(void)
{
    static const uint8_t vector[] = "123456789";
    uint32_t crc = huf_crc32(vector, 9);
    printf("test_crc32\n");
    CHECK(crc == 0xCBF43926u, "CRC32 = 0x%08X, expected 0xCBF43926", crc);
    CHECK(huf_crc32(NULL, 0) == 0, "CRC32 of empty input must be 0");
}

static void test_edge_cases(void)
{
    uint8_t one = 0x42;
    uint8_t zeros[1000];
    uint8_t *packed = NULL;
    size_t packed_size = 0;
    char err[256] = {0};
    size_t archive_size = 0;

    printf("test_edge_cases\n");
    memset(zeros, 0, sizeof(zeros));

    CHECK(roundtrip(NULL, 0, "empty", &archive_size) == 0, "empty roundtrip");
    CHECK(archive_size == HUF_HEADER_FIXED, "empty archive should be 20 bytes");
    CHECK(roundtrip(&one, 1, "single byte", &archive_size) == 0,
          "single byte roundtrip");
    CHECK(archive_size == HUF_HEADER_FIXED + 2 + 1,
          "one byte archive should be 23 bytes");

    CHECK(roundtrip(zeros, sizeof(zeros), "all zero", &archive_size) == 0,
          "constant data roundtrip");
    CHECK(archive_size == HUF_HEADER_FIXED + 2 + sizeof(zeros) / 8,
          "constant data archive size %llu", (unsigned long long)archive_size);

    CHECK(huf_compress(NULL, 0, &packed, &packed_size, err, sizeof(err)) == 0,
          "NULL empty compress: %s", err);
    free(packed);

    /* Every byte value exactly once. */
    {
        uint8_t all[256];
        for (int i = 0; i < 256; ++i)
            all[i] = (uint8_t)i;
        CHECK(roundtrip(all, sizeof(all), "all 256", NULL) == 0,
              "all byte values roundtrip");
    }
}

static void test_tree_properties(void)
{
    uint8_t data[4096];
    HufTree tree;
    char err[256] = {0};
    int i, j;
    long double weighted = 0.0L;

    printf("test_tree_properties\n");
    for (i = 0; i < (int)sizeof(data); ++i)
        data[i] = (uint8_t)(rng_next() % 7 == 0 ? 200 + (rng_next() % 4)
                                                 : 'a' + (rng_next() % 6));

    CHECK(huf_build(data, sizeof(data), &tree, err, sizeof(err)) == 0,
          "build failed: %s", err);
    if (g_failures > 0)
        return;

    CHECK(tree.used_count > 1, "expected several symbols");
    CHECK(tree.archive_bytes == tree.header_bytes + tree.bitstream_bytes,
          "archive size decomposition");
    CHECK(tree.bitstream_bits == (uint64_t)tree.bitstream_bytes * 8u ||
              tree.bitstream_bits + 7u >= tree.bitstream_bytes * 8u,
          "bit count / byte count mismatch");

    for (i = 0; i < 256; ++i) {
        if (tree.codes[i].length == 0) {
            CHECK(tree.codes[i].freq == 0, "unused symbol has frequency");
            continue;
        }
        CHECK(tree.codes[i].length >= 1 && tree.codes[i].length <= 63,
              "symbol %d bad length %d", i, tree.codes[i].length);
        CHECK(tree.codes[i].code < (1ULL << tree.codes[i].length),
              "symbol %d code does not fit its length", i);
        CHECK(tree.codes[i].freq == tree.freq[i],
              "symbol %d frequency mismatch", i);
        weighted += (long double)tree.codes[i].freq *
                    (long double)tree.codes[i].length;

        for (j = i + 1; j < 256; ++j) {
            const HufCode *a = &tree.codes[i];
            const HufCode *b = &tree.codes[j];
            int shorter, longer;
            uint64_t prefix_a, prefix_b;
            if (b->length == 0)
                continue;
            shorter = a->length < b->length ? a->length : b->length;
            longer = a->length < b->length ? b->length : a->length;
            prefix_a = a->code >> (a->length - shorter);
            prefix_b = b->code >> (b->length - shorter);
            CHECK(!(prefix_a == prefix_b && shorter == a->length &&
                    a->length != b->length) &&
                      !(prefix_a == prefix_b && shorter == b->length &&
                        a->length != b->length),
                  "codes %d and %d are not prefix free", i, j);
            (void)longer;
        }
    }

    CHECK(weighted == (long double)tree.bitstream_bits,
          "weighted lengths %Lf != bit count %llu", weighted,
          (unsigned long long)tree.bitstream_bits);
    CHECK(tree.entropy >= 0.0L && tree.entropy <= 8.0001L,
          "entropy out of range: %Lf", tree.entropy);
    CHECK(tree.avg_code_len >= tree.entropy - 1e-12L,
          "average length below entropy");
    CHECK(tree.efficiency > 0.0L && tree.efficiency <= 1.0001L,
          "efficiency out of range: %Lf", tree.efficiency);
    CHECK(tree.max_depth <= 63, "max depth %d", tree.max_depth);

    huf_tree_free(&tree);
    CHECK(tree.nodes == NULL && tree.root == NULL && tree.used_count == 0,
          "tree free did not clear fields");
}

static void test_entropy_and_optimality(void)
{
    uint8_t two[2000];
    uint8_t skew[100000];
    HufTree tree;
    char err[256] = {0};
    size_t i;
    int short_sym = -1, long_sym = -1;

    printf("test_entropy_and_optimality\n");
    for (i = 0; i < sizeof(two); ++i)
        two[i] = (i & 1) ? 'A' : 'B';
    CHECK(huf_build(two, sizeof(two), &tree, err, sizeof(err)) == 0,
          "two symbol build: %s", err);
    if (g_failures == 0) {
        CHECK(fabs((double)tree.entropy - 1.0) < 1e-9,
              "two equal symbols entropy = %Lf", tree.entropy);
        CHECK(fabs((double)tree.avg_code_len - 1.0) < 1e-9,
              "two equal symbols avg = %Lf", tree.avg_code_len);
        CHECK(tree.codes['A'].length == 1 && tree.codes['B'].length == 1,
              "two equal symbols should both be one bit");
    }
    huf_tree_free(&tree);

    for (i = 0; i < sizeof(skew); ++i) {
        uint32_t r = rng_next() % 100;
        skew[i] = (uint8_t)(r < 70 ? 'a' : r < 85 ? 'b' : r < 95 ? 'c'
                                                               : 'd');
    }
    CHECK(huf_build(skew, sizeof(skew), &tree, err, sizeof(err)) == 0,
          "skew build: %s", err);
    if (g_failures == 0) {
        for (i = 0; i < 256; ++i) {
            if (tree.codes[i].length == 0)
                continue;
            if (short_sym < 0 || tree.codes[i].length < tree.codes[short_sym].length)
                short_sym = (int)i;
            if (long_sym < 0 || tree.codes[i].length > tree.codes[long_sym].length)
                long_sym = (int)i;
        }
        CHECK(tree.codes[short_sym].freq >= tree.codes[long_sym].freq,
              "more frequent symbol has longer code");
        CHECK(tree.efficiency > 0.9L,
              "Huffman efficiency on skew data should be high, got %Lf",
              tree.efficiency);
    }
    huf_tree_free(&tree);
}

static void test_known_text_and_compression(void)
{
    static const char *text =
        "Huffman coding is a popular algorithm for lossless data compression. "
        "It assigns short codes to frequent symbols and long codes to rare "
        "symbols. The resulting code is a prefix code, so decoding is "
        "unambiguous. 哈夫曼编码是一种经典的无损压缩方法。";
    uint8_t *big;
    size_t big_size = 400000;
    size_t archive = 0;
    size_t i;
    HufTree tree;
    char err[256] = {0};

    printf("test_known_text_and_compression\n");
    CHECK(roundtrip((const uint8_t *)text, strlen(text), "known text", &archive) == 0,
          "text roundtrip");
    big = (uint8_t *)malloc(big_size);
    CHECK(big != NULL, "allocation");
    if (big == NULL)
        return;
    for (i = 0; i < big_size; ++i)
        big[i] = (uint8_t)text[i % strlen(text)];

    CHECK(huf_build(big, big_size, &tree, err, sizeof(err)) == 0,
          "large build: %s", err);
    CHECK(huf_compress(big, big_size, NULL, NULL, err, sizeof(err)) == -1,
          "compress must reject NULL output");
    CHECK(huf_decompress(NULL, 0, SIZE_MAX, NULL, NULL, NULL,
                         err, sizeof(err)) == -1,
          "decompress must reject NULL output");

    CHECK(roundtrip(big, big_size, "repeated text", &archive) == 0,
          "large roundtrip");
    CHECK(archive * 4 < big_size * 3,
          "repeated text should compress below 75%%: %llu -> %llu",
          (unsigned long long)big_size, (unsigned long long)archive);
    printf("  repeated text: %llu -> %llu bytes (%.2f%%)\n",
           (unsigned long long)big_size, (unsigned long long)archive,
           100.0 * (double)archive / (double)big_size);

    /* Random bytes are incompressible: archive must be slightly larger. */
    {
        uint8_t *noise = (uint8_t *)malloc(65536);
        CHECK(noise != NULL, "noise allocation");
        if (noise != NULL) {
            for (i = 0; i < 65536; ++i)
                noise[i] = (uint8_t)rng_next();
            CHECK(roundtrip(noise, 65536, "random noise", &archive) == 0,
                  "noise roundtrip");
            CHECK(archive > 65536,
                  "random data should expand a little: %llu",
                  (unsigned long long)archive);
            printf("  random noise : 65536 -> %llu bytes (%.2f%%)\n",
                   (unsigned long long)archive,
                   100.0 * (double)archive / 65536.0);
            free(noise);
        }
    }
    huf_tree_free(&tree);
    free(big);
}

static void test_archive_validation(void)
{
    uint8_t *packed = NULL;
    size_t packed_size = 0;
    char err[256] = {0};
    static const char sample[] =
        "The quick brown fox jumps over the lazy dog. 0123456789. "
        "The quick brown fox jumps over the lazy dog again.";
    int failures = 0;
    size_t i;
    int bit;

    printf("test_archive_validation\n");
    CHECK(huf_compress((const uint8_t *)sample, sizeof(sample) - 1,
                       &packed, &packed_size, err, sizeof(err)) == 0,
          "sample compress: %s", err);
    if (packed == NULL)
        return;

    for (i = 0; i < packed_size; ++i) {
        for (bit = 0; bit < 8; ++bit) {
            uint8_t *bad = (uint8_t *)malloc(packed_size);
            uint8_t *out = NULL;
            size_t out_size = 0;
            if (bad == NULL)
                continue;
            memcpy(bad, packed, packed_size);
            bad[i] ^= (uint8_t)(1u << bit);
            err[0] = '\0';
            if (huf_decompress(bad, packed_size, SIZE_MAX,
                               &out, &out_size, NULL,
                               err, sizeof(err)) == 0) {
                ++failures;
                printf("  [FAIL] corruption at byte %llu bit %d was accepted\n",
                       (unsigned long long)i, bit);
                free(out);
            }
            free(bad);
        }
    }
    CHECK(failures == 0, "%d corrupted archives were accepted", failures);

    failures = 0;
    for (i = 0; i < packed_size; ++i) {
        uint8_t *out = NULL;
        size_t out_size = 0;
        err[0] = '\0';
        if (huf_decompress(packed, i, SIZE_MAX, &out, &out_size,
                           NULL, err, sizeof(err)) == 0) {
            ++failures;
            printf("  [FAIL] truncation at %llu bytes was accepted\n",
                   (unsigned long long)i);
            free(out);
        }
    }
    CHECK(failures == 0, "%d truncated archives were accepted", failures);

    {
        uint8_t *out = NULL;
        size_t out_size = 0;
        uint8_t *bad = (uint8_t *)malloc(packed_size + 1);
        CHECK(bad != NULL, "allocation");
        if (bad != NULL) {
            memcpy(bad, packed, packed_size);
            bad[packed_size] = 0;
            CHECK(huf_decompress(bad, packed_size + 1, SIZE_MAX,
                                 &out, &out_size, NULL,
                                 err, sizeof(err)) == -1,
                  "trailing byte was accepted");
            free(out);
            free(bad);
        }
    }

    /*
     * P1-6：调用方上限必须在小内存分配之前生效。
     * 先试“真实大小 - 1”，再试一个头部伪造得很大的小归档。
     */
    {
        HufArchive meta;
        uint8_t *out = NULL;
        size_t out_size = 0;
        uint64_t original;

        CHECK(huf_archive_parse(packed, packed_size, &meta,
                                err, sizeof(err)) == 0,
              "parse sample: %s", err);
        original = meta.original_size;

        err[0] = '\0';
        out = NULL;
        out_size = 123;
        CHECK(original > 0 &&
                  huf_decompress(packed, packed_size, (size_t)(original - 1),
                                 &out, &out_size, NULL,
                                 err, sizeof(err)) == -1,
              "max_output one byte too small was accepted");
        CHECK(out == NULL && out_size == 0,
              "rejected decompress must not return a buffer");

        err[0] = '\0';
        out = NULL;
        out_size = 0;
        CHECK(huf_decompress(packed, packed_size, (size_t)original,
                             &out, &out_size, NULL,
                             err, sizeof(err)) == 0,
              "exact max_output was rejected: %s", err);
        CHECK(out_size == (size_t)original, "exact max_output returned %llu",
              (unsigned long long)out_size);
        free(out);

        {
            uint8_t *forged = (uint8_t *)malloc(packed_size);
            CHECK(forged != NULL, "forged allocation");
            if (forged != NULL) {
                uint64_t huge = (uint64_t)1 << 40; /* 1 TiB */
                int k;
                memcpy(forged, packed, packed_size);
                for (k = 0; k < 8; ++k)
                    forged[4 + k] = (uint8_t)(huge >> (8 * k));

                out = NULL;
                out_size = 0;
                err[0] = '\0';
                CHECK(huf_decompress(forged, packed_size, 1024 * 1024,
                                     &out, &out_size, NULL,
                                     err, sizeof(err)) == -1,
                      "forged 1 TiB header was accepted");
                CHECK(out == NULL && out_size == 0,
                      "forged archive returned a buffer");
                free(forged);
            }
        }
    }

    free(packed);
}

static void test_file_roundtrip(const char *path)
{
    size_t size = 0;
    uint8_t *data = read_file(path, &size);
    uint8_t *packed = NULL;
    size_t packed_size = 0;
    char out_path[1024];
    char err[256] = {0};
    int rc;

    if (data == NULL) {
        printf("test_file_roundtrip: cannot read %s (skipped)\n", path);
        return;
    }
    printf("test_file_roundtrip (%s, %llu bytes)\n", path,
           (unsigned long long)size);
    rc = huf_compress(data, size, &packed, &packed_size, err, sizeof(err));
    CHECK(rc == 0, "file compress: %s", err);
    if (rc == 0) {
        snprintf(out_path, sizeof(out_path), "%s.huf", path);
        CHECK(write_file(out_path, packed, packed_size) == 0,
              "cannot write %s", out_path);
        CHECK(roundtrip(data, size, "file", NULL) == 0, "file data roundtrip");
        printf("  %llu -> %llu bytes (%.2f%%)\n",
               (unsigned long long)size, (unsigned long long)packed_size,
               size ? 100.0 * (double)packed_size / (double)size : 0.0);
    }
    free(data);
    free(packed);
}

static void test_fuzz(void)
{
    uint8_t *data = (uint8_t *)malloc(8192);
    int iter;

    printf("test_fuzz (300 random distributions)\n");
    CHECK(data != NULL, "fuzz allocation");
    if (data == NULL)
        return;

    for (iter = 0; iter < 300; ++iter) {
        size_t size = (size_t)(rng_next() % 8192);
        int alphabet = 1 + (int)(rng_next() % 256);
        uint8_t base = (uint8_t)rng_next();
        size_t i;
        int before = g_failures;
        for (i = 0; i < size; ++i) {
            if (rng_next() % 5 == 0)
                data[i] = (uint8_t)rng_next();
            else
                data[i] = (uint8_t)(base + (rng_next() % (uint32_t)alphabet));
        }
        roundtrip(data, size, "fuzz", NULL);
        if (g_failures > before) {
            printf("  fuzz failed at iteration %d (size %llu, alphabet %d)\n",
                   iter, (unsigned long long)size, alphabet);
            break;
        }
    }
    free(data);
}

static void test_large_performance(void)
{
    const size_t size = 32u * 1024u * 1024u;
    uint8_t *data = (uint8_t *)malloc(size);
    uint8_t *packed = NULL;
    uint8_t *restored = NULL;
    size_t packed_size = 0;
    size_t restored_size = 0;
    char err[256] = {0};
    clock_t t0, t1;
    double seconds;
    size_t i;

    printf("test_large_performance (32 MiB)\n");
    CHECK(data != NULL, "large allocation");
    if (data == NULL)
        return;
    for (i = 0; i < size; ++i) {
        uint32_t r = rng_next() % 1000;
        if (r < 500)
            data[i] = ' ';
        else if (r < 700)
            data[i] = 'e';
        else if (r < 800)
            data[i] = 't';
        else if (r < 900)
            data[i] = '\n';
        else
            data[i] = (uint8_t)(rng_next());
    }

    t0 = clock();
    CHECK(huf_compress(data, size, &packed, &packed_size, err, sizeof(err)) == 0,
          "large compress: %s", err);
    t1 = clock();
    seconds = (double)(t1 - t0) / CLOCKS_PER_SEC;
    printf("  compress  : %.3f s (%.1f MiB/s), %llu -> %llu bytes\n", seconds,
           seconds > 0 ? (double)size / 1048576.0 / seconds : 0.0,
           (unsigned long long)size, (unsigned long long)packed_size);
    CHECK(seconds < 10.0, "compression too slow: %.2f s", seconds);

    t0 = clock();
    CHECK(huf_decompress(packed, packed_size, SIZE_MAX,
                         &restored, &restored_size, NULL,
                         err, sizeof(err)) == 0,
          "large decompress: %s", err);
    t1 = clock();
    seconds = (double)(t1 - t0) / CLOCKS_PER_SEC;
    printf("  decompress: %.3f s (%.1f MiB/s)\n", seconds,
           seconds > 0 ? (double)size / 1048576.0 / seconds : 0.0);
    CHECK(restored_size == size && restored != NULL &&
              memcmp(data, restored, size) == 0,
          "large payload mismatch");
    free(data);
    free(packed);
    free(restored);
}

int main(int argc, char **argv)
{
    printf("Huffman core test suite\n");
    printf("=======================\n");
    test_crc32();
    test_edge_cases();
    test_tree_properties();
    test_entropy_and_optimality();
    test_known_text_and_compression();
    test_archive_validation();
    test_fuzz();
    test_large_performance();
    if (argc > 1)
        test_file_roundtrip(argv[1]);

    printf("=======================\n");
    printf("%d checks, %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
