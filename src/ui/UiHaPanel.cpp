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
constexpr int32_t kBackW = 104;
constexpr int32_t kBackH = 34;
constexpr int32_t kTilePad = 18;
// Outlines are drawn outside the object, so unlike a border they never move
// the children of a card. Cards are kGap apart, leaving room for them.
constexpr int32_t kOutlineW = 3;

// Accent colours on top of the theme's card and text styles. A switch that is
// on turns its whole tile green so it reads from across the room.
const lv_color_t kOnColor = lv_color_hex(0x00c853);
const lv_color_t kOnBgColor = lv_color_hex(0x0b3a1e);
const lv_color_t kOnBgGradColor = lv_color_hex(0x03140a);
const lv_color_t kWaitColor = lv_color_hex(0xf59e0b);
const lv_color_t kOfflineColor = lv_color_hex(0xef4444);
const lv_color_t kTrackOffColor = lv_color_hex(0x3a3a3a);
const lv_color_t kPressColor = lv_color_hex(0xffe5a8);

// Montserrat carries LVGL's icon glyphs and has letters at large sizes; the
// Aura's JetBrains fonts above 18 px hold digits only. JetBrains 18 is the
// fallback so accented letters in Home Assistant labels still render.
lv_font_t g_name_font;
lv_font_t g_title_font;
bool g_fonts_ready = false;

void init_fonts() {
    if (g_fonts_ready) {
        return;
    }
    g_name_font = lv_font_montserrat_24;
    g_name_font.fallback = &ui_font_jet_reg_18;
    g_title_font = lv_font_montserrat_24;
    g_title_font.fallback = &ui_font_jet_reg_18;
    g_fonts_ready = true;
}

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

