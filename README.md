## Overview

**fastcc** is an experimental C23 compiler that supports both LLVM and Cranelift backends with a shared frontend.

Users can select Cranelift to prioritize compilation speed or LLVM to prioritize generated-code performance.

## Architecture

```text
pp_lexer ─→ pp_parser ─→ lexer ─→ parser (AST) ─→ codegen (HIR) ─→ MIR ─┬→ LLVM IR
                                                                        └→ Cranelift IR
```

**HIR** exposes an ABI-independent, high-level interface for lowering frontend semantics into MIR.
HIR is currently a thin abstraction over MIR: its operations lower directly into MIR instead of forming a separate in-memory graph.
HIR may become a separate in-memory representation as the compiler evolves.

**MIR** is a standalone, in-memory mid-level IR that corresponds closely to LLVM IR.
It serves as the common input to the two backend emitters, which lower it to LLVM IR or Cranelift IR.

The LLVM and Cranelift emitters are isolated in separate loadable modules, each linked only to its corresponding backend library.
fastcc loads the selected module on demand, so the unused backend is neither loaded nor initialized.
When only frontend processing is requested, such as with `-fsyntax-only`, neither module is loaded.

As a near-term correctness target, fastcc aims for structural equivalence between its LLVM IR and that emitted by Clang 23, as evaluated by `llvm-diff`.
Once sufficient reliability has been established, this compatibility constraint can be relaxed so that fastcc can evolve its IR generation independently.

## Platform Support

| Backend   | Linux x86-64 | Linux AArch64 | macOS amd64 | macOS arm64 |
| --------- | ------------ | ------------- | ----------- | ----------- |
| LLVM      | ✅           | ✅            | ✅          | ✅         |
| Cranelift | ✅[^1]       | ✅            | ✅[^1]      | ✅         |

[^1]: Cranelift does not guarantee ABI compatibility for variadic calls with floating-point arguments on System V.

Both backends were validated on all four targets by bootstrapping the complete fastcc codebase.
Bootstrap convergence was confirmed by comparing the stage-2 and stage-3 compiler binaries byte for byte.
For every translation unit, `llvm-diff` reported the LLVM IR emitted by fastcc as structurally equivalent to that emitted by Clang 23.

## Benchmarks

| Configuration       | Compile Time | Compile Time Ratio | Execution Time | Execution Time Ratio |
| ------------------- | -----------: | -----------------: | -------------: | -------------------: |
| `fcc -O0 -fllvm`    | 1.255s       | 1.30×              | 1.548s         | 0.95×                |
| `fcc -O1 -fllvm`    | 2.661s       | 2.75×              | 0.767s         | 0.47×                |
| `fcc -O2 -fllvm`    | 2.912s       | 3.01×              | 0.738s         | 0.45×                |
| `fcc -O3 -fllvm`    | 3.158s       | 3.27×              | 0.737s         | 0.45×                |
| `fcc -O0 -fno-llvm` | 0.967s       | 1.00×              | 1.631s         | 1.00×                |
| `fcc -O1 -fno-llvm` | 1.006s       | 1.04×              | 1.526s         | 0.94×                |

The geometric mean of the per-level speedups at `-O0` and `-O1` shows that Cranelift achieves **1.85×** the compilation throughput of LLVM.
The geometric mean of the per-level execution speedups shows that Cranelift-generated binaries achieve **0.69×** the execution performance of LLVM-generated binaries; equivalently, LLVM-generated binaries are **1.45×** as fast on this workload.

| Configuration | Compile Time | Compile Time Ratio | Execution Time | Execution Time Ratio |
| ------------- | -----------: | -----------------: | -------------: | -------------------: |
| `fcc -O0`[^2] | 1.006s       | 1.00×              | 1.526s         | 1.00×                |
| `fcc -O1`     | 2.661s       | 2.65×              | 0.767s         | 0.50×                |
| `fcc -O2`     | 2.912s       | 2.89×              | 0.738s         | 0.48×                |
| `fcc -O3`     | 3.158s       | 3.14×              | 0.737s         | 0.48×                |
| `gcc -O0`     | 2.068s       | 2.06×              | 1.506s         | 0.99×                |
| `gcc -O1`     | 3.716s       | 3.69×              | 0.759s         | 0.50×                |
| `gcc -O2`     | 4.131s       | 4.11×              | 0.733s         | 0.48×                |
| `gcc -O3`     | 4.420s       | 4.39×              | 0.723s         | 0.47×                |
| `clang -O0`   | 2.045s       | 2.03×              | 1.526s         | 1.00×                |
| `clang -O1`   | 3.469s       | 3.45×              | 0.767s         | 0.50×                |
| `clang -O2`   | 3.746s       | 3.72×              | 0.733s         | 0.48×                |
| `clang -O3`   | 3.941s       | 3.92×              | 0.737s         | 0.48×                |

[^2]: When no backend is specified, each optimization level maps to a configuration on fastcc’s Pareto frontier with respect to compilation time and resulting execution time, rather than to the corresponding optimization level of the default LLVM backend. Accordingly, `fcc -O0` uses the measurements for `fcc -O1 -fno-llvm`, not `fcc -O0 -fllvm`.

The geometric mean of the per-level speedups from `-O0` through `-O3` shows that fastcc achieves **1.55×** the compilation throughput of GCC and **1.44×** that of Clang.
The geometric mean of the per-level execution speedups shows that the resulting fastcc binaries achieve **0.988×** and **0.998×** the execution performance of their GCC- and Clang-built counterparts, corresponding to **1.25%** and **0.17%** longer execution times, respectively.

**Methodology.**
Compile time was measured as the wall-clock time required for each configuration to compile all fastcc translation units with `-c`, excluding linking.
Execution time was measured as the wall-clock time required for the fastcc binary built under each configuration to process all fastcc translation units in `-fsyntax-only` mode.
Code generation was excluded because the LLVM and Cranelift backend libraries were built by external toolchains; including backend execution would therefore confound the measurement with time spent in code not generated by the compiler configuration under test.
Each reported time is the arithmetic mean of 100 runs on macOS 26.6.2 (Apple M2 Pro, 16 GB unified memory). The comparison toolchains were GCC 16 and Clang 23.

**Statistical analysis.**
The relative-time columns report elapsed times normalized to the reference configuration, so lower values are better.
For any two configurations $A$ and $B$, the corresponding speedup ratio is the reciprocal of their elapsed-time ratio, so values greater than $1$ indicate that $A$ is faster than $B$.

**Compile-time speedup**

$$
S_{\mathrm{compile}}(A, B)
= \frac{T_{\mathrm{compile}}(B)}{T_{\mathrm{compile}}(A)}
$$

**Execution speedup**

$$
S_{\mathrm{execution}}(A, B)
= \frac{T_{\mathrm{execution}}(B)}{T_{\mathrm{execution}}(A)}
$$

Aggregate speedups across $n$ optimization levels are reported as the geometric mean of the corresponding per-level ratios:

$$
S_{\mathrm{GM}}(A, B)
= \exp\left(\frac{1}{n}\sum_{i=1}^{n}\ln S_i(A, B)\right)
$$
