// SPDX-License-Identifier: GPL-3.0-or-later

#include <string.h>
#include <unity.h>

#include "core/HaPanelState.h"

#include "../../src/core/HaPanelState.cpp"

namespace {

HaPanelState::ApplyResult apply(HaPanelState &state, const char *suffix, const char *payload) {
    return state.applyMessage(suffix, reinterpret_cast<const uint8_t *>(payload),
                              payload ? strlen(payload) : 0);
}

HaPanelState::Tile parse(const char *payload, bool expect_ok = true) {
    HaPanelState::Tile tile;
    const bool ok = HaPanelState::parseTilePayload(
        reinterpret_cast<const uint8_t *>(payload), strlen(payload), tile);
    TEST_ASSERT_EQUAL(expect_ok, ok);
    return tile;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_parse_switch_tile() {
    const HaPanelState::Tile tile = parse("switch;on;AMS HT");
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::Kind::Switch), static_cast<int>(tile.kind));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::TileState::On), static_cast<int>(tile.state));
    TEST_ASSERT_EQUAL_STRING("AMS HT", tile.label);
}

void test_parse_is_case_insensitive_and_trims_label() {
    const HaPanelState::Tile tile = parse("SWITCH;Off;  Hoge kant  ");
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::Kind::Switch), static_cast<int>(tile.kind));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::TileState::Off), static_cast<int>(tile.state));
    TEST_ASSERT_EQUAL_STRING("Hoge kant", tile.label);
}

void test_parse_button_without_state() {
    const HaPanelState::Tile tile = parse("button;;Display On");
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::Kind::Button), static_cast<int>(tile.kind));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::TileState::Unknown), static_cast<int>(tile.state));
    TEST_ASSERT_EQUAL_STRING("Display On", tile.label);
}

void test_parse_label_may_contain_separator() {
    const HaPanelState::Tile tile = parse("switch;on;A;B");
    TEST_ASSERT_EQUAL_STRING("A;B", tile.label);
}

void test_parse_unavailable_and_unknown_states() {
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::TileState::Unavailable),
                      static_cast<int>(parse("switch;unavailable;X2D").state));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::TileState::Unknown),
                      static_cast<int>(parse("switch;unknown;X2D").state));
}

void test_parse_clear_forms() {
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::Kind::None), static_cast<int>(parse("").kind));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::Kind::None), static_cast<int>(parse("none").kind));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::Kind::None),
                      static_cast<int>(parse("none;;ignored").kind));
}

void test_parse_rejects_malformed() {
    parse("switch", false);
    parse("switch;on", false);
    parse("light;on;Lamp", false);
    parse("switch;on;", false);
    parse("switch;on;   ", false);
}

void test_parse_truncates_long_label_on_utf8_boundary() {
    // 23 ASCII bytes followed by a two-byte 'é' that would straddle the limit.
    const HaPanelState::Tile tile = parse("switch;on;ABCDEFGHIJKLMNOPQRSTUVW\xC3\xA9XYZ");
    TEST_ASSERT_EQUAL_STRING("ABCDEFGHIJKLMNOPQRSTUVW", tile.label);
    const HaPanelState::Tile fits = parse("switch;on;ABCDEFGHIJKLMNOPQRSTUV\xC3\xA9XYZ");
    TEST_ASSERT_EQUAL_STRING("ABCDEFGHIJKLMNOPQRSTUV\xC3\xA9", fits.label);
}

void test_parse_drops_control_characters() {
    const HaPanelState::Tile tile = parse("switch;on;Lamp\n\x01X");
    TEST_ASSERT_EQUAL_STRING("LampX", tile.label);
}

