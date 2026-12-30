fn main() {
    println!("cargo::rerun-if-changed=build.rs");

    match std::env::var("CARGO_CFG_TARGET_OS").unwrap().as_str() {
        "linux" => println!("cargo::rustc-link-arg-cdylib=-Wl,-soname,libcranelift.so"),
        "macos" => {
            println!("cargo::rustc-link-arg-cdylib=-Wl,-install_name,@rpath/libcranelift.dylib")
        }
        _ => {}
    }
}
