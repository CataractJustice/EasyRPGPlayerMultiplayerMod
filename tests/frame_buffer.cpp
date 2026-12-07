#include "frame_buffer.h"
#include "map_data.h"
#include "doctest.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>

// Frame buffers come from other players: whatever is in one, parsing it must never read outside
// of the data, allocate absurd amounts of memory or hand out values that break the drawing code.

TEST_SUITE_BEGIN("FrameBuffer");

namespace {

FrameBufferSprite MakeSprite(const std::string& name, int x) {
	FrameBufferSprite sp;
	sp.x = x;
	sp.y = 100;
	sp.ox = 12;
	sp.oy = 32;
	sp.src_rect = Rect(24, 0, 24, 32);
	sp.sprite_rect = Rect(0, 0, 24, 32);
	sp.bitmap_name = name;
	sp.z = 40ULL << 56;
	return sp;
}

FrameBuffer MakeBuffer(size_t sprite_count = 2) {
	FrameBuffer fb;
	fb.frame_number = 7;
	fb.map_id = 105;
	fb.chipset_name = "Chipset01";
	fb.parallax_name = "Sky";
	fb.tiles.width = 3;
	fb.tiles.height = 2;
	fb.tiles.down = {0, 1, 2, 3000, 4000, 5000};
	fb.tiles.up = {BLOCK_F, BLOCK_F + 1, BLOCK_F, BLOCK_F, BLOCK_F + 5, BLOCK_F};
	fb.tiles.passable_down.assign(162, 0x0F);
	fb.tiles.passable_up.assign(144, 0x0F);
	for (int i = 0; i < 144; ++i) {
		fb.tiles.substitution_down.push_back(static_cast<unsigned char>(i));
		fb.tiles.substitution_up.push_back(static_cast<unsigned char>(i));
	}
	for (size_t i = 0; i < sprite_count; ++i) {
		fb.sprites.push_back(MakeSprite("Hero" + std::to_string(i), static_cast<int>(10 + i)));
	}
	FrameBufferSprite nametag = MakeSprite("", 50);
	nametag.resource_type = FrameBufferSprite::ResourceType::Nametag;
	nametag.nametag_text = "Player";
	nametag.system_name = "System";
	fb.sprites.push_back(nametag);
	return fb;
}

void PutU32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
	for (int i = 0; i < 4; ++i) {
		bytes[offset + i] = static_cast<uint8_t>((value >> (8 * i)) & 0xFF);
	}
}

}

TEST_CASE("a serialized buffer comes back the same") {
	const FrameBuffer fb = MakeBuffer();
	const auto bytes = fb.Serialize();
	REQUIRE(bytes.size() < FrameBufferFormat::MaxSize);

	const FrameBuffer read = FrameBuffer::Deserialize(bytes);
	REQUIRE(read.valid);
	CHECK(read.error.empty());
	CHECK(read.frame_number == 7);
	CHECK(read.map_id == 105);
	CHECK(read.screen_width == 320);
	CHECK(read.screen_height == 240);
	CHECK(read.chipset_name == "Chipset01");
	CHECK(read.parallax_name == "Sky");
	CHECK(read.tiles.width == 3);
	CHECK(read.tiles.height == 2);
	CHECK(read.tiles.down == fb.tiles.down);
	CHECK(read.tiles.up == fb.tiles.up);
	REQUIRE(read.sprites.size() == 3);
	CHECK(read.sprites[0].bitmap_name == "Hero0");
	CHECK(read.sprites[1].x == 11);
	CHECK(read.sprites[0].src_rect.x == 24);
	CHECK(read.sprites[0].z == (40ULL << 56));
	CHECK(read.sprites[2].resource_type == FrameBufferSprite::ResourceType::Nametag);
	CHECK(read.sprites[2].nametag_text == "Player");
	CHECK(read.sprites[2].system_name == "System");

	// Writing what was read gives exactly the same bytes
	CHECK(read.Serialize() == bytes);
}

TEST_CASE("an empty buffer, no data and the wrong magic or version are rejected") {
	CHECK_FALSE(FrameBuffer::Deserialize({}).valid);

	auto bytes = MakeBuffer().Serialize();
	auto bad_magic = bytes;
	bad_magic[0] ^= 0xFF;
	CHECK_FALSE(FrameBuffer::Deserialize(bad_magic).valid);

	auto old_version = bytes;
	PutU32(old_version, 4, 1);
	CHECK_FALSE(FrameBuffer::Deserialize(old_version).valid);
	PutU32(old_version, 4, 3);
	CHECK_FALSE(FrameBuffer::Deserialize(old_version).valid);
}