void test_tile_index_range() {
    size_t index = 99;
    TEST_ASSERT_TRUE(HaPanelState::parseTileIndex("1", index));
    TEST_ASSERT_EQUAL_UINT32(0, index);
    TEST_ASSERT_TRUE(HaPanelState::parseTileIndex("6", index));
    TEST_ASSERT_EQUAL_UINT32(5, index);
    TEST_ASSERT_FALSE(HaPanelState::parseTileIndex("0", index));
    TEST_ASSERT_FALSE(HaPanelState::parseTileIndex("7", index));
    TEST_ASSERT_FALSE(HaPanelState::parseTileIndex("01", index));
    TEST_ASSERT_FALSE(HaPanelState::parseTileIndex("1a", index));
    TEST_ASSERT_FALSE(HaPanelState::parseTileIndex("", index));
    TEST_ASSERT_FALSE(HaPanelState::parseTileIndex("99999999999999999999", index));
}

void test_apply_routes_title_and_tiles() {
    HaPanelState state;
    const uint32_t start = state.revision();
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::ApplyResult::Applied),
                      static_cast<int>(apply(state, "/panel/set/title", "Zolder")));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::ApplyResult::Applied),
                      static_cast<int>(apply(state, "/panel/set/tile/2", "switch;off;X2D")));
    HaPanelState::Snapshot snapshot;
    state.snapshot(snapshot);
    TEST_ASSERT_EQUAL_STRING("Zolder", snapshot.title);
    TEST_ASSERT_EQUAL_STRING("X2D", snapshot.tiles[1].label);
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::Kind::None),
                      static_cast<int>(snapshot.tiles[0].kind));
    TEST_ASSERT_TRUE(snapshot.revision > start);
}

void test_apply_classifies_foreign_and_invalid_topics() {
    HaPanelState state;
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::ApplyResult::NotPanel),
                      static_cast<int>(apply(state, "/command/backlight", "ON")));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::ApplyResult::Invalid),
                      static_cast<int>(apply(state, "/panel/set/tile/9", "switch;on;X")));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::ApplyResult::Invalid),
                      static_cast<int>(apply(state, "/panel/set/other", "x")));
    TEST_ASSERT_EQUAL(static_cast<int>(HaPanelState::ApplyResult::Invalid),
                      static_cast<int>(apply(state, "/panel/set/tile/1", "bogus;on;X")));
}

void test_invalid_message_keeps_previous_tile() {
    HaPanelState state;
    apply(state, "/panel/set/tile/1", "switch;on;AMS HT");
    const uint32_t revision = state.revision();
    apply(state, "/panel/set/tile/1", "bogus");
    HaPanelState::Snapshot snapshot;
    state.snapshot(snapshot);
    TEST_ASSERT_EQUAL_STRING("AMS HT", snapshot.tiles[0].label);
    TEST_ASSERT_EQUAL_UINT32(revision, state.revision());
}

void test_identical_message_does_not_bump_revision() {
    HaPanelState state;
    apply(state, "/panel/set/tile/3", "switch;on;Hoge kant");
    const uint32_t revision = state.revision();
    apply(state, "/panel/set/tile/3", "switch;on;Hoge kant");
    TEST_ASSERT_EQUAL_UINT32(revision, state.revision());
    apply(state, "/panel/set/tile/3", "switch;off;Hoge kant");
    TEST_ASSERT_TRUE(state.revision() > revision);
}

void test_press_requires_link_and_usable_tile() {
    HaPanelState state;
    apply(state, "/panel/set/tile/1", "switch;on;AMS HT");
    apply(state, "/panel/set/tile/2", "switch;unavailable;X2D");
    TEST_ASSERT_FALSE(state.requestPress(0));  // link down
    state.setLinkUp(true);
    TEST_ASSERT_FALSE(state.requestPress(0));  // Home Assistant not heard yet
    apply(state, "/panel/set/title", "Zolder");
    TEST_ASSERT_TRUE(state.requestPress(0));
    TEST_ASSERT_FALSE(state.requestPress(1));  // unavailable
    TEST_ASSERT_FALSE(state.requestPress(2));  // empty tile
    TEST_ASSERT_FALSE(state.requestPress(HaPanelState::kMaxTiles));
    TEST_ASSERT_EQUAL_HEX32(0x1, state.takePresses());
    TEST_ASSERT_EQUAL_HEX32(0x0, state.takePresses());
}

