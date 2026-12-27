#let report(zh: false) = {
  let t(en, cn) = if zh { cn } else { en }
  let ink = rgb("#172836")
  let slate = rgb("#496071")
  let sea = rgb("#006956")
  let linecolor = rgb("#c3d2d3")
  let faint = rgb("#eff6f4")
  let titlefont = ("Libertinus Serif", "Microsoft YaHei")
  let sans = ("Segoe UI", "Microsoft YaHei")
  let bodyfont = ("Libertinus Serif", "SimSun")
  let mono = "DejaVu Sans Mono"
  let pin = "7ffa56d024bfe6cde6435dc77a0d953f8e634fb2"
  let source = "https://github.com/sdy623/Rawfold/tree/" + pin
  let title = t("Byte-exact recovery in Rawfold", "Rawfold 的逐字节可逆性")
  set document(title: title, author: "Rawfold contributors", date: none)
  set text(font: bodyfont, size: t(11.6pt, 10.9pt), lang: t("en","zh"), fill: ink)
  set par(justify: true, leading: t(0.68em,0.87em), spacing: 0.88em)
  set page(paper:"a4", margin: (top: 26mm, bottom: 24mm, x: 23mm),
    header: [
      #set text(font: sans, size: 8.3pt, weight: "semibold",fill: slate)
      #text(fill: sea,tracking: 1pt)[RAWFOLD] #h(7pt) / #h(7pt) #t[Formal methods][形式化方法]
      #h(1fr) RF–01 #h(6pt) · #h(6pt) #t[Technical report][技术报告]
      #v(2pt)
      #line(length: 100%,stroke: .6pt + linecolor)
    ],
    footer: [
      #line(length: 100%,stroke: .6pt + linecolor)
      #v(2pt)
      #set text(font: sans, size: 8.2pt, fill: slate)
      #link(source)[Rawfold v0.1.0  ·  Build 18]   #h(8pt) / #h(8pt) Lean 4.24.0
      #h(1fr) #context [#counter(page).display("01") #h(3pt) / #h(3pt) #counter(page).final().first()]
    ])
  show math.equation.where(block:true): set block(above: 0.97em,below: 0.97em)
  show math.equation: set text(size: 1.01em)
  show link: set text(fill: sea)
  let head(no,body) = block(above: 17pt,below: 14pt)[
    #text(font:sans,weight:"semibold",size:12pt,fill:sea)[#no]#h(9pt)#text(font:titlefont,size:t(18.3pt,16.5pt),weight:"bold")[#body]
  ]
  let sub(body) = block(above:15pt,below:10pt)[#text(font:sans,weight:"semibold",size:t(11pt,10.9pt),fill:sea)[#body]]
  let stmt(name,body) = block(width:100%,fill:faint,inset:(y:9pt,x:11pt),
    stroke:(left:1.65pt + sea), above: 10pt,below: 10pt)[
    #text(font:sans,weight:"bold",size:9.8pt,fill:sea)[#name] #h(3pt) #body
  ]
  let proof = text(font:titlefont,weight:"bold")[#t[Proof.][证明。]]
  let ident(s) = box(text(font:mono,size:8.45pt,fill:sea,s))
  let ids(..items) = block(above:9pt,below:9pt)[
    #set par(justify:false,leading:4pt)
    #text(font:sans,weight:"bold",size:8pt,fill:slate)[LEAN] #h(6pt)
    #items.pos().map(ident).join([#h(8pt)])
  ]
  let note(body) = block(above:6pt,below:6pt)[
    #set text(fill:slate,size:t(9.7pt,9.1pt))
    #set par(leading:0.58em)
    #body
  ]
  let boxstep(label) = block(width:100%,inset:(y:7pt,x:2pt), stroke:0.6pt+linecolor, radius:2pt)[
    #align(center,text(size:9pt,font:sans,weight:"semibold",fill:sea,label))
  ]
  [
    #text(font:sans,fill:sea,tracking:0.8pt,size:9pt,weight:"bold")[#t[LOSSLESS CAMERA RAW COMPRESSION][相机 RAW 无损压缩]]
    #v(1pt)
    #text(font:titlefont,size:t(28pt,24pt),weight:"bold")[#title]
    #v(1pt)
    #text(font:titlefont,size:t(15.5pt,13.6pt),fill:slate)[#t[A Lean 4 study of predictive coding and camera bitstreams][预测编码与相机原始码流的 Lean 4 形式化证明]]
    #v(4pt)
    #text(font:sans,size:9pt,fill:slate)[Rawfold contributors #h(6pt) · #h(6pt) #t[Proof library 0.1.0][证明库 0.1.0] #h(6pt) · #h(6pt) #link(source)[7ffa56d]]
    #v(3pt)
    #line(length:100%,stroke:1pt+sea)
    #sub(t[Abstract][摘要])
    #t[Two camera files can yield the same sensor samples but differ in the last three bits of a scan. We formalize a reversible compression core in Lean 4. For a fixed lossless JPEG profile, we prove that every accepted scan can be transcoded through a static rANS model and restored byte for byte, including stuffing and padding. For bounded C-RAW coefficients we prove a second result down to length-prefixed binary rANS blocks. We separate these theorems from the acceptance check on a real archive and from finite tests against the Build 18 implementation.][两份相机文件即使解出完全相同的传感器样本，也可能只在扫描段最后三位不同。本文用 Lean 4 形式化 Rawfold 的可逆压缩核心。对于固定的无损 JPEG 配置，我们证明：凡是模型接受的扫描段，经过静态 rANS 转码后，均可逐字节还原，包括字节转义和末尾填充。对于有界的 C-RAW 系数，我们把证明推进到带长度前缀的二元 rANS 字节流。本文分别说明这些定理、实际归档的验收条件，以及与 Build 18 实现所做的有限对照测试。]

    #head("1",t[What must be recovered?][究竟要还原什么？])
    #t[Let $B = {0, …, 255}$ and let $B^*$ denote finite byte strings. Fix a profile $p$: dimensions, predictors, tables, initial states and any side information required by the decoder. An encoder $E_p$ may reject an input. Its output type $A$ may be a byte string or a record of already parsed fields.][记 $B = {0, …, 255}$，$B^*$ 为所有有限字节串。固定配置 $p$：尺寸、预测器、概率表、初始状态及解码所需的辅助信息。编码器 $E_p$ 可以拒绝输入。输出类型 $A$ 可以是字节串，也可以是字段已经解析好的记录。]

    #stmt(t[Definition 1.][定义 1。],t[Exactness on success means that, for all $x$ and $a$,][成功输入上的精确还原，是指对任意 $x$ 和 $a$，均有]
      + [$ E_p (x) = "some"(a) quad ==> quad D_p (a) = "some"(x). $])
    #t[Consequently, a single accepted representation cannot stand for two distinct inputs under the same profile. Apply $D_p$ to it twice and use uniqueness of the result. This is injectivity on the domain of success, not a bound on the compression ratio.][因此在相同配置下，一份成功编码的表示不能对应两份不同的原始输入。对它应用同一个 $D_p$，结果只可能有一个。这证明的是成功域上的单射性，并没有给出压缩率下界。]

    #v(2pt)
    #grid(columns:(1fr,20pt,1fr,20pt,1fr),align:horizon+center,
      boxstep(t[Camera scan][相机扫描字节]), [$arrow.l.r$],boxstep(t[Samples + pad][样本和尾部填充]),[$arrow.l.r$],boxstep(t[Payload + pad][压缩载荷和尾部填充]))
    #note(t[*Figure 1.* The camera and residual predictors need not be the same. Each must agree with its own inverse. Prefix and suffix bytes bypass both predictors.][*图 1。* 相机预测器与压缩预测器可以不同，但各自的编解码端必须一致。扫描区之外的前缀和后缀不参与预测。])

    #t[The proof follows three layers: arithmetic on an entropy state (§2), reversible representations (§§3–4), and assembly of the original byte string (§5). Section 6 reports the checks and their limits.][证明分为三个层次：熵编码状态的算术性质（第 2 节）、可逆数据表示（第 3、4 节）与原始字节串的拼接（第 5 节）。第 6 节列出可复核的检查结果及其局限。]

    #sub(t[What the specification deliberately separates][规范刻意区分的两件事])
    #t[A sample inverse, $D(E(X)) = X$, suffices for a list of integers. For an existing camera scan, the input is already encoded. One must additionally show that re-emitting a successfully parsed input returns its original syntax. An encoder may otherwise normalize a legal padding pattern and silently change the file.][若输入只是整数序列，证明 $D(E(X)) = X$ 就足以说明样本可逆。但原有相机扫描段本身已经编码过。还必须证明：对于解析成功的输入，重新生成后所得的语法表示与原字节完全一致。否则，即使只是将合法填充统一为某种固定形式，文件也会悄然改变。]

    #t[All results below are about functions defined in this proof library. Reference-code tests establish a narrower implementation link; they cannot turn a Lean model into a proof of a compiled application.][下文所有定理讨论的是证明库中定义的函数。与原始代码的对照只能支持有限范围内的实现一致性，不能把 Lean 模型的正确性直接等同于编译后应用的正确性。]
    #pagebreak()

    #set text(size:t(11.05pt,10.9pt))
    #head("2",t[Why a byte rANS step is invertible][字节 rANS 的单步为何可逆])
    #t[We specialize the rANS stack \[1, 2\] to Rawfold \[4\]. Its head is $x$; its byte stack is listed next-to-pop first. The empty state is $(L, [])$.][我们将非对称数字系统的整数栈形式 \[1, 2\] 实例化为 Rawfold 的实际常数与字节序 \[4\]。状态由整数头 $x$ 和字节栈组成，栈首是下一个待读字节。空消息的状态为 $(L, [])$。]
    $ M = 2^12, quad L = 2^23, quad L ≤ x < 256 L, quad I = [c, c+f) subset.eq [0,M). $
    #t[For a symbol of positive frequency $f$ and cumulative start $c$, spill the low byte and divide by 256 while the head is at least $T = 256 (L/M) f$. Let $y$ be the resulting head.][符号频数为正整数 $f$，累积起点为 $c$。只要整数头不小于阈值 $T = 256 (L/M) f$，就将低字节压栈并将整数头除以 256 取整。记处理后的整数头为 $y$。]
    #stmt(t[Lemma 1.][引理 1。],t[At most two spills suffice. The reduced state satisfies $2048 f ≤ y < 524288 f$. Refilling below $L$ restores exactly the original head and stack.][最多移出两个字节，且 $2048 f ≤ y < 524288 f$。当整数头低于 $L$ 时回填字节，可精确恢复原整数头与栈。])
    #proof #t[The lower bound follows from $f ≤ M$ without a spill and $T/256 = 2048 f$ otherwise. Two divisions give a head below $2^15 < T$. Each spill leaves the head below $L$; each pull inverts one division by the quotient–remainder identity. At the original state, pulls stop.][未移出字节时，下界由 $f ≤ M$ 得出；发生移出时，下界由 $T/256 = 2048 f$ 得出。两次除法后整数头小于 $2^15$，严格小于最小阈值。每次移出后整数头均低于 $L$，由商余恒等式可逐次逆转。恢复原状态后，继续尝试回填不再改变状态。]
    #ids("Rans.shrink_bounds","Rans.refill_shrink")
    #sub(t[The symbol interval identifies the inverse][由符号区间确定逆操作])
    #t[Write $y = q f + r$ with $0 ≤ r < f$. The new head $z$ reveals its slot:][令 $y = q f + r$，其中 $0 ≤ r < f$。压入符号得到新整数头 $z$，解码器读取槽号 $z mod M$。]
    $ z = q M + c + r, quad z mod M in I, quad
      floor(z/M) f + (z mod M) - c = y. $
    #t[Lemma 1 gives $2048 ≤ q < 524288$. Thus $L ≤ z < 256 L$ and another push is legal. The slot selects the symbol whenever the decoder table agrees on that interval. Recovering $y$ and refilling proves the one-step left inverse, including the old stack.][由引理 1，$2048 ≤ q < 524288$。故 $L ≤ z < 256 L$，可以继续压入符号。只要查找表在该区间内一致，槽号就唯一确定符号。恢复 $y$ 并回填字节，得到包括原栈在内的单步左逆。]
    #ids("Rans.push_normal","Rans.push_slot","Rans.pop_push")
    #sub(t[Causal binary models and termination][因果二元模型与终止性])
    #t[The frequency of one lies in $1…4095$. Advance the model forward but push events in reverse. Inductively the decoder sees the same history and table before each pop. Store the reversed stack followed by the 32-bit little-endian head.][每步符号 1 的频数在 $1…4095$ 之间。编码器正序更新模型，逆序压入事件。对事件序列归纳可知，解码器每次弹出符号前看到相同历史，故使用相同概率表。写入字节流时，反转后的栈在前，32 位小端整数头在后。]
    #t[No nonempty binary stream reaches the empty state: a spill grows the stack; otherwise $f < M$ forces the head to grow. Therefore the reference decoder needs only a safe upper bound. Using the larger of two lengths proves injectivity even for unequal-length bit strings.][非空二元流不会落入空状态：移出字节会使栈增长；否则因 $f < M$，整数头必然增大。参考解码器因此只需一个安全上界。取两个长度的较大值，即可证明不同长度的比特串也不会编码成同一字节串。]
    #ids("Rans.open_pack","Rans.pack_injective","Rans.unwire_wire")

    #sub(t[A concrete admissible probability update][一种具体且合法的概率更新])
    #t[The plain C-RAW counter starts with one count for each outcome. Write $a$ for ones and $t$ for total. At a total of 1024, halve each outcome count separately, rounding up. Both stay positive and the new total is below 1024. The integer frequency is][普通 C-RAW 计数器给两种结果各一个初始计数。令 $a$ 为一的次数，$t$ 为总次数。总数达到 1024 时，将两类计数分别折半并向上取整。两类仍为正，新的总数小于 1024。使用的整数频数为]
    $ q_1 = floor((4096 a + floor(t/2))/t), quad 1 ≤ q_1 ≤ 4095. $
    #t[The bound uses only $1 ≤ a < t < 1024$, not a statistical assumption on photographs.][不等式只用到 $1 ≤ a < t < 1024$。因此即使连续出现许多相同的位，下一位取反的编码区间也不会消失。结论不要求对拍摄内容作任何统计假设。]
    #ids("Counter.probability_range","Counter.adaptive_roundTrip")
    #pagebreak()

    #set text(size:t(11.6pt,11.2pt))
    #head("3",t[Recovering an accepted CR2 scan][从任意已接受的 CR2 扫描段恢复原字节])
    #t[We model the fixed 15-category Huffman table of the two-component 14-bit EOS 5D Mark III profile \[3, 4\]. Let $u$, $s$ and $v$ be arbitrary bytes before, inside and after the entropy scan. The file split, sample count and predictor contexts are given; no TIFF parsing is assumed to have been verified.][本节建模 EOS 5D Mark III 双分量 14 位配置使用的固定 15 类 Huffman 表 \[3, 4\]。用 $u$、$s$、$v$ 表示熵编码扫描段之前、之内和之后的任意字节。模型的输入已给定文件分段、样本数与预测上下文，本文不将 TIFF 解析器视为已验证。]
    #stmt(t[Theorem 1 · Exact file bytes.][定理 1 · 文件字节精确恢复。],t[If the modeled transcoder accepts $(u,s,v)$ and produces a packet $a$, its decoder returns $u ∥ s ∥ v$. The premise does not compare the result with a stored copy.][如果模型将 $(u,s,v)$ 成功转码为记录 $a$，解码结果就一定为 $u ∥ s ∥ v$。前提不含与原件副本的相等性比较。])
    #sub(t[Step 1 · Prove the parser in both directions][第一步：证明解析与生成互为逆操作])
    #t[For a nonzero difference $d$, the category is $n = 1 + floor(log_2 abs(d))$. A negative value uses amplitude $2^n - 1 - abs(d)$, otherwise the amplitude is $d$. Zero has category zero. We prove that successful parsing re-emits the exact codeword, including the sign convention. Induction on the known sample count gives][非零差值 $d$ 的类别为 $n = 1 + floor(log_2 abs(d))$。负值对应的幅度字段为 $2^n - 1 - abs(d)$，正值则为 $d$ 本身；零单独归入第零类。我们证明，每次解析成功后，重发符号可得到完全相同的码字，包括负数的表示。对给定样本数归纳，得到]
    $ "parseScan"(b) = "some"(X,P) quad ==> quad "emitScan"(X) ∥ P = b. $
    #t[Here $b$ is the unstuffed bit string. The suffix $P$ is kept, not regenerated as zeros. A second pair of inverse lemmas covers every inserted zero byte following FF.][其中 $b$ 是移除转义后的比特串。保留尾部 $P$ 的实际内容，而不将其补成零。另一对逆向引理处理每个 FF 字节后插入的零字节。]
    #ids("Repack.scan_reemit","Repack.stuff_unstuff","Sof3.scan_roundTrip")
    #sub(t[Step 2 · Encode the samples, not the original scan][第二步：压缩样本，而不保存原扫描段])
    #t[Zigzag maps each prediction error to $w < 32768$ on success. Set $k = max(0, floor(log_2 w) - 3)$ for $w > 0$, and $k = 0$ for zero. The token $t$ determines $k$; the bypass value $ell$ supplies the low bits.][转码成功时，每个预测误差经 ZigZag 映射为 $w < 32768$。若 $w > 0$，取 $k = max(0, floor(log_2 w) - 3)$，否则 $k = 0$。符号 $t$ 确定 $k$，旁路值 $ell$ 提供低位。]
    $ t = floor(w/2^k) + 8 k < 104, quad ell = w mod 2^k, quad w = (t-8k) 2^k + ell. $
    #t[Push the low bits before the token. Pop in reverse order and use §2, then add back the causal prediction. The reconstructed samples, original pad and inverse stuffing give the original scan. Concatenation proves Theorem 1.][先压入低位，再压入符号。解码时按逆序取出，应用第 2 节的结论，再加回因果预测值。由恢复的样本、原填充位和重新插入的转义字节得到原扫描段，拼接即得定理 1。]
    #ids("Static.band_roundTrip","Repack.file_exact","Repack.unique_input")
    #t[*Existence.* For aligned scans of bounded samples with fewer than eight pad bits, bounded predictions and positive mass for all 104 tokens suffice for acceptance. This stronger sufficient condition is not required by Theorem 1.][*存在性。* 对于按字节对齐、填充不足八位且样本合法的扫描段，只要预测值有界且全部 104 个符号都有正频数，编码就能成功。这是充分条件，定理 1 并不要求所有符号均被使用。]
    #ids("Repack.complete")

    #sub(t[A one-byte counterexample to pixel-only validation][仅比较像素为何不够：一个字节的反例])
    #t[With one sample equal to predictor 8192, the zero-difference code is 11100. The remaining three bits are not part of the sample. The following two scans give exactly the same residual payload in the executable witness.][设唯一样本与预测值都为 8192，零差值的码字是 11100。剩余三位不属于样本本身。下列两个扫描段在可执行示例中产生完全相同的残差载荷。]
    #align(center)[#text(font:mono,size:10pt)[E5 = 11100 #text(fill:sea,weight:"bold")[101] #h(24pt) E7 = 11100 #text(fill:sea,weight:"bold")[111]]]
    #t[Forgetting the suffix would merge these inputs. The actual model stores it separately, so the two packets differ and both restore exactly. The test is in #ident("tests/Boundary.lean").][若不保留尾部，两份输入会变成同一份表示。模型将尾部单独保存，因此两份记录不同，均能准确复原。这个例子位于 #ident("tests/Boundary.lean")。]
    #pagebreak()

    #set text(size:t(11.35pt,11.2pt))
    #head("4",t[From C-RAW coefficients to framed bytes][从 C-RAW 系数到分块字节流])
    #t[The target is the signed coefficient already recorded by the camera. A proof about that integer does not undo the camera's earlier quantization. We work on a sufficient, not maximal, range: both the sample $x$ and the causal prediction $p$ lie in $[-2^20, 2^20)$.][还原对象是相机已经记录下来的带符号系数。证明这些整数可以恢复，并不意味着可以逆转机内先前的量化。我们选取一个充分而非最大的取值域：样本 $x$ 与因果预测值 $p$ 都在 $[-2^20, 2^20)$ 内。]
    #stmt(t[Theorem 2 · Framed coefficient stream.][定理 2 · 分块系数流。],t[For every finite sequence in this range, decoding the compressed bytes with the same predictor, causal probability model, initial states and coefficient count returns the original sequence. Neither event count nor a probability trace is supplied.][对取值域内任意有限序列，在预测器、因果概率模型、初始状态和系数个数一致时，解码压缩字节流必然返回原序列。不向解码器传递事件个数或概率轨迹。])
    #sub(t[The event grammar][事件编码语法])
    #t[Let $d = x-p$. Then $abs(d) ≤ 2^21 - 1$. Zero emits one zero bit. Otherwise set $n = 1 + floor(log_2 abs(d))$ and $k = n - 1$. Emit $n$ ones, a zero only when $n < 21$, the low $k$ bits of the magnitude, then a sign bit. The leading one is implicit.][记 $d = x-p$，则 $abs(d) ≤ 2^21 - 1$。零只写一个零位。非零时令 $n = 1 + floor(log_2 abs(d))$，$k = n - 1$。先写 $n$ 个一；仅当 $n < 21$ 时再写一个零；接着写绝对值的低 $k$ 位，最后写符号位。最高位的一不必写入。]
    $ 2^k ≤ abs(d) < 2^(k+1) quad ==> quad 2^k + (abs(d) mod 2^k) = abs(d). $
    #proof #t[The bounded unary parser knows exactly when the zero is absent. It consumes only this event, preserving an arbitrary suffix. Add $p$ and advance using the recovered sample. Induction proves the whole list and an upper bound of 42 events per coefficient.][有界一元码解析器知道何时不读取终止零。它恰好消耗当前码字，保留任意后缀。加回 $p$ 后用已还原的样本更新状态。归纳即得整列还原，以及每个系数至多产生 42 个二元事件的上界。]
    #ids("Coeff.take_emit","Coeff.recover_events","Coeff.event_bound")
    #sub(t[Actual block boundaries][实际分块边界])
    #t[Cut the events every $2^18$ bits, including in the middle of a coefficient if necessary. Only the rANS state restarts. Two spills per event and a four-byte final state bound the length $m$ of each encoded block:][每 $2^18$ 个事件切分一次，边界可以落在一个系数内部。只重置 rANS 状态，概率模型延续。每个事件最多移出两个字节，另有四字节最终状态，因此每个编码块的长度 $m$ 满足]
    $ 4 ≤ m ≤ 2 ⋅ 2^18 + 4 = 524292 < 2^32. $
    #t[Hence the little-endian 32-bit length is exact. Reading the header consumes one block and leaves the following bytes unchanged. Apply §2 to each block, concatenate its events and apply the preceding inverse. The empty sequence produces no blocks.][所以 32 位小端长度字段不会溢出。读出长度后恰好取走一块，后续字节保持不变。对各块应用第 2 节的结论，拼接事件，再应用上述逆操作。空序列不产生任何块。]
    #ids("Chunked.peel_append","Chunked.read_write","Chunked.coefficient_stream")
    #sub(t[The camera Rice escape is a different code][相机 Rice 逃逸码是另一层编码])
    #t[For an unsigned $v < 2^21$ with quotient $floor(v/2^k) < 41$, emit the quotient in unary then $k$ remainder bits. Otherwise 41 zeros and a one introduce the full 21-bit value. The branch test and inverse preserve any unread suffix. This is one CRX primitive, not the full run grammar.][对无符号整数 $v < 2^21$，当商 $floor(v/2^k) < 41$ 时，以一元码写商，再写 $k$ 位余数。否则写 41 个零和一个一，接着写完整 21 位数值。分支解析后未读后缀保持不变。此处只验证一种 CRX 原语，未覆盖全部游程语法。]
    #ids("Bits.get_rice")
    #sub(t[A separate lemma for JPEG-guided Bayer samples][JPEG 辅助 Bayer 预测的独立引理])
    #t[For $0 ≤ x < 16384$ and any signed correction $g$,][对 $0 ≤ x < 16384$ 以及任意有符号修正量 $g$，有]
    $ ((x - g) mod 16384 + g) mod 16384 = x. $
    #t[Accuracy changes rate, not this identity. Agreement is essential: for $x = 0$, encoding with $g = 1$ and decoding with $g = 2$ gives 1. This lemma does not verify JPEG feature extraction or the complete FLZ path.][预测精度影响码长，不影响恒等式。但两端必须一致：若 $x = 0$，编码用 $g = 1$、解码用 $g = 2$，结果将是 1。该引理不涵盖 JPEG 特征提取，也不是完整 FLZ 路径的证明。]
    #ids("Bayer.guide_roundTrip")
    #pagebreak()

    #set text(size:t(11.6pt,11.2pt))
    #head("5",t[From a local inverse to an archive][从局部可逆到整份归档])
    #t[An archive preserves bytes that do not pass through a sensor codec: metadata, the camera preview, alignment, unrecognized fields and end fragments. We distinguish a structural assembly theorem from an operational rule for releasing a checked file.][归档还要保留许多不经过传感器编码器的字节，包括元数据、机内预览、对齐填充、未知字段和尾部片段。这里必须区分两类结论：如何将可逆的数据段拼回原文件，以及何时允许保存已经独立验证的归档。]
    #sub(t[Decomposing the original][原文件分解])
    #t[Let each $G_i$ be the unmodified gap preceding a removed segment $H_i$, and let $T$ be the trailing bytes. With ordered, disjoint segments the retained shell $S$ is][对每个被抽出的片段 $H_i$，记其前方未改动的间隙为 $G_i$，尾部字节为 $T$。若各片段按顺序排列且不重叠，原文件 $X$ 与保留的外壳 $S$ 满足]
    $ X = G_1 ∥ H_1 ∥ … ∥ G_n ∥ H_n ∥ T, quad S = G_1 ∥ … ∥ G_n ∥ T. $
    #t[The formal directory contains each gap length and encoded segment. It abstracts the application's absolute offsets after validation. For a preview, the local codec can simply be the identity.][形式化目录记录每个间隙的长度与片段的编码表示。它抽象了实际程序中已经过验证的绝对偏移量。对于直接保留的预览，局部编解码器可以采用恒等映射。]
    #stmt(t[Theorem 3 · Assembly.][定理 3 · 拼接。],t[If each local decoder returns the original segment, rebuilding from the retained shell and the directory returns exactly $X$.][如果每一个片段的局部解码器都返回它的原始字节，那么从外壳和目录重建的结果就是 $X$ 本身。])
    #proof #t[Take the first $abs(G_1)$ bytes of $S$ and append the decoded $H_1$. Dropping that gap leaves precisely the shell of the remaining segments. Induct on the number of segments. The base case returns $T$, including an empty trailer.][从 $S$ 取出前 $abs(G_1)$ 个字节，拼接解码所得的 $H_1$。去掉这个间隙后，剩余部分恰为其余片段的外壳。按片段数归纳，无片段时返回 $T$，包括空尾部的情形。]
    #ids("Archive.rebuild_exact","Archive.canonical_exact")
    #t[In particular, matching CRX coefficients alone does not imply a unique camera run representation. Build 18 checks re-emitted bytes and retains the last partially used byte \[4\]. The assembly theorem still needs a local inverse; it does not prove the entire CRX parser or HEIC wrapper.][尤其是，CRX 系数相同并不能推出相机对游程的表示唯一。Build 18 会比较重新生成的码流，并保留最后一个可能未用满的字节 \[4\]。拼接定理仍要求局部可逆；它并未验证整个 CRX 解析器或 HEIC 包装逻辑。]

    #sub(t[What a successful application check guarantees][应用验证成功后能够保证什么])
    #t[Let $X$ now denote the observed RAW and ordered sidecars, including their bytes, creation and modification times, and selected attributes. Access time, ACLs and unmodeled streams are excluded. Define a gate $P$ that accepts only if a separate decode $D_0$ returns the same observation.][这里将 $X$ 改记为原片及有序边车文件的可观察记录，包括字节、创建与修改时间和选定的属性。不包括访问时间、访问控制列表或模型之外的其他数据流。令 $P$ 仅在独立解码 $D_0$ 返回完全相同的记录时接受归档。]
    $ P(X,a) = "some"(a) ∧ a' = a ∧ D_1 (a) = D_0 (a) quad ==> quad D_1 (a') = "some"(X). $
    #t[This follows by substitution. The substantive premises are unchanged media bytes and agreement of the later decoder on this archive. The comparison in the application is bytewise as well as by digest. No property of a digest is used in the proof.][结论由代换直接得到。实质条件是存储的归档字节未改变，且日后的解码器对该归档给出相同结果。应用会进行逐字节比较，并额外核对摘要；数学证明不依赖摘要的任何性质。]
    #ids("Archive.publish_sound","Archive.later_restore","Archive.unique_origin")
    #sub(t[Where the implication stops][不能省去的前提])
    #t[Consider a decoder that returns the first byte of its input. A successful check on the byte 7 says nothing about a later read of 8. Conversely, a new decoder that always returns 8 fails even on the unchanged byte 7. Both hypotheses are needed. The formal result is a reason to preserve the archive and a compatible decoder, not a reason to discard the only backup.][设解码器只返回输入的首字节。即使对字节 7 的检查已经通过，也不能保证后来读到的字节 8 会解出 7。反过来，如果新版解码器总是返回 8，即使原归档仍是 7 也会失败。这说明两个条件都不可省略。需要保管好归档与兼容的解码器，不能据此删除唯一备份。]
    #pagebreak()

    #head("6",t[Reproduction and evidence][复现方法与证据])
    #sub(t[Kernel-checked mathematics][由内核检查的数学命题])
    #t[The library uses Lean 4.24.0 and its standard library. We built 14 modules and the root, then queried the dependencies of all 75 public theorems with #ident("#print axioms") \[5\]. The union is contained in #ident("propext"), #ident("Classical.choice") and #ident("Quot.sound"). No proof depends on a placeholder or a custom axiom. The separate executable suite has 18 boundary checks.][证明库仅依赖 Lean 4.24.0 及其标准库。我们构建了 14 个模块及入口文件，并用 #ident("#print axioms") 查询全部 75 条公开定理的传递依赖 \[5\]。其并集包含于 #ident("propext")、#ident("Classical.choice")、#ident("Quot.sound")。证明不依赖占位符或自设公理。另有 18 项独立的可执行边界检查。]
    #sub(t[Finite differential tests, not additional theorems][有限的差分测试，不计入定理数量])
    #t[The adapter includes the production C++ headers at commit #link(source)[7ffa56d]. We compiled with Zig 0.13.0 in C++20 mode. Every row below matched the executable Lean model. Rows are synthetic test records, not photographs or independent random trials.][测试适配器直接包含提交 #link(source)[7ffa56d] 的生产版 C++ 头文件，以 Zig 0.13.0 的 C++20 模式编译。下表全部记录均与可执行的 Lean 模型相符。统计单位是合成测试记录，不是照片，也不是独立随机试验。]
    #block(above:10pt,below:10pt)[
      #set text(size:t(10.2pt,9.8pt))
      #set par(justify:false,leading:0.54em)
      #table(columns:(1.12fr, .46fr, 2.76fr),inset:(x:6pt,y:7pt), align:(left,right,left),
        stroke:(x,y)=>(bottom:0.45pt+linecolor),
        fill:(x,y)=>if y==0 or y==7 {faint},
        table.header(t[*Path*][*路径*],t[*Rows*][*条数*],t[*Coverage*][*范围*]),
        t[Binary + counts][二元与自适应], [70],t[Every legal binary frequency, both bits; rescaling.][覆盖所有合法二元频数及两种取值，含计数缩放。],
        t[LL + detail][低频与细节], [2],t[Two 19-sample rows; C++ supplies context frequencies.][各 19 个样本；上下文频数来自 C++。],
        t[Rice code][Rice 码], [128],t[16 choices of $k$; boundaries of the escape code.][16 个 $k$ 值，含逃逸码边界。],
        t[Static tokens][静态符号], [32,767],t[All zigzag residuals 0–32,766 using one legal table.][一张合法表下穷举 0 至 32,766 的全部映射值。],
        t[Huffman + scan][码表与扫描], [16],t[15 codes; a stuffed 10-sample prefix of a full scan.][15 个码字与全长扫描中含转义的前 10 个样本。],
        t[Framing][分块], [1],t[The split after event 262,144; two block lengths.][跨越第 262,144 个事件，核对两块的长度与拼接。],
        t[*Matched*][*匹配*],[*32,984*],t[An extra wrong final-state byte was rejected.][另将终态改错一个字节，对照程序如期报错。],
      )
    ]
    #t[The full synthetic 5D III scan round-tripped in C++; only its aligned prefix crossed into Lean. We did not prove compiler correctness, finite-width arithmetic throughout the host code, file I/O, or end-to-end conformance of every codec. The first refinement target is a verified correspondence between serialized profile fields and the model parameters.][完整的合成 5D III 扫描段在 C++ 内往返，只有按字节对齐的前缀进入 Lean 对照。本文未证明编译器、宿主程序所有定宽运算、文件读写或所有编解码器的端到端正确性。下一步应首先验证序列化配置字段与模型参数的对应关系。]
    #sub(t[Negative control and reproducibility][负对照与复现])
    #t[We changed the high byte of the expected terminal word in the empty-message record. The comparison failed on row one as intended. This checks the sensitivity of the test harness, not general detection of damaged archives. The adapter needs no camera files, network service or user data.][我们把空消息测试记录中预期终态的最高字节改错。对照程序按预期在第一条记录拒绝了结果。它验证的是测试程序能发现这处差异，而非所有归档损坏都能被发现。适配器无需相机原片、网络服务或用户数据。]

    #t[The Lean proofs are independent of both the adapter and its output. The audit and the numerical comparison can be run separately, so an unavailable C++ checkout does not weaken or block the mathematical check.][Lean 证明既不导入 C++ 适配器，也不读取其输出。依赖核查与实现对照可以分开执行。即使没有 C++ 源码，也能独立检查全部数学证明。]
    #sub(t[References and artifacts][参考文献与复现材料])
    #block[
      #set text(size:t(9.3pt,9pt))
      #set par(leading:0.79em,justify:false)
      \[1\] J. Duda (2013). #link("https://arxiv.org/abs/1311.2540")[Asymmetric numeral systems]. arXiv:1311.2540. \
      \[2\] J. Townsend (2020). #link("https://arxiv.org/abs/2001.09186")[A tutorial on the range variant of asymmetric numeral systems]. \
      \[3\] ITU-T (1992). #link("https://www.w3.org/Graphics/JPEG/itu-t81.pdf")[T.81: Digital compression and coding of continuous-tone still images]. Annexes F, H. \
      \[4\] Rawfold contributors. #link(source + "/lab/src")[Build 18 implementation], #link("https://github.com/sdy623/Rawfold/blob/" + pin + "/FORMAT-LAB.md")[format notes]. #ident("7ffa56d") \
      \[5\] Lean contributors. #link("https://lean-lang.org/doc/reference/latest/ValidatingProofs/")[Validating Proofs]. #link("https://github.com/leanprover/lean4/releases/tag/v4.24.0")[Lean 4.24.0].
    ]
    #v(3pt)
    #note(t[Run #ident("python tools/check.py") at the repository root. See the README for the optional C++ comparison, machine-readable Lean declarations and the complete dependency report.][在仓库根目录执行 #ident("python tools/check.py")。可选 C++ 对照、Lean 声明及完整依赖记录的路径见 README。])
  ]
}
