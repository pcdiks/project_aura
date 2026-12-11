#include <unity.h>

#include "core/MqttAckRing.h"

void setUp() {}
void tearDown() {}

void test_empty_ring_contains_nothing() {
    MqttAckRing ring;
    TEST_ASSERT_FALSE(ring.contains(1));
    TEST_ASSERT_FALSE(ring.contains(0));
}

void test_recorded_id_is_found() {
    MqttAckRing ring;
    ring.record(42);
    TEST_ASSERT_TRUE(ring.contains(42));
    TEST_ASSERT_FALSE(ring.contains(43));
}

void test_heartbeat_ack_survives_a_later_tap_ack() {
    // The bug: one slot kept only the newest id, so a panel tap's PUBACK that
    // arrived after the heartbeat's within one poll hid the heartbeat's ack.
    MqttAckRing ring;
    const int heartbeat_id = 17;
    const int tap_id = 18;
    ring.record(heartbeat_id);
    ring.record(tap_id);
    TEST_ASSERT_TRUE(ring.contains(heartbeat_id));
    TEST_ASSERT_TRUE(ring.contains(tap_id));
}

void test_non_positive_ids_are_ignored() {
    MqttAckRing ring;
    ring.record(0);
    ring.record(-1);
    TEST_ASSERT_FALSE(ring.contains(0));
    TEST_ASSERT_FALSE(ring.contains(-1));
}

void test_ring_keeps_the_last_slots_ids() {
    MqttAckRing ring;
    const int total = static_cast<int>(MqttAckRing::kSlots) + 3;
    for (int id = 1; id <= total; ++id) {
        ring.record(id);
    }
    for (int id = 1; id <= total - static_cast<int>(MqttAckRing::kSlots); ++id) {
        TEST_ASSERT_FALSE(ring.contains(id));
    }
    for (int id = total - static_cast<int>(MqttAckRing::kSlots) + 1; id <= total; ++id) {
        TEST_ASSERT_TRUE(ring.contains(id));
    }
}

void test_clear_forgets_all_ids() {
    // resetLiveness() clears the ring, so ids from before a reconnect (a new
    // client may restart its msg id counter) cannot acknowledge a new heartbeat.
    MqttAckRing ring;
    ring.record(5);
    ring.record(6);
    ring.clear();
    TEST_ASSERT_FALSE(ring.contains(5));
    TEST_ASSERT_FALSE(ring.contains(6));
    ring.record(7);
    TEST_ASSERT_TRUE(ring.contains(7));
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_empty_ring_contains_nothing);
    RUN_TEST(test_recorded_id_is_found);
    RUN_TEST(test_heartbeat_ack_survives_a_later_tap_ack);
    RUN_TEST(test_non_positive_ids_are_ignored);
    RUN_TEST(test_ring_keeps_the_last_slots_ids);
    RUN_TEST(test_clear_forgets_all_ids);
    return UNITY_END();
}
