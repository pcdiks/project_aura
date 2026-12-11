# Home Assistant control panel

Aura can show a small control panel for Home Assistant on its main page. Home
Assistant decides what the panel contains; Aura only draws tiles and reports
taps. No Home Assistant token is stored on the device and nothing beyond the
existing MQTT connection is used.

## On the device

Tap the time card (bottom left of the main page) to open the panel. The time
card has a green outline while Home Assistant is answering:

| Situation | Time card |
| --- | --- |
| MQTT connected and Home Assistant answered since the last connect, with no sync request unanswered for 15 s | green outline |
| waiting for the first answer after a connect | no outline |
| MQTT down, or the last sync request went unanswered for 15 s | no outline |

Aura sends a sync request on every MQTT connect, every 5 minutes and whenever
the panel opens, so the outline also recovers by itself. The outline is drawn
outside the card, so the time text does not move. Tapping the card while Home
Assistant is not answering still opens the panel; it then shows the reason in
its header and dims the tiles.

The panel is a full-screen overlay with up to six tiles (3 x 2), a header with
the title, a status chip (`Connected`, `Waiting for HA`, `MQTT offline` or
`No tiles set up`) and a `Back` button. It closes itself after two minutes
without a tap.

| Tile | Shows | Tap |
| --- | --- | --- |
| switch | power icon, label, `On`/`Off` and a toggle; the card turns green when on | sends a press; shows `Switching...` with a spinner until Home Assistant reports the new state (4 s at most) |
| button | play icon, label and `Tap to run` | sends a press; shows `Sent` and blocks repeat taps for 1.2 s |

Tiles are dimmed and ignore taps while MQTT is disconnected or Home Assistant
is not answering (`Offline`), and when Home Assistant reports the entity as
`unavailable` (`Unavailable`). An empty slot is not drawn.

The overlay is built in code (`src/ui/UiHaPanel.cpp`), not in EEZ, so EEZ Build
never overwrites it. It is a child of the main page and works on both display
profiles, which share the 800 x 480 layout.

## MQTT contract

`<base>` is the device's MQTT base topic (default `project_aura`). All panel
messages are non-retained.

| Direction | Topic | Payload |
| --- | --- | --- |
| HA to Aura | `<base>/panel/set/title` | panel title, at most 24 bytes |
| HA to Aura | `<base>/panel/set/tile/<n>` | `<kind>;<state>;<label>`, n = 1..6 |
| Aura to HA | `<base>/panel/event/tile/<n>` | `press` (QoS 1) |
| Aura to HA | `<base>/panel/sync` | `request` |

- `kind` is `switch` or `button`; an empty payload, `none` or `none;;` clears
  the tile. `state` is `on`, `off`, `unavailable` or empty. `label` is at most
  24 bytes; longer labels are cut on a UTF-8 character boundary. The whole
  payload must fit the 63-byte MQTT ingress limit.
- Aura sends `sync` after every MQTT connect, every 5 minutes and whenever the
  panel is opened. Home Assistant answers by publishing the title and every
  tile. Any panel message counts as an answer; without one within 15 s Aura
  treats Home Assistant as not responding.
- Aura's command ingress queue holds eight messages. A full sync is seven
  messages; the automation below spaces them 50 ms apart.

Parsing and the press/sync outbox live in `src/core/HaPanelState.cpp` and are
covered by `test/test_ha_panel_state`.

## Home Assistant automations

Two automations implement the Zolder panel (created in Home Assistant on
2026-12-11 as `automation.aura_panel_publish_zolder_tiles` and
`automation.aura_panel_handle_zolder_taps`): one publishes tiles, the other
handles taps. Current layout:

| Tile | Entity | Tap |
| --- | --- | --- |
| 1 AMS HT | `switch.ams_ht_on_off` | `switch.toggle` |
| 2 Hoge kant | `switch.zolder_hoge_kant` | `switch.toggle` |
| 3 Airco | `climate.zolder` | `climate.turn_off` when on, `climate.turn_on` when off |
| 4 Display | `input_boolean.shairport_2` | `shell_command.shairport_off` or `shairport_on`, then sets the boolean |
| 5, 6 | empty | none |

The Airco tile is a switch tile for a climate entity: it shows `On` in every
HVAC mode except `off`. Sensibo's `climate.turn_on` resumes the last mode and
setpoint, so a tap after turning it off brings back, for example, heating at
24 °C. The Display tile uses the same toggle as the existing
`Zolder: Shairport on-off` automation: `input_boolean.shairport_2` records
which command was sent last, so the tile shows that, not a measured display
state. Slots without a tile are published as `none` so that a slot emptied in
Home Assistant is also cleared on Aura.

