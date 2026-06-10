#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod ffi;

#[tauri::command]
fn collect_all() -> Result<String, String> {
    let ctx = ffi::create_ctx()?;
    let json = ffi::collect_and_get_json(ctx, ffi::CollectMode::All)?;
    Ok(json)
}

#[tauri::command]
fn collect_system_live() -> Result<String, String> {
    let ctx = ffi::create_ctx()?;
    let json = ffi::collect_and_get_json(ctx, ffi::CollectMode::SystemLive)?;
    Ok(json)
}

mod tray;

fn main() {
    tauri::Builder::default()
        .plugin(tauri_plugin_opener::init())
        .invoke_handler(tauri::generate_handler![collect_all, collect_system_live])
        .setup(|app| {
            tray::create_tray(app)?;
            Ok(())
        })
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