TEST_CASE("cut off data is rejected at every length") {
	const auto bytes = MakeBuffer().Serialize();
	for (size_t length = 0; length < bytes.size(); ++length) {
		const std::vector<uint8_t> cut(bytes.begin(), bytes.begin() + length);
		const FrameBuffer fb = FrameBuffer::Deserialize(cut);
		CHECK_FALSE(fb.valid);
		// Nothing of a rejected buffer is kept
		CHECK(fb.sprites.empty());
		CHECK(fb.tiles.down.empty());
	}
}

TEST_CASE("data after the end is rejected") {
	auto bytes = MakeBuffer().Serialize();
	bytes.push_back(0);
	CHECK_FALSE(FrameBuffer::Deserialize(bytes).valid);
}

TEST_CASE("buffers over the size limit are rejected") {
	std::vector<uint8_t> bytes = MakeBuffer().Serialize();
	bytes.resize(FrameBufferFormat::MaxSize + 1);
	const FrameBuffer fb = FrameBuffer::Deserialize(bytes);
	CHECK_FALSE(fb.valid);
}

TEST_CASE("a sprite count that does not fit in the data is rejected without allocating it") {
	FrameBuffer empty;
	auto bytes = empty.Serialize();
	const size_t offset = bytes.size() - 4;

	for (uint32_t count : {1u, 100u, FrameBufferFormat::MaxSprites, FrameBufferFormat::MaxSprites + 1, 0x7FFFFFFFu, 0xFFFFFFFFu}) {
		auto patched = bytes;
		PutU32(patched, offset, count);
		const FrameBuffer fb = FrameBuffer::Deserialize(patched);
		CHECK_FALSE(fb.valid);
		CHECK(fb.sprites.empty());
	}
}

TEST_CASE("string lengths that run past the data or wrap around are rejected") {
	auto bytes = MakeBuffer().Serialize();
	// The chipset name starts after magic, version, frame, timestamp, map id, width and height
	const size_t length_offset = 28;
	for (uint32_t length : {200u, 0x100u, 0x7FFFFFFFu, 0xFFFFFFF0u, 0xFFFFFFFFu}) {
		auto patched = bytes;
		PutU32(patched, length_offset, length);
		CHECK_FALSE(FrameBuffer::Deserialize(patched).valid);
	}
}

TEST_CASE("tile windows that are too big or do not match their tiles are rejected") {
	const auto bytes = MakeBuffer().Serialize();

	// Find the window size: it follows the two tilemap layers, search for width 3 / height 2
	size_t window_offset = 0;
	for (size_t i = 0; i + 8 <= bytes.size(); ++i) {
		if (bytes[i] == 3 && bytes[i + 1] == 0 && bytes[i + 2] == 0 && bytes[i + 3] == 0 &&
				bytes[i + 4] == 2 && bytes[i + 5] == 0 && bytes[i + 6] == 0 && bytes[i + 7] == 0 &&
				bytes[i + 8] == 6) {
			window_offset = i;
		}
	}
	REQUIRE(window_offset > 0);

	for (uint32_t width : {0u, 4u, 129u, 0xFFFFFFFFu}) {
		auto patched = bytes;
		PutU32(patched, window_offset, width);
		CHECK_FALSE(FrameBuffer::Deserialize(patched).valid);
	}
	for (uint32_t height : {0u, 3u, 0x10000u, 0xFFFFFFFFu}) {
		auto patched = bytes;
		PutU32(patched, window_offset + 4, height);
		CHECK_FALSE(FrameBuffer::Deserialize(patched).valid);
	}
}

TEST_CASE("file names with paths, control characters or forbidden characters are rejected") {
	CHECK(FrameBuffer::IsSafeResourceName(""));
	CHECK(FrameBuffer::IsSafeResourceName("Hero 01"));
	CHECK(FrameBuffer::IsSafeResourceName("Hero(2)_v1.5"));
	CHECK(FrameBuffer::IsSafeResourceName("\xE3\x83\x95\xE3\x82\xA1"));

	for (const char* name : {"../x", "a/b", "a\\b", "..", ".", "a..b", "a:b", "a*b", "a?b", "a\"b", "a<b", "a>b", "a|b"}) {
		CHECK_FALSE(FrameBuffer::IsSafeResourceName(name));
	}
	CHECK_FALSE(FrameBuffer::IsSafeResourceName(std::string("a\0b", 3)));
	CHECK_FALSE(FrameBuffer::IsSafeResourceName("a\nb"));
	CHECK_FALSE(FrameBuffer::IsSafeResourceName("a\x7F"));
	CHECK_FALSE(FrameBuffer::IsSafeResourceName(std::string(256, 'a')));
	CHECK(FrameBuffer::IsSafeResourceName(std::string(255, 'a')));

	// A buffer that names such a file is rejected as a whole
	auto bytes = MakeBuffer().Serialize();
	const std::string needle = "Chipset01";
	auto it = std::search(bytes.begin(), bytes.end(), needle.begin(), needle.end());
	REQUIRE(it != bytes.end());
	*it = '/';
	CHECK_FALSE(FrameBuffer::Deserialize(bytes).valid);
}

