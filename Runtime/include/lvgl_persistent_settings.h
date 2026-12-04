#ifndef LVGL_PERSISTENT_SETTINGS_H
#define LVGL_PERSISTENT_SETTINGS_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LVGL_SETTINGS_STRING = 0, LVGL_SETTINGS_INT64, LVGL_SETTINGS_UINT64,
    LVGL_SETTINGS_DOUBLE, LVGL_SETTINGS_BOOL, LVGL_SETTINGS_DATE,
    LVGL_SETTINGS_TIME, LVGL_SETTINGS_TIMESTAMP, LVGL_SETTINGS_DURATION
} lvgl_settings_type_t;

typedef struct {
    lvgl_settings_type_t type;
    const char *string_value; /* UTF-8; DATE YYYY-MM-DD, TIME HH:MM:SS. */
    int64_t integer_value;    /* INT64, or signed milliseconds for timestamp/duration. */
    uint64_t unsigned_value;
    double real_value;
    bool boolean_value;
} lvgl_settings_value_t;

typedef enum {
    LVGL_SETTINGS_OK = 0, LVGL_SETTINGS_MISSING = 1, LVGL_SETTINGS_ERROR = 2
} lvgl_settings_result_t;

/* Synchronous LVGL-thread callbacks. Stores are "default", "nvs", or "fat";
 * key is a logical UTF-8 setting name, not an NVS namespace or snapshot key.
 * read strings are borrowed until the next provider call and are copied by the
 * caller immediately. write stages a value in RAM; commit is the durability
 * barrier. ERROR never means missing. Callbacks must not reenter UI/settings
 * operations; their context and provider must outlive registration. */
typedef struct lvgl_settings_provider {
    lvgl_settings_result_t (*read)(void *context, const char *store, const char *key,
        lvgl_settings_type_t type, lvgl_settings_value_t *output);
    lvgl_settings_result_t (*write)(void *context, const char *store, const char *key,
        const lvgl_settings_value_t *value);
    lvgl_settings_result_t (*commit)(void *context, const char *store);
} lvgl_settings_provider_t;

#ifdef __cplusplus
}
#endif
#endif
