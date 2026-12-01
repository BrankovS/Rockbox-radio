/* Edit the shared sections here, then run tools/sync-station-code.py. */

/* Shared matching: begin */
struct label_span {
    const unsigned char *text;
    size_t size;
};

struct fold_range {
    uint32_t first, last;
    int32_t delta;
    uint8_t step;
};

struct fold_expansion {
    uint32_t code, folded[3];
};

/* Fold tables: begin */
/* Unicode 15.1.0 default case folding. */
static const struct fold_range fold_ranges[] = {
    {0xb5, 0xb5, 775, 1},
    {0xc0, 0xd6, 32, 1},
    {0xd8, 0xde, 32, 1},
    {0x100, 0x12e, 1, 2},
    {0x132, 0x136, 1, 2},
    {0x139, 0x147, 1, 2},
    {0x14a, 0x176, 1, 2},
    {0x178, 0x178, -121, 1},
    {0x179, 0x17d, 1, 2},
    {0x17f, 0x17f, -268, 1},
    {0x181, 0x181, 210, 1},
    {0x182, 0x184, 1, 2},
    {0x186, 0x186, 206, 1},
    {0x187, 0x187, 1, 1},
    {0x189, 0x18a, 205, 1},
    {0x18b, 0x18b, 1, 1},
    {0x18e, 0x18e, 79, 1},
    {0x18f, 0x18f, 202, 1},
    {0x190, 0x190, 203, 1},
    {0x191, 0x191, 1, 1},
    {0x193, 0x193, 205, 1},
    {0x194, 0x194, 207, 1},
    {0x196, 0x196, 211, 1},
    {0x197, 0x197, 209, 1},
    {0x198, 0x198, 1, 1},
    {0x19c, 0x19c, 211, 1},
    {0x19d, 0x19d, 213, 1},
    {0x19f, 0x19f, 214, 1},
    {0x1a0, 0x1a4, 1, 2},
    {0x1a6, 0x1a6, 218, 1},
    {0x1a7, 0x1a7, 1, 1},
    {0x1a9, 0x1a9, 218, 1},
    {0x1ac, 0x1ac, 1, 1},
    {0x1ae, 0x1ae, 218, 1},
    {0x1af, 0x1af, 1, 1},
    {0x1b1, 0x1b2, 217, 1},
    {0x1b3, 0x1b5, 1, 2},
    {0x1b7, 0x1b7, 219, 1},
    {0x1b8, 0x1b8, 1, 1},
    {0x1bc, 0x1bc, 1, 1},
    {0x1c4, 0x1c4, 2, 1},
    {0x1c5, 0x1c5, 1, 1},
    {0x1c7, 0x1c7, 2, 1},
    {0x1c8, 0x1c8, 1, 1},
    {0x1ca, 0x1ca, 2, 1},
    {0x1cb, 0x1db, 1, 2},
    {0x1de, 0x1ee, 1, 2},
    {0x1f1, 0x1f1, 2, 1},
    {0x1f2, 0x1f4, 1, 2},
    {0x1f6, 0x1f6, -97, 1},
    {0x1f7, 0x1f7, -56, 1},
    {0x1f8, 0x21e, 1, 2},
    {0x220, 0x220, -130, 1},
    {0x222, 0x232, 1, 2},
    {0x23a, 0x23a, 10795, 1},
    {0x23b, 0x23b, 1, 1},
    {0x23d, 0x23d, -163, 1},
    {0x23e, 0x23e, 10792, 1},
    {0x241, 0x241, 1, 1},
    {0x243, 0x243, -195, 1},
    {0x244, 0x244, 69, 1},
    {0x245, 0x245, 71, 1},
    {0x246, 0x24e, 1, 2},
    {0x345, 0x345, 116, 1},
    {0x370, 0x372, 1, 2},
    {0x376, 0x376, 1, 1},
    {0x37f, 0x37f, 116, 1},
    {0x386, 0x386, 38, 1},
    {0x388, 0x38a, 37, 1},
    {0x38c, 0x38c, 64, 1},
    {0x38e, 0x38f, 63, 1},
    {0x391, 0x3a1, 32, 1},
    {0x3a3, 0x3ab, 32, 1},
    {0x3c2, 0x3c2, 1, 1},
    {0x3cf, 0x3cf, 8, 1},
    {0x3d0, 0x3d0, -30, 1},
    {0x3d1, 0x3d1, -25, 1},
    {0x3d5, 0x3d5, -15, 1},
    {0x3d6, 0x3d6, -22, 1},
    {0x3d8, 0x3ee, 1, 2},
    {0x3f0, 0x3f0, -54, 1},
    {0x3f1, 0x3f1, -48, 1},
    {0x3f4, 0x3f4, -60, 1},
    {0x3f5, 0x3f5, -64, 1},
    {0x3f7, 0x3f7, 1, 1},
    {0x3f9, 0x3f9, -7, 1},
    {0x3fa, 0x3fa, 1, 1},
    {0x3fd, 0x3ff, -130, 1},
    {0x400, 0x40f, 80, 1},
    {0x410, 0x42f, 32, 1},
    {0x460, 0x480, 1, 2},
    {0x48a, 0x4be, 1, 2},
    {0x4c0, 0x4c0, 15, 1},
    {0x4c1, 0x4cd, 1, 2},
    {0x4d0, 0x52e, 1, 2},
    {0x531, 0x556, 48, 1},
    {0x10a0, 0x10c5, 7264, 1},
    {0x10c7, 0x10c7, 7264, 1},
    {0x10cd, 0x10cd, 7264, 1},
    {0x13f8, 0x13fd, -8, 1},
    {0x1c80, 0x1c80, -6222, 1},
    {0x1c81, 0x1c81, -6221, 1},
    {0x1c82, 0x1c82, -6212, 1},
    {0x1c83, 0x1c84, -6210, 1},
    {0x1c85, 0x1c85, -6211, 1},
    {0x1c86, 0x1c86, -6204, 1},
    {0x1c87, 0x1c87, -6180, 1},
    {0x1c88, 0x1c88, 35267, 1},
    {0x1c90, 0x1cba, -3008, 1},
    {0x1cbd, 0x1cbf, -3008, 1},
    {0x1e00, 0x1e94, 1, 2},
    {0x1e9b, 0x1e9b, -58, 1},
    {0x1ea0, 0x1efe, 1, 2},
    {0x1f08, 0x1f0f, -8, 1},
    {0x1f18, 0x1f1d, -8, 1},
    {0x1f28, 0x1f2f, -8, 1},
    {0x1f38, 0x1f3f, -8, 1},
    {0x1f48, 0x1f4d, -8, 1},
    {0x1f59, 0x1f5f, -8, 2},
    {0x1f68, 0x1f6f, -8, 1},
    {0x1fb8, 0x1fb9, -8, 1},
    {0x1fba, 0x1fbb, -74, 1},
    {0x1fbe, 0x1fbe, -7173, 1},
    {0x1fc8, 0x1fcb, -86, 1},
    {0x1fd8, 0x1fd9, -8, 1},
    {0x1fda, 0x1fdb, -100, 1},
    {0x1fe8, 0x1fe9, -8, 1},
    {0x1fea, 0x1feb, -112, 1},
    {0x1fec, 0x1fec, -7, 1},
    {0x1ff8, 0x1ff9, -128, 1},
    {0x1ffa, 0x1ffb, -126, 1},
    {0x2126, 0x2126, -7517, 1},
    {0x212a, 0x212a, -8383, 1},
    {0x212b, 0x212b, -8262, 1},
    {0x2132, 0x2132, 28, 1},
    {0x2160, 0x216f, 16, 1},
    {0x2183, 0x2183, 1, 1},
    {0x24b6, 0x24cf, 26, 1},
    {0x2c00, 0x2c2f, 48, 1},
    {0x2c60, 0x2c60, 1, 1},
    {0x2c62, 0x2c62, -10743, 1},
    {0x2c63, 0x2c63, -3814, 1},
    {0x2c64, 0x2c64, -10727, 1},
    {0x2c67, 0x2c6b, 1, 2},
    {0x2c6d, 0x2c6d, -10780, 1},
    {0x2c6e, 0x2c6e, -10749, 1},
    {0x2c6f, 0x2c6f, -10783, 1},
    {0x2c70, 0x2c70, -10782, 1},
    {0x2c72, 0x2c72, 1, 1},
    {0x2c75, 0x2c75, 1, 1},
    {0x2c7e, 0x2c7f, -10815, 1},
    {0x2c80, 0x2ce2, 1, 2},
    {0x2ceb, 0x2ced, 1, 2},
    {0x2cf2, 0x2cf2, 1, 1},
    {0xa640, 0xa66c, 1, 2},
    {0xa680, 0xa69a, 1, 2},
    {0xa722, 0xa72e, 1, 2},
    {0xa732, 0xa76e, 1, 2},
    {0xa779, 0xa77b, 1, 2},
    {0xa77d, 0xa77d, -35332, 1},
    {0xa77e, 0xa786, 1, 2},
    {0xa78b, 0xa78b, 1, 1},
    {0xa78d, 0xa78d, -42280, 1},
    {0xa790, 0xa792, 1, 2},
    {0xa796, 0xa7a8, 1, 2},
    {0xa7aa, 0xa7aa, -42308, 1},
    {0xa7ab, 0xa7ab, -42319, 1},
    {0xa7ac, 0xa7ac, -42315, 1},
    {0xa7ad, 0xa7ad, -42305, 1},
    {0xa7ae, 0xa7ae, -42308, 1},
    {0xa7b0, 0xa7b0, -42258, 1},
    {0xa7b1, 0xa7b1, -42282, 1},
    {0xa7b2, 0xa7b2, -42261, 1},
    {0xa7b3, 0xa7b3, 928, 1},
    {0xa7b4, 0xa7c2, 1, 2},
    {0xa7c4, 0xa7c4, -48, 1},
    {0xa7c5, 0xa7c5, -42307, 1},
    {0xa7c6, 0xa7c6, -35384, 1},
    {0xa7c7, 0xa7c9, 1, 2},
    {0xa7d0, 0xa7d0, 1, 1},
    {0xa7d6, 0xa7d8, 1, 2},
    {0xa7f5, 0xa7f5, 1, 1},
    {0xab70, 0xabbf, -38864, 1},
    {0xff21, 0xff3a, 32, 1},
    {0x10400, 0x10427, 40, 1},
    {0x104b0, 0x104d3, 40, 1},
    {0x10570, 0x1057a, 39, 1},
    {0x1057c, 0x1058a, 39, 1},
    {0x1058c, 0x10592, 39, 1},
    {0x10594, 0x10595, 39, 1},
    {0x10c80, 0x10cb2, 64, 1},
    {0x118a0, 0x118bf, 32, 1},
    {0x16e40, 0x16e5f, 32, 1},
    {0x1e900, 0x1e921, 34, 1},
};

