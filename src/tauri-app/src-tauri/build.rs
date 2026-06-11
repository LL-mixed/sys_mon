fn main() {
    let manifest_dir = std::env::var("CARGO_MANIFEST_DIR").unwrap();
    // src-tauri/ -> tauri-app/ -> src/ -> project_root
    let project_root = std::path::Path::new(&manifest_dir)
        .parent().unwrap()  // tauri-app/
        .parent().unwrap()  // src/
        .parent().unwrap(); // project_root

    let lib_dir = project_root.join("build").join("src").join("api");
    let core_lib_dir = project_root.join("build").join("src").join("core");
    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    println!("cargo:rustc-link-search=native={}", core_lib_dir.display());
    println!("cargo:rustc-link-lib=static=sys_mon_static");
    println!("cargo:rustc-link-lib=static=sys_mon_core");

    // sys_mon_static depends on sys_mon_core which depends on macOS frameworks.
    // When linking a static library, the linker needs to see the system
    // frameworks and C++ stdlib that satisfy symbols from the static archive.
    #[cfg(target_os = "macos")]
    {
        println!("cargo:rustc-link-lib=framework=IOKit");
        println!("cargo:rustc-link-lib=framework=CoreFoundation");
        println!("cargo:rustc-link-lib=proc");
        // C++ static archive needs libc++ for new/delete, exceptions, RTTI
        println!("cargo:rustc-link-lib=c++");
    }

    tauri_build::build()
}
