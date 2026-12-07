#include "frame_buffer.h"
#include "map_data.h"
#include <algorithm>
#include <cmath>
#include <cstring>

// Reading and writing of frame buffers (see frame_buffer.h). Drawing is in frame_buffer_draw.cpp.
//
// Layout, all numbers little endian:
//   header      u32 magic, u32 version, u32 frame_number, u32 timestamp, u32 map_id,
//               i32 screen_width, i32 screen_height, string chipset_name, string parallax_name
//   render      4 x i32, 2 x u8, 4 x i32
//   screen fx   tone, color, 4 x i32 + u8, 4 x i32 + u8, 2 x i32
//   tilemaps    lower, then upper: 4 x i32, u64 z, 2 x u8, tone
//   tile window i32 width, i32 height, then 6 arrays: each u32 count, then the elements
//               (down i16, up i16, passable_down u8, passable_up u8, substitution_down u8, substitution_up u8)
//   panorama    4 x i32, u64 z, u8, string
//   sprites     u32 count, then the sprites (see WriteSprite)
// A string is a u32 length followed by that many bytes.

using namespace FrameBufferFormat;

namespace {

// Positions, offsets and scroll values are pixels. Anything beyond this is nonsense, and keeping
// them small also keeps all arithmetic done with them far away from integer overflow.
constexpr int32_t MaxCoordinate = 1 << 20;
// Source rectangles are cut out of bitmaps that are never larger than this
constexpr int32_t MaxRectValue = 2048;
constexpr double MaxZoom = 4.0;
constexpr double MaxAngle = 36000.0;
constexpr double MaxWaverPhase = 1.0e6;
constexpr int32_t MaxToneValue = 1024;
constexpr int32_t MaxFrames = 1 << 20;
constexpr int32_t MaxBushDepth = 1024;
constexpr int32_t MaxWaverDepth = 255;
constexpr int32_t MaxTileId = 0xFFFF;
// Highest value of Bitmap::BlendMode
constexpr int32_t MaxBlendType = 15;
// A buffer asks for at most this many different files to be downloaded
constexpr size_t MaxResourceRequests = 256;
// Chipset tables: 162 lower and 144 upper passability entries, 144 tile substitutions per layer
constexpr size_t LowerPassableSize = 162;
constexpr size_t UpperPassableSize = 144;
constexpr size_t SubstitutionSize = 144;
// Smallest possible serialized sprite, see WriteSprite. Used to reject absurd sprite counts before
// anything is allocated.
constexpr size_t MinSpriteBytes = 154;

template <typename T>
T Clamp(T value, T low, T high) {
	return value < low ? low : (value > high ? high : value);
}

double SanitizeDouble(double value, double low, double high, double fallback) {
	if (!std::isfinite(value)) {
		return fallback;
	}
	return Clamp(value, low, high);
}

// Lower layer: autotile ids of A/B (0 - 2999), C, D and the terrain E tiles. Everything else is
// not a tile and would index outside of the tables the tilemap uses.
short SanitizeLowerTile(int id) {
	if (id >= BLOCK_A && id < BLOCK_C) {
		const int sub = id % 1000;
		return (sub / 50 < 16 && sub % 50 < 47) ? static_cast<short>(id) : static_cast<short>(BLOCK_A);
	}
	if ((id >= BLOCK_C && id < BLOCK_C_END) || (id >= BLOCK_D && id < BLOCK_D_END) ||
			(id >= BLOCK_E && id < BLOCK_E_END)) {
		return static_cast<short>(id);
	}
	return static_cast<short>(BLOCK_A);
}

// Upper layer: only block F is drawn, BLOCK_F itself is the empty tile
short SanitizeUpperTile(int id) {
	return (id >= BLOCK_F && id < BLOCK_F_END) ? static_cast<short>(id) : static_cast<short>(BLOCK_F);
}

class Writer {
public:
	std::vector<uint8_t> buffer;

	Writer() { buffer.reserve(8192); }

