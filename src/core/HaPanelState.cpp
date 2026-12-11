// SPDX-License-Identifier: GPL-3.0-or-later
// GPL-3.0-or-later: https://www.gnu.org/licenses/gpl-3.0.html

#include "core/HaPanelState.h"

#include <string.h>

namespace {

constexpr char kSetTitleSuffix[] = "/panel/set/title";
constexpr char kSetTilePrefix[] = "/panel/set/tile/";
constexpr char kPanelPrefix[] = "/panel/";

bool has_prefix(const char *text, const char *prefix) {
    return strncmp(text, prefix, strlen(prefix)) == 0;
}

char ascii_lower(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

bool field_equals(const char *field, size_t length, const char *word) {
    const size_t word_length = strlen(word);
    if (length != word_length) {
        return false;
    }
    for (size_t i = 0; i < length; ++i) {
        if (ascii_lower(field[i]) != word[i]) {
            return false;
        }
    }
    return true;
}

// Copies printable text, dropping control bytes and trimming outer spaces.
// UTF-8 bytes are kept intact; a multi-byte sequence cut by the capacity is
// removed so LVGL never receives half a character.
void copy_text(char *out, size_t capacity, const char *in, size_t length) {
    while (length > 0 && in[0] == ' ') {
        ++in;
        --length;
    }
    while (length > 0 && in[length - 1] == ' ') {
        --length;
    }
    size_t written = 0;
    for (size_t i = 0; i < length && written < capacity; ++i) {
        const unsigned char c = static_cast<unsigned char>(in[i]);
        if (c < 0x20 || c == 0x7F) {
            continue;
        }
        out[written++] = static_cast<char>(c);
    }
    // Drop a trailing incomplete UTF-8 sequence.
    size_t lead = written;
    while (lead > 0 && (static_cast<unsigned char>(out[lead - 1]) & 0xC0) == 0x80) {
        --lead;
    }
    if (lead > 0) {
        const unsigned char first = static_cast<unsigned char>(out[lead - 1]);
        size_t expected = 1;
        if ((first & 0xE0) == 0xC0) {
            expected = 2;
        } else if ((first & 0xF0) == 0xE0) {
            expected = 3;
        } else if ((first & 0xF8) == 0xF0) {
            expected = 4;
        }
        if (expected > 1 && written - (lead - 1) < expected) {
            written = lead - 1;
        }
    }
    out[written] = '\0';
}

}  // namespace

HaPanelState::HaPanelState() {
#ifndef UNIT_TEST
    mutex_ = xSemaphoreCreateMutexStatic(&mutex_buffer_);
#endif
}

bool HaPanelState::parseTileIndex(const char *text, size_t &index_out) {
    if (!text || text[0] < '1' || text[0] > '9') {
        return false;
    }
    size_t value = 0;
    for (const char *p = text; *p; ++p) {
        if (*p < '0' || *p > '9' || value > kMaxTiles) {
            return false;
        }
        value = value * 10 + static_cast<size_t>(*p - '0');
    }
    if (value < 1 || value > kMaxTiles) {
        return false;
    }
    index_out = value - 1;
    return true;
}

bool HaPanelState::parseTilePayload(const uint8_t *payload, size_t length, Tile &out) {
    out = Tile{};
    const char *text = reinterpret_cast<const char *>(payload);
    if (!text || length == 0) {
        return true;  // Empty payload clears the tile.
    }
    const char *first = static_cast<const char *>(memchr(text, ';', length));
    if (!first) {
        return field_equals(text, length, "none");
    }
    const size_t kind_length = static_cast<size_t>(first - text);
    const char *rest = first + 1;
    const size_t rest_length = length - kind_length - 1;
    const char *second = static_cast<const char *>(memchr(rest, ';', rest_length));
    if (!second) {
        return false;
    }
    const size_t state_length = static_cast<size_t>(second - rest);
    const char *label = second + 1;
    const size_t label_length = rest_length - state_length - 1;

    if (field_equals(text, kind_length, "switch")) {
        out.kind = Kind::Switch;
    } else if (field_equals(text, kind_length, "button")) {
        out.kind = Kind::Button;
    } else if (field_equals(text, kind_length, "none") || kind_length == 0) {
        out.kind = Kind::None;
        return true;
    } else {
        return false;
    }

    if (state_length == 0) {
        out.state = TileState::Unknown;
    } else if (field_equals(rest, state_length, "on")) {
        out.state = TileState::On;
    } else if (field_equals(rest, state_length, "off")) {
        out.state = TileState::Off;
    } else if (field_equals(rest, state_length, "unavailable")) {
        out.state = TileState::Unavailable;
    } else {
        out.state = TileState::Unknown;
    }

    copy_text(out.label, sizeof(out.label) - 1, label, label_length);
    if (out.label[0] == '\0') {
        out = Tile{};
        return false;
    }
    return true;
}

HaPanelState::ApplyResult HaPanelState::applyMessage(const char *suffix,
                                                     const uint8_t *payload,
                                                     size_t length) {
    if (!suffix || !has_prefix(suffix, kPanelPrefix)) {
        return ApplyResult::NotPanel;
    }
    if (strcmp(suffix, kSetTitleSuffix) == 0) {
        char title[kTitleCapacity + 1] = {};
        copy_text(title, kTitleCapacity, reinterpret_cast<const char *>(payload),
                  payload ? length : 0);
        lock();
        bool changed = strcmp(title_, title) != 0;
        memcpy(title_, title, sizeof(title_));
        changed = markResponsiveLocked() || changed;
        unlock();
        if (changed) {
            bumpRevision();
        }
        return ApplyResult::Applied;
    }
    if (!has_prefix(suffix, kSetTilePrefix)) {
        return ApplyResult::Invalid;
    }
    size_t index = 0;
    if (!parseTileIndex(suffix + strlen(kSetTilePrefix), index)) {
        return ApplyResult::Invalid;
    }
    Tile tile;
    if (!parseTilePayload(payload, length, tile)) {
        return ApplyResult::Invalid;
    }
    lock();
    bool changed = memcmp(&tiles_[index], &tile, sizeof(Tile)) != 0;
    tiles_[index] = tile;
    changed = markResponsiveLocked() || changed;
    unlock();
    if (changed) {
        bumpRevision();
    }
    return ApplyResult::Applied;
}

void HaPanelState::setLinkUp(bool up) {
    lock();
    const bool changed = link_up_ != up;
    link_up_ = up;
    if (changed) {
        // A new or lost session must earn the responsive state again.
        ha_responsive_ = false;
        awaiting_response_ = false;
        sync_ever_sent_ = false;
    }
    unlock();
    if (changed) {
        // Presses made before the link changed belong to a session that no
        // longer exists; never replay them into a new one.
        presses_.store(0, std::memory_order_release);
        bumpRevision();
    }
}

void HaPanelState::tick(uint32_t now_ms) {
    bool changed = false;
    bool sync_due = false;
    lock();
    if (link_up_) {
        if (awaiting_response_ &&
            static_cast<uint32_t>(now_ms - last_sync_sent_ms_) >= kSyncTimeoutMs) {
            awaiting_response_ = false;
            changed = ha_responsive_;
            ha_responsive_ = false;
        }
        sync_due = sync_ever_sent_ &&
                   static_cast<uint32_t>(now_ms - last_sync_sent_ms_) >= kSyncIntervalMs;
    }
    unlock();
    if (sync_due) {
        requestSync();
    }
    if (changed) {
        bumpRevision();
    }
}

void HaPanelState::noteSyncSent(uint32_t now_ms) {
    lock();
    awaiting_response_ = true;
    sync_ever_sent_ = true;
    last_sync_sent_ms_ = now_ms;
    unlock();
}

bool HaPanelState::markResponsiveLocked() {
    awaiting_response_ = false;
    const bool changed = !ha_responsive_;
    ha_responsive_ = true;
    return changed;
}

uint32_t HaPanelState::takePresses() {
    return presses_.exchange(0, std::memory_order_acq_rel);
}

bool HaPanelState::takeSyncRequest() {
    return sync_requested_.exchange(false, std::memory_order_acq_rel);
}

void HaPanelState::snapshot(Snapshot &out) const {
    // Read the revision first: a concurrent change bumps it again afterwards,
    // so the UI never caches a snapshot under a revision newer than its data.
    out.revision = revision_.load(std::memory_order_acquire);
    lock();
    memcpy(out.title, title_, sizeof(out.title));
    memcpy(out.tiles, tiles_, sizeof(out.tiles));
    out.link_up = link_up_;
    out.ha_responsive = ha_responsive_;
    unlock();
}

bool HaPanelState::requestPress(size_t index) {
    if (index >= kMaxTiles) {
        return false;
    }
    lock();
    const bool pressable = link_up_ && ha_responsive_ &&
                           tiles_[index].kind != Kind::None &&
                           tiles_[index].state != TileState::Unavailable;
    unlock();
    if (!pressable) {
        return false;
    }
    presses_.fetch_or(1u << index, std::memory_order_acq_rel);
    return true;
}

void HaPanelState::requestSync() {
    sync_requested_.store(true, std::memory_order_release);
}

void HaPanelState::bumpRevision() {
    revision_.fetch_add(1, std::memory_order_acq_rel);
}

void HaPanelState::lock() const {
#ifdef UNIT_TEST
    mutex_.lock();
#else
    if (mutex_) {
        xSemaphoreTake(mutex_, portMAX_DELAY);
    }
#endif
}

void HaPanelState::unlock() const {
#ifdef UNIT_TEST
    mutex_.unlock();
#else
    if (mutex_) {
        xSemaphoreGive(mutex_);
    }
#endif
}
