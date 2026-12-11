// SPDX-License-Identifier: GPL-3.0-or-later
// GPL-3.0-or-later: https://www.gnu.org/licenses/gpl-3.0.html

#pragma once

#include <atomic>
#include <stddef.h>
#include <stdint.h>

#ifdef UNIT_TEST
#include <mutex>
#else
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

// Shared state of the Home Assistant control panel.
//
// Home Assistant owns the panel content. It publishes, non-retained, to
//   <base>/panel/set/title           payload: panel title, e.g. "Zolder"
//   <base>/panel/set/tile/<n>        payload: "<kind>;<state>;<label>"
// where n is 1..kMaxTiles, kind is "switch" or "button" (anything else or an
// empty payload clears the tile) and state is "on", "off", "unavailable" or
// empty. Aura publishes, non-retained,
//   <base>/panel/event/tile/<n>      payload: "press"
//   <base>/panel/sync                payload: "request"
// The sync request asks Home Assistant to republish every tile; it is sent on
// each MQTT connect, every kSyncIntervalMs and whenever the panel is opened.
// Home Assistant counts as responsive once any panel message arrives after a
// connect, and stops counting as responsive when a sync request goes
// unanswered for kSyncTimeoutMs or the MQTT link drops.
//
// The MQTT plane writes tiles and reads the outbox; the UI task reads tiles and
// writes the outbox. A mutex guards tile content, atomics carry the outbox.
class HaPanelState {
public:
    static constexpr size_t kMaxTiles = 6;
    static constexpr size_t kLabelCapacity = 24;
    static constexpr size_t kTitleCapacity = 24;
    static constexpr uint32_t kSyncIntervalMs = 5UL * 60UL * 1000UL;
    static constexpr uint32_t kSyncTimeoutMs = 15UL * 1000UL;

    enum class Kind : uint8_t {
        None = 0,
        Switch,
        Button,
    };

    enum class TileState : uint8_t {
        Unknown = 0,
        On,
        Off,
        Unavailable,
    };

    struct Tile {
        Kind kind = Kind::None;
        TileState state = TileState::Unknown;
        char label[kLabelCapacity + 1] = {};
    };

    struct Snapshot {
        char title[kTitleCapacity + 1] = {};
        Tile tiles[kMaxTiles]{};
        bool link_up = false;
        bool ha_responsive = false;
        uint32_t revision = 0;
    };

    enum class ApplyResult : uint8_t {
        NotPanel = 0,
        Applied,
        Invalid,
    };

    HaPanelState();

    // MQTT plane. `suffix` is the topic after the device base topic, for
    // example "/panel/set/tile/2".
    ApplyResult applyMessage(const char *suffix, const uint8_t *payload, size_t length);
    void setLinkUp(bool up);
    void tick(uint32_t now_ms);
    uint32_t takePresses();
    bool takeSyncRequest();
    void noteSyncSent(uint32_t now_ms);

    // UI task.
    uint32_t revision() const { return revision_.load(std::memory_order_acquire); }
    void snapshot(Snapshot &out) const;
    bool requestPress(size_t index);
    void requestSync();

    static bool parseTilePayload(const uint8_t *payload, size_t length, Tile &out);
    static bool parseTileIndex(const char *text, size_t &index_out);

private:
    void lock() const;
    void unlock() const;
    void bumpRevision();
    bool markResponsiveLocked();

#ifdef UNIT_TEST
    mutable std::mutex mutex_{};
#else
    mutable StaticSemaphore_t mutex_buffer_{};
    mutable SemaphoreHandle_t mutex_ = nullptr;
#endif
    char title_[kTitleCapacity + 1] = {};
    Tile tiles_[kMaxTiles]{};
    bool link_up_ = false;
    bool ha_responsive_ = false;
    bool awaiting_response_ = false;
    bool sync_ever_sent_ = false;
    uint32_t last_sync_sent_ms_ = 0;
    std::atomic<uint32_t> revision_{1};
    std::atomic<uint32_t> presses_{0};
    std::atomic<bool> sync_requested_{false};
};
