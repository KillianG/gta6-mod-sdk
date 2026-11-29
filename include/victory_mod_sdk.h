#ifndef VICTORY_MOD_SDK_H
#define VICTORY_MOD_SDK_H

#include <stddef.h>
#include <stdint.h>

#ifdef _WIN32
#define VICTORY_MOD_CALL __cdecl
#ifdef __cplusplus
#define VICTORY_MOD_EXPORT extern "C" __declspec(dllexport)
#else
#define VICTORY_MOD_EXPORT __declspec(dllexport)
#endif
#else
#define VICTORY_MOD_CALL
#define VICTORY_MOD_EXPORT
#endif

#define VICTORY_MOD_SDK_ABI_VERSION 1u

#ifdef __cplusplus
extern "C" {
#endif

typedef enum victory_mod_log_level {
    VICTORY_MOD_LOG_INFO = 0,
    VICTORY_MOD_LOG_WARNING = 1,
    VICTORY_MOD_LOG_ERROR = 2
} victory_mod_log_level;

typedef struct victory_mod_frame {
    uint32_t struct_size;
    uint32_t width;
    uint32_t height;
    float delta_seconds;

    /* Color is packed as 0xRRGGBBAA. Valid only during on_frame. */
    void(VICTORY_MOD_CALL* draw_text)(float x, float y, float size, uint32_t color, const char* utf8_text);
    void(VICTORY_MOD_CALL* measure_text)(float size, const char* utf8_text, float* width, float* height);

    /* Windows virtual-key input. Added append-only; check struct_size before use. */
    int(VICTORY_MOD_CALL* key_down)(uint32_t virtual_key);
    int(VICTORY_MOD_CALL* key_pressed)(uint32_t virtual_key);

    /* Filled rectangle, color 0xRRGGBBAA. Added append-only; check struct_size before use. */
    void(VICTORY_MOD_CALL* draw_rect)(float x, float y, float width, float height, uint32_t color);
} victory_mod_frame;

typedef struct victory_mod_host_api {
    uint32_t struct_size;
    uint32_t abi_version;

    void(VICTORY_MOD_CALL* log)(victory_mod_log_level level, const char* message);

    /* The mapped title image, currently named victory-image-*.dll by VIctory. */
    uintptr_t(VICTORY_MOD_CALL* title_base)(void);
    size_t(VICTORY_MOD_CALL* title_size)(void);

    /* Pattern bytes are compared where mask contains 'x'; '?' is a wildcard. */
    uintptr_t(VICTORY_MOD_CALL* scan_title)(const uint8_t* pattern, const char* mask);

    /* Creates and enables an in-process MinHook detour. */
    int(VICTORY_MOD_CALL* install_hook)(void* target, void* detour, void** original);

    /* Copies memory only when the complete source range is readable. */
    int(VICTORY_MOD_CALL* read_memory)(uintptr_t address, void* output, size_t size);

    /* Writes only to data pages that are already writable; never changes protection. */
    int(VICTORY_MOD_CALL* write_memory)(uintptr_t address, const void* data, size_t size);
} victory_mod_host_api;

typedef struct victory_mod_descriptor {
    uint32_t struct_size;
    uint32_t abi_version;
    const char* name;
    const char* version;
    void(VICTORY_MOD_CALL* on_load)(const victory_mod_host_api* host);
    void(VICTORY_MOD_CALL* on_frame)(const victory_mod_frame* frame);
    void(VICTORY_MOD_CALL* on_unload)(void);
} victory_mod_descriptor;

typedef const victory_mod_descriptor*(VICTORY_MOD_CALL* victory_mod_query_fn)(void);

/* Every mod DLL exports this exact function. */
VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query(void);

#ifdef __cplusplus
}
#endif

#endif
