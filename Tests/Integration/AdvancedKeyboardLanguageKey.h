#pragma once
#include <lv_advanced_keyboard.h>
#include <stdio.h>
#include <string.h>

static lv_obj_t* language_key_caption(lv_obj_t* grid, const char* caption)
{
    uint32_t i, j;
    for (i = 0; i < lv_obj_get_child_count(grid); ++i) {
        lv_obj_t* button = lv_obj_get_child(grid, (int32_t)i);
        if (lv_obj_is_hidden(button) || !lv_obj_has_class(button, &lv_button_class)) continue;
        for (j = 0; j < lv_obj_get_child_count(button); ++j) {
            lv_obj_t* label = lv_obj_get_child(button, (int32_t)j);
            if (lv_obj_has_class(label, &lv_label_class) && !strcmp(lv_label_get_text(label), caption)) return button;
        }
    }
    return NULL;
}

static bool language_key_failure(const char* message)
{
    fprintf(stderr, "Language key contract: %s\n", message);
    return false;
}

/* Check the rendered public key, independently of the private layout engine. */
static bool advanced_keyboard_language_key_layout(lv_obj_t* keyboard, const char* space_caption, bool numeric)
{
    lv_obj_t* grid = lv_advanced_keyboard_get_keyboard(keyboard);
    lv_obj_t* language = lv_advanced_keyboard_get_language_button(keyboard);
    lv_obj_t* neighbor;
    lv_area_t key_bounds, neighbor_bounds, grid_bounds;
    int32_t gap, center_difference;
    uint32_t i, visible = 0;
    if (!grid || !language || lv_obj_get_parent(language) != grid || !lv_obj_has_class(language, &lv_button_class))
        return language_key_failure("The language icon must be an actual button in the key grid");
    if (numeric) {
        const char* bottom[3] = {".", "0", LV_SYMBOL_BACKSPACE};
        const char* top[3] = {"1", "2", "3"};
        if (!lv_obj_is_hidden(language)) return language_key_failure("Numeric mode must hide the language icon");
        for (i = 0; i < 10; ++i) {
            char digit[2] = {(char)('0' + i), 0};
            if (!language_key_caption(grid, digit)) return language_key_failure("Numeric mode displaced a digit");
        }
        lv_obj_update_layout(keyboard);
        for (i = 0; i < 3; ++i) {
            lv_obj_t* lower = language_key_caption(grid, bottom[i]);
            lv_obj_t* upper = language_key_caption(grid, top[i]);
            lv_area_t lower_bounds, upper_bounds;
            if (!lower || !upper) return language_key_failure("Numeric mode omitted decimal or Delete");
            lv_obj_get_coords(lower, &lower_bounds); lv_obj_get_coords(upper, &upper_bounds);
            if (lower_bounds.x1 != upper_bounds.x1 || lower_bounds.x2 != upper_bounds.x2)
                return language_key_failure("Numeric mode must retain its original three-column keypad geometry");
        }
        for (i = 0; i < lv_obj_get_child_count(grid); ++i) {
            lv_obj_t* child = lv_obj_get_child(grid, (int32_t)i);
            if (!lv_obj_is_hidden(child) && lv_obj_has_class(child, &lv_button_class)) ++visible;
        }
        if (visible != 12) return language_key_failure("Numeric mode must contain only ten digits, decimal and Delete");
        return true;
    }
    if (lv_obj_is_hidden(language) || !lv_obj_is_clickable(language) || lv_obj_has_state(language, LV_STATE_DISABLED) ||
        lv_obj_is_click_focusable(language) || lv_obj_get_group(language))
        return language_key_failure("The language icon must stay available without stealing focus from its text field");
    neighbor = language_key_caption(grid, space_caption);
    if (!neighbor) {
        char uppercase[64];
        for (i = 0; space_caption[i] && i + 1 < sizeof uppercase; ++i)
            uppercase[i] = space_caption[i] >= 'a' && space_caption[i] <= 'z' ? (char)(space_caption[i] - 'a' + 'A') : space_caption[i];
        uppercase[i] = 0;
        neighbor = language_key_caption(grid, uppercase);
    }
    if (!neighbor) return language_key_failure("The adjacent Space/decimal key is missing");
    lv_obj_update_layout(keyboard);
    lv_obj_get_coords(language, &key_bounds); lv_obj_get_coords(neighbor, &neighbor_bounds); lv_obj_get_coords(grid, &grid_bounds);
    if (lv_obj_get_width(language) != lv_obj_get_height(language))
        return language_key_failure("The language icon key must have square bounds");
    gap = neighbor_bounds.x1 - key_bounds.x2;
    center_difference = key_bounds.y1 + key_bounds.y2 - neighbor_bounds.y1 - neighbor_bounds.y2;
    if (center_difference < -1 || center_difference > 1 || lv_obj_get_height(language) > lv_obj_get_height(neighbor) || gap < 1 || gap > 8 ||
        key_bounds.x1 < grid_bounds.x1 || key_bounds.x2 > grid_bounds.x2 ||
        key_bounds.y1 < grid_bounds.y1 || key_bounds.y2 > grid_bounds.y2)
        return language_key_failure("The language icon must fit in the same row immediately left of Space/decimal");
    if (!lv_color_eq(lv_obj_get_style_bg_color(language, LV_PART_MAIN), lv_obj_get_style_bg_color(neighbor, LV_PART_MAIN)) ||
        !lv_color_eq(lv_obj_get_style_text_color(language, LV_PART_MAIN), lv_obj_get_style_text_color(neighbor, LV_PART_MAIN)) ||
        lv_obj_get_style_radius(language, LV_PART_MAIN) != lv_obj_get_style_radius(neighbor, LV_PART_MAIN) ||
        lv_obj_get_style_text_font(language, LV_PART_MAIN) != lv_obj_get_style_text_font(neighbor, LV_PART_MAIN))
        return language_key_failure("The language icon must use the same colors, radius and font as the neighboring key");
    if (lv_obj_get_width(neighbor) <= lv_obj_get_width(language))
        return language_key_failure("Space must retain its wider typing target");
    return true;
}
