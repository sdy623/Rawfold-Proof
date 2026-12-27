# Rawfold 可逆性证明库与 librawfold

**能否保证压缩前后的 RAW 文件连最后一位都相同？** 这个独立仓库把 [Rawfold v0.1.0 Build 18](https://github.com/sdy623/Rawfold/tree/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2) 的关键压缩步骤写成 Lean 4 函数，并证明其逆操作。同一仓库还提供独立的原生归档和还原库，可直接读取 Build 18 及历史归档，不需要桌面应用。

[English](README.md) · [中文论文](paper/rawfold-proof-zh.pdf) · [English paper](paper/rawfold-proof.pdf) · [实现对应表](CORRESPONDENCE.md) · [复现记录](evidence/check.txt)

## 从哪里开始

- **验证数学证明：** 查看 [Lean 定理](Audit.lean)、[证明依赖](evidence/axioms.txt)和中英文论文。无需编译原生库。
- **开发归档工具：** [librawfold](librawfold/README.md) 将 Build 18 的实际编解码器封装成 C 接口。已有 [Windows x64 与 Linux x86-64 验证记录](librawfold/TESTING.md)。运行时不用 Lean、Qt 或 Python。
- **接入图片查看器：** 从[文件末尾 124 字节的只读识别](librawfold/VIEWERS.md)开始。沿用现有 JPEG/HEIC 显示逻辑，避免向归档内部回写元数据；这一步不需要链接编解码库。

## 最核心的结论

固定相同的配置后，对于模型接受的**任意输入扫描字节串**，有如下结论。完整定理见 [`Rawfold.Repack.file_exact`](Rawfold/Repack.lean#L189)：

```lean
transcode p before scan after = some a →
  restore p a = some (before ++ scan ++ after)
```

换句话说，若转码成功，解码就会返回原始前缀、扫描段和后缀的全部字节。压缩记录只保留前后原字节、填充位和压缩载荷，不保存原扫描段或样本副本。定理没有把“比较已通过”或“原始扫描段由我们生成”当作前提，也不依赖哈希。[存在性定理](Rawfold/Repack.lean#L230)给出了编码成功的充分条件；[唯一性推论](Rawfold/Repack.lean#L209)说明同一配置和记录不能代表两个不同的原始文件。

**一个反例。** [可执行的单样本检查](tests/Boundary.lean)中，十六进制的 `E5` 与 `E7` 都以零差值码字 `11100` 开头，解出的样本同为 8192，压缩残差载荷也完全相同。唯一差别是末尾的 `101` 与 `111`。若丢掉这三位，照片仍然一样，文件却不能保证原样还原。

| 层次 | 已证明 | 适用条件 |
| --- | --- | --- |
| [字节 rANS](Rawfold/Rans.lean#L116) 与[二元流](Rawfold/Blocks.lean#L60) | 归一化、字节栈、小端终态可逆，长度不同的比特串也不会合并 | 同一因果模型，符号 1 的频数为 1 至 4095 |
| [CR2 残差](Rawfold/Static.lean#L70)与[原始码流重建](Rawfold/Repack.lean#L189) | 接受的扫描段逐字节还原，含 FF 转义和末尾填充 | 固定 5D III 码表、分段、样本数和一致的上下文表；处理的是已解析记录 |
| [C-RAW 系数流](Rawfold/Chunked.lean#L137) | 系数经事件化、每 262,144 个事件分块、写入长度和编码字节后，还原原系数 | 系数和预测值在 [−2²⁰, 2²⁰)；已知系数数目，模型一致，无需传入原事件或概率轨迹 |
| [JPEG 辅助 Bayer](Rawfold/Plane.lean#L80) | 模 16,384 的减法和加法互逆 | 14 位样本，两端得到同一修正量；未证明 JPEG 解码器 |
| [文件拼接](Rawfold/Archive.lean#L29)与[日后解码](Rawfold/Archive.lean#L90) | 局部可逆可推出拼接可逆；验证成功的文件在前提满足时可再次恢复 | 片段有序、互不重叠；归档内容不变，日后解码器对这份归档的输出一致 |

**不能据此声称整个发行版已经被证明。** 尚未形式化验证完整的 TIFF、CR3、RARC 解析，全部机器整数与预测器、FLZ、其他品牌编码器、编译器及文件系统。C-RAW 恢复的是相机已记录的整数，不是机内量化之前的信息。证明不保证 20% 压缩率，也不是删除唯一备份的依据。

## 如何复核

只需 [Lean 4.24.0](lean-toolchain) 和标准库。无需 Mathlib、相机原片、外置字典或原版 C++ 代码。

```sh
lake build Rawfold
lake env lean Audit.lean
lake env lean tests/Boundary.lean
```

也可以用 Python 3.10 以上执行 `python tools/check.py`。脚本构建证明库，核对全部公开定理的传递公理依赖，再运行边界检查。[75 条公开定理](evidence/axioms.txt)最多只依赖 `propext`、`Quot.sound` 和 `Classical.choice`，没有自设公理或证明占位符。18 项边界检查不计为定理。

### 可选：与原版 C++ 对照

准备一份干净的 [Build 18 固定源码](https://github.com/sdy623/Rawfold/commit/7ffa56d024bfe6cde6435dc77a0d953f8e634fb2)、Git 和 Zig 0.13.0。不要切换正在使用的工作树。脚本不会自动下载或改动原项目。

```sh
python tools/check.py --rawfold ../Rawfold --zig zig
```

[C++ 适配器](tests/oracle.cpp)与 [Lean 对照器](Vectors.lean)共匹配 **32,984 条合成记录**。故意改错一个终态字节后，对照器在第 1 行报错。记录不是照片，也不是对 C++ 全部输入的证明。[覆盖范围和未覆盖部分](CORRESPONDENCE.md#test-protocol)。

### 重排论文

两种语言共用[同一份 Typst 源文件](paper/report.typ)。随库 PDF 使用 Typst 0.14.2 在 Windows 上排版，字体见 [英文说明](README.md#regenerate-the-paper)。

```sh
typst compile --root . paper/en.typ paper/rawfold-proof.pdf
typst compile --root . paper/zh.typ paper/rawfold-proof-zh.pdf
```

## 许可

本库原创证明、原生接口、测试适配器及报告采用 [GPL-3.0-only](LICENSE)。引用的论文、字体、外部工具和参考实现保留各自许可。