void test_presses_accumulate_until_taken() {
    HaPanelState state;
    state.setLinkUp(true);  // tiles applied below also mark HA responsive
    apply(state, "/panel/set/tile/1", "switch;on;A");
    apply(state, "/panel/set/tile/6", "button;;B");
    state.requestPress(0);
    state.requestPress(5);
    state.requestPress(0);
    TEST_ASSERT_EQUAL_HEX32((1u << 0) | (1u << 5), state.takePresses());
}

void test_link_change_drops_pending_presses() {
    HaPanelState state;
    state.setLinkUp(true);
    apply(state, "/panel/set/tile/1", "switch;on;A");
    state.requestPress(0);
    state.setLinkUp(true);  // unchanged link keeps the press
    TEST_ASSERT_EQUAL_HEX32(0x1, state.takePresses());
    state.requestPress(0);
    state.setLinkUp(false);
    state.setLinkUp(true);
    TEST_ASSERT_EQUAL_HEX32(0x0, state.takePresses());
}

namespace {

bool responsive(const HaPanelState &state) {
    HaPanelState::Snapshot snapshot;
    state.snapshot(snapshot);
    return snapshot.ha_responsive;
}

}  // namespace

void test_responsive_after_answer_to_sync() {
    HaPanelState state;
    state.setLinkUp(true);
    TEST_ASSERT_FALSE(responsive(state));
    state.noteSyncSent(1000);
    state.tick(5000);
    TEST_ASSERT_FALSE(responsive(state));
    const uint32_t revision = state.revision();
    apply(state, "/panel/set/title", "Zolder");
    TEST_ASSERT_TRUE(responsive(state));
    TEST_ASSERT_TRUE(state.revision() > revision);
}

void test_identical_answer_still_counts_as_response() {
    HaPanelState state;
    state.setLinkUp(true);
    apply(state, "/panel/set/title", "Zolder");
    state.noteSyncSent(1000);
    apply(state, "/panel/set/title", "Zolder");  // unchanged content
    state.tick(1000 + HaPanelState::kSyncTimeoutMs + 1);
    TEST_ASSERT_TRUE(responsive(state));
}

void test_unanswered_sync_times_out() {
    HaPanelState state;
    state.setLinkUp(true);
    apply(state, "/panel/set/title", "Zolder");
    state.noteSyncSent(1000);
    state.tick(1000 + HaPanelState::kSyncTimeoutMs - 1);
    TEST_ASSERT_TRUE(responsive(state));
    const uint32_t revision = state.revision();
    state.tick(1000 + HaPanelState::kSyncTimeoutMs);
    TEST_ASSERT_FALSE(responsive(state));
    TEST_ASSERT_TRUE(state.revision() > revision);
    apply(state, "/panel/set/title", "Zolder");  // late answer recovers
    TEST_ASSERT_TRUE(responsive(state));
}

void test_link_loss_clears_responsive() {
    HaPanelState state;
    state.setLinkUp(true);
    apply(state, "/panel/set/title", "Zolder");
    state.setLinkUp(false);
    TEST_ASSERT_FALSE(responsive(state));
    state.setLinkUp(true);
    TEST_ASSERT_FALSE(responsive(state));
}

void test_periodic_sync_after_interval() {
    HaPanelState state;
    state.setLinkUp(true);
    state.tick(HaPanelState::kSyncIntervalMs * 2);
    TEST_ASSERT_FALSE(state.takeSyncRequest());  // nothing sent yet this session
    state.noteSyncSent(1000);
    apply(state, "/panel/set/title", "Zolder");
    state.tick(1000 + HaPanelState::kSyncIntervalMs - 1);
    TEST_ASSERT_FALSE(state.takeSyncRequest());
    state.tick(1000 + HaPanelState::kSyncIntervalMs);
    TEST_ASSERT_TRUE(state.takeSyncRequest());
}

