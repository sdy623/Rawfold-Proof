# librawfold · native archive and restore library

A C ABI around the **real Rawfold v0.1.0 Build 18** codecs, not an invocation of the CLI. Create RARC1/2 archives in memory, recover original RAW/XMP bytes and recorded file information, extract the visible JPEG or HEIC preview, and read historical CR2C archives. No Qt, Python, Lean, camera SDK or subprocess at runtime. The archive itself needs no external dictionary.

[Public header](include/rawfold.h) · [Viewer integration](VIEWERS.md) · [Build and interop evidence](TESTING.md) · [中文说明](#中文说明)

## Pick the smallest integration

- **Just browsing?** Use the [header-only C tail probe](include/rawfold_probe.h). No shared library or image decode needed. A marker is a reason to avoid writing, not proof of integrity.
- **Need to read?** `rf_preview` returns only the visible prefix; `rf_restore` checks the recorded RAW digest and returns the original bytes and any sidecars. [Complete C reader](examples/restore_check.c).
- **Need to write?** `rf_archive` produces a new RARC record. It reopens that candidate in memory, reconstructs the file set, and compares all names, roles, bytes, recorded ticks and selected attributes before returning it. This is not verification of the destination disk. Save to a fresh file, reread and verify independently before treating it as an archive.

## Build

The codec snapshot is included. Neither build fetches anything or needs a Rawfold checkout. The Windows script uses Python only at build time.

**Linux x86-64.** CMake 3.18+, a C++20 compiler, pkg-config, zlib, OpenSSL Crypto, libjxl and libjxl_threads ≥ 0.7 development packages. For Ubuntu 24.04 these are provided by build-essential, cmake, pkg-config, zlib1g-dev, libssl-dev and libjxl-dev. The tests use Python 3.10+. Run from this directory:

```sh
cmake -S . -B out -DCMAKE_BUILD_TYPE=Release
cmake --build out --parallel 2
ctest --test-dir out --output-on-failure
out/viewer_hint photo.CR2C.JPG
out/restore_check photo.CR2C.JPG
```

Use `-DBUILD_TESTING=OFF` for the library alone. Link with `-lrawfold` and include `rawfold.h`.

**Windows x64.** Zig 0.13.0, Python 3.10+. Build against the included import libraries. For execution supply the 11 matching JXL runtime DLLs from the extracted [Build 18 portable package](https://github.com/sdy623/Rawfold/releases/tag/v0.1.0) `bin` folder. The optional staging step compares every DLL to the pinned manifest first. The Rawfold executable is not needed.

```powershell
python tools/windows.py --zig zig --out out --runtime "C:\path\to\Rawfold\bin"
zig cc -std=c11 -Iinclude examples/restore_check.c out/rawfold.lib -o out/restore_check.exe
zig cc -std=c11 -Iinclude examples/viewer_hint.c -o out/viewer_hint.exe
python tests/interop.py out/rawfold.dll
```

## C API · version 1

```c
#include "rawfold.h"

/* The host supplies actual bytes, a UTF-8 leaf name and recorded file times.
   On success the caller owns *candidate and must call rf_release. */
int archive_one(const char *leaf, const uint8_t *raw, size_t size,
                rf_stamp stamp, rf_result **candidate, rf_error *error) {
    rf_file file = { leaf, raw, size, stamp, RF_RAW };
    return rf_archive(&file, 1, RF_STANDARD, candidate, error);
}
```

1. Check `rf_version() == RF_ABI_VERSION`. Pass valid pointers to borrowed inputs. Set the output handle to NULL before a call. On success, enumerate `rf_count` and `rf_get`. For a newly encoded archive, item 0 contains the archive bytes. For recovery, item 0 contains the RAW. Each `rf_file` points into the result and expires at `rf_release`. Empty sidecar data can have a null pointer. Do not free library pointers yourself.
2. For input, put RAW first, then zero to two XMP items in increasing role order: `RF_XMP_STEM` (IMG.xmp), `RF_XMP_FULL` (IMG.CR3.xmp). Match the stem exactly except ASCII case. The API does not scan adjacent files. Names are NUL-terminated UTF-8 leaves, at most 1024 bytes; never use returned metadata as an output path. The host chooses every destination and must refuse collisions.
3. For new archives supply real positive FILETIME ticks (100 ns since 1601 UTC, below 2⁶³) for creation, modification and access. Only attributes in mask `0x2023` are accepted. Do not silently invent unavailable times. The host handles filesystem capture and application; access time is volatile. Historical unwrapped CR2C has no name/times: it returns an empty name and zero stamp. RAW and final archive each ≤96 MiB, XMP ≤16 MiB each. Working memory may be substantially larger.
4. `RF_STANDARD` and `RF_HIGH` correspond to the CLI's `archive-balanced` and `archive`. Check `rf_preview_media` before choosing .JPG or .HEIC. A generic wrapper can be larger than the input. Unsupported data can be rejected. All operations are synchronous; run compression outside the UI thread. For untrusted downloads use an isolated worker with resource limits. No assertion of safe execution on arbitrary hostile files is made.
5. Failures return a nonzero status and no handle. Optional `rf_error` receives a diagnostic. A preview is **not** full recovery, even if it looks correct. The caller still owns backup policy. There is no delete or replace API.

## Source and proof boundary

[tools/snapshot.py](tools/snapshot.py) exports the in-memory codec from [Rawfold 7ffa56d](https://github.com/sdy623/Rawfold/tree/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2). It removes CLI, path-based I/O, CPU reporting and diagnostics, and retains the relevant header closure. Run `python tools/snapshot.py /path/to/Rawfold` to compare all snapshot files against the pinned Git objects. The native adapter is [src/rawfold.cpp](src/rawfold.cpp); the snapshot is not a separate implementation of the arithmetic. Do not edit generated sources manually. Only use `--write` when the destination snapshot directory is absent.

The [Lean proofs](../README.md) cover specific mathematical transforms and assumptions, **not** the full library, C ABI, host applications, hardware, all camera parsers or an entire CR3 container. See [correspondence](../CORRESPONDENCE.md). The tests do not extend those theorem statements.

## 中文说明

这是从 Build 18 实际代码提取的独立共享库。调用端传入内存中的原片、实际文件时间和可选的两份 XMP。用 `rf_archive` 归档，`rf_preview` 读取 JPEG/HEIC 预览，`rf_restore` 完整还原。处理完成后用 `rf_release` 释放结果。Windows 构建 DLL，Linux 构建 .so，命令见上方。运行时不需要原版程序、Python、Lean 或 Qt。

生成归档时，库会在内存中重新解析和解压，逐项比较原始字节及所记录的信息。实际写盘、复读校验、文件时间和属性的应用由宿主负责。归档内的名字仅供展示，不得直接作为输出路径。库不会自行删除原片。只想让看图器识别和保护归档，请先接入[读尾部的轻量方案](VIEWERS.md)，不需要执行完整解码。

## Licensing

Rawfold and this adapter: [GPL-3.0-only](../LICENSE). Keep the individual notices with their components: [FLZ 2.2 (MIT)](src/build18/flz/LICENSE), [zlib 1.3.1](src/build18/win/zlib-1.3.1/LICENSE), [JPEG XL headers and import libraries](src/build18/win/jxl/LICENSE). The JXL Windows inputs originate from MSYS2 UCRT64 libjxl 0.11.2-4. Runtime DLLs are not in this repository. If distributing binaries, review the corresponding component sources and notices separately.
