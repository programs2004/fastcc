set shell := ["sh", "-eu", "-c"]

triple := `cc -dumpmachine`
build_root := "build/" + triple
build_stage1 := build_root + "/stage1"
build_stage2 := build_root + "/stage2"
build_stage3 := build_root + "/stage3"

cargo:
    @cargo build --manifest-path {{invocation_directory()}}/cranelift-c/Cargo.toml --target-dir {{build_root}}/target --release

build profile="debug": (_validate-profile profile) (cargo)
    @cmake -B {{build_stage1}} -G Ninja \
        -DCMAKE_BUILD_TYPE={{ if profile == "release" { "Release" } else { "Debug" } }} \
        .
    @ninja -C {{build_stage1}}
    @just compile-commands

bootstrap profile="debug" backend="llvm": (_validate-profile profile) (_validate-backend backend) (build profile)
    @rm -rf {{build_stage2}}
    @cmake -B {{build_stage2}} -G Ninja \
        -DCMAKE_BUILD_TYPE={{ if profile == "release" { "Release" } else { "Debug" } }} \
        -DCMAKE_C_COMPILER={{invocation_directory()}}/{{build_stage1}}/bin/fcc \
        -DCMAKE_C_FLAGS_DEBUG='-g' \
        -DCMAKE_C_FLAGS_RELEASE='-O3 -DNDEBUG' \
        -DCMAKE_C_FLAGS={{ if backend == "cranelift" { "-fno-llvm" } else { "" } }} \
        .
    @ninja -C {{build_stage2}}

cmp-bootstrap profile="debug" backend="llvm": (bootstrap profile backend)
    @rm -rf {{build_stage3}}
    @cmake -B {{build_stage3}} -G Ninja \
        -DCMAKE_BUILD_TYPE={{ if profile == "release" { "Release" } else { "Debug" } }} \
        -DCMAKE_C_COMPILER={{invocation_directory()}}/{{build_stage2}}/bin/fcc \
        -DCMAKE_C_FLAGS_DEBUG='-g' \
        -DCMAKE_C_FLAGS_RELEASE='-O3 -DNDEBUG' \
        -DCMAKE_C_FLAGS={{ if backend == "cranelift" { "-fno-llvm" } else { "" } }} \
        .
    @ninja -C {{build_stage3}}
    @cmp -s {{build_stage2}}/bin/fcc {{build_stage3}}/bin/fcc || (echo "cmp-bootstrap failed: stage2/bin/fcc != stage3/bin/fcc" >&2; exit 1)

compile-commands:
    @cp {{build_stage1}}/compile_commands.json compile_commands.json

test profile="debug": (_validate-profile profile) (build profile)
    @env "PATH={{invocation_directory()}}/{{build_stage1}}/bin:$PATH" lit -sv --timeout=10 tests

test-bootstrap profile="debug" backend="llvm": (bootstrap profile backend)
    @env "PATH={{invocation_directory()}}/{{build_stage2}}/bin:$PATH" lit -sv --timeout=10 tests

clean:
    @rm -rf {{build_stage1}} {{build_stage2}} {{build_stage3}}

_validate-profile profile:
    @test "{{profile}}" = "debug" -o "{{profile}}" = "release" || (echo "invalid profile: {{profile}} (expected: debug|release)" >&2; exit 1)

_validate-backend backend:
    @test "{{backend}}" = "llvm" -o "{{backend}}" = "cranelift" || (echo "invalid backend: {{backend}} (expected: llvm|cranelift)" >&2; exit 1)
