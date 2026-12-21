# Thumbnail pipeline

Local originals use the [freedesktop thumbnail cache](https://specifications.freedesktop.org/thumbnail/latest/), shared with Rummage and other desktop applications. Generated entries are ordinary lossless PNGs, not an application-specific container.

## Request and reuse

1. Select the tier from physical display coverage (including display scale and cover cropping): 128, 256, 512 or 1024 pixels on the longest edge.
2. Validate a desktop entry's file URI and modification time. Check file size and Ballpaper's nanosecond timestamp when those optional fields exist. Read the smallest available tier at least as large as requested, downscaling a larger cached entry as necessary.
3. On a miss, try a suitable legacy private thumbnail before decoding the source.
4. Decode at the requested tier. JPEG and WebP use decoder scaling; PNG currently requires a full decode followed by resizing. Every build privately links the bundled libwebp 1.6.0 with `subprojects/packagefiles/libwebp-decode-speed.patch`, which optimises lossy decoding and scaling. Nix and all native packages use the same offline source archive and patch; the system library is used only as an independent pixel-test reference. See [the bundled decoder notes](../vendor/webp/README.md) for provenance and update instructions.
5. Save an unedited, uncropped PNG atomically with private file permissions, using the SUB filter and zlib's RLE strategy at level 1 for fast encoding. Check that the source has not changed during generation. Apply private image adjustments only after obtaining these shared pixels.

The grid and card layouts initially request at most 256px. If their coverage needs a larger image, they retain the initial texture until refinement finishes. Small thumbnails are never upscaled and accepted as a completed larger request. The fullscreen Slices view may request up to 4096px for large or HiDPI coverage; images above the standard cache tiers are decoded on demand and are not written into the desktop cache.

Ordinary layouts load visible and nearby items. The globe retains its separate tiny atlas for its tiles and facet grouping. Provider previews, video posters and square crops continue to use Ballpaper's private WebP cache. Opening a cached PNG itself does not recursively cache another thumbnail of it.

## Warm-up and ownership

App Settings and the random-order background warmer prepare the shared **256px** tier. Manual builds have no byte cap. The background warmer retains a **192 MiB new-write allowance** per run. Existing cache hits consume none of that allowance. Independent background runs have independent allowances.

This is not a total-size cap on the desktop cache. Ballpaper does not scan the shared directory for quotas, lock the whole directory for each write, or evict another application's thumbnails. Shared cache cleanup remains separate. The old 192 MiB per-size pruning policy remains confined to private specialty previews.

## Benchmark performance reports

Normal manual builds no longer collect detailed stage/CPU timings, emit performance events or save JSON reports. The existing progress display and final elapsed-time summary remain. Reports saved by earlier diagnostic builds are left untouched.

The developer `thumbnail-cache-benchmark` explicitly enables profiling and includes a `thumbnail_cache_performance` object in each JSON output line. No wallpaper paths or filenames are included in that object. The benchmark is not built by default or installed with the app; see the commands below to run it when further investigation is useful.

The report includes status, timestamp, total/processed/created/cached/failed counts, worker count, available memory at startup, requested scheduling priority, written bytes, source bytes read, source formats detected from file contents, source pixel counts and scaled JPEG/WebP decode counts. `write_limit_bytes: null` means unlimited. `wall_seconds` includes library discovery and joining workers; `created_per_second` uses that full interval. This does not claim that the OS file cache was cold.

The `webp` object records the runtime decoder version, lossy/lossless/unknown bitstream counts, alpha and animation counts, and decode worker seconds for each subtype. These fields describe originals actually read during this run; cached thumbnails do not reveal their originals' WebP subtype. A file that fails feature parsing is counted as unknown. WebP subtype times are a breakdown of the decode path, not extra time to add to `worker_seconds`. Small originals that need no scaling are included too.

`worker_seconds` sums elapsed time across workers, so its values can exceed wall time; these are not CPU-time measurements. Stages are cache lookup (including metadata and legacy lookup), source read, decode, separate resize, and PNG encode/write. JPEG's separate final resize is counted under resize; WebP's decoder-integrated scaling and orientation remain under decode. PNG encoding and filesystem writes are combined because libpng streams output to the file; publication checks and flushing are included, but the thumbnail files are not fsynced. Source pixel counts cover successful original decodes, excluding desktop hits and legacy migrations. Format counts cover source reads, including files that subsequently fail decoding. Retries skipped by the failure cache remain failures without another read.

Actual execution time is measured with `CLOCK_THREAD_CPUTIME_ID` on the thumbnail workers:

- `worker_cpu_seconds` gives CPU seconds for the same stages as `worker_seconds`. WebP's `decode_worker_cpu_seconds` gives the corresponding subtype breakdown.
- `worker_cpu_total_seconds` sums execution time for the worker loops, including their bookkeeping and progress callbacks. `worker_elapsed_total_seconds` sums elapsed time for those same loops. Their non-negative difference is `worker_off_cpu_seconds`.
- `average_worker_cpu_cores` divides worker CPU seconds by the complete build's wall seconds: a value of 12 means the equivalent of twelve logical CPUs executing continuously over that interval. It is not a percentage or a count of physical cores.
- `worker_cpu_time_available` is false if any CPU clock read fails; CPU measurements and derived values then become JSON `null`, rather than misleading zeros.

These clocks exclude the UI thread, library discovery, final aggregation/joining and any codec helper threads. Internal WebP threading remains disabled. Stage and subtype breakdowns overlap and must not be added to their totals. A large elapsed/CPU gap indicates time off CPU, which can include scheduling delays, I/O, locks or page faults; it does not identify scheduler contention alone. CPU seconds close to elapsed worker seconds indicate active execution, but do not distinguish a slower processor or lower clock speed from more decoding work. Clock sampling is enabled only for profiled builds, and very short stages have normal clock-sampling noise.

CPU accounting was validated with the supplied 108-image sample, one thumbnail worker pinned to one logical CPU and a fresh temporary thumbnail cache per build. The idle run took 3.040s elapsed and 3.033s worker CPU time. With an equal-priority competing process on that same CPU, elapsed time rose to 6.101s while CPU time stayed at 3.033s; 3.067s was recorded off CPU. Removing the competing process returned the result to 3.037s elapsed and 3.030s CPU time. Cached revisits recorded zero decode CPU time. This checks execution/wait accounting, not multi-worker throughput or another machine's performance.

Ordinary picker loads, manual builds and background runs pass no performance collector, so the detailed timers and CPU-clock sampling remain inactive. Profiling is retained for explicit benchmark use.

## Reproduce the measurements

```sh
nix develop --command meson compile -C build thumbnail-cache-benchmark
nix develop --command build/thumbnail-cache-benchmark /path/to/wallpapers 5
```

The benchmark uses a fresh temporary cache/config for each run, then repeats the build against the populated cache. It never uses or clears the real desktop cache. JSON lines report time, created/failed counts and cache bytes. The OS file cache is not flushed. These are preparation/validation timings, not GPU rendering or end-to-end picker frame timings.

Local measurements on an Intel Core Ultra 9 275HX, optimized build, five runs for 54/390 entries and three runs for 1,000 entries, median:

| Collection | Empty thumbnail cache | Populated desktop cache | PNG cache bytes |
| --- | ---: | ---: | ---: |
| 54 local images (28 JPEG, 26 PNG) | 0.236 s | 0.007 s | 4,025,240 |
| 390 entries cycling through those 54 images | 0.951 s | 0.023 s | 29,215,932 |
| 1,000 entries cycling through those 54 images | 2.354 s | 0.053 s | 74,723,762 |

The larger collections repeat sources using different paths. They measure larger thumbnail workloads, not independent cold disk reads. The earlier 1024px private-cache builder measured 2.410 s before scaled JPEG decoding and 1.373 s afterwards on that collection. The new 256px pipeline deliberately prepares fewer pixels, so those figures compare user-visible preparation policies, not equal-resolution codec throughput.

## Isolating WebP decoding

```sh
nix develop --command meson compile -C build webp-decode-benchmark
# Directory, runs, worker count, thumbnail size, decoder mode, repeats per source:
nix develop --command build/webp-decode-benchmark /path/to/webp-sample 3 8 256 default 10
nix develop --command build/webp-decode-benchmark /path/to/webp-sample 3 8 256 threaded 10
```

This separate benchmark preloads compressed files into memory and excludes source reads, EXIF application, and PNG cache encoding. It accepts static WebP files up to the application's 64-megapixel limit, with at most 2 GiB of compressed inputs. Repeats reuse these inputs in memory to keep many workers supplied; this is decoder throughput, not a cold disk benchmark. JSON includes wall time, process CPU time, worker time by bitstream subtype, the runtime libwebp version and corpus sizes. Alternative modes are compared byte-for-byte against default pixels outside the timed interval. `sources_with_changed_pixels` counts differing source outputs; `fast` can change pixels for images that are not being reduced much and is experimental only.

`default` mirrors the existing scaled decoder; `threaded` enables libwebp's internal threading; `fast` explicitly disables filtering and fancy upsampling. For large reductions, [libwebp 1.6.0 already disables these operations](https://github.com/webmproject/libwebp/blob/v1.6.0/src/dec/webp_dec.c), so those flags are not an additional thumbnail optimisation. Output size alone does not measure source decoding cost. Compare sustained workloads and several worker counts before changing concurrency, especially when a small corpus contains a few much larger images.

Initial controlled measurements used the 54 local originals converted with `cwebp -m 2 -q 80` and separately with `cwebp -m 2 -lossless`, libwebp 1.6.0, 256px output, and three timed runs per case. These are converted fixtures, not the reported user's WebP files. Median decoder-only wall seconds:

| Bitstream | Workers | Existing decoder | Internal threading |
| --- | ---: | ---: | ---: |
| Lossy | 1 | 1.612 | 1.342 |
| Lossy | 8 | 0.484 | 0.432 |
| Lossy | 15 | 0.416 | 0.378 |
| Lossy | 23 | 0.394 | 0.360 |
| Lossless | 1 | 3.331 | 3.339 |
| Lossless | 8 | 0.804 | 0.800 |
| Lossless | 15 | 0.673 | 0.667 |
| Lossless | 23 | 0.629 | 0.621 |

All alternative-mode outputs matched default pixels for these fixtures. Explicit fast flags gave essentially unchanged timings. At one worker, reducing output to 128px changed lossy decode from 1.612 to 1.594 seconds and lossless from 3.331 to 3.328 seconds. Internal threading is promising for lossy latency, but 54 images leave few jobs per worker and the slowest files can dominate completion. No production decoder or concurrency default is changed on the strength of this small-corpus result.

### Supplied WebP sample: sustained cache builds

The supplied collection contains 107 lossy WebPs and one JPEG. The WebPs have no alpha or animation and average 3.73 megapixels, close to the original collection's reported 3.79-megapixel average. All 107 produced identical default/threaded decoder pixels.

The complete pipeline was compared using 1,080 entries repeating these 108 originals, with a fresh temporary thumbnail cache per trial and the OS file cache left warm. Separate baseline and experimental binaries differed only in enabling internal threads for scaled lossy WebP decoding. Each configuration ran three times; order alternated between configurations. The competing game workload was stopped for these measurements. Median complete-build wall seconds on the same Core Ultra 9 275HX:

| CPU affinity | Thumbnail workers | Existing decoder | Internal threading |
| --- | ---: | ---: | ---: |
| All 24 logical CPUs | 15 | 2.252 s | 1.888 s |
| All 24 logical CPUs | 23 | 1.604 s | 1.663 s |
| Limited to 16 logical CPUs | 15 | 2.191 s | 2.156 s |
| Limited to 16 logical CPUs | 8 | — | 3.035 s |

At 16-CPU affinity, the existing decoder's three runs ranged from 2.051 to 2.227 seconds; the threaded decoder ranged from 2.121 to 2.198 seconds. The 1.6% median difference is smaller than the observed variation and did not consistently win paired trials. Reducing the threaded pool to eight workers was about 38% slower than the existing 15-worker pool. At full host concurrency, threading did not beat the existing 23-worker builder either. The gain with 15 workers on the unrestricted host has spare CPU capacity available and is not evidence of a gain on a 16-thread machine.

Every run completed all 1,080 entries without failures and wrote the same 84,838,080 cache bytes. Revisiting the populated cache took 79ms with 16-CPU affinity and 15 workers. These are repeated-sample tests on a different processor; CPU affinity does not reproduce another machine's cores, SMT topology or clock speeds, and these timings do not predict that machine's cold disk performance. No reliable bulk-build benefit was established, so the experimental threading change was reverted and the existing decoder and worker defaults remain in place.

## Validation

The desktop-cache regression test uses independently written PNGs, including text after IDAT and an undecodable original, to prove that a foreign cache hit bypasses source decoding. It covers URI escaping, source invalidation, corruption, larger-tier reuse, no upscale on a large request, legacy migration, transparency, private permissions, cache recursion, edits and write allowances. Decoder and layout tests cover JPEG variants and EXIF, physical sizing and HiDPI coverage. The complete Meson suite contains 33 tests.

`nix develop --command python3 tests/manual_thumbnail_build.py` exercises the manual button in an isolated compositor, checks thumbnail creation/reuse, and verifies that performance events and report writes stay disabled. An uncapped 3,000-entry repeated-source benchmark wrote 224,622,669 bytes (214 MiB), completing every entry beyond the former 192 MiB limit; its cached revisit performed no source reads or writes. These fixtures establish accounting and limit behavior, not expected throughput for a different user's collection.

The legacy `layer_views.py` script currently has unrelated assumptions about all cards being clipped to their band and a fixed keyboard row in the F2 settings editor. The existing curved-card overflow behavior contradicts the first assumption. Its rendering/navigation checks were exercised, but the complete legacy script is not counted as a passing check. The dedicated grid, carousel-motion and overflow checks validate the thumbnail paths separately.