void test_tick_wraps_millis() {
    HaPanelState state;
    state.setLinkUp(true);
    apply(state, "/panel/set/title", "Zolder");
    const uint32_t sent = 0xFFFFFF00u;
    state.noteSyncSent(sent);
    state.tick(sent + 100);  // wrapped past zero, still within the timeout
    TEST_ASSERT_TRUE(responsive(state));
    state.tick(sent + HaPanelState::kSyncTimeoutMs);
    TEST_ASSERT_FALSE(responsive(state));
}

void test_no_timeout_while_link_down() {
    HaPanelState state;
    state.noteSyncSent(1000);
    state.tick(1000 + HaPanelState::kSyncIntervalMs);
    TEST_ASSERT_FALSE(state.takeSyncRequest());
}

// MqttManager reports the link before it sends a session's first sync, and
// again on every later pass. Those repeats must keep the session's sync state:
// clearing it stopped the periodic sync until the panel was opened.
void test_first_sync_survives_repeated_link_up() {
    HaPanelState state;
    state.setLinkUp(true);
    state.noteSyncSent(1000);
    state.setLinkUp(true);
    apply(state, "/panel/set/title", "Zolder");
    state.setLinkUp(true);
    TEST_ASSERT_TRUE(responsive(state));
    state.tick(1000 + HaPanelState::kSyncIntervalMs);
    TEST_ASSERT_TRUE(state.takeSyncRequest());
}

void test_link_change_bumps_revision() {
    HaPanelState state;
    const uint32_t start = state.revision();
    state.setLinkUp(false);
    TEST_ASSERT_EQUAL_UINT32(start, state.revision());
    state.setLinkUp(true);
    TEST_ASSERT_TRUE(state.revision() > start);
}

void test_sync_request_is_taken_once() {
    HaPanelState state;
    TEST_ASSERT_FALSE(state.takeSyncRequest());
    state.requestSync();
    state.requestSync();
    TEST_ASSERT_TRUE(state.takeSyncRequest());
    TEST_ASSERT_FALSE(state.takeSyncRequest());
}

int main(int, char **) {
    UNITY_BEGIN();
    RUN_TEST(test_parse_switch_tile);
    RUN_TEST(test_parse_is_case_insensitive_and_trims_label);
    RUN_TEST(test_parse_button_without_state);
    RUN_TEST(test_parse_label_may_contain_separator);
    RUN_TEST(test_parse_unavailable_and_unknown_states);
    RUN_TEST(test_parse_clear_forms);
    RUN_TEST(test_parse_rejects_malformed);
    RUN_TEST(test_parse_truncates_long_label_on_utf8_boundary);
    RUN_TEST(test_parse_drops_control_characters);
    RUN_TEST(test_tile_index_range);
    RUN_TEST(test_apply_routes_title_and_tiles);
    RUN_TEST(test_apply_classifies_foreign_and_invalid_topics);
    RUN_TEST(test_invalid_message_keeps_previous_tile);
    RUN_TEST(test_identical_message_does_not_bump_revision);
    RUN_TEST(test_press_requires_link_and_usable_tile);
    RUN_TEST(test_presses_accumulate_until_taken);
    RUN_TEST(test_link_change_drops_pending_presses);
    RUN_TEST(test_link_change_bumps_revision);
    RUN_TEST(test_sync_request_is_taken_once);
    RUN_TEST(test_responsive_after_answer_to_sync);
    RUN_TEST(test_identical_answer_still_counts_as_response);
    RUN_TEST(test_unanswered_sync_times_out);
    RUN_TEST(test_link_loss_clears_responsive);
    RUN_TEST(test_periodic_sync_after_interval);
    RUN_TEST(test_tick_wraps_millis);
    RUN_TEST(test_no_timeout_while_link_down);
    RUN_TEST(test_first_sync_survives_repeated_link_up);
    return UNITY_END();
}
