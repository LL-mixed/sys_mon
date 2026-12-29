#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::sync::atomic::{AtomicBool, Ordering};
use tauri::Manager;

pub static SHOULD_QUIT: AtomicBool = AtomicBool::new(false);

mod ffi;
#[cfg(target_os = "macos")]
mod macos_glass;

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

fn take_ffi_string(ptr: *mut std::os::raw::c_char) -> Result<String, String> {
    if ptr.is_null() {
        return Err(last_ffi_error());
    }
    let value = unsafe { std::ffi::CStr::from_ptr(ptr) }
        .to_str()
        .map(str::to_string)
        .map_err(|error| error.to_string());
    unsafe { libc::free(ptr as *mut libc::c_void) };
    value
}

fn last_ffi_error() -> String {
    let ptr = unsafe { ffi::sys_mon_last_error() };
    if ptr.is_null() {
        return "dashboard layout operation failed".into();
    }
    unsafe { std::ffi::CStr::from_ptr(ptr) }
        .to_str()
        .ok()
        .filter(|value| !value.is_empty())
        .unwrap_or("dashboard layout operation failed")
        .to_string()
}

#[tauri::command]
fn get_dashboard_layout() -> Result<String, String> {
    take_ffi_string(unsafe { ffi::sys_mon_get_dashboard_layout_json() })
}

#[tauri::command]
fn save_dashboard_layout(layout_json: String) -> Result<String, String> {
    let body = std::ffi::CString::new(layout_json).map_err(|error| error.to_string())?;
    const SUCCESS: i32 = 0;
    if unsafe { ffi::sys_mon_save_dashboard_layout_json(body.as_ptr()) } != SUCCESS {
        return Err(last_ffi_error());
    }
    get_dashboard_layout()
}

#[tauri::command]
fn reset_dashboard_layout() -> Result<String, String> {
    const SUCCESS: i32 = 0;
    if unsafe { ffi::sys_mon_reset_dashboard_layout() } != SUCCESS {
        return Err(last_ffi_error());
    }
    get_dashboard_layout()
}

fn layout_menu_command(id: &str) -> Option<&'static str> {
    match id {
        "layout_edit" => Some("edit"),
        "layout_done" => Some("done"),
        "layout_cards" => Some("cards"),
        "layout_reset" => Some("reset"),
        "layout_2cols" => Some("columns:2"),
        "layout_3cols" => Some("columns:3"),
        _ => None,
    }
}

fn dispatch_layout_menu(app: &tauri::AppHandle, command: &str) {
    let Some(window) = app.get_webview_window("main") else {
        eprintln!("layout menu dispatch failed: main WebView not found");
        return;
    };
    let script = format!(
        "window.dispatchEvent(new CustomEvent(\
         'sys-mon-layout-menu', {{ detail: '{command}' }}));"
    );
    if let Err(error) = window.eval(&script) {
        eprintln!("layout menu dispatch failed: {error}");
    }
}

mod tray;

fn main() {
    let app = tauri::Builder::default()
        .plugin(tauri_plugin_opener::init())
        .invoke_handler(tauri::generate_handler![
            collect_all,
            collect_system_live,
            get_dashboard_layout,
            save_dashboard_layout,
            reset_dashboard_layout
        ])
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

            // macOS app menu with custom About panel + Layout submenu
            #[cfg(target_os = "macos")]
            {
                use tauri::menu::{AboutMetadataBuilder, Menu, MenuItem, SubmenuBuilder};
                if let Some(window) = app.get_webview_window("main") {
                    macos_glass::add_backdrop(&window)?;
                }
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

                // Layout submenu — replaces the in-window toolbar.
                let layout_menu = SubmenuBuilder::new(handle, "Layout")
                    .item(&MenuItem::with_id(
                        handle,
                        "layout_edit",
                        "Edit Layout",
                        true,
                        None::<&str>,
                    )?)
                    .item(&MenuItem::with_id(
                        handle,
                        "layout_done",
                        "Done",
                        true,
                        None::<&str>,
                    )?)
                    .item(&MenuItem::with_id(
                        handle,
                        "layout_cards",
                        "Show Cards…",
                        true,
                        None::<&str>,
                    )?)
                    .separator()
                    .item(&MenuItem::with_id(
                        handle,
                        "layout_2cols",
                        "2 Columns",
                        true,
                        None::<&str>,
                    )?)
                    .item(&MenuItem::with_id(
                        handle,
                        "layout_3cols",
                        "3 Columns",
                        true,
                        None::<&str>,
                    )?)
                    .separator()
                    .item(&MenuItem::with_id(
                        handle,
                        "layout_reset",
                        "Reset to Default",
                        true,
                        None::<&str>,
                    )?)
                    .build()?;

                menu.append(&app_menu)?;
                menu.append(&layout_menu)?;
                app.set_menu(menu)?;
            }

            Ok(())
        })
        .on_menu_event(|app, event| {
            if let Some(command) = layout_menu_command(event.id().as_ref()) {
                dispatch_layout_menu(app, command);
            }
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

#[cfg(test)]
mod tests {
    use super::layout_menu_command;

    #[test]
    fn maps_layout_menu_ids_to_frontend_commands() {
        assert_eq!(layout_menu_command("layout_edit"), Some("edit"));
        assert_eq!(layout_menu_command("layout_done"), Some("done"));
        assert_eq!(layout_menu_command("layout_cards"), Some("cards"));
        assert_eq!(layout_menu_command("layout_reset"), Some("reset"));
        assert_eq!(layout_menu_command("layout_2cols"), Some("columns:2"));
        assert_eq!(layout_menu_command("layout_3cols"), Some("columns:3"));
        assert_eq!(layout_menu_command("unknown"), None);
    }
}
