fn main() {
    let manifest_dir = std::env::var("CARGO_MANIFEST_DIR").unwrap();
    // src-tauri/ -> tauri-app/ -> src/ -> project_root
    let project_root = std::path::Path::new(&manifest_dir)
        .parent().unwrap()  // tauri-app/
        .parent().unwrap()  // src/
        .parent().unwrap(); // project_root

    let lib_dir = project_root.join("build").join("src").join("api");
    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    println!("cargo:rustc-link-lib=dylib=sys_mon");

    #[cfg(target_os = "macos")]
    {
        println!("cargo:rustc-link-arg=-Wl,-rpath,{}", lib_dir.display());
    }

    tauri_build::build()
}
