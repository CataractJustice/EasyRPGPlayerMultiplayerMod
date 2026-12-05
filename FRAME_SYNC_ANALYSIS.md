# Frame Synchronization Analysis for EasyRPG Player Multiplayer Mod

## Overview

This document analyzes the EasyRPGPlayerMultiplayerMod codebase to identify all data required to synchronize a complete frame between two clients playing the same game. The goal is to implement two functions:
1. `CreateFrameBuffer()` - Serializes all rendering state into a buffer
2. `DrawFrameFromBuffer(buffer)` - Deserializes and renders a frame from a received buffer

## Current Multiplayer Architecture

The mod currently uses a **packet-based incremental synchronization** approach:
- Individual packets for position, facing, sprite, movespeed, jump, etc.
- Packets are sent when values change
- Remote players are represented as `MultiplayerCharacter` objects with their own `Sprite_Character`

This approach has limitations:
- Packet loss or reordering causes desync
- No complete frame state for late joiners
- Difficult to implement features like spectator mode or replay

## Required Data for Complete Frame Rendering

### 1. Map State (Global, Same for All Clients)
These are identical for all clients on the same map and don't need per-frame sync if map is already loaded:

| Data | Source | Notes |
|------|--------|-------|
| Map ID | `Game_Map::GetMapId()` | Integer |
| Chipset Name | `Game_Map::GetChipsetName()` | String (for tileset) |
| Parallax Name | `Game_Map::Parallax::GetName()` | String |
| Parallax Params | `Game_Map::Parallax::GetX()`, `GetY()`, scroll settings | |
| Map Dimensions | `Game_Map::GetTilesX()`, `GetTilesY()` | |
| Map Data (Lower/Upper) | `Game_Map::GetMapDataDown()`, `GetMapDataUp()` | Large arrays |
| Passages | `Game_Map::GetPassagesDown()`, `GetPassagesUp()` | |
| Animation Type/Speed | `Game_Map::GetAnimationType()`, `GetAnimationSpeed()` | |
| Screen Position | `Game_Map::GetDisplayX()`, `GetDisplayY()` | 1/16 pixel units |
| Loop Settings | `Game_Map::LoopHorizontal()`, `LoopVertical()` | Boolean |
| Panorama Position | `Game_Map::Parallax::GetX()`, `GetY()` | |

### 2. Screen Effects (Global)
| Data | Source | Notes |
|------|--------|-------|
| Tint (RGBA + time) | `Game_Screen::data.tint_*` | 4 ints + time |
| Flash (RGB + level + time) | `Game_Screen::data.flash_*`, `flash_sat`, `flash_period` | |
| Shake (strength, speed, time, position) | `Game_Screen::data.shake_*`, `shake_period` | |
| Weather (type, strength, particles) | `Game_Screen::data.weather`, `data.weather_strength`, `particles` | Particle positions can be derived |
| Battle Animation | `Game_Screen::animation` | Complex, may skip for map-only sync |
| Movie | `Game_Screen::movie_*` | Optional |

### 3. Player State (Local Player - The "Camera")
The local player's state determines the viewport:

| Data | Source | Notes |
|------|--------|-------|
| Position (X, Y) | `Game_Player::GetX()`, `GetY()` | Tile coordinates |
| Screen Position | `Game_Player::GetScreenX()`, `GetScreenY()` | Pixel coordinates |
| Direction | `Game_Player::GetDirection()` | 0-7 (including diagonals) |
| Facing | `Game_Player::GetFacing()` | 0-3 (cardinal only) |
| Move Speed | `Game_Player::GetMoveSpeed()` | 1-6 |
| Move Frequency | `Game_Player::GetMoveFrequency()` | 1-8 |
| Animation Frame | `Game_Player::GetAnimFrame()` | 0-3 |
| Animation Type | `Game_Player::GetAnimationType()` | Enum |
| Transparency | `Game_Player::GetTransparency()` | 0-7 |
| Opacity | `Game_Character::GetOpacity()` | Derived 0-255 |
| Sprite Name/Index | `Game_Player::GetSpriteName()`, `GetSpriteIndex()` | String + int |
| Layer | `Game_Player::GetLayer()` | Below/Same/Above |
| Jumping | `Game_Character::IsJumping()` | Boolean |
| Jump Height | `Game_Character::GetJumpHeight()` | Pixels |
| Remaining Step | `Game_Character::GetRemainingStep()` | For movement interpolation |
| Vehicle | `Game_Player::GetVehicle()` | Type + state |
| Pan X/Y | `Game_Player::GetPanX()`, `GetPanY()` | Camera offset |
| Pan Finish X/Y | `Game_Player::data()->pan_finish_x`, `pan_finish_y` | Target camera pos |
| Pan Speed | `Game_Player::data()->pan_speed` | |
| Through | `Game_Character::IsThrough()` | Boolean |
| Bush Depth | `Game_Character::GetBushDepth()` | 0-12 |
| Flash Color | `Game_Character::GetFlashColor()` | RGB + power |

