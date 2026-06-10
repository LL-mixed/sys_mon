use std::ffi::CStr;
use std::os::raw::c_char;

#[repr(C)]
pub struct sys_mon_ctx {
    _private: [u8; 0],
}

extern "C" {
    fn sys_mon_create() -> *mut sys_mon_ctx;
    fn sys_mon_destroy(ctx: *mut sys_mon_ctx);
    fn sys_mon_collect_all(ctx: *mut sys_mon_ctx) -> i32;
    fn sys_mon_collect_hw_status(ctx: *mut sys_mon_ctx) -> i32;
    fn sys_mon_collect_system_live(ctx: *mut sys_mon_ctx) -> i32;
    fn sys_mon_get_json(ctx: *mut sys_mon_ctx) -> *mut c_char;
    fn sys_mon_get_hw_status_json(ctx: *mut sys_mon_ctx) -> *mut c_char;
    fn sys_mon_get_system_live_json(ctx: *mut sys_mon_ctx) -> *mut c_char;
}

pub enum CollectMode {
    All,
    #[allow(dead_code)]
    HwStatus,
    SystemLive,
}

pub struct CtxGuard {
    ptr: *mut sys_mon_ctx,
}

impl Drop for CtxGuard {
    fn drop(&mut self) {
        if !self.ptr.is_null() {
            unsafe { sys_mon_destroy(self.ptr) }
        }
    }
}

pub fn create_ctx() -> Result<CtxGuard, String> {
    let ctx = unsafe { sys_mon_create() };
    if ctx.is_null() {
        Err("sys_mon_create returned null".into())
    } else {
        Ok(CtxGuard { ptr: ctx })
    }
}

pub fn collect_and_get_json(guard: CtxGuard, mode: CollectMode) -> Result<String, String> {
    let ctx = guard.ptr;
    let ret = match mode {
        CollectMode::All => unsafe { sys_mon_collect_all(ctx) },
        CollectMode::HwStatus => unsafe { sys_mon_collect_hw_status(ctx) },
        CollectMode::SystemLive => unsafe { sys_mon_collect_system_live(ctx) },
    };
    if ret != 0 {
        return Err(format!("collect returned error code: {ret}"));
    }

    let json_ptr = match mode {
        CollectMode::All => unsafe { sys_mon_get_json(ctx) },
        CollectMode::HwStatus => unsafe { sys_mon_get_hw_status_json(ctx) },
        CollectMode::SystemLive => unsafe { sys_mon_get_system_live_json(ctx) },
    };

    if json_ptr.is_null() {
        return Err("get_json returned null".into());
    }

    let json = unsafe { CStr::from_ptr(json_ptr) }
        .to_str()
        .map_err(|e| e.to_string())?
        .to_string();

    // The C API allocates with strdup, caller must free
    unsafe { libc::free(json_ptr as *mut libc::c_void) };

    Ok(json)
}
