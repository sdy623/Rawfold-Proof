# Interoperability checks · ABI 1

**Reference:** [Rawfold v0.1.0 Build 18](https://github.com/sdy623/Rawfold/releases/tag/v0.1.0) at [7ffa56d](https://github.com/sdy623/Rawfold/commit/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2). These are compatibility tests, **not** a new compression benchmark or an extension to the Lean theorems. No camera files are distributed here.

## Windows x64 · Zig 0.13.0

The C ABI was exercised through [ctypes](tests/interop.py). Every row below ran **in both directions**: the DLL encoded and the released CLI independently restored; the CLI encoded and the DLL restored. We compared the complete RAW byte string and SHA-256 to the source, compared the returned preview to the CLI's extracted prefix, and checked sidecar bytes where present. SDK records used fixed synthetic FILETIME values. XMP cases use two names, one opaque binary payload and one empty file. Archive sizes are the actual in-memory SDK outputs, not estimates.

| Public input | Profile | Media | XMP | RAW bytes | Archive bytes | Preview bytes |
|---|---|---|---:|---:|---:|---:|
| RPU771.CR2 | Standard | JPEG | 2 | 25,965,009 | 19,974,723 | 1,342,634 |
| RPU4515.CR3 | High | JPEG | 0 | 31,606,200 | 28,536,791 | 1,503,417 |
| RPU4543.CR3 | High | JPEG | 0 | 16,351,073 | 14,999,937 | 1,504,932 |
| RPU6587.CR3 | Standard | HEIC | 2 | 14,606,994 | 13,898,606 | 6,059,730 |
| RPU7881.CR3 | Standard | HEIC | 2 | 54,439,072 | 51,409,650 | 10,548,955 |
| RPU1312.ARW | Standard | JPEG | 2 | 43,319,296 | 30,910,601 | 581,688 |
| RPU1976.NEF | Standard | JPEG | 2 | 21,463,323 | 18,519,231 | 1,873,049 |

The historical unwrapped CC0 example `RPU771.CR2C.JPG` also returned the original 25,965,009 bytes and a 1,479,342-byte JPEG prefix. The CLI in the measured two-way test was the released `cr2c-vnni.exe`, SHA-256 `19898f80bda219cfb771df99ffc4083a5904ef356612384e8acf0d8f266bbaa1` from [the Build 18 records](https://github.com/sdy623/Rawfold/blob/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2/benchmarks/18/parts.csv). A preliminary check with an older experimental executable failed on the JPEG-assisted C-RAW packet. Its directory name was misleading. Repeating with the pinned release passed; do not assume every previous reader can open newer packets.

## Linux x86-64 · Ubuntu 24.04 (WSL 2)

CMake 3.28.3, GCC 13.3, libjxl 0.7.0, OpenSSL 3.0.13 and zlib 1.3. The shared library and C examples built, both CTest targets passed, and the C client opened the historical archive. The Linux ABI independently round-tripped RPU771, RPU4543, RPU6587, RPU1976 and RPU1312 in Standard mode with both XMP forms. This is not a claim about all Linux distributions or about an upstream viewer.

## Reproduce

See the [build commands](README.md#build), [test output](../evidence/native.txt) and the upstream [Canon R](https://github.com/sdy623/Rawfold/blob/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2/benchmarks/10/inputs.csv) and [other camera](https://github.com/sdy623/Rawfold/blob/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2/benchmarks/08/inputs.csv) inputs. Supply your own paths. The CLI is optional and used only for differential testing. Use the portable engine on CPUs without AVX-512 VNNI.

```sh
python tests/interop.py out/rawfold.dll --legacy /path/RPU771.CR2C.JPG --original /path/RPU771.CR2
python tests/interop.py out/rawfold.dll --raw /path/RPU771.CR2 --sides --cli /path/cr2c-lab.exe --both
python tests/interop.py out/rawfold.dll --raw /path/RPU4515.CR3 /path/RPU4543.CR3 --high --expect JPEG --cli /path/cr2c-lab.exe --both
python tests/interop.py out/rawfold.dll --raw /path/RPU6587.CR3 /path/RPU7881.CR3 --sides --expect HEIC --cli /path/cr2c-lab.exe --both
python tests/interop.py out/rawfold.dll --raw /path/RPU1312.ARW /path/RPU1976.NEF --sides --cli /path/cr2c-lab.exe --both
python3 tests/interop.py out/librawfold.so --raw /path/RPU6587.CR3 --sides --expect HEIC
```

Tests include oversized inputs, absent or invalid footers, truncated archives, changed digest bytes, bad profile, zero timestamps, bad leaf names and duplicate or unrelated sidecars. The standalone probe test is independent of all codec dependencies. No test here simulates media failure or proves general safety on adversarial input.