### 4. Events (Map Events)
For each active event on the map:

| Data | Source | Notes |
|------|--------|-------|
| Event ID | `Game_Event::GetId()` | Integer |
| Position (X, Y) | `Game_Event::GetX()`, `GetY()` | Tile coords |
| Screen Position | `Game_Event::GetScreenX()`, `GetScreenY()` | Pixel coords |
| Direction | `Game_Event::GetDirection()` | |
| Facing | `Game_Event::GetFacing()` | |
| Move Speed | `Game_Event::GetMoveSpeed()` | |
| Move Frequency | `Game_Event::GetMoveFrequency()` | |
| Animation Frame | `Game_Event::GetAnimFrame()` | |
| Animation Type | `Game_Event::GetAnimationType()` | |
| Transparency | `Game_Event::GetTransparency()` | |
| Sprite Name/Index | `Game_Event::GetSpriteName()`, `GetSpriteIndex()` | |
| Layer | `Game_Event::GetLayer()` | |
| Through | `Game_Event::IsThrough()` | |
| Bush Depth | `Game_Event::GetBushDepth()` | |
| Visible | `Game_Event::IsVisible()` | Boolean |
| Active | `Game_Event::IsActive()` | Boolean |
| Move Route | `Game_Event::GetMoveRoute()` | Complex, may need full state |
| Move Route Index | `Game_Event::GetMoveRouteIndex()` | |
| Opacity | `Game_Event::GetOpacity()` | |
| Flash Color | `Game_Event::GetFlashColor()` | |
| Jumping | `Game_Event::IsJumping()` | |
| Remaining Step | `Game_Event::GetRemainingStep()` | |

### 5. Vehicles (Boat, Ship, Airship)
Each vehicle has similar state to events:

| Data | Source | Notes |
|------|--------|-------|
| Position (X, Y) | `Game_Vehicle::GetX()`, `GetY()` | |
| Screen Position | `Game_Vehicle::GetScreenX()`, `GetScreenY()` | |
| Direction/Facing | `Game_Vehicle::GetDirection()`, `GetFacing()` | |
| Move Speed | `Game_Vehicle::GetMoveSpeed()` | |
| Vehicle Type | `Game_Vehicle::GetVehicleType()` | Enum |
| Flying (Airship) | `Game_Vehicle::IsFlying()` | |
| Ascending/Descending | `Game_Vehicle::IsAscendingOrDescending()` | |
| Sprite Name/Index | `Game_Vehicle::GetSpriteName()`, `GetSpriteIndex()` | |

### 6. Pictures (Show Picture command)
For each shown picture:

| Data | Source | Notes |
|------|--------|-------|
| Picture ID | Index in array | |
| Name | `SavePicture::name` | String |
| Position (X, Y) | `SavePicture::current_x`, `current_y` | |
| Scale | `SavePicture::current_magnify` | |
| Opacity/Transparency | `SavePicture::current_top_trans`, `current_bot_trans` | |
| Tint (RGB + Saturation) | `SavePicture::current_red`, `green`, `blue`, `sat` | |
| Effect Mode | `SavePicture::effect_mode` | Enum |
| Effect Power | `SavePicture::current_effect_power` | |
| Angle (Maniac) | `SavePicture::maniac_current_angle` | |
| Origin | `SavePicture::origin` | Center/Top-left |
| Fixed to Map | `SavePicture::fixed_to_map` | Boolean |
| Visible | Derived from name not empty | |

