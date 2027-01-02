/*
 * SPDX-License-Identifier: MIT
 *
 * ディープスリープは電源オフ扱いで、復帰時は再起動になりレイヤー状態が失われる。
 * 選択中のベースレイヤーの番号をフラッシュに保存し、起動時に復元する。
 * ベースレイヤーは 0 〜 CONFIG_PERSISTENT_LAYER_BASE_COUNT - 1。
 */

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/settings/settings.h>
#include <zephyr/logging/log.h>

#include <zmk/event_manager.h>
#include <zmk/events/layer_state_changed.h>
#include <zmk/keymap.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

BUILD_ASSERT(CONFIG_PERSISTENT_LAYER_BASE_COUNT <= ZMK_KEYMAP_LAYERS_LEN,
             "CONFIG_PERSISTENT_LAYER_BASE_COUNT exceeds the layers in the keymap");

// フラッシュに保存済みのベースレイヤー番号
static uint8_t saved_layer;

// 有効なベースレイヤーのうち最も番号の大きいもの
static uint8_t current_base_layer(void) {
    for (uint8_t layer = CONFIG_PERSISTENT_LAYER_BASE_COUNT - 1; layer > 0; layer--) {
        if (zmk_keymap_layer_active(layer)) {
            return layer;
        }
    }

    return 0;
}

static void save_work_handler(struct k_work *work) {
    uint8_t layer = current_base_layer();

    // 変化がなければ書き込まない（フラッシュの消耗を抑える）
    if (layer == saved_layer) {
        return;
    }

    int ret = settings_save_one("persistent_layer/base", &layer, sizeof(layer));
    if (ret < 0) {
        LOG_ERR("Failed to save base layer (%d)", ret);
        return;
    }

    saved_layer = layer;
}

static K_WORK_DELAYABLE_DEFINE(save_work, save_work_handler);

static int layer_listener(const zmk_event_t *eh) {
    const struct zmk_layer_state_changed *ev = as_zmk_layer_state_changed(eh);

    if (ev && ev->layer < CONFIG_PERSISTENT_LAYER_BASE_COUNT) {
        k_work_reschedule(&save_work, K_MSEC(CONFIG_PERSISTENT_LAYER_SAVE_DELAY_MS));
    }

    return ZMK_EV_EVENT_BUBBLE;
}

ZMK_LISTENER(persistent_layer, layer_listener);
ZMK_SUBSCRIPTION(persistent_layer, zmk_layer_state_changed);

static int persistent_layer_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg) {
    if (!settings_name_steq(name, "base", NULL)) {
        return -ENOENT;
    }

    if (len != sizeof(saved_layer)) {
        return -EINVAL;
    }

    ssize_t ret = read_cb(cb_arg, &saved_layer, sizeof(saved_layer));
    return ret < 0 ? ret : 0;
}

// 全設定の読み込み後に呼ばれる
static int persistent_layer_commit(void) {
    // レイヤー 0 は常に有効。範囲外の値（設定変更前の保存値など）は無視する
    if (saved_layer > 0 && saved_layer < CONFIG_PERSISTENT_LAYER_BASE_COUNT) {
        // &to と同じくロック付きで有効化する
        zmk_keymap_layer_activate(saved_layer, true);
    }

    return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(persistent_layer, "persistent_layer", NULL, persistent_layer_set,
                               persistent_layer_commit, NULL);