TEST_CASE("serializing leaves out what the other side would reject") {
	FrameBuffer fb = MakeBuffer();
	fb.sprites.push_back(MakeSprite("../../secret", 1));
	fb.chipset_name = "a/b";
	const FrameBuffer read = FrameBuffer::Deserialize(fb.Serialize());
	REQUIRE(read.valid);
	CHECK(read.chipset_name.empty());
	CHECK(read.sprites.size() == 3);
	for (const auto& sp : read.sprites) {
		CHECK(sp.bitmap_name != "../../secret");
	}

	FrameBuffer many = MakeBuffer(0);
	for (size_t i = 0; i < FrameBufferFormat::MaxSprites + 10; ++i) {
		many.sprites.push_back(MakeSprite("Hero", 1));
	}
	const auto bytes = many.Serialize();
	CHECK(bytes.size() < FrameBufferFormat::MaxSize);
	const FrameBuffer read_many = FrameBuffer::Deserialize(bytes);
	REQUIRE(read_many.valid);
	CHECK(read_many.sprites.size() == FrameBufferFormat::MaxSprites);
}

TEST_CASE("values that would break the drawing are brought into range") {
	FrameBuffer fb = MakeBuffer(1);
	auto& sp = fb.sprites[0];
	sp.x = std::numeric_limits<int32_t>::max();
	sp.y = std::numeric_limits<int32_t>::min();
	sp.zoom_x = std::numeric_limits<double>::quiet_NaN();
	sp.zoom_y = 1.0e300;
	sp.angle = std::numeric_limits<double>::infinity();
	sp.waver_phase = -std::numeric_limits<double>::infinity();
	sp.src_rect = Rect(-5, -5, 100000, -1);
	sp.sprite_rect = Rect(1 << 30, 0, 0, 1 << 30);
	sp.bush_depth = -1;
	sp.opacity_top = 100000;
	sp.opacity_bottom = -100000;
	sp.blend_type = 1000;
	sp.waver_depth = std::numeric_limits<int32_t>::max();
	sp.tile_id = -3;
	sp.tone = Tone(-1, 100000, 5, std::numeric_limits<int32_t>::min());
	fb.tilemap_lower.ox = std::numeric_limits<int32_t>::max();
	fb.screen_effect.flash_current_level = 100000;
	fb.screen_effect.shake_position = -1000000;
	fb.screen_effect.shake_time_left = std::numeric_limits<int32_t>::max();
	fb.tiles.down = {-1, -32768, 32767, 2046, 5143, 5144};
	fb.tiles.up = {0, 9999, 32767, -5, 10143, 10144};
	fb.tiles.substitution_down.assign(144, 255);
	fb.tiles.passable_down.assign(3, 1);

	const FrameBuffer read = FrameBuffer::Deserialize(fb.Serialize());
	REQUIRE(read.valid);
	const auto& rs = read.sprites[0];
	CHECK(std::abs(rs.x) <= (1 << 20));
	CHECK(std::abs(rs.y) <= (1 << 20));
	CHECK(std::isfinite(rs.zoom_x));
	CHECK(rs.zoom_x >= 0.0);
	CHECK(rs.zoom_y <= 4.0);
	CHECK(std::isfinite(rs.angle));
	CHECK(std::isfinite(rs.waver_phase));
	for (const Rect& r : {rs.src_rect, rs.sprite_rect}) {
		CHECK(r.x >= 0);
		CHECK(r.y >= 0);
		CHECK(r.width >= 0);
		CHECK(r.height >= 0);
		CHECK(r.x <= 2048);
		CHECK(r.width <= 2048);
		CHECK(r.height <= 2048);
	}
	CHECK(rs.bush_depth >= 0);
	CHECK(rs.opacity_top <= 255);
	CHECK(rs.opacity_bottom >= 0);
	CHECK(rs.blend_type <= 15);
	CHECK(rs.waver_depth <= 255);
	CHECK(rs.tile_id >= 0);
	CHECK(rs.tone.red >= 0);
	CHECK(rs.tone.green <= 1024);
	CHECK(rs.tone.gray >= 0);
	CHECK(std::abs(read.tilemap_lower.ox) <= (1 << 20));
	CHECK(read.screen_effect.flash_current_level <= 31);
	CHECK(read.screen_effect.shake_position >= -255);

	// Tile ids that are not tiles become the empty tile of their layer
	for (short id : read.tiles.down) {
		const bool ab = id >= 0 && id < BLOCK_C;
		const bool c = id >= BLOCK_C && id < BLOCK_C_END;
		const bool d = id >= BLOCK_D && id < BLOCK_D_END;
		const bool e = id >= BLOCK_E && id < BLOCK_E_END;
		CHECK((ab || c || d || e));
	}
	for (short id : read.tiles.up) {
		CHECK(id >= BLOCK_F);
		CHECK(id < BLOCK_F_END);
	}
	CHECK(read.tiles.down[3] == 2046);
	CHECK(read.tiles.down[4] == 5143);
	CHECK(read.tiles.down[5] == BLOCK_A);

	// The tables are always big enough for every tile id
	CHECK(read.tiles.passable_down.size() >= 162);
	CHECK(read.tiles.passable_up.size() >= 144);
	CHECK(read.tiles.substitution_down.size() >= 144);
	CHECK(read.tiles.substitution_up.size() >= 144);
	for (unsigned char value : read.tiles.substitution_down) {
		CHECK(value < 144);
	}
}

