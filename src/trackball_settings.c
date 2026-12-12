/*
 * Copyright (c) 2026 The ZMK Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#define DT_DRV_COMPAT zmk_input_processor_trackball_settings

#include <errno.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <drivers/behavior.h>
#include <drivers/input_processor.h>
#include <zmk/behavior.h>

LOG_MODULE_REGISTER(trackball_settings, CONFIG_ZMK_LOG_LEVEL);

enum trackball_adjustment {
    TRACKBALL_SCROLL_DECREASE,
    TRACKBALL_SCROLL_INCREASE,
    TRACKBALL_ROTATE_COUNTERCLOCKWISE,
    TRACKBALL_ROTATE_CLOCKWISE,
};

enum trackball_processor_mode {
    TRACKBALL_PROCESSOR_CURSOR,
    TRACKBALL_PROCESSOR_SCROLL_TRANSFORM,
    TRACKBALL_PROCESSOR_SCROLL_SCALE,
};

struct sensitivity_ratio {
    int32_t numerator;
    int32_t denominator;
};

static const struct sensitivity_ratio sensitivity_ratios[] = {
    {1, 20},
    {1, 10},
    {3, 20},
    {1, 4},
};

static uint8_t current_sensitivity = ARRAY_SIZE(sensitivity_ratios) - 1;
static uint8_t current_orientation;
static int32_t scroll_remainders[2];
static K_MUTEX_DEFINE(trackball_settings_mutex);

static int trackball_settings_set(const char *name, size_t len, settings_read_cb read_cb,
                                  void *cb_arg) {
    uint8_t value;
    ssize_t read_len;

    if (strcmp(name, "sensitivity") != 0 && strcmp(name, "orientation") != 0) {
        return -ENOENT;
    }

    if (len != sizeof(value)) {
        LOG_ERR("Invalid stored trackball setting length for %s", name);
        return -EINVAL;
    }

    read_len = read_cb(cb_arg, &value, sizeof(value));
    if (read_len != sizeof(value)) {
        LOG_ERR("Failed to read stored trackball setting %s: %d", name, (int)read_len);
        return read_len < 0 ? (int)read_len : -EINVAL;
    }

    if (strcmp(name, "sensitivity") == 0) {
        if (value >= ARRAY_SIZE(sensitivity_ratios)) {
            LOG_ERR("Invalid stored trackball sensitivity index %u", value);
            return -EINVAL;
        }
        current_sensitivity = value;
    } else {
        if (value >= 4) {
            LOG_ERR("Invalid stored trackball orientation index %u", value);
            return -EINVAL;
        }
        current_orientation = value;
    }

    scroll_remainders[0] = 0;
    scroll_remainders[1] = 0;
    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(trackball_settings, "trackball", NULL, trackball_settings_set, NULL,
                               NULL);

static int persist_setting(const char *name, uint8_t value) {
    int ret = settings_save_one(name, &value, sizeof(value));
    if (ret < 0) {
        LOG_ERR("Failed to persist trackball setting %s: %d", name, ret);
    }
    return ret;
}

static int apply_adjustment(uint32_t adjustment) {
    const char *setting_name = NULL;
    uint8_t value = 0;
    bool changed = false;
    int ret = 0;

    k_mutex_lock(&trackball_settings_mutex, K_FOREVER);

    switch (adjustment) {
    case TRACKBALL_SCROLL_DECREASE:
        if (current_sensitivity > 0) {
            current_sensitivity--;
            changed = true;
        }
        setting_name = "trackball/sensitivity";
        value = current_sensitivity;
        break;
    case TRACKBALL_SCROLL_INCREASE:
        if (current_sensitivity + 1 < ARRAY_SIZE(sensitivity_ratios)) {
            current_sensitivity++;
            changed = true;
        }
        setting_name = "trackball/sensitivity";
        value = current_sensitivity;
        break;
    case TRACKBALL_ROTATE_COUNTERCLOCKWISE:
        current_orientation = (current_orientation + 1) % 4;
        changed = true;
        setting_name = "trackball/orientation";
        value = current_orientation;
        break;
    case TRACKBALL_ROTATE_CLOCKWISE:
        current_orientation = (current_orientation + 3) % 4;
        changed = true;
        setting_name = "trackball/orientation";
        value = current_orientation;
        break;
    default:
        k_mutex_unlock(&trackball_settings_mutex);
        LOG_ERR("Invalid trackball adjustment %u", adjustment);
        return -EINVAL;
    }

    if (changed) {
        scroll_remainders[0] = 0;
        scroll_remainders[1] = 0;
        ret = persist_setting(setting_name, value);
    }

    k_mutex_unlock(&trackball_settings_mutex);
    return ret;
}

#define DT_DRV_COMPAT zmk_behavior_trackball_adjust

static int trackball_adjust_binding_pressed(struct zmk_behavior_binding *binding,
                                            struct zmk_behavior_binding_event event) {
    return apply_adjustment(binding->param1);
}

static int trackball_adjust_binding_released(struct zmk_behavior_binding *binding,
                                             struct zmk_behavior_binding_event event) {
    return 0;
}

static const struct behavior_driver_api trackball_adjust_behavior_api = {
    .binding_pressed = trackball_adjust_binding_pressed,
    .binding_released = trackball_adjust_binding_released,
};

BEHAVIOR_DT_INST_DEFINE(0, NULL, NULL, NULL, NULL, POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,
                        &trackball_adjust_behavior_api);

#undef DT_DRV_COMPAT
#define DT_DRV_COMPAT zmk_input_processor_trackball_settings

static void rotate_relative_event(struct input_event *event, uint8_t orientation) {
    const uint16_t code = event->code;
    const int32_t value = event->value;

    switch (orientation) {
    case 1:
        if (code == INPUT_REL_X) {
            event->code = INPUT_REL_Y;
            event->value = -value;
        } else {
            event->code = INPUT_REL_X;
        }
        break;
    case 2:
        event->value = -value;
        break;
    case 3:
        if (code == INPUT_REL_X) {
            event->code = INPUT_REL_Y;
        } else {
            event->code = INPUT_REL_X;
            event->value = -value;
        }
        break;
    default:
        break;
    }
}

static int trackball_settings_handle_event(const struct device *dev, struct input_event *event,
                                           uint32_t mode, uint32_t param2,
                                           struct zmk_input_processor_state *state) {
    uint16_t axis_index;

    if (mode > TRACKBALL_PROCESSOR_SCROLL_SCALE) {
        LOG_ERR("Invalid trackball processor mode %u", mode);
        return -EINVAL;
    }

    if (event->type != INPUT_EV_REL) {
        return ZMK_INPUT_PROC_CONTINUE;
    }

    k_mutex_lock(&trackball_settings_mutex, K_FOREVER);
    if (mode == TRACKBALL_PROCESSOR_SCROLL_SCALE) {
        if (event->code != INPUT_REL_WHEEL && event->code != INPUT_REL_HWHEEL) {
            k_mutex_unlock(&trackball_settings_mutex);
            return ZMK_INPUT_PROC_CONTINUE;
        }
        axis_index = event->code == INPUT_REL_HWHEEL ? 0 : 1;
        const struct sensitivity_ratio ratio = sensitivity_ratios[current_sensitivity];
        const int32_t scaled_value =
            event->value * ratio.numerator + scroll_remainders[axis_index];
        event->value = scaled_value / ratio.denominator;
        scroll_remainders[axis_index] =
            scaled_value - (event->value * ratio.denominator);
    } else if (event->code == INPUT_REL_X || event->code == INPUT_REL_Y) {
        rotate_relative_event(event, current_orientation);
        if (mode == TRACKBALL_PROCESSOR_SCROLL_TRANSFORM && event->code == INPUT_REL_Y) {
            event->value = -event->value;
        }
    } else {
        k_mutex_unlock(&trackball_settings_mutex);
        return ZMK_INPUT_PROC_CONTINUE;
    }

    k_mutex_unlock(&trackball_settings_mutex);
    return ZMK_INPUT_PROC_CONTINUE;
}

static const struct zmk_input_processor_driver_api trackball_settings_processor_api = {
    .handle_event = trackball_settings_handle_event,
};

static int trackball_settings_processor_init(const struct device *dev) { return 0; }

#define TRACKBALL_SETTINGS_PROCESSOR_INST(n)                                                       \
    DEVICE_DT_INST_DEFINE(n, trackball_settings_processor_init, NULL, NULL, NULL, POST_KERNEL,     \
                          CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,                                    \
                          &trackball_settings_processor_api);

DT_INST_FOREACH_STATUS_OKAY(TRACKBALL_SETTINGS_PROCESSOR_INST)
