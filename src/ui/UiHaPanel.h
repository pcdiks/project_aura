// SPDX-License-Identifier: GPL-3.0-or-later
// GPL-3.0-or-later: https://www.gnu.org/licenses/gpl-3.0.html

#pragma once

#include <stddef.h>
#include <stdint.h>

#include <lvgl.h>

#include "core/HaPanelState.h"

// Home Assistant control panel overlay on the main page.
//
// Built in code instead of EEZ so that EEZ Build never overwrites it. The time
// card of the main page opens it and carries a green outline while Home
// Assistant answers sync requests. The overlay is a full-screen child of the
// main page with up to HaPanelState::kMaxTiles tiles, so screen changes hide it
// and deleting the main page deletes it; delete callbacks drop stale pointers.
//
// Every method runs on the UI task with the LVGL lock held.
class UiHaPanel {
public:
    explicit UiHaPanel(HaPanelState &state) : state_(state) {}

    void poll(uint32_t now_ms, bool main_screen_active);
    bool isOpen() const { return overlay_ != nullptr; }

private:
    static constexpr uint32_t kSwitchPendingMs = 4000;
    static constexpr uint32_t kButtonPendingMs = 1200;
    static constexpr uint32_t kIdleCloseMs = 120000;

    void attachTimeCard();
    void renderTimeCard(const HaPanelState::Snapshot &snapshot);
    void open(uint32_t now_ms);
    void close();
    void clearOverlayPointers();
    void buildOverlay();
    void buildTile(size_t index, int32_t x, int32_t y, int32_t w, int32_t h);
    void render(const HaPanelState::Snapshot &snapshot);
    void onTilePressed(size_t index);

    static void onTimeCardClicked(lv_event_t *e);
    static void onTimeCardDeleted(lv_event_t *e);
    static void onBackClicked(lv_event_t *e);
    static void onTileClicked(lv_event_t *e);
    static void onOverlayDeleted(lv_event_t *e);

    HaPanelState &state_;
    lv_obj_t *time_card_ = nullptr;
    lv_obj_t *overlay_ = nullptr;
    lv_obj_t *title_label_ = nullptr;
    lv_obj_t *status_dot_ = nullptr;
    lv_obj_t *status_label_ = nullptr;
    lv_obj_t *tile_btn_[HaPanelState::kMaxTiles] = {};
    lv_obj_t *tile_icon_[HaPanelState::kMaxTiles] = {};
    lv_obj_t *tile_label_[HaPanelState::kMaxTiles] = {};
    lv_obj_t *tile_state_[HaPanelState::kMaxTiles] = {};
    lv_obj_t *tile_toggle_[HaPanelState::kMaxTiles] = {};
    lv_obj_t *tile_spinner_[HaPanelState::kMaxTiles] = {};
    uint32_t pending_until_ms_[HaPanelState::kMaxTiles] = {};
    uint32_t rendered_revision_ = 0;
    bool time_card_rendered_ = false;
    bool force_render_ = false;
    uint32_t last_interaction_ms_ = 0;
    uint32_t now_ms_ = 0;
};