static const struct fold_expansion fold_expansions[] = {
    {0xdf, {0x73, 0x73, 0x0}},
    {0x130, {0x69, 0x307, 0x0}},
    {0x149, {0x2bc, 0x6e, 0x0}},
    {0x1f0, {0x6a, 0x30c, 0x0}},
    {0x390, {0x3b9, 0x308, 0x301}},
    {0x3b0, {0x3c5, 0x308, 0x301}},
    {0x587, {0x565, 0x582, 0x0}},
    {0x1e96, {0x68, 0x331, 0x0}},
    {0x1e97, {0x74, 0x308, 0x0}},
    {0x1e98, {0x77, 0x30a, 0x0}},
    {0x1e99, {0x79, 0x30a, 0x0}},
    {0x1e9a, {0x61, 0x2be, 0x0}},
    {0x1e9e, {0x73, 0x73, 0x0}},
    {0x1f50, {0x3c5, 0x313, 0x0}},
    {0x1f52, {0x3c5, 0x313, 0x300}},
    {0x1f54, {0x3c5, 0x313, 0x301}},
    {0x1f56, {0x3c5, 0x313, 0x342}},
    {0x1f80, {0x1f00, 0x3b9, 0x0}},
    {0x1f81, {0x1f01, 0x3b9, 0x0}},
    {0x1f82, {0x1f02, 0x3b9, 0x0}},
    {0x1f83, {0x1f03, 0x3b9, 0x0}},
    {0x1f84, {0x1f04, 0x3b9, 0x0}},
    {0x1f85, {0x1f05, 0x3b9, 0x0}},
    {0x1f86, {0x1f06, 0x3b9, 0x0}},
    {0x1f87, {0x1f07, 0x3b9, 0x0}},
    {0x1f88, {0x1f00, 0x3b9, 0x0}},
    {0x1f89, {0x1f01, 0x3b9, 0x0}},
    {0x1f8a, {0x1f02, 0x3b9, 0x0}},
    {0x1f8b, {0x1f03, 0x3b9, 0x0}},
    {0x1f8c, {0x1f04, 0x3b9, 0x0}},
    {0x1f8d, {0x1f05, 0x3b9, 0x0}},
    {0x1f8e, {0x1f06, 0x3b9, 0x0}},
    {0x1f8f, {0x1f07, 0x3b9, 0x0}},
    {0x1f90, {0x1f20, 0x3b9, 0x0}},
    {0x1f91, {0x1f21, 0x3b9, 0x0}},
    {0x1f92, {0x1f22, 0x3b9, 0x0}},
    {0x1f93, {0x1f23, 0x3b9, 0x0}},
    {0x1f94, {0x1f24, 0x3b9, 0x0}},
    {0x1f95, {0x1f25, 0x3b9, 0x0}},
    {0x1f96, {0x1f26, 0x3b9, 0x0}},
    {0x1f97, {0x1f27, 0x3b9, 0x0}},
    {0x1f98, {0x1f20, 0x3b9, 0x0}},
    {0x1f99, {0x1f21, 0x3b9, 0x0}},
    {0x1f9a, {0x1f22, 0x3b9, 0x0}},
    {0x1f9b, {0x1f23, 0x3b9, 0x0}},
    {0x1f9c, {0x1f24, 0x3b9, 0x0}},
    {0x1f9d, {0x1f25, 0x3b9, 0x0}},
    {0x1f9e, {0x1f26, 0x3b9, 0x0}},
    {0x1f9f, {0x1f27, 0x3b9, 0x0}},
    {0x1fa0, {0x1f60, 0x3b9, 0x0}},
    {0x1fa1, {0x1f61, 0x3b9, 0x0}},
    {0x1fa2, {0x1f62, 0x3b9, 0x0}},
    {0x1fa3, {0x1f63, 0x3b9, 0x0}},
    {0x1fa4, {0x1f64, 0x3b9, 0x0}},
    {0x1fa5, {0x1f65, 0x3b9, 0x0}},
    {0x1fa6, {0x1f66, 0x3b9, 0x0}},
    {0x1fa7, {0x1f67, 0x3b9, 0x0}},
    {0x1fa8, {0x1f60, 0x3b9, 0x0}},
    {0x1fa9, {0x1f61, 0x3b9, 0x0}},
    {0x1faa, {0x1f62, 0x3b9, 0x0}},
    {0x1fab, {0x1f63, 0x3b9, 0x0}},
    {0x1fac, {0x1f64, 0x3b9, 0x0}},
    {0x1fad, {0x1f65, 0x3b9, 0x0}},
    {0x1fae, {0x1f66, 0x3b9, 0x0}},
    {0x1faf, {0x1f67, 0x3b9, 0x0}},
    {0x1fb2, {0x1f70, 0x3b9, 0x0}},
    {0x1fb3, {0x3b1, 0x3b9, 0x0}},
    {0x1fb4, {0x3ac, 0x3b9, 0x0}},
    {0x1fb6, {0x3b1, 0x342, 0x0}},
    {0x1fb7, {0x3b1, 0x342, 0x3b9}},
    {0x1fbc, {0x3b1, 0x3b9, 0x0}},
    {0x1fc2, {0x1f74, 0x3b9, 0x0}},
    {0x1fc3, {0x3b7, 0x3b9, 0x0}},
    {0x1fc4, {0x3ae, 0x3b9, 0x0}},
    {0x1fc6, {0x3b7, 0x342, 0x0}},
    {0x1fc7, {0x3b7, 0x342, 0x3b9}},
    {0x1fcc, {0x3b7, 0x3b9, 0x0}},
    {0x1fd2, {0x3b9, 0x308, 0x300}},
    {0x1fd3, {0x3b9, 0x308, 0x301}},
    {0x1fd6, {0x3b9, 0x342, 0x0}},
    {0x1fd7, {0x3b9, 0x308, 0x342}},
    {0x1fe2, {0x3c5, 0x308, 0x300}},
    {0x1fe3, {0x3c5, 0x308, 0x301}},
    {0x1fe4, {0x3c1, 0x313, 0x0}},
    {0x1fe6, {0x3c5, 0x342, 0x0}},
    {0x1fe7, {0x3c5, 0x308, 0x342}},
    {0x1ff2, {0x1f7c, 0x3b9, 0x0}},
    {0x1ff3, {0x3c9, 0x3b9, 0x0}},
    {0x1ff4, {0x3ce, 0x3b9, 0x0}},
    {0x1ff6, {0x3c9, 0x342, 0x0}},
    {0x1ff7, {0x3c9, 0x342, 0x3b9}},
    {0x1ffc, {0x3c9, 0x3b9, 0x0}},
    {0xfb00, {0x66, 0x66, 0x0}},
    {0xfb01, {0x66, 0x69, 0x0}},
    {0xfb02, {0x66, 0x6c, 0x0}},
    {0xfb03, {0x66, 0x66, 0x69}},
    {0xfb04, {0x66, 0x66, 0x6c}},
    {0xfb05, {0x73, 0x74, 0x0}},
    {0xfb06, {0x73, 0x74, 0x0}},
    {0xfb13, {0x574, 0x576, 0x0}},
    {0xfb14, {0x574, 0x565, 0x0}},
    {0xfb15, {0x574, 0x56b, 0x0}},
    {0xfb16, {0x57e, 0x576, 0x0}},
    {0xfb17, {0x574, 0x56d, 0x0}},
};
/* Fold tables: end */

