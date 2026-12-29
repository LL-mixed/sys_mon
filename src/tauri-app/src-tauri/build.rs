use std::process::Command;

fn main() {
    let manifest_dir = std::env::var("CARGO_MANIFEST_DIR").unwrap();
    // src-tauri/ -> tauri-app/ -> src/ -> project_root
    let project_root = std::path::Path::new(&manifest_dir)
        .parent().unwrap()  // tauri-app/
        .parent().unwrap()  // src/
        .parent().unwrap(); // project_root

    let lib_dir = project_root.join("build").join("src").join("api");
    let core_lib_dir = project_root.join("build").join("src").join("core");
    let codex_lib_dir = project_root.join("build").join("src").join("codex");
    let glm_lib_dir = project_root.join("build").join("src").join("glm");
    let kimi_lib_dir = project_root.join("build").join("src").join("kimi");
    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    println!("cargo:rustc-link-search=native={}", core_lib_dir.display());
    println!("cargo:rustc-link-search=native={}", codex_lib_dir.display());
    println!("cargo:rustc-link-search=native={}", glm_lib_dir.display());
    println!("cargo:rustc-link-search=native={}", kimi_lib_dir.display());
    println!("cargo:rustc-link-lib=static=sys_mon_static");
    println!("cargo:rustc-link-lib=static=sys_mon_core");
    println!("cargo:rustc-link-lib=static=codex_usage_core");
    println!("cargo:rustc-link-lib=static=glm_usage_core");
    println!("cargo:rustc-link-lib=static=kimi_usage_core");

    // sys_mon_static depends on sys_mon_core which depends on macOS frameworks.
    // When linking a static library, the linker needs to see the system
    // frameworks and C++ stdlib that satisfy symbols from the static archive.
    #[cfg(target_os = "macos")]
    {
        let glass_source = "src/macos_glass_edge.m";
        println!("cargo:rerun-if-changed={glass_source}");
        cc::Build::new()
            .file(glass_source)
            .flag("-fobjc-arc")
            .cargo_metadata(false)
            .compile("sysmon_glass_edge");
        let glass_lib = std::path::PathBuf::from(std::env::var_os("OUT_DIR").unwrap())
            .join("libsysmon_glass_edge.a");
        println!("cargo:rustc-link-arg-bin=sys-mon-gui=-force_load");
        println!("cargo:rustc-link-arg-bin=sys-mon-gui={}", glass_lib.display());
        for framework in ["CoreGraphics", "QuartzCore"] {
            println!("cargo:rustc-link-arg-bin=sys-mon-gui=-framework");
            println!("cargo:rustc-link-arg-bin=sys-mon-gui={framework}");
        }
        println!("cargo:rustc-link-lib=framework=IOKit");
        println!("cargo:rustc-link-lib=framework=CoreFoundation");
        println!("cargo:rustc-link-lib=proc");
        println!("cargo:rustc-link-lib=curl");
        println!("cargo:rustc-link-lib=c++");
    }

    #[cfg(target_os = "linux")]
    {
        println!("cargo:rustc-link-lib=stdc++");
        println!("cargo:rustc-link-lib=dl");
        println!("cargo:rustc-link-lib=curl");
    }

    // Embed build metadata for the About panel
    let git_hash = Command::new("git")
        .args(["rev-parse", "--short", "HEAD"])
        .current_dir(&project_root)
        .output()
        .ok()
        .and_then(|o| String::from_utf8(o.stdout).ok())
        .unwrap_or_else(|| "unknown".to_string())
        .trim()
        .to_string();
    println!("cargo:rustc-env=GIT_HASH={}", git_hash);

    let build_date = Command::new("date")
        .args(["+%Y-%m-%d %H:%M:%S"])
        .output()
        .ok()
        .and_then(|o| String::from_utf8(o.stdout).ok())
        .unwrap_or_else(|| "unknown".to_string())
        .trim()
        .to_string();
    println!("cargo:rustc-env=BUILD_DATE={}", build_date);

    tauri_build::build()
}
