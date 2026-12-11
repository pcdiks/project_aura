// SPDX-License-Identifier: GPL-3.0-or-later
// GPL-3.0-or-later: https://www.gnu.org/licenses/gpl-3.0.html

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

// Remembers the most recent MQTT_EVENT_PUBLISHED message ids.
//
// The esp-mqtt event task records acknowledgements; the network task asks
// whether a given id was acknowledged. A single "last id" slot lost the
// liveness heartbeat's PUBACK whenever another QoS 1 acknowledgement (for
// example an HA panel tap) arrived before the network task read it, which left
// the heartbeat outstanding until the liveness timeout forced a reconnect.
//
// One writer (the MQTT event task) and one reader (the network task). Lock-free;
// a reader may miss an id only if more than kSlots acknowledgements arrive
// between two reads, which at a 10 ms poll is far beyond the QoS 1 rate.
class MqttAckRing {
public:
    static constexpr size_t kSlots = 8;

    void record(int msg_id) {
        if (msg_id <= 0) {
            return;
        }
        const uint32_t index = next_.fetch_add(1, std::memory_order_relaxed) % kSlots;
        slots_[index].store(msg_id, std::memory_order_release);
    }

    bool contains(int msg_id) const {
        if (msg_id <= 0) {
            return false;
        }
        for (const auto &slot : slots_) {
            if (slot.load(std::memory_order_acquire) == msg_id) {
                return true;
            }
        }
        return false;
    }

    void clear() {
        for (auto &slot : slots_) {
            slot.store(0, std::memory_order_release);
        }
    }

private:
    std::atomic<int> slots_[kSlots] = {};
    std::atomic<uint32_t> next_{0};
};