lv_obj_t *make_card(lv_obj_t *parent, int32_t w, int32_t h) {
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_set_size(card, w, h);
    strip_padding(card);
    add_style_style_card_base(card);
    lv_obj_set_style_radius(card, 15, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(card, 255, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_scrollable(card, false);
    return card;
}

lv_obj_t *make_card_button(lv_obj_t *parent, int32_t w, int32_t h) {
    lv_obj_t *btn = make_card(parent, w, h);
    set_press_outline(btn);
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
    status_dot_ = nullptr;
    status_label_ = nullptr;
    memset(tile_btn_, 0, sizeof(tile_btn_));
    memset(tile_icon_, 0, sizeof(tile_icon_));
    memset(tile_label_, 0, sizeof(tile_label_));
    memset(tile_state_, 0, sizeof(tile_state_));
    memset(tile_toggle_, 0, sizeof(tile_toggle_));
    memset(tile_spinner_, 0, sizeof(tile_spinner_));
}

void UiHaPanel::buildOverlay() {
    init_fonts();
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

    // Every child below is placed with lv_obj_align() against its parent, so
    // LVGL re-places it whenever text or size changes. Positions computed from
    // another object's coordinates were wrong on the first frame, before LVGL
    // had laid that object out.
    lv_obj_t *header = make_card(overlay_, kScreenW - 2 * kMargin, kHeaderH);
    lv_obj_set_pos(header, kMargin, kHeaderY);
    make_static(header);

    title_label_ = make_label(header, &g_title_font);
    lv_obj_set_width(title_label_, 330);
    lv_label_set_long_mode(title_label_, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(title_label_, LV_ALIGN_LEFT_MID, 18, 0);

    lv_obj_t *back = make_card_button(header, kBackW, kBackH);
    lv_obj_align(back, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_add_event_cb(back, onBackClicked, LV_EVENT_CLICKED, this);
    lv_obj_t *back_label = make_label(back, &lv_font_montserrat_18);
    lv_label_set_text_static(back_label, LV_SYMBOL_LEFT "  Back");
    lv_obj_center(back_label);

    // Status chip: a dot and a short text, kept in a row by flex layout.
    lv_obj_t *chip = lv_obj_create(header);
    strip_padding(chip);
    lv_obj_set_style_bg_opa(chip, LV_OPA_TRANSP, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(chip, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_size(chip, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(chip, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(chip, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER,
                          LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(chip, 8, LV_PART_MAIN | LV_STATE_DEFAULT);
    make_static(chip);
    lv_obj_align(chip, LV_ALIGN_RIGHT_MID, -(kBackW + 28), 0);

    status_dot_ = lv_obj_create(chip);
    lv_obj_set_size(status_dot_, 10, 10);
    strip_padding(status_dot_);
    lv_obj_set_style_radius(status_dot_, LV_RADIUS_CIRCLE, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_border_width(status_dot_, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(status_dot_, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    make_static(status_dot_);

    status_label_ = make_label(chip, &lv_font_montserrat_16);

    const int32_t grid_y = kHeaderY + kHeaderH + kGap;
    const int32_t grid_h = kScreenH - grid_y - kGap;
    const int32_t tile_w = (kScreenW - 2 * kMargin - (kColumns - 1) * kGap) / kColumns;
    const int32_t tile_h = (grid_h - (kRows - 1) * kGap) / kRows;
    for (size_t i = 0; i < HaPanelState::kMaxTiles; ++i) {
        const int32_t col = static_cast<int32_t>(i) % kColumns;
        const int32_t row = static_cast<int32_t>(i) / kColumns;
        buildTile(i, kMargin + col * (tile_w + kGap), grid_y + row * (tile_h + kGap), tile_w,
                  tile_h);
    }
}

void UiHaPanel::buildTile(size_t index, int32_t x, int32_t y, int32_t w, int32_t h) {
    lv_obj_t *tile = make_card_button(overlay_, w, h);
    lv_obj_set_pos(tile, x, y);
    // "On": the theme card turns green. Only colours change, never the border
    // width, so the children do not shift.
    const lv_style_selector_t on = LV_PART_MAIN | LV_STATE_CHECKED;
    lv_obj_set_style_bg_color(tile, kOnBgColor, on);
    lv_obj_set_style_bg_grad_color(tile, kOnBgGradColor, on);
    lv_obj_set_style_bg_grad_dir(tile, LV_GRAD_DIR_VER, on);
    lv_obj_set_style_border_color(tile, kOnColor, on);
    lv_obj_set_style_shadow_color(tile, kOnColor, on);
    lv_obj_set_style_opa(tile, LV_OPA_40, LV_PART_MAIN | LV_STATE_DISABLED);
    lv_obj_set_user_data(tile, reinterpret_cast<void *>(index));
    lv_obj_add_event_cb(tile, onTileClicked, LV_EVENT_CLICKED, this);
    tile_btn_[index] = tile;

    lv_obj_t *icon = make_label(tile, &lv_font_montserrat_32);
    lv_obj_set_style_text_opa(icon, LV_OPA_80, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(icon, LV_ALIGN_TOP_LEFT, kTilePad, kTilePad - 2);
    tile_icon_[index] = icon;

    // Two lines at most; longer names end in dots.
    lv_obj_t *name = make_label(tile, &g_name_font);
    lv_obj_set_size(name, w - 2 * kTilePad, 2 * lv_font_get_line_height(&g_name_font) + 4);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, kTilePad, kTilePad + 44);
    tile_label_[index] = name;

    lv_obj_t *state = make_label(tile, &lv_font_montserrat_16);
    lv_obj_set_style_text_opa(state, LV_OPA_80, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_align(state, LV_ALIGN_BOTTOM_LEFT, kTilePad, -kTilePad);
    tile_state_[index] = state;

    // Shows the switch state like Home Assistant does; taps go to the tile.
    lv_obj_t *toggle = lv_switch_create(tile);
    lv_obj_set_size(toggle, 56, 30);
    lv_obj_align(toggle, LV_ALIGN_BOTTOM_RIGHT, -kTilePad + 2, -kTilePad + 4);
    lv_obj_set_style_bg_color(toggle, kTrackOffColor, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_opa(toggle, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_bg_color(toggle, kOnColor, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(toggle, lv_color_white(), LV_PART_KNOB | LV_STATE_DEFAULT);
    lv_obj_set_style_anim_duration(toggle, 0, LV_PART_MAIN | LV_STATE_DEFAULT);
    make_static(toggle);
    tile_toggle_[index] = toggle;

    // Spins while a switch waits for its new state from Home Assistant.
    lv_obj_t *spinner = lv_spinner_create(tile);
    lv_obj_set_size(spinner, 30, 30);
    lv_spinner_set_anim_params(spinner, 1000, 270);
    lv_obj_set_style_arc_width(spinner, 4, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_width(spinner, 4, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_color(spinner, kTrackOffColor, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_arc_color(spinner, kOnColor, LV_PART_INDICATOR | LV_STATE_DEFAULT);
    lv_obj_align(spinner, LV_ALIGN_BOTTOM_RIGHT, -kTilePad - 12, -kTilePad + 4);
    make_static(spinner);
    lv_obj_set_hidden(spinner, true);
    tile_spinner_[index] = spinner;
}

void UiHaPanel::render(const HaPanelState::Snapshot &snapshot) {
    lv_label_set_text(title_label_, snapshot.title[0] ? snapshot.title : "Home Assistant");
    const bool connected = snapshot.link_up && snapshot.ha_responsive;
    const char *status_text = "Connected";
    lv_color_t status_color = kOnColor;
    if (!snapshot.link_up) {
        status_text = "MQTT offline";
        status_color = kOfflineColor;
    } else if (!snapshot.ha_responsive) {
        status_text = "Waiting for HA";
        status_color = kWaitColor;
    } else if (!panel_has_content(snapshot)) {
        status_text = "No tiles set up";
        status_color = kWaitColor;
    }
    lv_label_set_text_static(status_label_, status_text);
    lv_obj_set_style_bg_color(status_dot_, status_color, LV_PART_MAIN | LV_STATE_DEFAULT);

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

        const bool is_switch = tile.kind == HaPanelState::Kind::Switch;
        const bool usable = connected && tile.state != HaPanelState::TileState::Unavailable;
        const bool pending = pending_until_ms_[i] != 0;
        const bool on = is_switch && tile.state == HaPanelState::TileState::On;
        lv_obj_set_state(btn, LV_STATE_DISABLED, !usable);
        lv_obj_set_state(btn, LV_STATE_CHECKED, on && !pending);

        lv_label_set_text_static(tile_icon_[i], is_switch ? LV_SYMBOL_POWER : LV_SYMBOL_PLAY);
        const bool green_icon = (on && !pending) || (!is_switch && pending);
        if (green_icon) {
            lv_obj_set_style_text_color(tile_icon_[i], kOnColor, LV_PART_MAIN | LV_STATE_DEFAULT);
        } else {
            // Back to the theme's text colour.
            lv_obj_remove_local_style_prop(tile_icon_[i], LV_STYLE_TEXT_COLOR,
                                           LV_PART_MAIN | LV_STATE_DEFAULT);
        }

        const char *state_text = "";
        if (!usable) {
            state_text = connected ? "Unavailable" : "Offline";
        } else if (pending) {
            state_text = is_switch ? "Switching..." : LV_SYMBOL_OK "  Sent";
        } else if (!is_switch) {
            state_text = "Tap to run";
        } else if (tile.state == HaPanelState::TileState::On) {
            state_text = "On";
        } else if (tile.state == HaPanelState::TileState::Off) {
            state_text = "Off";
        } else {
            state_text = "Unknown";
        }
        lv_label_set_text_static(tile_state_[i], state_text);

        lv_obj_set_hidden(tile_toggle_[i], !is_switch || pending);
        lv_obj_set_state(tile_toggle_[i], LV_STATE_CHECKED, on);
        lv_obj_set_hidden(tile_spinner_[i], !(is_switch && pending && usable));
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