### 7. Remote Players (Other Clients)
Each `MultiplayerCharacter` needs:

| Data | Source | Notes |
|------|--------|-------|
| Account ID | `MultiplayerCharacter::id` | uint64 |
| Position (X, Y) | `GetX()`, `GetY()` | |
| Screen Position | `GetScreenX()`, `GetScreenY()` | |
| Direction/Facing | `GetDirection()`, `GetFacing()` | |
| Move Speed | `GetMoveSpeed()` | |
| Sprite Name/Index | `GetSpriteName()`, `GetSpriteIndex()` | |
| Layer | `GetLayer()` | |
| Transparency | `GetTransparency()` | |
| Nametag | `MultiplayerCharacter::nametag` | String |
| System Name | `MultiplayerCharacter::systemname` | String |
| Visible/Confirmed | `IsVisible()`, `confirmed` | |
| Cover State | `MultiplayerCharacter::coverState` | -1, 0, 1 |
| Opacity/Fade | `sprite->GetFadeAlpha()` | |
| Flash Color | `GetFlashColor()` | |

### 8. Tilemap Rendering Offsets
Calculated in `Spriteset_Map::CalculateMapRenderOffset()`:

| Data | Source | Notes |
|------|--------|-------|
| Map Render OX/OY | `Spriteset_Map::map_render_ox`, `map_render_oy` | |
| Map Tiles X/Y | `Spriteset_Map::map_tiles_x`, `map_tiles_y` | |
| Need X/Y Clone | `need_x_clone`, `need_y_clone` | For looping maps |

### 9. Priority/Z-Order Constants (from drawable.h)
```
Priority_TilesetBelow = 20ULL << z_offset
Priority_EventsBelow = 30ULL << z_offset
Priority_Player = 40ULL << z_offset
Priority_TilesetAbove = 50ULL << z_offset
Priority_EventsAbove = 60ULL << z_offset
Priority_EventsFlying = 70ULL << z_offset
```

## Data Structure Design

### FrameBuffer Structure
```cpp
struct FrameBuffer {
    // Header
    uint32_t magic;           // "ERPF" - EasyRPG Player Frame
    uint32_t version;         // Format version
    uint32_t frame_number;    // Monotonically increasing
    uint32_t timestamp;       // Frame timestamp
    
    // Map State
    uint32_t map_id;
    std::string chipset_name;
    std::string parallax_name;
    ParallaxParams parallax;
    uint16_t map_tiles_x, map_tiles_y;
    bool loop_horizontal, loop_vertical;
    
    // Screen Position
    int32_t display_x, display_y;  // 1/16 pixel
    int32_t parallax_x, parallax_y;
    
    // Screen Effects
    TintData tint;
    FlashData flash;
    ShakeData shake;
    WeatherData weather;
    
    // Local Player (Camera)
    PlayerState local_player;
    
    // Events
    std::vector<EventState> events;
    
    // Vehicles
    VehicleState vehicles[3];  // Boat, Ship, Airship
    
    // Pictures
    std::vector<PictureState> pictures;
    
    // Remote Players
    std::vector<RemotePlayerState> remote_players;
    
    // Render Offsets
    int32_t render_ox, render_oy;
    int32_t map_tiles_x_px, map_tiles_y_px;
    bool need_x_clone, need_y_clone;
};
```

### Serialization Strategy

1. **Fixed-size header** for quick parsing
2. **Variable-length sections** with length prefixes
3. **String interning** for repeated strings (sprite names, etc.)
4. **Delta compression** for subsequent frames (optional optimization)
5. **Bit packing** for boolean/enum values (like current position packets)

## Implementation Approach

### Function 1: CreateFrameBuffer()
```cpp
std::vector<uint8_t> CreateFrameBuffer(uint32_t frame_number) {
    FrameBuffer buffer;
    buffer.magic = 0x46505245; // "ERPF"
    buffer.version = 1;
    buffer.frame_number = frame_number;
    buffer.timestamp = GetCurrentFrameTime();
    
    // Populate all sections...
    PopulateMapState(buffer);
    PopulateScreenEffects(buffer);
    PopulateLocalPlayer(buffer);
    PopulateEvents(buffer);
    PopulateVehicles(buffer);
    PopulatePictures(buffer);
    PopulateRemotePlayers(buffer);
    PopulateRenderOffsets(buffer);
    
    return Serialize(buffer);
}
```

