#pragma once

#include <array>
#include <cstdint>
#include <optional>

/** Width in pixels of a standard RPG Maker character sprite frame. */
constexpr int VisibilityMaskWidth = 24;

/** Height in pixels of a standard RPG Maker character sprite frame. */
constexpr int VisibilityMaskHeight = 32;

/** Number of bytes needed to store a 24x32 bitmask (768 bits -> 96 bytes). */
constexpr int VisibilityMaskBytes =
	(VisibilityMaskWidth * VisibilityMaskHeight + 7) / 8;

/**
 * Per-pixel visibility bitmask for a 24x32 character sprite frame.
 *
 * Bit (x + y * VisibilityMaskWidth) is set (1) when the pixel is NOT blocked by
 * an event sprite or by a tile drawn above the player, and clear (0) when it is
 * blocked. Bits are packed least-significant-bit first within each byte.
 */
using SpriteVisibilityMask = std::array<uint8_t, VisibilityMaskBytes>;

/**
 * Determines which pixels of the Main_Data::game_player sprite are not blocked
 * by an event sprite or by a tile drawn above the player.
 *
 * The player's current charset frame must be exactly 24x32 pixels. When it is not
 * (tile-based graphics, a different frame size, or missing graphics) the function
 * terminates early and returns std::nullopt.
 *
 * Occluders are the map drawables that are rendered above the player: event
 * sprites and the upper tile layers. Vehicles, the local player and multiplayer
 * characters are excluded. The scene is rendered into an off-screen buffer so
 * the engine's own tile/autotile and sprite alpha handling is reused instead of
 * being reimplemented.
 *
 * @param disable_tile_culling when true, tilemap layers are not tested as occluders
 * @return the visibility mask, or std::nullopt when the player sprite is not 24x32
 *         or the required graphics are unavailable.
 */
std::optional<SpriteVisibilityMask> BuildPlayerSpriteVisibilityMask(bool disable_tile_culling = false);