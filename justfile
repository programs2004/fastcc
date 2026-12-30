set minimum-version := "1.55.0"
set shell := ["sh", "-eu", "-c"]
set default-list
set lazy
set quiet

root := justfile_directory()
host := `rustc --print host-tuple`
cargo_root := root / "cranelift-c/target" / host
cranelift_dir := cargo_root / "release"
build_stage1 := "build/stage1"
build_stage2 := "build/stage2"
prefix := absolute_path(env("PREFIX", "/usr/local"))

# Build or clean Cranelift for the current host.
[arg("action", pattern="build|clean")]
cargo action:
    cargo {{ action }} --manifest-path cranelift-c/Cargo.toml --target-dir "{{ cargo_root }}" \
        {{ if action == "build" { "--release --locked" } else { "" } }}

[script]
_prepare:
    if [ ! -f build/.host ] || [ "$(cat build/.host)" != "{{ host }} $PWD" ]; then
        rm -rf {{ build_stage1 }} {{ build_stage2 }}
        rm -f compile_commands.json
        mkdir -p build
        echo "{{ host }} $PWD" > build/.host
    fi

_test stage run_tests:
    if {{ run_tests }}; then env "PATH={{ root / stage / "bin" }}:$PATH" lit -sv tests; fi

# Build Stage 1 and optionally run its tests.
[arg("run_tests", long="test", value="true", help="Run the lit tests after building")]
[arg("profile", long="release", value="Release", help="Build in Release mode")]
build profile="Debug" run_tests="false": (cargo "build") _prepare && (_test build_stage1 run_tests)
    cmake -B {{ build_stage1 }} -G Ninja \
        -DCMAKE_BUILD_TYPE={{ profile }} \
        -DCRANELIFT_BUILD_DIR="{{ cranelift_dir }}" \
        .
    ln -sfn {{ build_stage1 }}/compile_commands.json compile_commands.json
    cmake --build {{ build_stage1 }}

# Build Stage 2 and optionally run its tests.
[arg("run_tests", long="test", value="true", help="Run the lit tests after building")]
[arg("profile", long="release", value="Release", help="Build in Release mode")]
[arg("backend", long="cranelift", value="-fno-llvm", help="Compile Stage 2 with the Cranelift backend")]
bootstrap profile="Debug" backend="-fllvm" run_tests="false": (build profile) && (_test build_stage2 run_tests)
    cmake --fresh -B {{ build_stage2 }} -G Ninja \
        -DCMAKE_BUILD_TYPE={{ profile }} \
        -DCRANELIFT_BUILD_DIR="{{ cranelift_dir }}" \
        -DCMAKE_C_COMPILER="{{ root / build_stage1 / "bin/fcc" }}" \
        -DCMAKE_C_FLAGS={{ backend }} \
        .
    cmake --build {{ build_stage2 }} --clean-first

# Build Stage 1 in Release mode and install it under PREFIX.
install: (build "Release") uninstall
    cmake --install {{ build_stage1 }} --prefix {{ quote(prefix) }}

# Remove the files installed by fastcc under PREFIX.
uninstall:
    rm -rf "${DESTDIR:-}"{{ quote(prefix / "lib/fcc") }}
    rm -f "${DESTDIR:-}"{{ quote(prefix / "bin/fcc") }}

clean:
    rm -f compile_commands.json
    rm -rf build
