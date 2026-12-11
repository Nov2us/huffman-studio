/* Deterministic byte distribution for the built-in 3D tree demo. */
#ifndef HUFFMAN_DEMO_DATA_H
#define HUFFMAN_DEMO_DATA_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define DEMO_DATA_BYTES (32u * 1024u * 1024u)
#define DEMO_PAGE_BYTES (64u * 1024u)
#define DEMO_SYMBOLS 152u

static inline unsigned demo_symbol_weight(unsigned rank)
{
    if (rank < 8)   return 1400u - rank * 106u;
    if (rank < 24)  return 380u - (rank - 8u) * 14u;
    if (rank < 60)  return 108u - (rank - 24u) * 2u;
    if (rank < 104) return 34u - (rank - 60u) / 2u;
    return 9u - (rank - 104u) / 8u;
}

/* Cumulative rounding makes the frequencies add up to exactly one page. */
static inline void demo_fill_page(uint8_t *page)
{
    unsigned total = 0, cumulative = 0;
    size_t start = 0;
    uint32_t state = UINT32_C(0x89f267ac);
    for (unsigned rank = 0; rank < DEMO_SYMBOLS; ++rank)
        total += demo_symbol_weight(rank);
    for (unsigned rank = 0; rank < DEMO_SYMBOLS; ++rank) {
        size_t end;
        unsigned byte = (rank * 73u + 0x20u) & 255u;
        cumulative += demo_symbol_weight(rank);
        end = (size_t)cumulative * DEMO_PAGE_BYTES / total;
        memset(page + start, (int)byte, end - start);
        start = end;
    }
    for (size_t i = DEMO_PAGE_BYTES - 1u; i > 0; --i) {
        size_t j;
        uint8_t byte;
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        j = state % (i + 1u);
        byte = page[i];
        page[i] = page[j];
        page[j] = byte;
    }
}

#endif
