#ifndef EP_FRAME_BUFFER_H
#define EP_FRAME_BUFFER_H

#include <cstddef>
#include <cstdint>
#include <vector>
#include <string>
#include <memory>
#include <utility>
#include "color.h"
#include "tone.h"
#include "rect.h"
#include "drawable.h"

// A frame buffer is a snapshot of one game frame. One player produces it, the server stores it and
// any other player can open it later. Whatever is read from one is therefore UNTRUSTED input:
// Deserialize() checks every size against the bytes that are really there and clamps every value
// that is later used for drawing. The limits below are mirrored by the server in
// hisui-gaming-server/server/frame-capture-validator.js, change both together and bump Version.
namespace FrameBufferFormat {
	constexpr uint32_t Magic = 0x46505245; // "ERPF"
	constexpr uint32_t Version = 2;

	// Anything larger is rejected before it is parsed
	constexpr size_t MaxSize = 1024 * 1024;

	constexpr uint32_t MaxSprites = 4096;
	// File names (charsets, chipsets, ...), in bytes
	constexpr uint32_t MaxNameLength = 255;
	// Player names shown above a character, in bytes
	constexpr uint32_t MaxNametagLength = 64;

	constexpr int32_t MinScreenSize = 16;
	constexpr int32_t MaxScreenWidth = 1920;
	constexpr int32_t MaxScreenHeight = 1080;

	// Only the tiles that are on screen (plus a margin) are stored, in tiles per side
	constexpr int32_t MaxTileWindowSize = 128;
	// How many tiles around the visible area are stored, so autotiles at the border look right
	constexpr int32_t TileWindowMargin = 2;

	// Passability and tile substitution tables (a chipset has 162 lower and 144 upper entries)
	constexpr uint32_t MaxTableSize = 256;
}

struct FrameBufferSprite {
	int32_t x = 0;
	int32_t y = 0;
	int32_t ox = 0;
	int32_t oy = 0;
	int32_t render_ox = 0;
	int32_t render_oy = 0;
	Rect src_rect;
	Rect sprite_rect;
	double zoom_x = 1.0;
	double zoom_y = 1.0;
	double angle = 0.0;
	bool flip_x = false;
	bool flip_y = false;
	int32_t bush_depth = 0;
	int32_t opacity_top = 255;
	int32_t opacity_bottom = 128;
	int32_t blend_type = 0;
	Color blend_color;
	Tone tone;
	Color flash_effect;
	int32_t waver_depth = 0;
	double waver_phase = 0.0;
	Drawable::Z_t z = 0;
	bool visible = true;
	bool dirty = false;
	std::string bitmap_name;
	// Resource type for proper cache lookup
	enum class ResourceType : uint8_t {
		Charset,
		Picture,
		Tile,
		Panorama,
		Chipset,
		AirshipShadow,
		Timer,
		Screen,
		Frame,
		Nametag
	};
	ResourceType resource_type = ResourceType::Charset;
	// For tile-based characters (no charset, uses chipset tile)
	bool is_tile_character = false;
	int32_t tile_id = 0;
	// For nametags: store the text and system font name
	std::string nametag_text;
	std::string system_name;
};

struct FrameBufferPlane {
	int32_t ox = 0;
	int32_t oy = 0;
	int32_t render_ox = 0;
	int32_t render_oy = 0;
	Drawable::Z_t z = 0;
	bool visible = true;
	std::string bitmap_name;
};

struct FrameBufferTilemapLayer {
	// Scroll position relative to the first column / row of the tile window (see FrameBufferTileWindow)
	int32_t ox = 0;
	int32_t oy = 0;
	int32_t render_ox = 0;
	int32_t render_oy = 0;
	Drawable::Z_t z = 0;
	bool visible = true;
	bool fast_blit = false;
	Tone tone;
};

struct FrameBufferScreenEffect {
	Tone tone;
	Color flash_color;
	int32_t flash_time_left = 0;
	int32_t flash_current_level = 0;
	bool flash_continuous = false;
	int32_t shake_strength = 0;
	int32_t shake_speed = 0;
	int32_t shake_time_left = 0;
	int32_t shake_position = 0;
	bool shake_continuous = false;
	int32_t weather_type = 0;
	int32_t weather_strength = 0;
};

struct FrameBufferRenderState {
	int32_t map_render_ox = 0;
	int32_t map_render_oy = 0;
	int32_t map_tiles_x = 0;
	int32_t map_tiles_y = 0;
	bool need_x_clone = false;
	bool need_y_clone = false;
	int32_t display_x = 0;
	int32_t display_y = 0;
	int32_t parallax_x = 0;
	int32_t parallax_y = 0;
};

// The part of the map that is visible in the frame, with a small margin around it.
// Columns and rows are stored the way they are drawn, so on a looping map the window simply
// continues past the map edge. On a map that does not loop, it is cut at the map edge.
struct FrameBufferTileWindow {
	int32_t width = 0;
	int32_t height = 0;
	// width * height tile ids each, row by row
	std::vector<short> down;
	std::vector<short> up;
	// Chipset passability of the lower / upper layer tiles
	std::vector<unsigned char> passable_down;
	std::vector<unsigned char> passable_up;
	// Tile substitution of the lower / upper layer (see Game_Map::GetTilesLayer)
	std::vector<unsigned char> substitution_down;
	std::vector<unsigned char> substitution_up;
};

class FrameBuffer {
public:
	// Header
	uint32_t magic = FrameBufferFormat::Magic; // "ERPF"
	uint32_t version = FrameBufferFormat::Version;
	uint32_t frame_number = 0;
	uint32_t timestamp = 0;

	// Map identification
	uint32_t map_id = 0;
	// Size of the screen the frame was taken on
	int32_t screen_width = 320;
	int32_t screen_height = 240;
	std::string chipset_name;
	std::string parallax_name;

	// Render state
	FrameBufferRenderState render_state;

	// Screen effects
	FrameBufferScreenEffect screen_effect;

	// Tilemap layers
	FrameBufferTilemapLayer tilemap_lower;
	FrameBufferTilemapLayer tilemap_upper;

	// Visible map tiles (for cross-map rendering)
	FrameBufferTileWindow tiles;

	// Panorama
	FrameBufferPlane panorama;

	// Sprites (characters, events, vehicles, pictures, etc.)
	std::vector<FrameBufferSprite> sprites;

	// Set by Deserialize: true only when the whole buffer was well formed and every value is in range.
	// Drawing a buffer that is not valid draws nothing.
	bool valid = false;
	// Why Deserialize rejected the buffer
	std::string error;

	// Serialize to byte vector
	std::vector<uint8_t> Serialize() const;

	// Deserialize from byte vector. Never throws and never reads outside of data; the result is
	// only usable when valid is true.
	static FrameBuffer Deserialize(const std::vector<uint8_t>& data);

	// Draw the frame to a bitmap
	void DrawToBitmap(class Bitmap& dst) const;

	// Collects all external resources (folder, file) referenced by this buffer.
	// Used to ensure the resources are downloaded before rendering on platforms
	// that load game assets asynchronously (e.g. Emscripten).
	std::vector<std::pair<std::string, std::string>> GetResourceRequests() const;

	// A file name that is safe to hand to the resource loader: no path separators, no "..",
	// no control characters and none of the characters Windows forbids in file names.
	static bool IsSafeResourceName(const std::string& name);
};

#endif
