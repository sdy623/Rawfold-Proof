# Rawfold Proof · librawfold

**Can a predictive RAW compressor return every byte, including the bits a camera viewer ignores?** This repository pairs a standalone Lean 4 proof library and a six-page technical report with a native archive and restore library for [Rawfold v0.1.0 Build 18](https://github.com/sdy623/Rawfold/tree/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2). The native library reads real Build 18 and historical archives without Qt, Python or the desktop program.

[Paper · English](paper/rawfold-proof.pdf) · [中文论文](paper/rawfold-proof-zh.pdf) · [中文说明](README.zh-CN.md) · [Implementation map](CORRESPONDENCE.md) · [Reproduction log](evidence/check.txt)

## Choose an entry point

- **Mathematics:** [Lean declarations](Audit.lean), [proof dependencies](evidence/axioms.txt) and the two papers above. No native build required.
- **Archive and restore:** [librawfold](librawfold/README.md) exposes a C API over the Build 18 C++ codec. [Build and interoperability results](librawfold/TESTING.md) cover Windows x64 and Linux x86-64. Lean is not a runtime dependency.
- **Image viewers:** start with the [124-byte read-only probe](librawfold/VIEWERS.md). Keep existing JPEG/HEIC rendering; avoid metadata writes into archive files. No codec linking is needed for this first step.

## The central result

For a fixed supported profile, a successful transcode of an arbitrary input scan has a left inverse. The following is the conclusion of [`Rawfold.Repack.file_exact`](Rawfold/Repack.lean#L189), with binders elided:

```lean
transcode p before scan after = some a →
  restore p a = some (before ++ scan ++ after)
```

The scan **need not be assumed to have come from our encoder**. The proof starts with successful parsing and follows the bits back out. The packet contains the surrounding bytes, the pad and the rANS payload, not the original scan or a copy of the samples. It does not rely on a digest or an assumption that decoding was tested successfully. [`Repack.complete`](Rawfold/Repack.lean#L230) gives sufficient conditions for success; [`Repack.unique_input`](Rawfold/Repack.lean#L209) rules out two different original byte strings producing the same packet under the same profile.

Why care about the last three bits? In the [one-sample witness](tests/Boundary.lean) both `E5` and `E7` start with the same 5-bit zero-difference code, `11100`. They decode to the same 8192 and the same residual payload. Their pads are `101` and `111`. Forgetting that suffix would silently lose file identity.

| Layer | Checked result | Scope |
| --- | --- | --- |
| [Byte rANS](Rawfold/Rans.lean#L116) and [binary streams](Rawfold/Blocks.lean#L60) | Exact normalization, stack, little-endian terminal word and injectivity across lengths | Shared causal model; frequency of one in 1…4095 |
| [CR2 residuals](Rawfold/Static.lean#L70) and [scan re-emission](Rawfold/Repack.lean#L189) | Accepted scans recover all original bytes, including FF stuffing and padding | Fixed 5D III Huffman table, known split and count, agreeing context tables; a parsed packet, not a TIFF/RARC parser |
| [C-RAW coefficient stream](Rawfold/Chunked.lean#L137) | Coefficients → events → 262,144-event chunks → length-prefixed bytes → same coefficients | Inputs and predictions in [−2²⁰, 2²⁰); same count and causal model, no event trace supplied |
| [JPEG-guided Bayer](Rawfold/Plane.lean#L80) | Subtracting and adding the same correction modulo 16,384 is exact | 14-bit samples, identical guide; not a proof of a JPEG implementation |
| [File assembly](Rawfold/Archive.lean#L29) and [later recovery](Rawfold/Archive.lean#L90) | Local inverses compose; the checked observation survives a compatible later decode | Ordered gaps; unchanged archive and decoder agreement on this archive |

**Limit.** These are proofs of mathematical functions, not of the shipped executable. We have not formally connected all C++ parsers, tables, predictors, machine arithmetic, FLZ, other camera formats or the filesystem to these functions. In particular a C-RAW coefficient is an integer the camera *already recorded*. This result is not a proof of all CR3 bytes or of recovery before camera quantization. Do not discard backups on this basis. No compression ratio is implied.

## Reproduce

Use Lean **4.24.0** (pinned in [lean-toolchain](lean-toolchain)). Only the standard library is needed; no Mathlib, photographs, external dictionaries or C++ checkout.

```sh
lake build Rawfold
lake env lean Audit.lean
lake env lean tests/Boundary.lean
```

Alternatively, with Python 3.10+, run `python tools/check.py`. It builds the library, checks that [Audit.lean](Audit.lean) covers every public theorem, checks transitive axiom dependencies, and runs the boundary suite. [All 75 declarations](evidence/axioms.txt) depend only on a subset of `propext`, `Quot.sound` and `Classical.choice`. No extra axioms or proof placeholders. The 18 executable checks are separate.

### Optional: differential test against the production headers

Use a separate checkout with unchanged codec sources from the [pinned source](https://github.com/sdy623/Rawfold/commit/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2), Git and Zig 0.13.0. Do not switch an active working tree. The harness neither downloads sources nor writes to the reference checkout.

```sh
python tools/check.py --rawfold ../Rawfold --zig zig
```

The [adapter](tests/oracle.cpp) and [Lean reader](Vectors.lean) matched on **32,984 synthetic rows**. The intentionally wrong terminal byte failed at row 1. These finite comparisons can expose model drift, not establish universal C++ correctness. See [coverage and exceptions](CORRESPONDENCE.md#test-protocol).

### Regenerate the paper

The checked-in PDFs were built with Typst 0.14.2 on Windows. Use Libertinus Serif, New Computer Modern Math, DejaVu Sans Mono, Segoe UI, Microsoft YaHei and SimSun for the same layout. Fonts are not bundled independently. Both editions share [one source](paper/report.typ).

```sh
typst compile --root . paper/en.typ paper/rawfold-proof.pdf
typst compile --root . paper/zh.typ paper/rawfold-proof-zh.pdf
```

## License

Original proof sources, native adapter and report: [GPL-3.0-only](LICENSE). The cited publications, external tools, fonts and reference implementation retain their own terms.
