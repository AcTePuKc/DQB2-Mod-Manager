#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define DQB2_PLUGIN_ABI_V1 1u
// All objects and drawing stay owned by their original module. UTF-8 strings
// are borrowed only for the immediate call; no STL/ImGui objects cross the ABI.
typedef struct DQB2ClockSnapshotV1 { uint32_t in_game; float time_of_day; uint32_t island; } DQB2ClockSnapshotV1;
typedef struct DQB2HostApiV1 {
 uint32_t size, abi; void* context;
 const char* (*tr)(void*,const char* key,const char* english);
 uint32_t (*clock_get)(void*,DQB2ClockSnapshotV1*);
 uint32_t (*clock_set)(void*,float);
 const char* (*island_name)(void*,uint32_t);
 void (*text)(void*,const char*,uint32_t role); // 0 normal, 1 muted, 2 gold
 void (*separator)(void*); void (*spacing)(void*); void (*same_line)(void*);
 uint32_t (*checkbox)(void*,const char*,uint32_t*);
 uint32_t (*button)(void*,const char*);
 uint32_t (*slider_float)(void*,const char*,float*,float,float,const char* format);
 void (*compact_hud)(void*,const char* primary,const char* secondary);
} DQB2HostApiV1;
typedef struct DQB2PluginV1 {
 uint32_t size,abi; const char* id;
 void (*enable)(); void (*disable)(); void (*tick)(float);
 void (*render_tab)(); void (*render_hud)();
 void (*load_config)(const char* json);
 uint32_t (*save_config)(char* out,uint32_t capacity); // bytes needed incl NUL
 uint32_t (*query_flag)(const char* key);
} DQB2PluginV1;
typedef const DQB2PluginV1* (*DQB2QueryPluginV1)(const DQB2HostApiV1* host);
#ifdef __cplusplus
}
#endif
