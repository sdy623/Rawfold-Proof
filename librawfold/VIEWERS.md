# Protect the archive while showing the photo

**First request to a viewer: do not overwrite the recovery data.** A Rawfold file looks like a normal JPEG or HEIC. A metadata edit, lossless JPEG rotation, or automatic “save tags to image” can leave a perfectly good preview while destroying the archive. The low-cost first step is recognition and a safe write policy, not integrating another RAW decoder.

## Read-only recognition

[Standalone C example](examples/viewer_hint.c) · [Single header](include/rawfold_probe.h) · [Tests](tests/probe.c)

1. Use the normal JPEG/HEIC loader. From a seekable local file, read the **last 124 bytes** into a small buffer. File extensions are not sufficient. For non-seekable inputs, do not download the entire object just to probe for this badge.
2. Pass that suffix to `rf_probe_tail`. A positive hint means “potential archive”, not “verified”. No network, codec, database entry, sidecar scan, digest calculation or sensor decode is needed.
3. Keep browsing, zoom, thumbnails and normal rendering. Label the item **RAW archive · preview**. Suppress automatic in-place metadata saves, lossy rewrites, rotations and optimize-on-close. Offer **Export preview as a copy** or a separate catalog/sidecar. Never modify an existing XMP automatically.
4. If the footer is absent or broken, do not conclude that overwriting is safe. A suggestive compound extension with no recognizable marker merits a warning. A damaged archive can still contain a viewable picture. Never describe a hint as verified.
5. Optionally add explicit **Restore original…** as a separate action, isolated from thumbnail scanning. Ask for a new destination. Treat embedded names as untrusted labels. Only report success after byte checks, including the sidecars. Do not remove the archive.

### Byte layout, independent of programming language

Offsets below are relative to EOF. A signature is exactly eight bytes. Check the outer record first, then the historical footer.

| Hint | Offset | Bytes (hex) | Meaning |
|---|---:|---|---|
| RARC1 | −40 | `52 41 52 43 01 0D 0A 1A` | RAW file record |
| RARC2 | −40 | `52 41 52 43 02 0D 0A 1A` | Extended file record, possibly with XMP |
| CR2C | −124 | `43 52 32 43 0D 0A 1A 0A` | Historical CR2 archive |

RARC records need at least 120 bytes for the fixed trailer. The implementation deliberately performs no arbitrary substring search. The marker alone can be copied into an ordinary file; it must never enable automatic execution. For actual preview extraction or recovery, see [the full library](README.md).

## Acceptance checklist for a maintainer

| Case | Expected |
| --- | --- |
| Ordinary JPEG / HEIC, including a short file | No archive badge merely because of an extension |
| Historical CC0 CR2C, RARC1, RARC2, renamed file | Badge follows the footer, not the name |
| HDR CR3 with HEIC prefix | Keep the existing HEIF renderer; do not seek a smaller JPEG |
| Embedded edit or auto-save requested | Original archive stays byte-identical; offer a separate output |
| Truncated archive, bad checksum or copied signature | Never claim integrity from a marker; explicit restore must reject corruption |
| Directory containing many archives | At most one short suffix read per requested probe, no RAW decoder during scanning |

Use the CC0 `bin/example/RPU771.CR2C.JPG` in the [Build 18 portable release](https://github.com/sdy623/Rawfold/releases/tag/v0.1.0) for the legacy path. Other real cases and the comparison protocol are in [TESTING.md](TESTING.md). The test matrix above describes desired host behavior, **not** a claim that an upstream viewer has implemented it.

## 中文接入要点

先保留现有 JPEG/HEIC 渲染路径，只读文件末尾 124 字节。匹配表中的尾标时提示“RAW 归档 · 预览”，不要自动旋转、优化或回写元数据。提示仅表示疑似归档，不能显示“校验通过”。预览导出必须另存，不能覆盖归档。需要恢复原片时，再让用户明确选择新目标并调用完整解码器。