TEST_CASE("sprite types that do not exist are rejected") {
	FrameBuffer fb = MakeBuffer(1);
	fb.sprites[0].resource_type = static_cast<FrameBufferSprite::ResourceType>(10);
	CHECK_FALSE(FrameBuffer::Deserialize(fb.Serialize()).valid);
	fb.sprites[0].resource_type = static_cast<FrameBufferSprite::ResourceType>(255);
	CHECK_FALSE(FrameBuffer::Deserialize(fb.Serialize()).valid);
}

TEST_CASE("files to download are listed once, and not too many") {
	FrameBuffer fb = MakeBuffer(0);
	for (int i = 0; i < 100; ++i) {
		fb.sprites.push_back(MakeSprite("Same", i));
	}
	FrameBuffer read = FrameBuffer::Deserialize(fb.Serialize());
	REQUIRE(read.valid);
	CHECK(read.GetResourceRequests().size() == 4); // chipset, parallax, "Same" once, system of the nametag

	FrameBuffer wide = MakeBuffer(0);
	for (int i = 0; i < 1000; ++i) {
		wide.sprites.push_back(MakeSprite("Hero" + std::to_string(i), i));
	}
	read = FrameBuffer::Deserialize(wide.Serialize());
	REQUIRE(read.valid);
	CHECK(read.GetResourceRequests().size() == 256);

	// Nothing is requested for a buffer that was rejected
	CHECK(FrameBuffer::Deserialize({1, 2, 3}).GetResourceRequests().empty());
}

TEST_CASE("changed or random bytes never break the parser") {
	const auto original = MakeBuffer(3).Serialize();
	uint32_t seed = 12345;
	auto next = [&seed]() {
		seed = seed * 1664525u + 1013904223u;
		return seed >> 8;
	};

	// Every byte set to a few extreme values
	for (size_t i = 0; i < original.size(); ++i) {
		for (uint8_t value : {0x00, 0x01, 0x7F, 0x80, 0xFF}) {
			auto patched = original;
			patched[i] = value;
			const FrameBuffer fb = FrameBuffer::Deserialize(patched);
			if (fb.valid) {
				CHECK(fb.sprites.size() <= FrameBufferFormat::MaxSprites);
				CHECK(fb.tiles.down.size() == static_cast<size_t>(fb.tiles.width) * fb.tiles.height);
				CHECK(fb.tiles.up.size() == fb.tiles.down.size());
			}
		}
	}

	// Many random changes
	for (int round = 0; round < 3000; ++round) {
		auto patched = original;
		const int changes = 1 + next() % 8;
		for (int c = 0; c < changes; ++c) {
			patched[next() % patched.size()] = static_cast<uint8_t>(next());
		}
		if (next() % 4 == 0) {
			patched.resize(next() % (patched.size() + 1));
		}
		const FrameBuffer fb = FrameBuffer::Deserialize(patched);
		if (fb.valid) {
			CHECK(fb.sprites.size() <= FrameBufferFormat::MaxSprites);
		} else {
			CHECK(fb.sprites.empty());
		}
	}

	// Pure noise
	for (int round = 0; round < 500; ++round) {
		std::vector<uint8_t> noise(next() % 600);
		for (auto& b : noise) {
			b = static_cast<uint8_t>(next());
		}
		CHECK_FALSE(FrameBuffer::Deserialize(noise).valid);
	}
}

TEST_SUITE_END();