	void u8(uint8_t v) { buffer.push_back(v); }
	void u16(uint16_t v) {
		u8(static_cast<uint8_t>(v & 0xFF));
		u8(static_cast<uint8_t>(v >> 8));
	}
	void u32(uint32_t v) {
		u16(static_cast<uint16_t>(v & 0xFFFF));
		u16(static_cast<uint16_t>(v >> 16));
	}
	void u64(uint64_t v) {
		u32(static_cast<uint32_t>(v & 0xFFFFFFFF));
		u32(static_cast<uint32_t>(v >> 32));
	}
	void i16(int16_t v) { u16(static_cast<uint16_t>(v)); }
	void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
	void f64(double v) {
		uint64_t bits;
		std::memcpy(&bits, &v, sizeof(bits));
		u64(bits);
	}
	void boolean(bool v) { u8(v ? 1 : 0); }
	void str(const std::string& s, uint32_t max_length) {
		const uint32_t length = static_cast<uint32_t>(std::min<size_t>(s.size(), max_length));
		u32(length);
		buffer.insert(buffer.end(), s.begin(), s.begin() + length);
	}
	void tone(const Tone& t) {
		i32(t.red);
		i32(t.green);
		i32(t.blue);
		i32(t.gray);
	}
	void color(const Color& c) {
		u8(c.red);
		u8(c.green);
		u8(c.blue);
		u8(c.alpha);
	}
	void rect(const Rect& r) {
		i32(r.x);
		i32(r.y);
		i32(r.width);
		i32(r.height);
	}
};

// Reads from memory that may be cut off or made up. A read that does not fit returns zero and
// puts the reader in the failed state for good; it never reads past the end.
class Reader {
public:
	Reader(const uint8_t* begin, size_t size) : ptr(begin), left(size) {}

	bool ok() const { return !failed; }
	size_t remaining() const { return failed ? 0 : left; }
	const std::string& error() const { return message; }

	void fail(const char* why) {
		if (!failed) {
			failed = true;
			message = why;
		}
	}

	uint8_t u8() {
		uint8_t v = 0;
		take(&v, 1);
		return v;
	}
	uint16_t u16() {
		const uint16_t lo = u8();
		const uint16_t hi = u8();
		return static_cast<uint16_t>(lo | (hi << 8));
	}
	uint32_t u32() {
		const uint32_t lo = u16();
		const uint32_t hi = u16();
		return lo | (hi << 16);
	}
	uint64_t u64() {
		const uint64_t lo = u32();
		const uint64_t hi = u32();
		return lo | (hi << 32);
	}
	int16_t i16() { return static_cast<int16_t>(u16()); }
	int32_t i32() { return static_cast<int32_t>(u32()); }
	double f64() {
		const uint64_t bits = u64();
		double v;
		std::memcpy(&v, &bits, sizeof(v));
		return v;
	}
	bool boolean() { return u8() != 0; }

	int32_t coordinate() { return Clamp(i32(), -MaxCoordinate, MaxCoordinate); }
	int32_t ranged(int32_t low, int32_t high) { return Clamp(i32(), low, high); }

	std::string str(uint32_t max_length) {
		const uint32_t length = u32();
		if (failed) {
			return std::string();
		}
		if (length > max_length) {
			fail("string too long");
			return std::string();
		}
		if (length > left) {
			fail("string runs past the end of the data");
			return std::string();
		}
		std::string s;
		s.resize(length);
		if (length > 0) {
			take(&s[0], length);
		}
		return s;
	}

	// A file name that will be requested from the game files
	std::string resourceName() {
		std::string s = str(MaxNameLength);
		if (!failed && !FrameBuffer::IsSafeResourceName(s)) {
			fail("unsafe file name");
			return std::string();
		}
		return s;
	}

	// An element count that is followed by count * element_size bytes. The count is checked against
	// what is left before anything is allocated.
	uint32_t count(uint32_t max_count, size_t element_size) {
		const uint32_t n = u32();
		if (failed) {
			return 0;
		}
		if (n > max_count) {
			fail("too many elements");
			return 0;
		}
		if (static_cast<uint64_t>(n) * element_size > left) {
			fail("elements run past the end of the data");
			return 0;
		}
		return n;
	}

	Tone tone() {
		Tone t;
		t.red = ranged(0, MaxToneValue);
		t.green = ranged(0, MaxToneValue);
		t.blue = ranged(0, MaxToneValue);
		t.gray = ranged(0, MaxToneValue);
		return t;
	}
	Color color() {
		Color c;
		c.red = u8();
		c.green = u8();
		c.blue = u8();
		c.alpha = u8();
		return c;
	}
	Rect rect() {
		Rect r;
		r.x = ranged(0, MaxRectValue);
		r.y = ranged(0, MaxRectValue);
		r.width = ranged(0, MaxRectValue);
		r.height = ranged(0, MaxRectValue);
		return r;
	}

private:
	void take(void* dst, size_t n) {
		if (failed) {
			return;
		}
		if (n > left) {
			fail("unexpected end of data");
			return;
		}
		std::memcpy(dst, ptr, n);
		ptr += n;
		left -= n;
	}

