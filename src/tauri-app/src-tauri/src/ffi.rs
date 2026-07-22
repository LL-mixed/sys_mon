use std::os::raw::c_char;

#[repr(C)]
pub struct sys_mon_ctx {
    _private: [u8; 0],
}

extern "C" {
    pub fn sys_mon_create() -> *mut sys_mon_ctx;
    pub fn sys_mon_destroy(ctx: *mut sys_mon_ctx);
    pub fn sys_mon_collect_all(ctx: *mut sys_mon_ctx) -> i32;
    pub fn sys_mon_get_json(ctx: *mut sys_mon_ctx) -> *mut c_char;
    pub fn sys_mon_get_dashboard_layout_json() -> *mut c_char;
    pub fn sys_mon_save_dashboard_layout_json(json: *const c_char) -> i32;
    pub fn sys_mon_reset_dashboard_layout() -> i32;
    pub fn sys_mon_last_error() -> *const c_char;
}
