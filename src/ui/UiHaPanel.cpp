// SPDX-License-Identifier: GPL-3.0-or-later
// GPL-3.0-or-later: https://www.gnu.org/licenses/gpl-3.0.html

#include "ui/UiHaPanel.h"

#include <string.h>

#include "core/Logger.h"
#include "ui/fonts.h"
#include "ui/screens.h"
#include "ui/styles.h"

namespace {

// Main page geometry (800x480, both display profiles); see create_screen_page_main_pro.
constexpr int32_t kScreenW = 800;
constexpr int32_t kScreenH = 480;
constexpr int32_t kMargin = 15;
constexpr int32_t kHeaderY = 21;
constexpr int32_t kHeaderH = 50;
constexpr int32_t kGap = 15;
constexpr int32_t kColumns = 3;
constexpr int32_t kRows = 2;
constexpr int32_t kBackX = 660;
constexpr int32_t kBackY = 9;
constexpr int32_t kBackW = 98;
constexpr int32_t kBackH = 30;
// Outlines are drawn outside the object, so unlike a border they never move
// the children of a card. Cards are kGap apart, leaving room for them.
constexpr int32_t kOutlineW = 3;

const lv_color_t kOnColor = lv_color_hex(0x00c853);
const lv_color_t kOffColor = lv_color_hex(0x3a3a3a);
const lv_color_t kPressColor = lv_color_hex(0x2196f3);

void strip_padding(lv_obj_t *obj) {
    lv_obj_set_style_pad_all(obj, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
}

void make_static(lv_obj_t *obj) {
    lv_obj_set_scrollable(obj, false);
    lv_obj_set_clickable(obj, false);
}

lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font) {
    lv_obj_t *label = lv_label_create(parent);
    add_style_style_text_primary(label);
    lv_obj_set_style_text_font(label, font, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_clickable(label, false);
    return label;
}

void set_press_outline(lv_obj_t *obj) {
    lv_obj_set_style_outline_color(obj, kPressColor, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_outline_width(obj, kOutlineW, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_outline_opa(obj, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_PRESSED);
    lv_obj_set_style_outline_pad(obj, 0, LV_PART_MAIN | LV_STATE_PRESSED);
}

lv_obj_t *make_card_button(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h) {
    lv_obj_t *btn = lv_obj_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    strip_padding(btn);
    add_style_style_card_base(btn);
    lv_obj_set_style_radius(btn, 15, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(btn, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    set_press_outline(btn);
    lv_obj_set_scrollable(btn, false);
    lv_obj_set_clickable(btn, true);
    return btn;
}

bool panel_has_content(const HaPanelState::Snapshot &snapshot) {
    for (const HaPanelState::Tile &tile : snapshot.tiles) {
        if (tile.kind != HaPanelState::Kind::None) {
            return true;
        }
    }
    return false;
}

}  // namespace

void UiHaPanel::poll(uint32_t now_ms, bool main_screen_active) {
    now_ms_ = now_ms;
    if (!main_screen_active || !objects.page_main_pro) {
        if (overlay_) {
            close();
        }
        return;
    }
    attachTimeCard();

    if (overlay_ && static_cast<uint32_t>(now_ms - last_interaction_ms_) >= kIdleCloseMs) {
        close();
    }

    bool pending_expired = false;
    for (uint32_t &until : pending_until_ms_) {
        if (until != 0 && static_cast<int32_t>(now_ms - until) >= 0) {
            until = 0;
            pending_expired = true;
        }
    }

    const uint32_t revision = state_.revision();
    if (revision == rendered_revision_ && time_card_rendered_ && !pending_expired &&
        !force_render_) {
        return;
    }
    HaPanelState::Snapshot snapshot;
    state_.snapshot(snapshot);
    if (snapshot.revision != rendered_revision_) {
        // Fresh data from Home Assistant settles any optimistic feedback.
        memset(pending_until_ms_, 0, sizeof(pending_until_ms_));
    }
    renderTimeCard(snapshot);
    if (overlay_) {
        render(snapshot);
    }
    rendered_revision_ = snapshot.revision;
    force_render_ = false;
}

void UiHaPanel::attachTimeCard() {
    lv_obj_t *card = objects.card_time_pro;
    if (!card || card == time_card_) {
        return;
    }
    // The EEZ card is a plain container; make it a button without touching
    // its layout. Local styles here win over the shared theme card style.
    lv_obj_set_clickable(card, true);
    set_press_outline(card);
    lv_obj_set_style_outline_color(card, kOnColor, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_outline_opa(card, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_outline_pad(card, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_outline_width(card, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_add_event_cb(card, onTimeCardClicked, LV_EVENT_CLICKED, this);
    lv_obj_add_event_cb(card, onTimeCardDeleted, LV_EVENT_DELETE, this);
    time_card_ = card;
    time_card_rendered_ = false;
}

void UiHaPanel::renderTimeCard(const HaPanelState::Snapshot &snapshot) {
    if (!time_card_) {
        return;
    }
    const bool connected = snapshot.link_up && snapshot.ha_responsive;
    lv_obj_set_style_outline_width(time_card_, connected ? kOutlineW : 0,
                                   LV_PART_MAIN | LV_STATE_DEFAULT);
    time_card_rendered_ = true;
}

void UiHaPanel::open(uint32_t now_ms) {
    if (!objects.page_main_pro) {
        return;
    }
    if (!overlay_) {
        buildOverlay();
    }
    last_interaction_ms_ = now_ms;
    memset(pending_until_ms_, 0, sizeof(pending_until_ms_));
    // Render now so the freshly built tiles never show placeholder text.
    HaPanelState::Snapshot snapshot;
    state_.snapshot(snapshot);
    render(snapshot);
    rendered_revision_ = snapshot.revision;
    // Ask Home Assistant to refresh every tile while the panel is in view.
    state_.requestSync();
    LOGI("UI", "Home Assistant panel opened");
}

void UiHaPanel::close() {
    if (!overlay_) {
        return;
    }
    lv_obj_t *overlay = overlay_;
    // The async delete keeps this safe when called from one of the overlay's
    // own click handlers.
    lv_obj_remove_event_cb_with_user_data(overlay, onOverlayDeleted, this);
    clearOverlayPointers();
    lv_obj_delete_async(overlay);
}

void UiHaPanel::clearOverlayPointers() {
    overlay_ = nullptr;
    title_label_ = nullptr;
    status_label_ = nullptr;
    memset(tile_btn_, 0, sizeof(tile_btn_));
    memset(tile_label_, 0, sizeof(tile_label_));
    memset(tile_state_, 0, sizeof(tile_state_));
    memset(tile_dot_, 0, sizeof(tile_dot_));
}

void UiHaPanel::buildOverlay() {
    overlay_ = lv_obj_create(objects.page_main_pro);
    lv_obj_set_pos(overlay_, 0, 0);
    lv_obj_set_size(overlay_, kScreenW, kScreenH);
    strip_padding(overlay_);
    lv_obj_set_style_border_width(overlay_, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(overlay_, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    add_style_style_screen_bg(overlay_);
    lv_obj_set_style_bg_opa(overlay_, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scrollable(overlay_, false);
    // Swallow touches so nothing on the main page underneath reacts.
    lv_obj_set_clickable(overlay_, true);
    lv_obj_add_event_cb(overlay_, onOverlayDeleted, LV_EVENT_DELETE, this);

    lv_obj_t *header = lv_obj_create(overlay_);
    lv_obj_set_pos(header, kMargin, kHeaderY);
    lv_obj_set_size(header, kScreenW - 2 * kMargin, kHeaderH);
    strip_padding(header);
    add_style_style_card_base(header);
    lv_obj_set_style_radius(header, 15, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(header, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    make_static(header);

    title_label_ = make_label(header, &ui_font_jet_reg_18);
    lv_obj_set_pos(title_label_, 16, 14);

    status_label_ = make_label(header, &ui_font_jet_reg_14);
    lv_obj_set_pos(status_label_, 300, 17);
    lv_obj_set_width(status_label_, 340);
    lv_label_set_long_mode(status_label_, LV_LABEL_LONG_MODE_DOTS);

    lv_obj_t *back = make_card_button(header, kBackX, kBackY, kBackW, kBackH);
    lv_obj_add_event_cb(back, onBackClicked, LV_EVENT_CLICKED, this);
    lv_obj_t *back_label = make_label(back, &ui_font_jet_reg_14);
    lv_label_set_text_static(back_label, "BACK");
    lv_obj_center(back_label);

    const int32_t grid_y = kHeaderY + kHeaderH + kGap;
    const int32_t grid_h = kScreenH - grid_y - kGap;
    const int32_t tile_w = (kScreenW - 2 * kMargin - (kColumns - 1) * kGap) / kColumns;
    const int32_t tile_h = (grid_h - (kRows - 1) * kGap) / kRows;
    for (size_t i = 0; i < HaPanelState::kMaxTiles; ++i) {
        const int32_t col = static_cast<int32_t>(i) % kColumns;
        const int32_t row = static_cast<int32_t>(i) / kColumns;
        lv_obj_t *tile = make_card_button(overlay_, kMargin + col * (tile_w + kGap),
                                          grid_y + row * (tile_h + kGap), tile_w, tile_h);
        lv_obj_set_style_outline_color(tile, kOnColor, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_outline_width(tile, kOutlineW, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_outline_opa(tile, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_outline_pad(tile, 0, LV_PART_MAIN | LV_STATE_CHECKED);
        lv_obj_set_style_opa(tile, LV_OPA_40, LV_PART_MAIN | LV_STATE_DISABLED);
        lv_obj_set_user_data(tile, reinterpret_cast<void *>(i));
        lv_obj_add_event_cb(tile, onTileClicked, LV_EVENT_CLICKED, this);
        tile_btn_[i] = tile;

        lv_obj_t *label = make_label(tile, &ui_font_jet_reg_18);
        lv_obj_set_pos(label, 18, 18);
        lv_obj_set_width(label, tile_w - 36);
        lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
        tile_label_[i] = label;

        lv_obj_t *dot = lv_obj_create(tile);
        lv_obj_set_size(dot, 18, 18);
        lv_obj_set_pos(dot, 18, tile_h - 38);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_border_width(dot, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(dot, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
        make_static(dot);
        tile_dot_[i] = dot;

        lv_obj_t *state = make_label(tile, &ui_font_jet_reg_18);
        lv_obj_set_pos(state, 46, tile_h - 41);
        tile_state_[i] = state;
    }
}

void UiHaPanel::render(const HaPanelState::Snapshot &snapshot) {
    lv_label_set_text(title_label_, snapshot.title[0] ? snapshot.title : "Home Assistant");
    const bool connected = snapshot.link_up && snapshot.ha_responsive;
    if (!snapshot.link_up) {
        lv_label_set_text_static(status_label_, "MQTT offline");
    } else if (!snapshot.ha_responsive) {
        lv_label_set_text_static(status_label_, "Waiting for Home Assistant");
    } else if (!panel_has_content(snapshot)) {
        lv_label_set_text_static(status_label_, "No tiles configured");
    } else {
        lv_label_set_text_static(status_label_, "");
    }

    for (size_t i = 0; i < HaPanelState::kMaxTiles; ++i) {
        const HaPanelState::Tile &tile = snapshot.tiles[i];
        lv_obj_t *btn = tile_btn_[i];
        if (!btn) {
            continue;
        }
        if (tile.kind == HaPanelState::Kind::None) {
            lv_obj_set_hidden(btn, true);
            continue;
        }
        lv_obj_set_hidden(btn, false);
        lv_label_set_text(tile_label_[i], tile.label);

        const bool usable = connected && tile.state != HaPanelState::TileState::Unavailable;
        lv_obj_set_state(btn, LV_STATE_DISABLED, !usable);

        const bool pending = pending_until_ms_[i] != 0;
        const bool on = tile.kind == HaPanelState::Kind::Switch &&
                        tile.state == HaPanelState::TileState::On;
        lv_obj_set_state(btn, LV_STATE_CHECKED, on && !pending);

        const char *state_text = "";
        const bool show_dot = tile.kind == HaPanelState::Kind::Switch;
        if (pending) {
            state_text = "...";
        } else if (!usable) {
            state_text = connected ? "UNAVAILABLE" : "OFFLINE";
        } else if (tile.kind == HaPanelState::Kind::Button) {
            state_text = "TAP TO RUN";
        } else if (tile.state == HaPanelState::TileState::On) {
            state_text = "ON";
        } else if (tile.state == HaPanelState::TileState::Off) {
            state_text = "OFF";
        } else {
            state_text = "--";
        }
        lv_label_set_text_static(tile_state_[i], state_text);
        lv_obj_set_pos(tile_state_[i], show_dot ? 46 : 18, lv_obj_get_y(tile_dot_[i]) - 3);
        lv_obj_set_hidden(tile_dot_[i], !show_dot);
        if (show_dot) {
            lv_obj_set_style_bg_color(tile_dot_[i], on && !pending ? kOnColor : kOffColor,
                                      LV_PART_MAIN | LV_STATE_DEFAULT);
        }
    }
}

void UiHaPanel::onTilePressed(size_t index) {
    last_interaction_ms_ = now_ms_;
    if (index >= HaPanelState::kMaxTiles || pending_until_ms_[index] != 0) {
        return;  // Ignore repeat taps until Home Assistant answers.
    }
    HaPanelState::Snapshot snapshot;
    state_.snapshot(snapshot);
    const bool is_switch = snapshot.tiles[index].kind == HaPanelState::Kind::Switch;
    if (!state_.requestPress(index)) {
        return;
    }
    // A switch waits for its new state from Home Assistant; a button has no
    // state, so it only shows brief feedback and blocks accidental double taps.
    const uint32_t until = now_ms_ + (is_switch ? kSwitchPendingMs : kButtonPendingMs);
    pending_until_ms_[index] = until != 0 ? until : 1;  // zero means "not pending"
    force_render_ = true;
}

void UiHaPanel::onTimeCardClicked(lv_event_t *e) {
    UiHaPanel *self = static_cast<UiHaPanel *>(lv_event_get_user_data(e));
    if (self) {
        self->open(self->now_ms_);
    }
}

void UiHaPanel::onTimeCardDeleted(lv_event_t *e) {
    UiHaPanel *self = static_cast<UiHaPanel *>(lv_event_get_user_data(e));
    if (self) {
        self->time_card_ = nullptr;
        self->time_card_rendered_ = false;
    }
}

void UiHaPanel::onBackClicked(lv_event_t *e) {
    UiHaPanel *self = static_cast<UiHaPanel *>(lv_event_get_user_data(e));
    if (self) {
        self->close();
    }
}

void UiHaPanel::onTileClicked(lv_event_t *e) {
    UiHaPanel *self = static_cast<UiHaPanel *>(lv_event_get_user_data(e));
    lv_obj_t *tile = lv_event_get_current_target_obj(e);
    if (!self || !tile) {
        return;
    }
    self->onTilePressed(reinterpret_cast<size_t>(lv_obj_get_user_data(tile)));
}

void UiHaPanel::onOverlayDeleted(lv_event_t *e) {
    UiHaPanel *self = static_cast<UiHaPanel *>(lv_event_get_user_data(e));
    if (self) {
        self->clearOverlayPointers();
    }
}
