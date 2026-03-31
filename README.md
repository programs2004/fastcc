## Overview

**fastcc** is an experimental C compiler that supports both **LLVM** and **Cranelift** backends under a single frontend.

It uses the Cranelift backend when fast build times are preferred, and the LLVM backend when higher code quality is required.

## Architecture

`pp_lexer → pp_parser → lexer → parser → codegen → IR`

The IR is not a standalone intermediate representation generated in memory.

Instead, it is an abstraction layer over LLVM IR and Cranelift IR that simply routes code generation requests to the selected backend.

This design preserves the abstraction needed for multi-backend support while minimizing the overhead that would otherwise come from generating and translating through a separate intermediate IR.

## Platform Support

| Backend   | Linux x86-64 | Linux AArch64 | macOS amd64 | macOS arm64 |
| --------- | ------------ | ------------- | ----------- | ----------- |
| LLVM      | ✅           | ✅            | ✅          | ✅         |
| Cranelift | ✅[^1]       | ✅            | ✅[^1]      | ✅         |

[^1]: ABI compatibility is not guaranteed when calling variadic functions with floating-point arguments.

## Benchmarks

| Command             | Compile Time | Compile Time Ratio | Runtime | Runtime Ratio |
| ------------------- | ------------ | ------------------ | ------- | ------------- |
| `fcc -O0 -fllvm`    | 2.484s       | 1.0x               | 1.950s  | 1.0x          |
| `fcc -O1 -fllvm`    | 5.240s       | 2.11x              | 1.460s  | 0.75x         |
| `fcc -O2 -fllvm`    | 5.803s       | 2.34x              | 1.399s  | 0.72x         |
| `fcc -O3 -fllvm`    | 5.924s       | 2.39x              | 1.401s  | 0.72x         |
| `fcc -O0 -fno-llvm` | 1.939s       | 0.78x              | 1.930s  | 0.99x         |
| `fcc -O1 -fno-llvm` | 2.018s       | 0.81x              | 1.759s  | 0.90x         |

On average, the **Cranelift backend** compiles **1.26x faster** than the **LLVM backend** and produces code that runs **1.06x faster**.

| Command     | Compile Time | Compile Time Ratio | Runtime | Runtime Ratio |
|-------------|--------------|--------------------|---------|---------------|
| `fcc -O0`   | 2.018s       | 1.0x               | 1.759s  | 1.0x          |
| `fcc -O1`   | 5.240s       | 2.60x              | 1.460s  | 0.83x         |
| `fcc -O2`   | 5.803s       | 2.88x              | 1.399s  | 0.80x         |
| `fcc -O3`   | 5.924s       | 2.94x              | 1.401s  | 0.80x         |
| `gcc -O0`   | 2.902s       | 1.43x              | 1.864s  | 1.06x         |
| `gcc -O1`   | 5.262s       | 2.61x              | 1.402s  | 0.80x         |
| `gcc -O2`   | 8.194s       | 4.06x              | 1.383s  | 0.78x         |
| `gcc -O3`   | 9.042s       | 4.48x              | 1.383s  | 0.78x         |
| `clang -O0` | 2.744s       | 1.36x              | 1.930s  | 1.10x         |
| `clang -O1` | 5.992s       | 2.97x              | 1.401s  | 0.80x         |
| `clang -O2` | 6.457s       | 3.20x              | 1.398s  | 0.79x         |
| `clang -O3` | 6.686s       | 3.31x              | 1.395s  | 0.79x         |

On average, **fastcc** compiles **1.33x faster** than **gcc** and **1.18x faster** than **clang**, while producing code that runs at **essentially the same speed** as **gcc** (0.998x as fast) and **slightly faster** than **clang** (1.01x as fast). not bad.

**Methodology**. **Compile time** was measured as the time required for gcc, clang, and fcc (built in release mode) to compile the full fastcc codebase with `-c`, with linking excluded to isolate compiler throughput. **Runtime** was measured by rebuilding fastcc with each compiler and optimization level, then timing the resulting binary while it processed the full codebase in `-fsyntax-only` mode. Backend execution was intentionally excluded from this measurement to avoid confounding the results with dependencies on libraries built by external compilers.

These benchmarks were measured on **Linux x86-64** using **GCC 15** and **Clang 22**.
