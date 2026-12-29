# Implementation notes

## Runtime ownership

```mermaid
flowchart LR
  B[Buttons] --> I[GPIO ISR]
  I --> Q[Raw edge queue: 16]
  Q --> IN[Input task: priority 5]
  IN --> E[Semantic queue: 32]
  IN --> P[Power state mailbox: 1]
  E --> R[Reader task: priority 2]
  P --> R
  R --> REQ[Display request: 1]
  REQ --> D[Display task: priority 3]
  D --> ACK[Completion + cookie: 1]
  ACK --> R
  R --> SD[microSD files]
  D --> EP[E-paper]
```

The reader owns navigation, filesystem/font reads, and framebuffer mutation.
The display owns its panel handle. A rendered buffer is lent until a matching
completion, including on errors; the reader cannot render into it meanwhile.
Actions arriving during rendering or a pending render are coalesced, rather than
applied against a stale page. Progress commits only after successful completion.

Input ISRs use FromISR queue APIs and no file/SPI calls. The input task resamples
GPIO levels after overflow. Sleep/wake use an overwrite mailbox, keeping them
out of a potentially full tap queue. The reader flushes stale taps on power events.

SPI2 initialization is shared and serialized. Both CS lines are inactive while
SD enters SPI mode and mounts FAT32. Only then does the panel task attach/run.
ESP-IDF arbitrates separate SPI devices. The application mutex covers panel
transfers and mounting, never glyph rendering, SD-backed layout, queue waits,
or BUSY waits. This avoids locking SD out during refresh or recursively locking
when a font read needs SPI.

The diagnostic T02 bring-up remains a separate opt-in boot path, never concurrent
with the full reader; it owns SPI2 temporarily and requires SD removal.

## Memory and source-level limits

| Resource | Current limit/default |
| --- | --- |
| Host framebuffer | One 66,240-byte 1-bit native scan buffer |
| Display DMA scratch | 1,024 bytes |
| Task stacks | Reader 16,384; display 4,096; input 3,072 bytes |
| Font allocator | 96 KiB cap, one active face/current glyph |
| FreeType raster scratch | 4 KiB stack pool, 8 module slots |
| JPEG work pool | 8,192 bytes; baseline JPEG |
| Image dimensions | At most 2,048×2,048; compressed entry ≤8 MiB |
| PNG | Streaming scan decoder; alpha composited onto white |
| EPUB file | At most 128 MiB |
| ZIP entries / manifest / spine | 1,024 / 512 / 256 |
| Uncompressed XHTML chapter | 2 MiB |
| Normalized chapter cache | 12 MiB per chapter |
| XML markup / nesting / comment | 2,048 bytes / 64 levels / 65,536 bytes |
| XML text chunks | About 512 bytes plus bounded entity lookahead |
| Path | 255 bytes, resolved inside EPUB root |
| Library | 128 books; recursion depth 4 |
| Layout word scratch | 128 code points; longer words can split |
| Page history | 8,192 checksummed transitions per layout cache |
| Backward fallback | At most 8,192 pages scanned within a chapter |
| Reading font sizes | 18, 22, 24, 28, 32, 36, 40 pixels |

JPEG is decoded in tiles and PNG by scan state; there is no RGB image framebuffer.
Images preserve proportions and use ordered dithering, with placeholders on failure.
The reader never loads a whole font or book into RAM. Stored/deflated ZIP entries
are streamed to bounded caches and verified by CRC. Long CRC/decode/parse/layout
loops yield so the idle task and input can run. Reflow preserves a content anchor,
not a page number. Previous-page history is cached on SD with a font-sensitive key.

FreeType host allocator peak with the supplied faces in the test was 60,704 bytes.
Compiler stack reports after pool reduction show approximately 4.3 KiB for layout
and 4.1 KiB for mono rasterization **per function**, not total call-chain usage.
These are not C3 high-water/heap measurements. Check the serial diagnostics under
combined workloads; the >=32 KiB free-heap target remains an open device gate.
C++ allocation failures unwind resources into a retry/error path using a 4 KiB
emergency exception pool. FreeType also has its own checked allocation cap.

## Recovery and persistence

Book metadata/spine/nav use bounded incremental XML parsing; no browser engine,
scripts, custom/external entity expansion, embedded fonts or publisher CSS engine.
CDATA is streamed without entity expansion. NCX and EPUB 3 nav labels map to spine
chapters; fragment-level TOC sections are not separate chapter entries.

Normalized content caches have version, identity and CRC; corrupt ones rebuild on
reopen. Anchors identify spine item and normalized content offset, with dedicated
image records. Two alternating fixed-size journal slots carry checksums/sequence;
a truncated newest record falls back to the older valid record. Files are flushed
and synced, but physical card/controller power-loss guarantees require testing.
The last-book pointer is also journaled. Card migration/renamed paths can require
manual selection; per-book state uses content identity.

At boot, an SD initialization failure holds all panel traffic off, preserving its
last image and reporting via USB serial. Button actions retry. A new graphical
missing-card screen cannot safely be assumed on an uninitialized shared bus.
This is a known departure from the original graphical recovery wish.

The error-screen retry closes book/font handles and remounts SD before reopening.
If remount fails, panel requests fail without SPI traffic until SD is initialized
again. Hot removal during writes remains unsafe for the filesystem; recoverable
errors do not guarantee protection against card/filesystem corruption.

On display faults, the frame returns to the reader without progress advancement.
Next attempts reinitialize the panel. Optional PWR is driven low on shutdown;
without it, failed panel sleep can require disconnecting panel power.

## Remaining device acceptance

All software exists and automated host acceptance is available. Do not mark the
hardware-dependent parent tasks complete from compilation or simulation alone.

- Supply/verify GPIOs, PWR wiring, button polarity/strapping and actual panel scan
  direction. Verify the T02 numbered/UP pattern and retained image.
- Exercise actual buttons, debounce/chords, raw/semantic queue overflow and wake.
- Verify SD/display coexistence and SD access during BUSY, error/remount behavior.
- Measure peak/minimum/largest heap and all task stack margins with fonts, large
  images, long chapters and repeated transitions; meet the 32 KiB free target.
- Measure actual page/open/refresh latency and BUSY stuck-high/stuck-low recovery.
- Test physical restart/interrupted save, independent book positions, cache recovery,
  manual sleep/wake and retained image on the USB prototype.

Partial refresh, actual CPU sleep and battery optimization remain deferred; this
release uses full refresh, controller sleep after updates, and application sleep.
