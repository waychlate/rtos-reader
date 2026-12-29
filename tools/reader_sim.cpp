#include "reader_application.hpp"
#include <array>
#include <cstdio>
#include <string>
using namespace reader;
int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: reader_sim SD_ROOT OUTPUT.pbm [commands]\nCommands: < > "
                        "previous/next, m hold-left, s hold-right, z sleep, w wake\n");
        return 2;
    }
    Application app(argv[1]);
    static std::array<uint8_t, READER_FRAMEBUFFER_BYTES> frame;
    auto present = [&]() {
        for (unsigned i = 0; i < 4; i++) {
            if (!app.render(frame.data()))
                break;
            if (!app.displayed(true))
                break;
        }
    };
    present();
    if (argc > 3)
        for (char c : std::string(argv[3])) {
            reader_event_t e = c == '<'   ? READER_EVENT_LEFT
                               : c == '>' ? READER_EVENT_RIGHT
                               : c == 'm' ? READER_EVENT_HOLD_LEFT
                               : c == 's' ? READER_EVENT_HOLD_RIGHT
                               : c == 'z' ? READER_EVENT_SLEEP
                               : c == 'w' ? READER_EVENT_WAKE
                                          : READER_EVENT_NONE;
            if (app.event(e))
                present();
        }
    FILE *f = fopen(argv[2], "wb");
    if (!f)
        return 1;
    fprintf(f, "P4\n552 960\n");
    for (unsigned y = 0; y < 960; y++)
        for (unsigned x = 0; x < 552; x += 8) {
            unsigned char b = 0;
            for (unsigned bit = 0; bit < 8; bit++)
                if (!(frame[(551 - x - bit) * 120 + y / 8] & (0x80 >> (y % 8))))
                    b |= (unsigned char)(0x80 >> bit);
            if (fputc(b, f) == EOF) {
                fclose(f);
                return 1;
            }
        }
    if (fclose(f))
        return 1;
    printf("view=%d chapter=%lu offset=%lu font=%u asleep=%d font_peak=%zu\n", (int)app.view(),
           (unsigned long)app.position().spine, (unsigned long)app.position().offset,
           app.font_size(), app.sleeping(), app.font_peak());
    return 0;
}