```yaml
alias: "Aura panel: publish Zolder tiles"
mode: queued
max: 3
triggers:
  - trigger: mqtt
    topic: project_aura/panel/sync
  - trigger: state
    entity_id:
      - switch.ams_ht_on_off
      - switch.zolder_hoge_kant
      - climate.zolder
      - input_boolean.shairport_2
    to: null  # state changes only; for climate.zolder a change of HVAC mode
  - trigger: homeassistant
    event: start
variables:
  tiles:
    - { kind: switch, entity: switch.ams_ht_on_off, label: AMS HT }
    - { kind: switch, entity: switch.zolder_hoge_kant, label: Hoge kant }
    - { kind: switch, entity: climate.zolder, label: Airco }
    - { kind: switch, entity: input_boolean.shairport_2, label: Display }
    - { kind: none }
    - { kind: none }
actions:
  - action: mqtt.publish
    data:
      topic: project_aura/panel/set/title
      payload: Zolder
  - repeat:
      for_each: "{{ tiles }}"
      sequence:
        - delay: { milliseconds: 50 }
        - action: mqtt.publish
          data:
            topic: "project_aura/panel/set/tile/{{ repeat.index }}"
            payload: >-
              {%- if repeat.item.kind == 'switch' -%}
                {%- set s = states(repeat.item.entity) -%}
                switch;{%- if s in ['unavailable', 'unknown'] -%}unavailable
                {%- elif s == 'off' -%}off{%- else -%}on{%- endif -%};{{ repeat.item.label }}
              {%- elif repeat.item.kind == 'button' -%}
                button;;{{ repeat.item.label }}
              {%- else -%}
                none
              {%- endif -%}
```

```yaml
alias: "Aura panel: handle Zolder taps"
mode: queued
max: 10
triggers:
  - { trigger: mqtt, topic: project_aura/panel/event/tile/1, payload: press, id: tile_1 }
  - { trigger: mqtt, topic: project_aura/panel/event/tile/2, payload: press, id: tile_2 }
  - { trigger: mqtt, topic: project_aura/panel/event/tile/3, payload: press, id: tile_3 }
  - { trigger: mqtt, topic: project_aura/panel/event/tile/4, payload: press, id: tile_4 }
actions:
  - choose:
      - conditions: [{ condition: trigger, id: tile_1 }]
        sequence:
          - alias: "Ignore a duplicate tap: switch unchanged for 2 s"
            condition: state
            entity_id: switch.ams_ht_on_off
            state: ["on", "off"]
            for: { seconds: 2 }
          - action: switch.toggle
            target: { entity_id: switch.ams_ht_on_off }
          - alias: Wait for the new state so a queued duplicate sees it
            wait_for_trigger:
              - { trigger: state, entity_id: switch.ams_ht_on_off, to: null }
            timeout: { seconds: 3 }
            continue_on_timeout: true
      - conditions: [{ condition: trigger, id: tile_2 }]
        sequence:
          - alias: "Ignore a duplicate tap: switch unchanged for 2 s"
            condition: state
            entity_id: switch.zolder_hoge_kant
            state: ["on", "off"]
            for: { seconds: 2 }
          - action: switch.toggle
            target: { entity_id: switch.zolder_hoge_kant }
          - alias: Wait for the new state so a queued duplicate sees it
            wait_for_trigger:
              - { trigger: state, entity_id: switch.zolder_hoge_kant, to: null }
            timeout: { seconds: 3 }
            continue_on_timeout: true
      - conditions: [{ condition: trigger, id: tile_3 }]
        sequence:
          - alias: "Ignore a duplicate tap: AC mode unchanged for 2 s"
            condition: state
            entity_id: climate.zolder
            state: ["off", "cool", "heat", "dry", "heat_cool", "fan_only"]
            for: { seconds: 2 }
          - if:
              - { condition: state, entity_id: climate.zolder, state: "off" }
            then:
              - action: climate.turn_on  # Sensibo resumes the last mode and setpoint
                target: { entity_id: climate.zolder }
            else:
              - action: climate.turn_off
                target: { entity_id: climate.zolder }
          - alias: Wait for the new state so a queued duplicate sees it
            wait_for_trigger:
              - { trigger: state, entity_id: climate.zolder, to: null }
            timeout: { seconds: 5 }  # Sensibo is a cloud API
            continue_on_timeout: true
      - conditions: [{ condition: trigger, id: tile_4 }]
        sequence:
          - alias: "Ignore a duplicate tap: display state unchanged for 2 s"
            condition: state
            entity_id: input_boolean.shairport_2
            state: ["on", "off"]
            for: { seconds: 2 }
          - if:
              - { condition: state, entity_id: input_boolean.shairport_2, state: "on" }
            then:
              - action: shell_command.shairport_off
              - action: input_boolean.turn_off
                target: { entity_id: input_boolean.shairport_2 }
            else:
              - action: shell_command.shairport_on
              - action: input_boolean.turn_on
                target: { entity_id: input_boolean.shairport_2 }
```

Taps are sent with QoS 1, so on a slow link the broker can deliver the same tap
twice (seen on 2026-12-11: two presses of one tile arrived 1 ms apart). A toggle
is not idempotent, so each tile ignores a tap when its entity changed in the
last 2 seconds, and the switch and Airco tiles wait for the new state so that a
queued duplicate is checked after the change. The Display tile needs no wait:
its boolean changes as soon as the shell command returns. Real repeat taps are
rarely that fast: after a tap the tile ignores further taps until Home Assistant
sends new state, or for 4 s.

To change the panel, edit the `tiles` list and keep the tap mapping's tile
numbers in step; the device needs no update.
