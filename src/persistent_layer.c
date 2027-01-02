/*
 * SPDX-License-Identifier: MIT
 *
 * ディープスリープは電源オフ扱いで、復帰時は再起動になりレイヤー状態が失われる。
 * 指定レイヤーのオン/オフをフラッシュに保存し、起動時に復元する。
 */

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/logging/log.h>

#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

BUILD_ASSERT(CONFIG_PERSISTENT_LAYER_ID < ZMK_KEYMAP_LAYERS_LEN,
             "CONFIG_PERSISTENT_LAYER_ID is not a layer in the keymap");

// フラッシュに保存済みの値
static uint8_t saved_active;

static void save_work_handler(struct k_work *work) {
    uint8_t active = zmk_keymap_layer_active(CONFIG_PERSISTENT_LAYER_ID);

    // 変化がなければ書き込まない（フラッシュの消耗を抑える）
    if (active == saved_active) {
        return;
    }

    int ret = settings_save_one("persistent_layer/active", &active, sizeof(active));
    if (ret < 0) {
        LOG_ERR("Failed to save layer state (%d)", ret);
        return;
    }

    saved_active = active;
}

static K_WORK_DELAYABLE_DEFINE(save_work, save_work_handler);

static int layer_listener(const zmk_event_t *eh) {
    const struct zmk_layer_state_changed *ev = as_zmk_layer_state_changed(eh);

    if (ev && ev->layer == CONFIG_PERSISTENT_LAYER_ID) {
        k_work_reschedule(&save_work, K_MSEC(CONFIG_PERSISTENT_LAYER_SAVE_DELAY_MS));
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(persistent_layer, layer_listener);
ZMK_SUBSCRIPTION(persistent_layer, zmk_layer_state_changed);

static int persistent_layer_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    if (!settings_name_steq(name, "active", NULL)) {
        return -ENOENT;
    }

    if (len != sizeof(saved_active)) {
        return -EINVAL;
    }

    ssize_t ret = read_cb(cb_arg, &saved_active, sizeof(saved_active));
    return ret < 0 ? ret : 0;
}

// 全設定の読み込み後に呼ばれる
static int persistent_layer_commit(void) {
    if (saved_active) {
        zmk_keymap_layer_activate(CONFIG_PERSISTENT_LAYER_ID);
    }

    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(persistent_layer, "persistent_layer", NULL, persistent_layer_set,
                               persistent_layer_commit, NULL);