	const uint8_t* ptr;
	size_t left;
	bool failed = false;
	std::string message;
};

void WriteSprite(Writer& w, const FrameBufferSprite& sp) {
	w.i32(sp.x);
	w.i32(sp.y);
	w.i32(sp.ox);
	w.i32(sp.oy);
	w.i32(sp.render_ox);
	w.i32(sp.render_oy);
	w.rect(sp.src_rect);
	w.rect(sp.sprite_rect);
	w.f64(sp.zoom_x);
	w.f64(sp.zoom_y);
	w.f64(sp.angle);
	w.boolean(sp.flip_x);
	w.boolean(sp.flip_y);
	w.i32(sp.bush_depth);
	w.i32(sp.opacity_top);
	w.i32(sp.opacity_bottom);
	w.i32(sp.blend_type);
	w.color(sp.blend_color);
	w.tone(sp.tone);
	w.color(sp.flash_effect);
	w.i32(sp.waver_depth);
	w.f64(sp.waver_phase);
	w.u64(sp.z);
	w.boolean(sp.visible);
	w.boolean(sp.dirty);
	w.str(sp.bitmap_name, MaxNameLength);
	w.boolean(sp.is_tile_character);
	w.i32(sp.tile_id);
	w.u8(static_cast<uint8_t>(sp.resource_type));
	// For Nametag: store the text and system name
	if (sp.resource_type == FrameBufferSprite::ResourceType::Nametag) {
		w.str(sp.nametag_text, MaxNametagLength);
		w.str(sp.system_name, MaxNameLength);
	}
}

void ReadSprite(Reader& r, FrameBufferSprite& sp) {
	sp.x = r.coordinate();
	sp.y = r.coordinate();
	sp.ox = r.coordinate();
	sp.oy = r.coordinate();
	sp.render_ox = r.coordinate();
	sp.render_oy = r.coordinate();
	sp.src_rect = r.rect();
	sp.sprite_rect = r.rect();
	sp.zoom_x = SanitizeDouble(r.f64(), 0.0, MaxZoom, 1.0);
	sp.zoom_y = SanitizeDouble(r.f64(), 0.0, MaxZoom, 1.0);
	sp.angle = SanitizeDouble(r.f64(), -MaxAngle, MaxAngle, 0.0);
	sp.flip_x = r.boolean();
	sp.flip_y = r.boolean();
	sp.bush_depth = r.ranged(0, MaxBushDepth);
	sp.opacity_top = r.ranged(0, 255);
	sp.opacity_bottom = r.ranged(0, 255);
	sp.blend_type = r.ranged(0, MaxBlendType);
	sp.blend_color = r.color();
	sp.tone = r.tone();
	sp.flash_effect = r.color();
	sp.waver_depth = r.ranged(0, MaxWaverDepth);
	sp.waver_phase = SanitizeDouble(r.f64(), -MaxWaverPhase, MaxWaverPhase, 0.0);
	sp.z = r.u64();
	sp.visible = r.boolean();
	sp.dirty = r.boolean();
	sp.bitmap_name = r.resourceName();
	sp.is_tile_character = r.boolean();
	sp.tile_id = r.ranged(0, MaxTileId);
	const uint8_t type = r.u8();
	if (type > static_cast<uint8_t>(FrameBufferSprite::ResourceType::Nametag)) {
		r.fail("unknown sprite type");
		return;
	}
	sp.resource_type = static_cast<FrameBufferSprite::ResourceType>(type);
	if (sp.resource_type == FrameBufferSprite::ResourceType::Nametag) {
		sp.nametag_text = r.str(MaxNametagLength);
		sp.system_name = r.resourceName();
	}
}

void WriteTilemapLayer(Writer& w, const FrameBufferTilemapLayer& layer) {
	w.i32(layer.ox);
	w.i32(layer.oy);
	w.i32(layer.render_ox);
	w.i32(layer.render_oy);
	w.u64(layer.z);
	w.boolean(layer.visible);
	w.boolean(layer.fast_blit);
	w.tone(layer.tone);
}

void ReadTilemapLayer(Reader& r, FrameBufferTilemapLayer& layer) {
	layer.ox = r.coordinate();
	layer.oy = r.coordinate();
	layer.render_ox = r.coordinate();
	layer.render_oy = r.coordinate();
	layer.z = r.u64();
	layer.visible = r.boolean();
	layer.fast_blit = r.boolean();
	layer.tone = r.tone();
}

// Chipset tables are padded the way Game_Map pads them when a chipset is too short
void ReadTable(Reader& r, std::vector<unsigned char>& table, size_t min_size, unsigned char padding, bool identity, unsigned char max_value) {
	const uint32_t n = r.count(MaxTableSize, 1);
	table.clear();
	for (uint32_t i = 0; i < n; ++i) {
		table.push_back(std::min(r.u8(), max_value));
	}
	while (table.size() < min_size) {
		table.push_back(identity ? static_cast<unsigned char>(table.size()) : padding);
	}
}

void WriteTable(Writer& w, const std::vector<unsigned char>& table) {
	const uint32_t n = static_cast<uint32_t>(std::min<size_t>(table.size(), MaxTableSize));
	w.u32(n);
	for (uint32_t i = 0; i < n; ++i) {
		w.u8(table[i]);
	}
}

bool ReadFrame(Reader& r, FrameBuffer& fb) {
	// Header
	if (r.u32() != Magic) {
		r.fail("not a frame buffer");
		return false;
	}
	fb.magic = Magic;
	fb.version = r.u32();
	if (!r.ok() || fb.version != Version) {
		r.fail("unsupported version");
		return false;
	}
	fb.frame_number = r.u32();
	fb.timestamp = r.u32();

	// Map identification
	fb.map_id = r.u32();
	fb.screen_width = r.ranged(MinScreenSize, MaxScreenWidth);
	fb.screen_height = r.ranged(MinScreenSize, MaxScreenHeight);
	fb.chipset_name = r.resourceName();
	fb.parallax_name = r.resourceName();

	// Render state
	auto& rs = fb.render_state;
	rs.map_render_ox = r.coordinate();
	rs.map_render_oy = r.coordinate();
	rs.map_tiles_x = r.coordinate();
	rs.map_tiles_y = r.coordinate();
	rs.need_x_clone = r.boolean();
	rs.need_y_clone = r.boolean();
	rs.display_x = r.coordinate();
	rs.display_y = r.coordinate();
	rs.parallax_x = r.coordinate();
	rs.parallax_y = r.coordinate();

	// Screen effects
	auto& se = fb.screen_effect;
	se.tone = r.tone();
	se.flash_color = r.color();
	se.flash_time_left = r.ranged(0, MaxFrames);
	// Flash::MakeColor multiplies this by 8 and stores it in a byte
	se.flash_current_level = r.ranged(0, 31);
	se.flash_continuous = r.boolean();
	se.shake_strength = r.ranged(0, 255);
	se.shake_speed = r.ranged(0, 255);
	se.shake_time_left = r.ranged(0, MaxFrames);
	se.shake_position = r.ranged(-255, 255);
	se.shake_continuous = r.boolean();
	se.weather_type = r.ranged(0, 255);
	se.weather_strength = r.ranged(0, 255);
	if (!r.ok()) {
		return false;
	}

	// Tilemap layers
	ReadTilemapLayer(r, fb.tilemap_lower);
	ReadTilemapLayer(r, fb.tilemap_upper);

	// Visible map tiles
	auto& tiles = fb.tiles;
	tiles.width = r.ranged(0, MaxTileWindowSize);
	tiles.height = r.ranged(0, MaxTileWindowSize);
	if (!r.ok()) {
		return false;
	}
	const uint32_t tile_count = static_cast<uint32_t>(tiles.width) * static_cast<uint32_t>(tiles.height);

	// Down and up must both hold exactly one id per tile of the window
	const uint32_t down_count = r.count(tile_count, 2);
	if (r.ok() && down_count != tile_count) {
		r.fail("tile window does not match its size");
		return false;
	}
	tiles.down.resize(down_count);
	for (uint32_t i = 0; i < down_count; ++i) {
		tiles.down[i] = SanitizeLowerTile(r.i16());
	}
	const uint32_t up_count = r.count(tile_count, 2);
	if (r.ok() && up_count != tile_count) {
		r.fail("tile window does not match its size");
		return false;
	}
	tiles.up.resize(up_count);
	for (uint32_t i = 0; i < up_count; ++i) {
		tiles.up[i] = SanitizeUpperTile(r.i16());
	}
	// Substitution values are used to index the passability tables: 0 - 143, and 18 + 143 < 162
	ReadTable(r, tiles.passable_down, LowerPassableSize, 0x0F, false, 0xFF);
	ReadTable(r, tiles.passable_up, UpperPassableSize, 0x0F, false, 0xFF);
	ReadTable(r, tiles.substitution_down, SubstitutionSize, 0, true, static_cast<unsigned char>(SubstitutionSize - 1));
	ReadTable(r, tiles.substitution_up, SubstitutionSize, 0, true, static_cast<unsigned char>(SubstitutionSize - 1));
	if (!r.ok()) {
		return false;
	}

	// Panorama
	auto& pa = fb.panorama;
	pa.ox = r.coordinate();
	pa.oy = r.coordinate();
	pa.render_ox = r.coordinate();
	pa.render_oy = r.coordinate();
	pa.z = r.u64();
	pa.visible = r.boolean();
	pa.bitmap_name = r.resourceName();
	if (!r.ok()) {
		return false;
	}

	// Sprites
	const uint32_t sprite_count = r.count(MaxSprites, MinSpriteBytes);
	if (!r.ok()) {
		return false;
	}
	fb.sprites.resize(sprite_count);
	for (uint32_t i = 0; i < sprite_count && r.ok(); ++i) {
		ReadSprite(r, fb.sprites[i]);
	}
	return r.ok();
}

} // namespace

