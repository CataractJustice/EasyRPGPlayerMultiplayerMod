# Finding Map Transfer Commands on the Current Map

## Purpose

Identify every map event on the current map that contains a **map transfer** command, so a navigation minimap can render all connections to other maps.

This is unrelated to the multiplayer functionality.

---

## The map transfer command

| Item | Value |
|------|-------|
| Command code | `lcf::rpg::EventCommand::Code::Teleport` = **10810** |
| Interpreter implementation | `Game_Interpreter_Map::CommandTeleport` — `src/game_interpreter_map.cpp:594` |
| Command name in lcf | `Teleport` |

### Command parameters (`EventCommand.parameters`)

Confirmed at `src/game_interpreter_map.cpp:603-611`:

- `parameters[0]` — destination **map ID** (`int map_id`)
- `parameters[1]` — destination **tile X** (`int x`)
- `parameters[2]` — destination **tile Y** (`int y`)
- `parameters[3]` — destination **direction - 1** (RPG2k3 only; `direction = parameters[3] - 1`)

### Relevant lcf type definitions

All headers are installed system-wide under `/usr/include/lcf/rpg/`.

**`lcf::rpg::EventCommand`** (`eventcommand.h:29-370`):
```cpp
enum class Code { ..., Teleport = 10810, ... };
int32_t code = 0;
int32_t indent = 0;
DBString string;
DBArray<int32_t> parameters;
```

**`lcf::rpg::EventPage`** (`eventpage.h`):
```cpp
std::vector<EventCommand> event_commands;   // the command list for this page
// also: int32_t x, y; int32_t trigger; EventPageCondition condition; ...
```

**`lcf::rpg::Event`** (`event.h`):
```cpp
int ID = 0;
DBString name;
int32_t x = 0;
int32_t y = 0;
std::vector<EventPage> pages;
```

**`lcf::rpg::Map`** (`map.h`):
```cpp
std::vector<Event> events;   // all events defined on this map
```

---

## Accessing the current map's events from the game side

| Accessor | File:line | Returns |
|----------|-----------|---------|
| `Game_Map::GetMap()` | `src/game_map.h:409` | `lcf::rpg::Map const&` — the raw current map data |
| `Game_Map::GetEvents()` | `src/game_map.h:585` | `std::vector<Game_Event>&` — live game events on current map |
| `Game_Map::GetMapId()` | `src/game_map.h:416` | `int` — current map ID |
| `Game_Event::GetList()` | `src/game_event.cpp:380-381` | commands of the **active page only** |

`Game_Event` wraps `lcf::rpg::Event` (`game_event.h:227`: `const lcf::rpg::Event* event`) and exposes pages via `GetPage(int)`, `GetActivePage()`, `GetNumPages()`.

---

## Recommended detection approach

To find **all** potential transfer connections (including those behind conditional branches, switches, or inactive pages), scan **every page** of **every event** on the current map, not just the active page.

Pseudo-implementation:

```cpp
#include <lcf/rpg/map.h>
#include <lcf/rpg/eventcommand.h>
#include "game_map.h"

struct MapConnection {
    int source_map_id;   // current map
    int event_id;
    int event_x, event_y;
    int page_index;
    int target_map_id;   // parameters[0]
    int target_x;        // parameters[1]
    int target_y;        // parameters[2]
    int indent;          // 0 = top-level, >0 = inside a conditional branch
};

std::vector<MapConnection> FindMapTransferConnections() {
    std::vector<MapConnection> connections;
    const lcf::rpg::Map& map = Game_Map::GetMap();
    int source_map_id = Game_Map::GetMapId();

    for (const lcf::rpg::Event& ev : map.events) {
        for (size_t page_idx = 0; page_idx < ev.pages.size(); ++page_idx) {
            const auto& page = ev.pages[page_idx];
            for (const lcf::rpg::EventCommand& com : page.event_commands) {
                if (com.code != lcf::rpg::EventCommand::Code::Teleport)
                    continue;
                if (com.parameters.size() < 3)
                    continue;

                connections.push_back(MapConnection{
                    .source_map_id = source_map_id,
                    .event_id = ev.ID,
                    .event_x = ev.x,
                    .event_y = ev.y,
                    .page_index = (int)page_idx,
                    .target_map_id = com.parameters[0],
                    .target_x = com.parameters[1],
                    .target_y = com.parameters[2],
                    .indent = com.indent,
                });
            }
        }
    }
    return connections;
}
```

### Why scan all pages instead of `GetList()`?

`Game_Event::GetList()` (`game_event.cpp:380-381`) returns only the **currently active page**'s commands:

```cpp
const std::vector<lcf::rpg::EventCommand>& Game_Event::GetList() const {
    return page ? page->event_commands : _empty_list;
}
```

A transfer command sitting on an inactive page (e.g. gated by a switch condition, or on a page that becomes active later) would be missed. For a minimap that shows all possible connections, iterate `ev.pages[i].event_commands` directly.

### Conditional branches

A transfer command can be nested inside a `ConditionalBranch` (code `12010`). The `indent` field of `EventCommand` indicates nesting depth. The transfer command itself still has `code == 10810`, so scanning for that code catches it regardless of branch nesting. The `indent` value can be recorded if the minimap wants to distinguish direct transfers from conditional ones.

### Common events

`CallCommonEvent` (code `1005`) can invoke a common event that itself contains a transfer. Those live in `lcf::Data::commonevents` (`src/game_commonevent.cpp:92`) and are **not** part of a specific map's event list, so they are out of scope for "events on the current map". If common-event transfers need to be included, that is a separate lookup.

---

## Files to reference when implementing

- `src/game_map.h` — `GetMap()`, `GetEvents()`, `GetMapId()`
- `src/game_event.h` / `src/game_event.cpp` — `Game_Event`, `GetList()`, `GetPage()`, `GetActivePage()`
- `src/game_interpreter_map.cpp:594` — `CommandTeleport` (parameter order reference)
- `/usr/include/lcf/rpg/eventcommand.h` — `EventCommand::Code::Teleport = 10810`, parameter layout
- `/usr/include/lcf/rpg/event.h` — `Event { ID, name, x, y, pages }`
- `/usr/include/lcf/rpg/eventpage.h` — `EventPage { event_commands, x, y, trigger, condition }`
- `/usr/include/lcf/rpg/map.h` — `Map { events }`