### Function 2: DrawFrameFromBuffer()
```cpp
void DrawFrameFromBuffer(const std::vector<uint8_t>& data, Bitmap& dst) {
    FrameBuffer buffer = Deserialize(data);
    
    // Apply map state (if different from current)
    ApplyMapState(buffer);
    
    // Apply screen effects
    ApplyScreenEffects(buffer);
    
    // Set render offsets
    ApplyRenderOffsets(buffer);
    
    // Draw in correct Z-order:
    // 1. Parallax
    // 2. Tilemap (lower)
    // 3. Events below
    // 4. Player / same-layer events
    // 5. Tilemap (upper)
    // 6. Events above
    // 7. Flying events/vehicles
    // 8. Pictures
    // 9. Remote players
    // 10. Screen effects (flash, tint, shake)
    
    DrawFrameLayers(dst, buffer);
}
```

## Key Challenges

1. **Map Data Size**: Full map data is large (~500x500 tiles = 250K shorts per layer). Solution: Only send on map change, reference by map ID otherwise.

2. **Sprite Graphics**: Sprite bitmaps are loaded asynchronously. Solution: Reference by name/index, assume assets are available.

3. **Animation State**: Character animation depends on frame counter. Solution: Include global frame counter.

4. **Z-Order Precision**: The Z-value encoding uses 16 bits each for Y, X, ID. Must reconstruct exactly.

5. **Occlusion**: Tile-based occlusion (star tiles) must be computed identically.

6. **Floating Point**: Some positions use doubles (Maniac patch). Must serialize precisely.

7. **Timing**: Frame-perfect sync requires deterministic simulation.

## Recommended Packet Format (Compact)

For network transmission, use a compact binary format similar to existing packets:

```
[Header: 16 bytes]
[Map Reference: variable]
[Screen Effects: ~48 bytes]
[Local Player: ~64 bytes]
[Event Count: 2 bytes]
[Event Array: N * ~80 bytes]
[Vehicle Array: 3 * ~48 bytes]
[Picture Count: 2 bytes]
[Picture Array: N * ~64 bytes]
[Remote Player Count: 2 bytes]
[Remote Player Array: N * ~80 bytes]
[Render Offsets: 24 bytes]
```

Total estimate: ~2-5 KB per frame for typical maps (much less with delta compression).

## Integration Points

### Where to Call CreateFrameBuffer()
- In `Scene_Map::vUpdate()` after `UpdateGraphics()`
- Or in a new `Scene_Map::CaptureFrame()` method
- Should run after all game state updates but before drawing

### Where to Call DrawFrameFromBuffer()
- In a new "Spectator" or "Replay" scene
- Or as a debug overlay in `Scene_Map::DrawForeground()`
- Could replace normal rendering for testing

## Testing Strategy

1. **Determinism Test**: Run two instances with same inputs, compare frame buffers
2. **Replay Test**: Record frames, play back and verify visual match
3. **Network Test**: Send frames over localhost, verify remote rendering
4. **Edge Cases**: Map transitions, battles, menu scenes, weather changes

## Existing Code to Leverage

- `datapacketshandler.cpp` - Packet serialization patterns
- `positionpacket.h` - Bit-packing techniques
- `sprite_character.cpp` - Rendering logic (Draw, ComputeScreenGeometry)
- `spriteset_map.cpp` - Layer rendering order
- `game_screen.cpp` - Screen effect state
- `multiplayercharacter.cpp` - Remote player rendering

## Next Steps

1. Define exact C++ structures for each state type
2. Implement serialization/deserialization helpers
3. Create `FrameBuffer` class with `Serialize()`/`Deserialize()`
4. Implement `CreateFrameBuffer()` in `scene_map.cpp`
5. Implement `DrawFrameFromBuffer()` in new `frame_renderer.cpp`
6. Add debug key to capture/display frames
7. Test with two client instances