bool FrameBuffer::IsSafeResourceName(const std::string& name) {
	if (name.size() > MaxNameLength || name == ".") {
		return false;
	}
	for (unsigned char c : name) {
		if (c < 0x20 || c == 0x7F) {
			return false;
		}
		switch (c) {
			case '/': case '\\': case ':': case '*': case '?': case '"': case '<': case '>': case '|':
				return false;
			default:
				break;
		}
	}
	return name.find("..") == std::string::npos;
}

std::vector<uint8_t> FrameBuffer::Serialize() const {
	Writer w;

	// Header
	w.u32(Magic);
	w.u32(Version);
	w.u32(frame_number);
	w.u32(timestamp);

	// Map identification
	w.u32(map_id);
	w.i32(Clamp(screen_width, MinScreenSize, MaxScreenWidth));
	w.i32(Clamp(screen_height, MinScreenSize, MaxScreenHeight));
	w.str(IsSafeResourceName(chipset_name) ? chipset_name : std::string(), MaxNameLength);
	w.str(IsSafeResourceName(parallax_name) ? parallax_name : std::string(), MaxNameLength);

	// Render state
	auto& rs = render_state;
	w.i32(rs.map_render_ox);
	w.i32(rs.map_render_oy);
	w.i32(rs.map_tiles_x);
	w.i32(rs.map_tiles_y);
	w.boolean(rs.need_x_clone);
	w.boolean(rs.need_y_clone);
	w.i32(rs.display_x);
	w.i32(rs.display_y);
	w.i32(rs.parallax_x);
	w.i32(rs.parallax_y);

	// Screen effects
	auto& se = screen_effect;
	w.tone(se.tone);
	w.color(se.flash_color);
	w.i32(se.flash_time_left);
	w.i32(se.flash_current_level);
	w.boolean(se.flash_continuous);
	w.i32(se.shake_strength);
	w.i32(se.shake_speed);
	w.i32(se.shake_time_left);
	w.i32(se.shake_position);
	w.boolean(se.shake_continuous);
	w.i32(se.weather_type);
	w.i32(se.weather_strength);

	// Tilemap layers
	WriteTilemapLayer(w, tilemap_lower);
	WriteTilemapLayer(w, tilemap_upper);

	// Visible map tiles. A window that is not consistent is written as an empty one.
	const bool window_ok = tiles.width >= 0 && tiles.height >= 0 &&
		tiles.width <= MaxTileWindowSize && tiles.height <= MaxTileWindowSize &&
		tiles.down.size() == static_cast<size_t>(tiles.width) * static_cast<size_t>(tiles.height) &&
		tiles.up.size() == tiles.down.size();
	w.i32(window_ok ? tiles.width : 0);
	w.i32(window_ok ? tiles.height : 0);
	const size_t written_tiles = window_ok ? tiles.down.size() : 0;
	w.u32(static_cast<uint32_t>(written_tiles));
	for (size_t i = 0; i < written_tiles; ++i) {
		w.i16(tiles.down[i]);
	}
	w.u32(static_cast<uint32_t>(written_tiles));
	for (size_t i = 0; i < written_tiles; ++i) {
		w.i16(tiles.up[i]);
	}
	WriteTable(w, tiles.passable_down);
	WriteTable(w, tiles.passable_up);
	WriteTable(w, tiles.substitution_down);
	WriteTable(w, tiles.substitution_up);

	// Panorama
	auto& pa = panorama;
	w.i32(pa.ox);
	w.i32(pa.oy);
	w.i32(pa.render_ox);
	w.i32(pa.render_oy);
	w.u64(pa.z);
	w.boolean(pa.visible);
	w.str(IsSafeResourceName(pa.bitmap_name) ? pa.bitmap_name : std::string(), MaxNameLength);

	// Sprites. The ones whose names cannot be loaded anyway are left out, and so is everything
	// beyond the limit, so that the result is always accepted by Deserialize.
	std::vector<const FrameBufferSprite*> to_write;
	for (const auto& sp : sprites) {
		if (to_write.size() >= MaxSprites) {
			break;
		}
		if (!IsSafeResourceName(sp.bitmap_name) || !IsSafeResourceName(sp.system_name)) {
			continue;
		}
		to_write.push_back(&sp);
	}
	w.u32(static_cast<uint32_t>(to_write.size()));
	for (const FrameBufferSprite* sp : to_write) {
		WriteSprite(w, *sp);
	}

	return std::move(w.buffer);
}

