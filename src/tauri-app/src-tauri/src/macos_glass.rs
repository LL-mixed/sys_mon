use objc2::MainThreadMarker;
use objc2_app_kit::{
    NSAutoresizingMaskOptions, NSView, NSVisualEffectBlendingMode, NSVisualEffectMaterial,
    NSVisualEffectState, NSVisualEffectView, NSWindowOrderingMode,
};

extern "C" {
    fn sysmon_add_glass_edge(view: *const NSView, frost: *const NSVisualEffectView);
}

pub(crate) fn add_backdrop(
    window: &tauri::WebviewWindow,
) -> Result<(), Box<dyn std::error::Error>> {
    let main_thread = MainThreadMarker::new().ok_or("glass requires the AppKit main thread")?;
    let view = window.ns_view()?.cast::<NSView>();
    // Tauri's window owns this content view for the duration of setup.
    let view = unsafe { view.as_ref() }.ok_or("glass requires a native content view")?;
    let frost = NSVisualEffectView::initWithFrame(main_thread.alloc(), view.bounds());
    frost.setMaterial(NSVisualEffectMaterial::UnderWindowBackground);
    frost.setBlendingMode(NSVisualEffectBlendingMode::BehindWindow);
    frost.setState(NSVisualEffectState::Active);
    // Blend the frost itself so the desktop remains visible through it.
    frost.setAlphaValue(0.9);
    frost.setAutoresizingMask(
        NSAutoresizingMaskOptions::ViewWidthSizable | NSAutoresizingMaskOptions::ViewHeightSizable,
    );
    view.addSubview_positioned_relativeTo(&frost, NSWindowOrderingMode::Below, None);
    // Both views are retained on the main thread for the duration of the call.
    unsafe { sysmon_add_glass_edge(view, &*frost) };
    Ok(())
}
