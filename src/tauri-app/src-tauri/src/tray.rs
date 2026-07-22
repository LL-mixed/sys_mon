use serde_json::Value;
use tauri::{
    menu::{MenuBuilder, MenuItemBuilder},
    tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent},
    App, Manager, Runtime,
};

pub struct TrayState<R: Runtime> {
    pub cpu_item: tauri::menu::MenuItem<R>,
    pub cpu_temp_item: tauri::menu::MenuItem<R>,
    pub gpu_temp_item: tauri::menu::MenuItem<R>,
    pub mem_item: tauri::menu::MenuItem<R>,
    pub load_item: tauri::menu::MenuItem<R>,
    pub battery_item: tauri::menu::MenuItem<R>,
}

pub fn create_tray<R: Runtime>(app: &App<R>) -> Result<(), Box<dyn std::error::Error>> {
    let info_title = MenuItemBuilder::with_id("info_title", "System Monitor")
        .enabled(false)
        .build(app)?;
    let cpu_item = MenuItemBuilder::with_id("cpu_info", "CPU: --")
        .enabled(false)
        .build(app)?;
    let cpu_temp_item = MenuItemBuilder::with_id("cpu_temp_info", "CPU Temp: --")
        .enabled(false)
        .build(app)?;
    let gpu_temp_item = MenuItemBuilder::with_id("gpu_temp_info", "GPU Temp: --")
        .enabled(false)
        .build(app)?;
    let mem_item = MenuItemBuilder::with_id("mem_info", "Mem: --")
        .enabled(false)
        .build(app)?;
    let load_item = MenuItemBuilder::with_id("load_info", "Load: --")
        .enabled(false)
        .build(app)?;
    let battery_item = MenuItemBuilder::with_id("battery_info", "Battery: --")
        .enabled(false)
        .build(app)?;

    let show = MenuItemBuilder::with_id("show", "Show Window").build(app)?;
    let quit = MenuItemBuilder::with_id("quit", "Quit").build(app)?;

    let menu = MenuBuilder::new(app)
        .item(&info_title)
        .separator()
        .item(&cpu_item)
        .item(&cpu_temp_item)
        .item(&gpu_temp_item)
        .item(&mem_item)
        .item(&load_item)
        .item(&battery_item)
        .separator()
        .item(&show)
        .separator()
        .item(&quit)
        .build()?;

    app.manage(TrayState {
        cpu_item,
        cpu_temp_item,
        gpu_temp_item,
        mem_item,
        load_item,
        battery_item,
    });

    let tray_icon = tauri::image::Image::from_bytes(include_bytes!("../icons/tray-icon.png"))
        .expect("Failed to load tray icon");

    let _tray = TrayIconBuilder::new()
        .icon(tray_icon)
        .tooltip("System Monitor")
        .menu(&menu)
        .on_menu_event(|app, event| match event.id().as_ref() {
            "show" => {
                if let Some(w) = app.get_webview_window("main") {
                    let _ = w.show();
                    let _ = w.set_focus();
                }
            }
            "quit" => {
                crate::SHOULD_QUIT.store(true, std::sync::atomic::Ordering::SeqCst);
                app.exit(0);
            }
            _ => {}
        })
        .on_tray_icon_event(|tray, event| {
            if let TrayIconEvent::Click {
                button: MouseButton::Left,
                button_state: MouseButtonState::Up,
                ..
            } = event
            {
                let app = tray.app_handle();
                if let Some(w) = app.get_webview_window("main") {
                    if w.is_visible().unwrap_or(false) {
                        let _ = w.hide();
                    } else {
                        let _ = w.show();
                        let _ = w.set_focus();
                    }
                }
            }
        })
        .build(app)?;

    Ok(())
}

pub fn update_tray_info<R: Runtime>(app: &tauri::AppHandle<R>, json: &str) {
    let app_clone = app.clone();
    let json = json.to_string();
    let _ = app.run_on_main_thread(move || {
        let state = match app_clone.try_state::<TrayState<R>>() {
            Some(s) => s,
            None => return,
        };

        let data: Value = match serde_json::from_str(&json) {
            Ok(d) => d,
            Err(_) => return,
        };

        let hw = &data["hardware_static"];
        let status = &data["hardware_status"];
        let live = &data["system_live"];

        let cpu_model = hw["cpu"]["model"].as_str().unwrap_or("Unknown");
        let cores = hw["cpu"]["cores"].as_u64().unwrap_or(0);
        let threads = hw["cpu"]["threads"].as_u64().unwrap_or(0);
        let _ = state
            .cpu_item
            .set_text(format!("{}  |  {}C/{}T", cpu_model, cores, threads));

        let cpu_temp_text = if let Some(temp) = status["cpu_temp"]["current"].as_f64() {
            format!("CPU Temp: {:.1}°C", temp)
        } else {
            "CPU Temp: --".to_string()
        };
        let _ = state.cpu_temp_item.set_text(cpu_temp_text);

        let gpu_temp_text = if let Some(gpu) = status["gpus"].as_array().and_then(|g| g.first()) {
            if let Some(temp) = gpu["temperature"].as_f64() {
                format!("GPU Temp: {:.1}°C", temp)
            } else {
                "GPU Temp: --".to_string()
            }
        } else {
            "GPU Temp: --".to_string()
        };
        let _ = state.gpu_temp_item.set_text(gpu_temp_text);

        let total = hw["memory"]["total_bytes"].as_u64().unwrap_or(0);
        let used = live["memory"]["used_bytes"].as_u64().unwrap_or(0);
        let mem_text = if total > 0 {
            let pct = (used as f64 / total as f64 * 100.0) as u64;
            format!(
                "Mem: {} / {} GB  ({}%)",
                used / 1024 / 1024 / 1024,
                total / 1024 / 1024 / 1024,
                pct
            )
        } else {
            "Mem: --".to_string()
        };
        let _ = state.mem_item.set_text(mem_text);

        let load_1m = live["load"]["avg_1m"].as_f64().unwrap_or(0.0);
        let _ = state.load_item.set_text(format!("Load: {:.2}", load_1m));

        let battery_text = if let Some(bat) = status["battery"].as_object() {
            let pct = bat["percent"].as_f64().unwrap_or(0.0);
            let state_str = bat["state"].as_str().unwrap_or("");
            format!("Battery: {:.0}% {}", pct, state_str)
        } else {
            "Battery: --".to_string()
        };
        let _ = state.battery_item.set_text(battery_text);
    });
}
