#include "reader_render.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <pngle.h>
#include <tjpgd.h>
namespace reader {
struct ImageContext {
    FILE *file = nullptr;
    uint8_t *frame = nullptr;
    unsigned sw = 0, sh = 0, dw = 0, dh = 0;
    int left = 0, top = 0;
    bool done = false;
    unsigned work = 0;
    void dimensions(unsigned w, unsigned h) {
        sw = w;
        sh = h;
        dw = std::min(w, 504u);
        dh = (unsigned)((uint64_t)h * dw / w);
        if (dh > 840) {
            dh = 840;
            dw = (unsigned)((uint64_t)w * dh / h);
        }
        dw = std::max(dw, 1u);
        dh = std::max(dh, 1u);
        left = (552 - (int)dw) / 2;
        top = 50 + (840 - (int)dh) / 2;
    }
    void pixel(unsigned x, unsigned y, const uint8_t *rgba) {
        if (x >= sw || y >= sh)
            return;
        unsigned x0 = (unsigned)(((uint64_t)x * dw + sw - 1) / sw),
                 x1 = (unsigned)(((uint64_t)(x + 1) * dw + sw - 1) / sw);
        unsigned y0 = (unsigned)(((uint64_t)y * dh + sh - 1) / sh),
                 y1 = (unsigned)(((uint64_t)(y + 1) * dh + sh - 1) / sh);
        unsigned gray = (77u * rgba[0] + 150u * rgba[1] + 29u * rgba[2]) >> 8;
        gray = (gray * rgba[3] + 255u * (255 - rgba[3])) / 255;
        static const uint8_t bayer[4][4] = {
            {0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
        for (unsigned yy = y0; yy < y1; yy++)
            for (unsigned xx = x0; xx < x1; xx++)
                reader_framebuffer_pixel(frame, left + (int)xx, top + (int)yy,
                                         gray < 8u + 16u * bayer[yy % 4][xx % 4]);
    }
};
static uint32_t big32(const uint8_t *b) {
    return (uint32_t(b[0]) << 24) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 8) | b[3];
}
static void png_draw(pngle_t *p, uint32_t x, uint32_t y, uint32_t w, uint32_t h,
                     const uint8_t rgba[4]) {
    auto *s = (ImageContext *)pngle_get_user_data(p);
    for (uint32_t yy = 0; yy < h && y + yy < s->sh; yy++)
        for (uint32_t xx = 0; xx < w && x + xx < s->sw; xx++)
            s->pixel(x + xx, y + yy, rgba);
    s->work += w * h;
    if (s->work >= 8192) {
        s->work = 0;
        cooperate();
    }
}
static void png_done(pngle_t *p) {
    ((ImageContext *)pngle_get_user_data(p))->done = true;
}
static size_t jpeg_read(JDEC *j, uint8_t *buffer, size_t count) {
    auto *s = (ImageContext *)j->device;
    if (buffer)
        return fread(buffer, 1, count, s->file);
    return fseek(s->file, (long)count, SEEK_CUR) == 0 ? count : 0;
}
static int jpeg_draw(JDEC *j, void *bitmap, JRECT *r) {
    auto *s = (ImageContext *)j->device;
    const uint8_t *rgb = (uint8_t *)bitmap;
    for (unsigned y = r->top; y <= r->bottom; y++)
        for (unsigned x = r->left; x <= r->right; x++) {
            uint8_t rgba[4] = {rgb[0], rgb[1], rgb[2], 255};
            s->pixel(x, y, rgba);
            rgb += 3;
        }
    if (++s->work % 64 == 0)
        cooperate();
    return 1;
}
bool draw_image(const std::string &path, uint8_t *frame, std::string &error) {
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) {
        error = "Cannot open illustration";
        return false;
    }
    ScopedFile file_guard(f);
    ImageContext s;
    s.file = f;
    s.frame = frame;
    uint8_t header[33];
    size_t n = fread(header, 1, sizeof header, f);
    fseek(f, 0, SEEK_SET);
    bool ok = false;
    if (n >= 33 && !memcmp(header, "\x89PNG\r\n\x1a\n", 8)) {
        unsigned w = big32(header + 16), h = big32(header + 20);
        if (memcmp(header + 12, "IHDR", 4) || !w || !h || w > 2048 || h > 2048) {
            error = "PNG dimension limit";
            close_file(f);
            return false;
        }
        s.dimensions(w, h);
        pngle_t *p = pngle_new();
        if (!p) {
            error = "PNG memory limit";
            close_file(f);
            return false;
        }
        std::unique_ptr<pngle_t, decltype(&pngle_destroy)> png_guard(p, pngle_destroy);
        pngle_set_user_data(p, &s);
        pngle_set_draw_callback(p, png_draw);
        pngle_set_done_callback(p, png_done);
        std::array<uint8_t, 1024> data;
        size_t used = 0, total = 0;
        ok = true;
        while (!s.done) {
            size_t got = fread(data.data() + used, 1, data.size() - used, f);
            used += got;
            total += got;
            if (total > MaxImage) {
                ok = false;
                break;
            }
            int eaten = pngle_feed(p, data.data(), used);
            if (eaten < 0) {
                ok = false;
                error = pngle_error(p);
                break;
            }
            if ((size_t)eaten > used) {
                ok = false;
                break;
            }
            used -= (size_t)eaten;
            if (used)
                memmove(data.data(), data.data() + eaten, used);
            if (!got && !s.done) {
                ok = false;
                break;
            }
            if (used == data.size()) {
                ok = false;
                break;
            }
            cooperate();
        }
        ok = ok && s.done;
        png_guard.reset();
    } else if (n >= 2 && header[0] == 0xff && header[1] == 0xd8) {
        void *pool = malloc(8192);
        JDEC jd{};
        if (pool && jd_prepare(&jd, jpeg_read, pool, 8192, &s) == JDR_OK && jd.width && jd.height &&
            jd.width <= 2048 && jd.height <= 2048) {
            s.dimensions(jd.width, jd.height);
            ok = jd_decomp(&jd, jpeg_draw, 0) == JDR_OK;
        }
        free(pool);
    } else
        error = "Unsupported illustration format";
    if (!ok && error.empty())
        error = "Unsupported, corrupt or oversized illustration";
    close_file(f);
    return ok;
}
} // namespace reader
