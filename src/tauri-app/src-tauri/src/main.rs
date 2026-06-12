#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::sync::atomic::{AtomicBool, Ordering};
use tauri::Manager;

pub static SHOULD_QUIT: AtomicBool = AtomicBool::new(false);

mod ffi;

/// Thread-safe wrapper around the FFI context.
/// The C API is not thread-safe, so access is serialized via a Mutex.
pub struct FfiCtx(std::sync::Mutex<*mut ffi::sys_mon_ctx>);

unsafe impl Send for FfiCtx {}
unsafe impl Sync for FfiCtx {}

impl FfiCtx {
    pub fn new() -> Result<Self, String> {
        let ctx = unsafe { ffi::sys_mon_create() };
        if ctx.is_null() {
            Err("sys_mon_create returned null".into())
        } else {
            Ok(FfiCtx(std::sync::Mutex::new(ctx)))
        }
    }

    pub fn collect_all(&self) -> Result<String, String> {
        let ctx = self.0.lock().map_err(|e| e.to_string())?;
        let ret = unsafe { ffi::sys_mon_collect_all(*ctx) };
        if ret != 0 {
            return Err(format!("collect returned error code: {ret}"));
        }
        let json_ptr = unsafe { ffi::sys_mon_get_json(*ctx) };
        if json_ptr.is_null() {
            return Err("get_json returned null".into());
        }
        let json = unsafe { std::ffi::CStr::from_ptr(json_ptr) }
            .to_str()
            .map_err(|e| e.to_string())?
            .to_string();
        unsafe { libc::free(json_ptr as *mut libc::c_void) };
        Ok(json)
    }
}

impl Drop for FfiCtx {
    fn drop(&mut self) {
        if let Ok(ctx) = self.0.lock() {
            unsafe { ffi::sys_mon_destroy(*ctx) };
        }
    }
}

#[tauri::command]
fn collect_all(app: tauri::AppHandle, ctx: tauri::State<'_, FfiCtx>) -> Result<String, String> {
    let json = ctx.collect_all()?;
    tray::update_tray_info(&app, &json);
    Ok(json)
}

#[tauri::command]
fn collect_system_live(ctx: tauri::State<'_, FfiCtx>) -> Result<String, String> {
    ctx.collect_all()
}

mod tray;

fn main() {
    let app = tauri::Builder::default()
        .plugin(tauri_plugin_opener::init())
        .invoke_handler(tauri::generate_handler![collect_all, collect_system_live])
        .on_window_event(|window, event| {
            if let tauri::WindowEvent::CloseRequested { api, .. } = event {
                window.hide().unwrap();
                api.prevent_close();
            }
        })
        .setup(|app| {
            let ctx = FfiCtx::new()?;
            app.manage(ctx);
            tray::create_tray(app)?;

            // macOS app menu with custom About panel
            #[cfg(target_os = "macos")]
            {
                use tauri::menu::{AboutMetadataBuilder, Menu, SubmenuBuilder};
                let handle = app.handle();
                let menu = Menu::new(handle)?;
                let app_menu = SubmenuBuilder::new(handle, "System Monitor")
                    .about(Some(
                        AboutMetadataBuilder::new()
                            .name(Some("System Monitor"))
                            .version(Some(env!("CARGO_PKG_VERSION")))
                            .credits(Some(format!(
                                "Git: {}\nBuilt: {}\nAuthor: liliang <liliang6@me.com>",
                                env!("GIT_HASH"),
                                env!("BUILD_DATE")
                            )))
                            .build(),
                    ))
                    .separator()
                    .quit()
                    .build()?;
                menu.append(&app_menu)?;
                app.set_menu(menu)?;
            }

            Ok(())
        })
        .build(tauri::generate_context!())
        .expect("error while building tauri application");

    app.run(|_app_handle, event| match event {
        tauri::RunEvent::ExitRequested { api, .. } => {
            if !SHOULD_QUIT.load(Ordering::SeqCst) {
                api.prevent_exit();
            }
        }
        _ => {}
    });
}
