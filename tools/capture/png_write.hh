#pragma once

// Minimal RGBA8 PNG writer for the developer capture tool. It produces a spec-
// compliant PNG using uncompressed DEFLATE (stored) blocks, CRC-32 and
// Adler-32 — enough for lossless screenshots with no third-party code.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace capture_png {

inline uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        ready = true;
    }
    for (size_t i = 0; i < len; ++i)
        crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return crc;
}

inline uint32_t adler32(const uint8_t *data, size_t len) {
    uint32_t s1 = 1, s2 = 0;
    while (len > 0) {
        const size_t chunk = std::min<size_t>(len, 5552);
        len -= chunk;
        for (size_t i = 0; i < chunk; ++i) {
            s1 += *data++;
            s2 += s1;
        }
        s1 %= 65521u;
        s2 %= 65521u;
    }
    return (s2 << 16) | s1;
}

inline void put_be32(std::vector<uint8_t> &out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>(v & 0xFF));
}

inline bool write_all(FILE *f, const void *data, size_t len) {
    return len == 0 || std::fwrite(data, 1, len, f) == len;
}

inline bool write_chunk(FILE *f, const char type[4], const uint8_t *data, size_t len) {
    uint8_t len_be[4] = {
        static_cast<uint8_t>((len >> 24) & 0xFF),
        static_cast<uint8_t>((len >> 16) & 0xFF),
        static_cast<uint8_t>((len >> 8) & 0xFF),
        static_cast<uint8_t>(len & 0xFF),
    };
    if (!write_all(f, len_be, 4)) return false;
    if (!write_all(f, type, 4)) return false;
    if (data && len && !write_all(f, data, len)) return false;
    uint32_t crc = 0xFFFFFFFFu;
    crc = crc32_update(crc, reinterpret_cast<const uint8_t *>(type), 4);
    if (data && len) crc = crc32_update(crc, data, len);
    crc ^= 0xFFFFFFFFu;
    uint8_t crc_be[4] = {
        static_cast<uint8_t>((crc >> 24) & 0xFF),
        static_cast<uint8_t>((crc >> 16) & 0xFF),
        static_cast<uint8_t>((crc >> 8) & 0xFF),
        static_cast<uint8_t>(crc & 0xFF),
    };
    return write_all(f, crc_be, 4);
}

// Writes an RGBA8 (4 bytes/pixel, packed) image as a PNG.
inline bool write_rgba_png(const char *path, int w, int h, const uint8_t *rgba) {
    if (!path || !rgba || w <= 0 || h <= 0) return false;

    const size_t row_bytes = static_cast<size_t>(w) * 4u;
    const size_t raw_size = static_cast<size_t>(h) * (row_bytes + 1u);
    std::vector<uint8_t> raw(raw_size);
    for (int y = 0; y < h; ++y) {
        uint8_t *dst = raw.data() + static_cast<size_t>(y) * (row_bytes + 1u);
        dst[0] = 0;  // filter type: None
        std::memcpy(dst + 1, rgba + static_cast<size_t>(y) * row_bytes, row_bytes);
    }

    std::vector<uint8_t> idat;
    idat.reserve(2 + raw_size + (raw_size / 65535u + 1u) * 5u + 4u);
    idat.push_back(0x78);  // CMF: deflate, 32K window
    idat.push_back(0x01);  // FLG: no dict, check bits valid
    size_t off = 0;
    while (off < raw_size) {
        const size_t block = std::min<size_t>(65535u, raw_size - off);
        const bool final_block = (off + block == raw_size);
        idat.push_back(final_block ? 0x01 : 0x00);  // BFINAL | BTYPE=00
        idat.push_back(static_cast<uint8_t>(block & 0xFF));
        idat.push_back(static_cast<uint8_t>((block >> 8) & 0xFF));
        const uint16_t nlen = static_cast<uint16_t>(~block);
        idat.push_back(static_cast<uint8_t>(nlen & 0xFF));
        idat.push_back(static_cast<uint8_t>((nlen >> 8) & 0xFF));
        idat.insert(idat.end(), raw.begin() + static_cast<long>(off),
                    raw.begin() + static_cast<long>(off + block));
        off += block;
    }
    put_be32(idat, adler32(raw.data(), raw.size()));

    std::vector<uint8_t> ihdr;
    ihdr.reserve(13);
    put_be32(ihdr, static_cast<uint32_t>(w));
    put_be32(ihdr, static_cast<uint32_t>(h));
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(6);  // colour type: RGBA
    ihdr.push_back(0);  // compression
    ihdr.push_back(0);  // filter
    ihdr.push_back(0);  // interlace

    FILE *f = std::fopen(path, "wb");
    if (!f) return false;
    static const uint8_t signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    bool ok = write_all(f, signature, sizeof signature);
    ok = ok && write_chunk(f, "IHDR", ihdr.data(), ihdr.size());
    ok = ok && write_chunk(f, "IDAT", idat.data(), idat.size());
    ok = ok && write_chunk(f, "IEND", nullptr, 0);
    if (std::fclose(f) != 0) ok = false;
    return ok;
}

}  // namespace capture_png