static uint32_t read_utf8(const unsigned char **cursor, const unsigned char *end)
{
    const unsigned char *text = *cursor;
    unsigned first = *text++;
    *cursor = text;
    if (first < 0x80)
        return first;

    /* Preserve malformed bytes individually so unrelated labels stay distinct. */
    uint32_t invalid = 0x110000 + first;
    if (first < 0xc2 || first > 0xf4)
        return invalid;
    unsigned count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    if ((size_t)(end - text) < count)
        return invalid;
    uint32_t code = first & (0x7f >> (count + 1));
    for (unsigned i = 0; i < count; ++i)
    {
        if ((text[i] & 0xc0) != 0x80)
            return invalid;
        code = (code << 6) | (text[i] & 0x3f);
    }
    if ((count == 2 && code < 0x800) || (count == 3 && code < 0x10000) ||
        code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
        return invalid;
    *cursor = text + count;
    return code;
}

static bool label_space(uint32_t code)
{
    return code == ' ' || (code >= '\t' && code <= '\r') || code == 0x85 ||
           code == 0xa0 || code == 0x1680 || (code >= 0x2000 && code <= 0x200a) ||
           code == 0x2028 || code == 0x2029 || code == 0x202f ||
           code == 0x205f || code == 0x3000;
}

static struct label_span trimmed_label(const char *text, size_t size)
{
    const unsigned char *start = (const unsigned char *)text;
    const unsigned char *end = start + size;
    while (start < end)
    {
        const unsigned char *next = start;
        if (!label_space(read_utf8(&next, end)))
            break;
        start = next;
    }
    while (end > start)
    {
        const unsigned char *last = end - 1;
        while (last > start && (*last & 0xc0) == 0x80)
            --last;
        const unsigned char *next = last;
        if (!label_space(read_utf8(&next, end)) || next != end)
            break;
        end = last;
    }
    return (struct label_span) {start, end - start};
}

static struct label_span raw_label(const char *text)
{
    return (struct label_span) {(const unsigned char *)text, rb->strlen(text)};
}

static bool missing_label(struct label_span label)
{
    return !label.size ||
           (label.size == sizeof(UNTAGGED) - 1 &&
            !rb->strncasecmp((const char *)label.text, UNTAGGED, label.size));
}

struct fold_cursor {
    const unsigned char *next, *end;
    uint32_t pending[2];
};

static struct fold_cursor fold_label(struct label_span label)
{
    return (struct fold_cursor) {.next = label.text, .end = label.text + label.size};
}

static uint32_t next_folded(struct fold_cursor *cursor)
{
    if (cursor->pending[0])
    {
        uint32_t code = cursor->pending[0];
        cursor->pending[0] = cursor->pending[1];
        cursor->pending[1] = 0;
        return code;
    }
    if (cursor->next == cursor->end)
        return 0;

    uint32_t code = read_utf8(&cursor->next, cursor->end);
    if (code < 128)
        return code >= 'A' && code <= 'Z' ? code + ('a' - 'A') : code;

    size_t low = 0, high = ARRAYLEN(fold_ranges);
    while (low < high)
    {
        size_t mid = low + (high - low) / 2;
        const struct fold_range *range = &fold_ranges[mid];
        if (code < range->first)
            high = mid;
        else if (code > range->last)
            low = mid + 1;
        else if (range->step == 1 || ((code - range->first) & 1) == 0)
            return code + range->delta;
        else
            break;
    }

    low = 0;
    high = ARRAYLEN(fold_expansions);
    while (low < high)
    {
        size_t mid = low + (high - low) / 2;
        const struct fold_expansion *entry = &fold_expansions[mid];
        if (code < entry->code)
            high = mid;
        else if (code > entry->code)
            low = mid + 1;
        else
        {
            cursor->pending[0] = entry->folded[1];
            cursor->pending[1] = entry->folded[2];
            return entry->folded[0];
        }
    }
    return code;
}

static int compare_labels(struct label_span a, struct label_span b)
{
    struct fold_cursor left = fold_label(a), right = fold_label(b);
    for (;;)
    {
        uint32_t x = next_folded(&left), y = next_folded(&right);
        if (x != y)
            return x < y ? -1 : 1;
        if (!x)
            return 0;
    }
}

static bool next_composer_label(const char **cursor, struct label_span *label)
{
    while (*cursor)
    {
        const char *start = *cursor;
        const char *separator = rb->strchr(start, ';');
        size_t size = separator ? (size_t)(separator - start) : rb->strlen(start);
        *cursor = separator ? separator + 1 : NULL;
        *label = trimmed_label(start, size);
        if (!missing_label(*label))
            return true;
    }
    return false;
}

static bool composer_matches(const char *composer, const char *filter)
{
    struct label_span wanted = trimmed_label(filter, rb->strlen(filter));
    if (missing_label(wanted))
        return false;

    /* Older versions let users save the whole value, including any separators. */
    if (rb->strchr(filter, ';'))
        return !compare_labels(trimmed_label(composer, rb->strlen(composer)), wanted);

    struct label_span label;
    while (next_composer_label(&composer, &label))
        if (!compare_labels(label, wanted))
            return true;
    return false;
}

static bool station_matches(const struct station *station, long release_year, char *tag)
{
    if ((station->from || station->to) &&
        (release_year <= 0 || (station->from && release_year < station->from) ||
                              (station->to && release_year > station->to)))
        return false;
    if (station->genre[0] &&
        (!rb->tagcache_retrieve(&search, search.idx_id, tag_genre, tag, TAGCACHE_BUFSZ) ||
         !rb->strcmp(tag, UNTAGGED) || rb->strcasecmp(tag, station->genre)))
        return false;
    return !station->composer[0] ||
           (rb->tagcache_retrieve(&search, search.idx_id, tag_composer, tag, TAGCACHE_BUFSZ) &&
            composer_matches(tag, station->composer));
}
/* Shared matching: end */

/* Shared names: begin */
static bool has_text(const char *text)
{
    return trimmed_label(text, rb->strlen(text)).size != 0;
}

static bool has_filters(const struct station *station)
{
    return station->from || station->to || has_text(station->genre) || has_text(station->composer);
}

static size_t append_name(char *name, struct label_span label, size_t budget)
{
    size_t size = MIN(label.size, budget);
    while (size && size < label.size && (label.text[size] & 0xc0) == 0x80)
        --size;
    while (size && label.text[size - 1] == ' ')
        --size;
    rb->memcpy(name, label.text, size);
    name[size] = '\0';
    return size;
}

static void suggest_name(char *name)
{
    char years[20] = "";
    if (draft.from && draft.to && draft.from != draft.to)
        rb->snprintf(years, sizeof(years), "%u-%u", (unsigned)draft.from, (unsigned)draft.to);
    else if (draft.from && draft.to)
        rb->snprintf(years, sizeof(years), "%u", (unsigned)draft.from);
    else if (draft.from)
        rb->snprintf(years, sizeof(years), "From %u", (unsigned)draft.from);
    else if (draft.to)
        rb->snprintf(years, sizeof(years), "Through %u", (unsigned)draft.to);

    struct label_span composer = trimmed_label(draft.composer, rb->strlen(draft.composer));
    struct label_span genre = trimmed_label(draft.genre, rb->strlen(draft.genre));
    if (!composer.size && !genre.size)
    {
        rb->snprintf(name, STATION_NAME_SIZE, "%s FM", years[0] ? years : "Library");
        return;
    }

    char suffix[24];
    if (years[0])
        rb->snprintf(suffix, sizeof(suffix), " %s%s", years, composer.size ? "" : " FM");
    else
        rb->strlcpy(suffix, composer.size ? "" : " FM", sizeof(suffix));

    size_t available = STATION_NAME_SIZE - 1 - rb->strlen(suffix);
    size_t written;
    if (composer.size && genre.size)
    {
        size_t genre_room = MIN(genre.size, (available - 3) / 3);
        written = append_name(name, composer, available - 3 - genre_room);
        rb->memcpy(name + written, " / ", 3);
        written += 3;
        written += append_name(name + written, genre, available - written);
    }
    else
        written = append_name(name, composer.size ? composer : genre, available);
    rb->strlcpy(name + written, suffix, STATION_NAME_SIZE - written);
}
/* Shared names: end */

/* Shared picker: begin */
struct tag_picker {
    uint16_t *items;
    size_t tail;
    unsigned count, slots;
};

static const char *picker_label(uint16_t offset)
{
    return (const char *)candidates + offset;
}

static const char *tag_choice(int item, void *data, char *buffer, size_t size)
{
    const struct tag_picker *picker = data;
    (void)buffer;
    (void)size;
    if (item == 0)
        return "Any";
    if (item == 1)
        return "Type a tag...";
    return picker_label(picker->items[item - 2]);
}

static int tag_picker_event(int action, struct gui_synclist *list)
{
    (void)list;
    if (action == ACTION_STD_MENU)
        return ACTION_STD_CANCEL;
    if (action != SYS_USB_CONNECTED)
        return action;
    handle_usb(action);
    return ACTION_STD_CANCEL;
}

static bool add_picker_label(struct tag_picker *picker, struct label_span label)
{
    unsigned slot = 0;
    if (picker->slots)
    {
        struct fold_cursor cursor = fold_label(label);
        uint32_t hash = 2166136261u, code;
        while ((code = next_folded(&cursor)))
            hash = (hash ^ code) * 16777619u;
        slot = hash & (picker->slots - 1);
        while (candidates[slot])
        {
            if (!compare_labels(raw_label(picker_label(candidates[slot])), label))
                return true;
            slot = (slot + 1) & (picker->slots - 1);
        }
        if (picker->count * 4 >= picker->slots * 3)
            return false;
    }

    size_t head = (picker->slots + picker->count + 1) * sizeof(*candidates);
    if (head + label.size + 1 > picker->tail)
        return false;
    picker->tail -= label.size + 1;
    char *text = (char *)candidates + picker->tail;
    rb->memcpy(text, label.text, label.size);
    text[label.size] = '\0';
    picker->items[picker->count++] = picker->tail;
    if (picker->slots)
        candidates[slot] = picker->tail;
    return true;
}

static int compare_picker_labels(const void *left, const void *right)
{
    return compare_labels(raw_label(picker_label(*(const uint16_t *)left)),
                          raw_label(picker_label(*(const uint16_t *)right)));
}

static void edit_tag(int tag, char *value)
{
    /* The list owns the existing candidate buffer until it closes. */
    char text[TAGCACHE_BUFSZ];
    struct tag_picker picker = {.tail = MIN(capacity * sizeof(*candidates), UINT16_MAX)};
    if (tag == tag_composer && picker.tail >= 16)
    {
        picker.slots = 1;
        while (picker.slots < 4096 && (picker.slots * 2) * 8 <= picker.tail)
            picker.slots *= 2;
        rb->memset(candidates, 0, picker.slots * sizeof(*candidates));
    }
    picker.items = candidates + picker.slots;

    bool full = false;
    int action = ACTION_NONE;
    long next_event = *rb->current_tick + HZ / 4;
    if (rb->tagcache_search(&search, tag))
    {
        while (!full && rb->tagcache_get_next(&search, text, sizeof(text)))
        {
            if (TIME_AFTER(*rb->current_tick, next_event))
            {
                next_event = *rb->current_tick + HZ / 4;
                rb->yield();
                action = rb->get_action(CONTEXT_LIST, TIMEOUT_NOBLOCK);
                if (action == ACTION_STD_MENU || action == ACTION_STD_CANCEL || action == SYS_USB_CONNECTED)
                    break;
            }
            if (tag == tag_composer)
            {
                const char *cursor = text;
                struct label_span label;
                while (next_composer_label(&cursor, &label))
                    if (!add_picker_label(&picker, label))
                    {
                        full = true;
                        break;
                    }
            }
            else if (!missing_label(raw_label(text)))
                full = !add_picker_label(&picker, raw_label(text));
        }
    }
    rb->tagcache_search_finish(&search);
    if (action == SYS_USB_CONNECTED)
        handle_usb(action);
    if (usb || action == ACTION_STD_MENU || action == ACTION_STD_CANCEL)
        return;

    if (tag == tag_composer)
        rb->qsort(picker.items, picker.count, sizeof(*picker.items), compare_picker_labels);
    int focus = value[0] ? 1 : 0;
    for (unsigned i = 0; value[0] && i < picker.count; ++i)
    {
        const char *entry = picker_label(picker.items[i]);
        bool matches = tag == tag_composer ? !compare_labels(raw_label(entry),
            trimmed_label(value, rb->strlen(value))) : !rb->strcasecmp(entry, value);
        if (matches)
        {
            focus = i + 2;
            break;
        }
    }
    if (full)
        rb->splash(HZ, "List is full. Use Type a tag for other values.");

    struct simplelist_info info;
    rb->simplelist_info_init(&info, tag == tag_genre ? "Genre" : "Composer", picker.count + 2, &picker);
    info.selection = focus;
    info.get_name = tag_choice;
    info.action_callback = tag_picker_event;
    info.hide_theme = true;
    if (rb->simplelist_show_list(&info))
    {
        usb = true;
        flush_radio(NULL);
    }
    if (usb || info.selection < 0)
        return;
    if (info.selection == 0)
        value[0] = '\0';
    else if (info.selection == 1)
    {
        rb->strlcpy(text, value, sizeof(text));
        if (rb->kbd_input(text, sizeof(text), NULL) != 0)
            return;
        struct label_span label = trimmed_label(text, rb->strlen(text));
        if (tag == tag_composer && rb->strchr((const char *)label.text, ';'))
        {
            rb->splash(HZ, "Enter one Composer label here.");
            return;
        }
        rb->memcpy(value, label.text, label.size);
        value[label.size] = '\0';
    }
    else
        rb->strlcpy(value, tag_choice(info.selection, &picker, NULL, 0), TAGCACHE_BUFSZ);
}
/* Shared picker: end */
