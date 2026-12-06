#ifndef EP_FRAME_BUFFER_H
#define EP_FRAME_BUFFER_H

#include <cstdint>
#include <vector>
#include <string>
#include <memory>
#include <utility>
#include "color.h"
#include "tone.h"
#include "rect.h"
#include "drawable.h"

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

class FrameBuffer {
public:
	// Header
	uint32_t magic = 0x46505245; // "ERPF"
	uint32_t version = 1;
	uint32_t frame_number = 0;
	uint32_t timestamp = 0;

	// Map identification
	uint32_t map_id = 0;
	std::string chipset_name;
	std::string parallax_name;

	// Render state
	FrameBufferRenderState render_state;

	// Screen effects
	FrameBufferScreenEffect screen_effect;

	// Tilemap layers
	FrameBufferTilemapLayer tilemap_lower;
	FrameBufferTilemapLayer tilemap_upper;

	// Map tile data (for cross-map rendering)
	std::vector<short> map_data_down;
	std::vector<short> map_data_up;
	std::vector<unsigned char> map_passable_down;
	std::vector<unsigned char> map_passable_up;
	int map_tiles_x = 0;
	int map_tiles_y = 0;

	// Panorama
	FrameBufferPlane panorama;

	// Sprites (characters, events, vehicles, pictures, etc.)
	std::vector<FrameBufferSprite> sprites;

	// Serialize to byte vector
	std::vector<uint8_t> Serialize() const;

	// Deserialize from byte vector
	static FrameBuffer Deserialize(const std::vector<uint8_t>& data);

	// Draw the frame to a bitmap
	void DrawToBitmap(class Bitmap& dst) const;

	// Collects all external resources (folder, file) referenced by this buffer.
	// Used to ensure the resources are downloaded before rendering on platforms
	// that load game assets asynchronously (e.g. Emscripten).
	std::vector<std::pair<std::string, std::string>> GetResourceRequests() const;

private:
	// Helper to write string to buffer
	static void WriteString(std::vector<uint8_t>& buffer, const std::string& str);
	static std::string ReadString(const uint8_t*& ptr, const uint8_t* end);

	// Helper to write/read Tone
	static void WriteTone(std::vector<uint8_t>& buffer, const Tone& tone);
	static Tone ReadTone(const uint8_t*& ptr, const uint8_t* end);

	// Helper to write/read Color
	static void WriteColor(std::vector<uint8_t>& buffer, const Color& color);
	static Color ReadColor(const uint8_t*& ptr, const uint8_t* end);

	// Helper to write/read Rect
	static void WriteRect(std::vector<uint8_t>& buffer, const Rect& rect);
	static Rect ReadRect(const uint8_t*& ptr, const uint8_t* end);
};

#endif