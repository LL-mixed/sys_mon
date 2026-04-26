#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sys_mon_ctx sys_mon_ctx;

sys_mon_ctx* sys_mon_create(void);
void         sys_mon_destroy(sys_mon_ctx* ctx);

int  sys_mon_collect_static(sys_mon_ctx* ctx);
int  sys_mon_collect_hw_status(sys_mon_ctx* ctx);
int  sys_mon_collect_system_live(sys_mon_ctx* ctx);
int  sys_mon_collect_all(sys_mon_ctx* ctx);

char*       sys_mon_get_json(sys_mon_ctx* ctx);
char*       sys_mon_get_static_json(sys_mon_ctx* ctx);
char*       sys_mon_get_hw_status_json(sys_mon_ctx* ctx);
char*       sys_mon_get_system_live_json(sys_mon_ctx* ctx);

const char* sys_mon_last_error(void);

#ifdef __cplusplus
}
#endif
