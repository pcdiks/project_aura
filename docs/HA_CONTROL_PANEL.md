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

The panel is a full-screen overlay with up to six tiles (3 x 2) and a `BACK`
button. It closes itself after two minutes without a tap.

| Tile | Shows | Tap |
| --- | --- | --- |
| switch | label, dot and `ON`/`OFF`; green border when on | sends a press; shows `...` until Home Assistant reports the new state (4 s at most) |
| button | label and `TAP TO RUN` | sends a press; blocks repeat taps for 1.2 s |

Tiles are dimmed and ignore taps while MQTT is disconnected or Home Assistant
is not answering (`OFFLINE`), and when Home Assistant reports the entity as
`unavailable`.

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

Two automations implement the Zolder panel (created in Home Assistant on 2026-12-11 as
`automation.aura_panel_publish_zolder_tiles` and `automation.aura_panel_handle_zolder_taps`): one publishes tiles, the other
handles taps. Tiles 5 and 6 run the existing `shell_command.shairport_on` and
`shell_command.shairport_off` and keep `input_boolean.shairport_2` in step, so
the existing `Zolder: Shairport on-off` toggle keeps working.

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
      - switch.x2d_on_off
      - switch.zolder_hoge_kant
      - switch.zolder_climate_react
    to: null  # state changes only, not attribute updates
  - trigger: homeassistant
    event: start
variables:
  tiles:
    - { kind: switch, entity: switch.ams_ht_on_off, label: AMS HT }
    - { kind: switch, entity: switch.x2d_on_off, label: X2D }
    - { kind: switch, entity: switch.zolder_hoge_kant, label: Hoge kant }
    - { kind: switch, entity: switch.zolder_climate_react, label: Climate React }
    - { kind: button, label: Display On }
    - { kind: button, label: Display Off }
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
                switch;{{ s if s in ['on', 'off'] else 'unavailable' }};{{ repeat.item.label }}
              {%- else -%}
                button;;{{ repeat.item.label }}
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
  - { trigger: mqtt, topic: project_aura/panel/event/tile/5, payload: press, id: tile_5 }
  - { trigger: mqtt, topic: project_aura/panel/event/tile/6, payload: press, id: tile_6 }
actions:
  - choose:
      - conditions: [{ condition: trigger, id: tile_1 }]
        sequence:
          - action: switch.toggle
            target: { entity_id: switch.ams_ht_on_off }
      - conditions: [{ condition: trigger, id: tile_2 }]
        sequence:
          - action: switch.toggle
            target: { entity_id: switch.x2d_on_off }
      - conditions: [{ condition: trigger, id: tile_3 }]
        sequence:
          - action: switch.toggle
            target: { entity_id: switch.zolder_hoge_kant }
      - conditions: [{ condition: trigger, id: tile_4 }]
        sequence:
          - action: switch.toggle
            target: { entity_id: switch.zolder_climate_react }
      - conditions: [{ condition: trigger, id: tile_5 }]
        sequence:
          - action: shell_command.shairport_on
          - action: input_boolean.turn_on
            target: { entity_id: input_boolean.shairport_2 }
      - conditions: [{ condition: trigger, id: tile_6 }]
        sequence:
          - action: shell_command.shairport_off
          - action: input_boolean.turn_off
            target: { entity_id: input_boolean.shairport_2 }
```

To change the panel, edit the `tiles` list and the tap mapping; the device
needs no update.