FrameBuffer FrameBuffer::Deserialize(const std::vector<uint8_t>& data) {
	FrameBuffer fb;
	fb.valid = false;

	if (data.empty()) {
		fb.error = "empty";
		return fb;
	}
	if (data.size() > MaxSize) {
		fb.error = "larger than the maximum frame buffer size";
		return fb;
	}

	Reader reader(data.data(), data.size());
	const bool parsed = ReadFrame(reader, fb);
	if (!parsed || !reader.ok()) {
		const std::string why = reader.error().empty() ? std::string("malformed data") : reader.error();
		// Nothing that was read before the error may be drawn
		fb = FrameBuffer();
		fb.error = why;
		return fb;
	}
	if (reader.remaining() != 0) {
		fb = FrameBuffer();
		fb.error = "unexpected data after the end";
		return fb;
	}

	fb.valid = true;
	return fb;
}

std::vector<std::pair<std::string, std::string>> FrameBuffer::GetResourceRequests() const {
	std::vector<std::pair<std::string, std::string>> requests;
	if (!valid) {
		return requests;
	}
	auto add = [&requests](const std::string& dir, const std::string& file) {
		if (file.empty() || requests.size() >= MaxResourceRequests) {
			return;
		}
		const auto request = std::make_pair(dir, file);
		if (std::find(requests.begin(), requests.end(), request) == requests.end()) {
			requests.push_back(request);
		}
	};

	// Map-level resources
	add("ChipSet", chipset_name);
	add("Panorama", parallax_name);

	// Sprite resources
	for (const auto& sp : sprites) {
		switch (sp.resource_type) {
			case FrameBufferSprite::ResourceType::Charset:
				add("CharSet", sp.bitmap_name);
				break;
			case FrameBufferSprite::ResourceType::Picture:
				add("Picture", sp.bitmap_name);
				break;
			case FrameBufferSprite::ResourceType::Tile:
			case FrameBufferSprite::ResourceType::Chipset:
				// Tile sprites reference the chipset bitmap
				add("ChipSet", sp.bitmap_name);
				break;
			case FrameBufferSprite::ResourceType::Panorama:
				add("Panorama", sp.bitmap_name);
				break;
			case FrameBufferSprite::ResourceType::Nametag:
				add("System", sp.system_name);
				break;
			default:
				// AirshipShadow, Timer, Screen, Frame are not rendered from
				// external files in DrawToBitmap, so nothing to request here.
				break;
		}
	}

	return requests;
}
