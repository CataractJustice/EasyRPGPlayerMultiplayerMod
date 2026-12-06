#include "frame_buffer.h"
#include "bitmap.h"
#include "cache.h"
#include "sprite.h"
#include "tilemap.h"
#include "tilemap_layer.h"
#include "plane.h"
#include "output.h"
#include "flash.h"
#include "font.h"
#include "text.h"
#include <algorithm>
#include <cstring>

std::vector<uint8_t> FrameBuffer::Serialize() const {
	std::vector<uint8_t> buffer;
	buffer.reserve(4096);

	auto write = [&](const void* data, size_t size) {
		const uint8_t* bytes = static_cast<const uint8_t*>(data);
		buffer.insert(buffer.end(), bytes, bytes + size);
	};

	auto write32 = [&](int32_t val) { write(&val, 4); };
	auto writeu32 = [&](uint32_t val) { write(&val, 4); };
	auto write16 = [&](uint16_t val) { write(&val, 2); };
	auto write8 = [&](uint8_t val) { write(&val, 1); };

	// Header
	write32(magic);
	write32(version);
	write32(frame_number);
	write32(timestamp);

	// Map identification
	write32(map_id);
	WriteString(buffer, chipset_name);
	WriteString(buffer, parallax_name);

	// Render state
	auto& rs = render_state;
	write32(rs.map_render_ox);
	write32(rs.map_render_oy);
	write32(rs.map_tiles_x);
	write32(rs.map_tiles_y);
	write8(rs.need_x_clone);
	write8(rs.need_y_clone);
	write32(rs.display_x);
	write32(rs.display_y);
	write32(rs.parallax_x);
	write32(rs.parallax_y);

	// Screen effects
	auto& se = screen_effect;
	WriteTone(buffer, se.tone);
	WriteColor(buffer, se.flash_color);
	write32(se.flash_time_left);
	write32(se.flash_current_level);
	write8(se.flash_continuous);
	write32(se.shake_strength);
	write32(se.shake_speed);
	write32(se.shake_time_left);
	write32(se.shake_position);
	write8(se.shake_continuous);
	write32(se.weather_type);
	write32(se.weather_strength);

	// Tilemap lower layer
	auto& tl = tilemap_lower;
	write32(tl.ox);
	write32(tl.oy);
	write32(tl.render_ox);
	write32(tl.render_oy);
	write(&tl.z, 8);
	write8(tl.visible);
	write8(tl.fast_blit);
	WriteTone(buffer, tl.tone);

	// Tilemap upper layer
	auto& tu = tilemap_upper;
	write32(tu.ox);
	write32(tu.oy);
	write32(tu.render_ox);
	write32(tu.render_oy);
	write(&tu.z, 8);
	write8(tu.visible);
	write8(tu.fast_blit);
	WriteTone(buffer, tu.tone);

	// Map tile data
	write32(static_cast<uint32_t>(map_tiles_x));
	write32(static_cast<uint32_t>(map_tiles_y));
	write32(static_cast<uint32_t>(map_data_down.size()));
	for (short val : map_data_down) {
		write16(val);
	}
	write32(static_cast<uint32_t>(map_data_up.size()));
	for (short val : map_data_up) {
		write16(val);
	}
	// Passable data
	write32(static_cast<uint32_t>(map_passable_down.size()));
	for (unsigned char val : map_passable_down) {
		write8(val);
	}
	write32(static_cast<uint32_t>(map_passable_up.size()));
	for (unsigned char val : map_passable_up) {
		write8(val);
	}

	// Panorama
	auto& pa = panorama;
	write32(pa.ox);
	write32(pa.oy);
	write32(pa.render_ox);
	write32(pa.render_oy);
	write(&pa.z, 8);
	write8(pa.visible);
	WriteString(buffer, pa.bitmap_name);

	// Sprites
	write32(static_cast<uint32_t>(sprites.size()));
	for (const auto& sp : sprites) {
		write32(sp.x);
		write32(sp.y);
		write32(sp.ox);
		write32(sp.oy);
		write32(sp.render_ox);
		write32(sp.render_oy);
		WriteRect(buffer, sp.src_rect);
		WriteRect(buffer, sp.sprite_rect);
		// Write doubles as raw bytes
		write(&sp.zoom_x, 8);
		write(&sp.zoom_y, 8);
		write(&sp.angle, 8);
		write8(sp.flip_x);
		write8(sp.flip_y);
		write32(sp.bush_depth);
		write32(sp.opacity_top);
		write32(sp.opacity_bottom);
		write32(sp.blend_type);
		WriteColor(buffer, sp.blend_color);
		WriteTone(buffer, sp.tone);
		WriteColor(buffer, sp.flash_effect);
		write32(sp.waver_depth);
		write(&sp.waver_phase, 8);
		write(&sp.z, 8);
		write8(sp.visible);
		write8(sp.dirty);
		WriteString(buffer, sp.bitmap_name);
		write8(sp.is_tile_character);
		write32(sp.tile_id);
		write8(static_cast<uint8_t>(sp.resource_type));
		// For Nametag: store the text and system name
		if (sp.resource_type == FrameBufferSprite::ResourceType::Nametag) {
			WriteString(buffer, sp.nametag_text);
			WriteString(buffer, sp.system_name);
		}
	}

	return buffer;
}

FrameBuffer FrameBuffer::Deserialize(const std::vector<uint8_t>& data) {
	FrameBuffer fb;
	if (data.size() < 16) return fb;

	const uint8_t* ptr = data.data();
	const uint8_t* end = ptr + data.size();

	auto read = [&](void* dst, size_t size) -> bool {
		if (ptr + size > end) return false;
		std::memcpy(dst, ptr, size);
		ptr += size;
		return true;
	};

	auto readi32 = [&](int32_t& val) -> bool { return read(&val, 4); };
	auto readu32 = [&](uint32_t& val) -> bool { return read(&val, 4); };
	auto read16 = [&](uint16_t& val) -> bool { return read(&val, 2); };
	auto read8 = [&](uint8_t& val) -> bool { return read(&val, 1); };

	// Header
	uint32_t magic_check;
	if (!readu32(magic_check) || magic_check != 0x46505245) return fb;
	readu32(fb.version);
	readu32(fb.frame_number);
	readu32(fb.timestamp);

	// Map identification
	readu32(fb.map_id);
	fb.chipset_name = ReadString(ptr, end);
	fb.parallax_name = ReadString(ptr, end);

	// Render state
	auto& rs = fb.render_state;
	readi32(rs.map_render_ox);
	readi32(rs.map_render_oy);
	readi32(rs.map_tiles_x);
	readi32(rs.map_tiles_y);
	uint8_t tmp8;
	read8(tmp8); rs.need_x_clone = tmp8;
	read8(tmp8); rs.need_y_clone = tmp8;
	readi32(rs.display_x);
	readi32(rs.display_y);
	readi32(rs.parallax_x);
	readi32(rs.parallax_y);

	// Screen effects
	auto& se = fb.screen_effect;
	se.tone = ReadTone(ptr, end);
	se.flash_color = ReadColor(ptr, end);
	readi32(se.flash_time_left);
	readi32(se.flash_current_level);
	read8(tmp8); se.flash_continuous = tmp8;
	readi32(se.shake_strength);
	readi32(se.shake_speed);
	readi32(se.shake_time_left);
	readi32(se.shake_position);
	read8(tmp8); se.shake_continuous = tmp8;
	readi32(se.weather_type);
	readi32(se.weather_strength);

	// Tilemap lower layer
	auto& tl = fb.tilemap_lower;
	readi32(tl.ox);
	readi32(tl.oy);
	readi32(tl.render_ox);
	readi32(tl.render_oy);
	read(&tl.z, 8);
	read8(tmp8); tl.visible = tmp8;
	read8(tmp8); tl.fast_blit = tmp8;
	tl.tone = ReadTone(ptr, end);

	// Tilemap upper layer
	auto& tu = fb.tilemap_upper;
	readi32(tu.ox);
	readi32(tu.oy);
	readi32(tu.render_ox);
	readi32(tu.render_oy);
	read(&tu.z, 8);
	read8(tmp8); tu.visible = tmp8;
	read8(tmp8); tu.fast_blit = tmp8;
	tu.tone = ReadTone(ptr, end);

	// Map tile data
	uint32_t map_tiles_x, map_tiles_y;
	readu32(map_tiles_x);
	readu32(map_tiles_y);
	fb.map_tiles_x = static_cast<int32_t>(map_tiles_x);
	fb.map_tiles_y = static_cast<int32_t>(map_tiles_y);
	
	uint32_t down_size;
	readu32(down_size);
	fb.map_data_down.resize(down_size);
	for (uint32_t i = 0; i < down_size; ++i) {
		int16_t val;
		read(&val, 2);
		fb.map_data_down[i] = val;
	}
	
	uint32_t up_size;
	readu32(up_size);
	fb.map_data_up.resize(up_size);
	for (uint32_t i = 0; i < up_size; ++i) {
		int16_t val;
		read(&val, 2);
		fb.map_data_up[i] = val;
	}
	
	// Passable data
	uint32_t passable_down_size;
	readu32(passable_down_size);
	fb.map_passable_down.resize(passable_down_size);
	for (uint32_t i = 0; i < passable_down_size; ++i) {
		uint8_t val;
		read8(val);
		fb.map_passable_down[i] = val;
	}
	
	uint32_t passable_up_size;
	readu32(passable_up_size);
	fb.map_passable_up.resize(passable_up_size);
	for (uint32_t i = 0; i < passable_up_size; ++i) {
		uint8_t val;
		read8(val);
		fb.map_passable_up[i] = val;
	}

	// Panorama
	auto& pa = fb.panorama;
	readi32(pa.ox);
	readi32(pa.oy);
	readi32(pa.render_ox);
	readi32(pa.render_oy);
	read(&pa.z, 8);
	read8(tmp8); pa.visible = tmp8;
	pa.bitmap_name = ReadString(ptr, end);

	// Sprites
	uint32_t sprite_count;
	readu32(sprite_count);
	fb.sprites.resize(sprite_count);
	for (uint32_t i = 0; i < sprite_count; ++i) {
		auto& sp = fb.sprites[i];
		readi32(sp.x);
		readi32(sp.y);
		readi32(sp.ox);
		readi32(sp.oy);
		readi32(sp.render_ox);
		readi32(sp.render_oy);
		sp.src_rect = ReadRect(ptr, end);
		sp.sprite_rect = ReadRect(ptr, end);
		read(&sp.zoom_x, 8);
		read(&sp.zoom_y, 8);
		read(&sp.angle, 8);
		read8(tmp8); sp.flip_x = tmp8;
		read8(tmp8); sp.flip_y = tmp8;
		readi32(sp.bush_depth);
		readi32(sp.opacity_top);
		readi32(sp.opacity_bottom);
		readi32(sp.blend_type);
		sp.blend_color = ReadColor(ptr, end);
		sp.tone = ReadTone(ptr, end);
		sp.flash_effect = ReadColor(ptr, end);
		readi32(sp.waver_depth);
		read(&sp.waver_phase, 8);
		read(&sp.z, 8);
		read8(tmp8); sp.visible = tmp8;
		read8(tmp8); sp.dirty = tmp8;
		sp.bitmap_name = ReadString(ptr, end);
		read8(tmp8); sp.is_tile_character = tmp8;
		readi32(sp.tile_id);
		read8(tmp8); sp.resource_type = static_cast<FrameBufferSprite::ResourceType>(tmp8);
		// For Nametag: read the text and system name
		if (sp.resource_type == FrameBufferSprite::ResourceType::Nametag) {
			sp.nametag_text = ReadString(ptr, end);
			sp.system_name = ReadString(ptr, end);
		}
	}

	return fb;
}

std::vector<std::pair<std::string, std::string>> FrameBuffer::GetResourceRequests() const {
	std::vector<std::pair<std::string, std::string>> requests;
	auto add = [&requests](const std::string& dir, const std::string& file) {
		if (file.empty()) {
			return;
		}
		requests.emplace_back(dir, file);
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

void FrameBuffer::DrawToBitmap(Bitmap& dst) const {
	// Clear the destination
	dst.Clear();

	// Apply screen shake offset
	int shake_x = 0;
	if (screen_effect.shake_time_left > 0) {
		shake_x = screen_effect.shake_position;
	}

	// Draw panorama first (background)
	if (panorama.visible && !panorama.bitmap_name.empty()) {
		BitmapRef bmp = Cache::Panorama(panorama.bitmap_name);
		if (bmp) {
			Plane plane;
			plane.SetBitmap(bmp);
			plane.SetOx(panorama.ox + shake_x);
			plane.SetOy(panorama.oy);
			plane.SetRenderOx(panorama.render_ox);
			plane.SetRenderOy(panorama.render_oy);
			plane.SetZ(panorama.z);
			plane.SetVisible(true);
			plane.Draw(dst);
		}
	}

	// Prepare tilemap layers if visible
	BitmapRef chipset = nullptr;
	TilemapLayer* tilemap_lower_layer = nullptr;
	TilemapLayer* tilemap_upper_layer = nullptr;

	if (tilemap_lower.visible && !chipset_name.empty() && !map_data_down.empty()) {
		chipset = Cache::Chipset(chipset_name);
		if (chipset) {
			tilemap_lower_layer = new TilemapLayer(0); // 0 = lower layer
			tilemap_lower_layer->SetChipset(chipset);
			tilemap_lower_layer->SetOx(tilemap_lower.ox + shake_x);
			tilemap_lower_layer->SetOy(tilemap_lower.oy);
			tilemap_lower_layer->SetRenderOx(tilemap_lower.render_ox);
			tilemap_lower_layer->SetRenderOy(tilemap_lower.render_oy);
			tilemap_lower_layer->SetTone(tilemap_lower.tone);
			tilemap_lower_layer->SetFastBlit(tilemap_lower.fast_blit);
			tilemap_lower_layer->SetWidth(map_tiles_x);
			tilemap_lower_layer->SetHeight(map_tiles_y);
			tilemap_lower_layer->SetMapData(map_data_down);
			tilemap_lower_layer->SetPassable(map_passable_down);
		}
	}

	if (tilemap_upper.visible && !chipset_name.empty() && !map_data_up.empty()) {
		if (!chipset) {
			chipset = Cache::Chipset(chipset_name);
		}
		if (chipset) {
			tilemap_upper_layer = new TilemapLayer(1); // 1 = upper layer
			tilemap_upper_layer->SetChipset(chipset);
			tilemap_upper_layer->SetOx(tilemap_upper.ox + shake_x);
			tilemap_upper_layer->SetOy(tilemap_upper.oy);
			tilemap_upper_layer->SetRenderOx(tilemap_upper.render_ox);
			tilemap_upper_layer->SetRenderOy(tilemap_upper.render_oy);
			tilemap_upper_layer->SetTone(tilemap_upper.tone);
			tilemap_upper_layer->SetFastBlit(tilemap_upper.fast_blit);
			tilemap_upper_layer->SetWidth(map_tiles_x);
			tilemap_upper_layer->SetHeight(map_tiles_y);
			tilemap_upper_layer->SetMapData(map_data_up);
			tilemap_upper_layer->SetPassable(map_passable_up);
		}
	}

	// Z values for tilemap sub-layers (matching TilemapLayer constructor)
	// z_offset = 56 (64 - 8)
	constexpr Drawable::Z_t z_offset = 56;
	constexpr Drawable::Z_t Priority_TilesetBelow = 20ULL << z_offset;
	constexpr Drawable::Z_t Priority_TilesetAbove = 50ULL << z_offset;

	// Tilemap sub-layer Z values
	Drawable::Z_t lower_tilebelow_z = tilemap_lower.z; // Priority_TilesetBelow
	Drawable::Z_t lower_tileabove_z = Priority_TilesetAbove + 100;
	Drawable::Z_t upper_tilebelow_z = tilemap_lower.z + 0x201; // Priority_TilesetBelow + 0x201
	Drawable::Z_t upper_tileabove_z = Priority_TilesetAbove + 101;

	// Collect all drawables (tilemap sub-layers + sprites) with their Z values
	struct DrawCommand {
		Drawable::Z_t z;
		enum Type { TilemapLowerBelow, TilemapLowerAbove, TilemapUpperBelow, TilemapUpperAbove, Sprite } type;
		const FrameBufferSprite* sprite = nullptr;
	};
	std::vector<DrawCommand> draw_commands;

	// Add tilemap sub-layers
	if (tilemap_lower_layer) {
		draw_commands.push_back({lower_tilebelow_z, DrawCommand::TilemapLowerBelow});
		draw_commands.push_back({lower_tileabove_z, DrawCommand::TilemapLowerAbove});
	}
	if (tilemap_upper_layer) {
		draw_commands.push_back({upper_tilebelow_z, DrawCommand::TilemapUpperBelow});
		draw_commands.push_back({upper_tileabove_z, DrawCommand::TilemapUpperAbove});
	}

	// Add sprites
	for (const auto& sp : sprites) {
		// Allow nametags even with empty bitmap_name (they generate bitmap from text)
		if (sp.visible && (!sp.bitmap_name.empty() || sp.resource_type == FrameBufferSprite::ResourceType::Nametag)) {
			draw_commands.push_back({sp.z, DrawCommand::Sprite, &sp});
		}
	}

	// Sort by Z
	std::stable_sort(draw_commands.begin(), draw_commands.end(),
		[](const DrawCommand& a, const DrawCommand& b) {
			return a.z < b.z;
		});

	// Execute draw commands in Z order
	for (const auto& cmd : draw_commands) {
		switch (cmd.type) {
			case DrawCommand::TilemapLowerBelow:
				if (tilemap_lower_layer) {
					tilemap_lower_layer->Draw(dst, 0, tilemap_lower.render_ox, tilemap_lower.render_oy);
				}
				break;
			case DrawCommand::TilemapLowerAbove:
				if (tilemap_lower_layer) {
					tilemap_lower_layer->Draw(dst, 100, tilemap_lower.render_ox, tilemap_lower.render_oy);
				}
				break;
			case DrawCommand::TilemapUpperBelow:
				if (tilemap_upper_layer) {
					tilemap_upper_layer->Draw(dst, 1, tilemap_upper.render_ox, tilemap_upper.render_oy);
				}
				break;
			case DrawCommand::TilemapUpperAbove:
				if (tilemap_upper_layer) {
					tilemap_upper_layer->Draw(dst, 101, tilemap_upper.render_ox, tilemap_upper.render_oy);
				}
				break;
			case DrawCommand::Sprite: {
				const auto* sp = cmd.sprite;
				if (!sp) continue;
				// Skip if no bitmap name AND not a nametag (nametags generate their bitmap dynamically)
				if (sp->bitmap_name.empty() && sp->resource_type != FrameBufferSprite::ResourceType::Nametag) continue;
				
				// Local variables for nametag origin (since sp is const)
				int32_t nametag_ox = 0;
				int32_t nametag_oy = 0;
				
				BitmapRef bmp;
				switch (sp->resource_type) {
					case FrameBufferSprite::ResourceType::Tile:
						bmp = Cache::Tile(sp->bitmap_name, sp->tile_id);
						break;
					case FrameBufferSprite::ResourceType::Picture:
						bmp = Cache::Picture(sp->bitmap_name, true);
						break;
					case FrameBufferSprite::ResourceType::Panorama:
						bmp = Cache::Panorama(sp->bitmap_name);
						break;
					case FrameBufferSprite::ResourceType::Chipset:
						bmp = Cache::Chipset(sp->bitmap_name);
						break;
					case FrameBufferSprite::ResourceType::Nametag: {
						// Render nametag text using system font (like Nametags::UpdateNametagBitmap)
						// Truncate to 8 characters like the original
						std::string nametag = sp->nametag_text.substr(0, 8);
						Output::Debug("[FrameBuffer] Drawing nametag: text='{}', system='{}', z={}, x={}, y={}",
							nametag, sp->system_name, sp->z, sp->x, sp->y);
						if (!nametag.empty()) {
							FontRef font = Font::Tiny();
							if (font) {
								Rect text_size = Text::GetSize(*font, nametag);
								if (text_size.width > 0 && text_size.height > 0) {
									BitmapRef system = Cache::System(sp->system_name);
									if (!system) {
										system = Cache::SystemOrBlack();
									}
									if (system) {
										constexpr int padding = 0;
										int w = text_size.width + padding * 2;
										int h = text_size.height + padding * 2;
										bmp = Bitmap::Create(w, h, Color(0, 0, 0, 0));
										if (bmp) {
											Text::Draw(*bmp, padding, padding, *font, *system, 0, nametag);
											// Set origin to center-bottom like NametagSprite does (use local vars for const sp)
											nametag_ox = w / 2;
											nametag_oy = h;
											Output::Debug("[FrameBuffer] Nametag bitmap created: {}x{}, ox={}, oy={}", w, h, nametag_ox, nametag_oy);
										} else {
											Output::Warning("[FrameBuffer] Failed to create nametag bitmap");
										}
									}
								}
							}
						}
						break;
					}
					case FrameBufferSprite::ResourceType::Charset:
					bmp = Cache::Charset(sp->bitmap_name);
					break;
					default:
					break;
				}
				if (!bmp) continue;

				Sprite sprite;
				sprite.SetBitmap(bmp);
				// For Nametag: use full bitmap rect since we just created it
				if (sp->resource_type == FrameBufferSprite::ResourceType::Nametag) {
					sprite.SetSrcRect(Rect{0, 0, bmp->GetWidth(), bmp->GetHeight()});
					sprite.SetSpriteRect(Rect{0, 0, bmp->GetWidth(), bmp->GetHeight()});
				} else {
					sprite.SetSrcRect(sp->src_rect);
					sprite.SetSpriteRect(sp->sprite_rect);
				}
				sprite.SetX(sp->x + shake_x);
				sprite.SetY(sp->y);
				// Use nametag-specific origin for nametags, otherwise use sprite origin
				if (sp->resource_type == FrameBufferSprite::ResourceType::Nametag) {
					sprite.SetOx(nametag_ox);
					sprite.SetOy(nametag_oy);
				} else {
					sprite.SetOx(sp->ox);
					sprite.SetOy(sp->oy);
				}
				sprite.SetRenderOx(sp->render_ox);
				sprite.SetRenderOy(sp->render_oy);
				sprite.SetZoomX(sp->zoom_x);
				sprite.SetZoomY(sp->zoom_y);
				sprite.SetAngle(sp->angle);
				sprite.SetFlipX(sp->flip_x);
				sprite.SetFlipY(sp->flip_y);
				sprite.SetBushDepth(sp->bush_depth);
				sprite.SetOpacity(sp->opacity_top, sp->opacity_bottom);
				sprite.SetBlendType(sp->blend_type);
				sprite.SetBlendColor(sp->blend_color);
				sprite.SetTone(sp->tone);
				sprite.SetFlashEffect(sp->flash_effect);
				sprite.SetWaverDepth(sp->waver_depth);
				sprite.SetWaverPhase(sp->waver_phase);
				sprite.SetZ(sp->z);
				sprite.SetVisible(sp->visible);
				sprite.Draw(dst);
				break;
			}
		}
	}

	// Cleanup
	delete tilemap_lower_layer;
	delete tilemap_upper_layer;

	// Apply screen tone/flash
	if (screen_effect.tone.red != 0 || screen_effect.tone.green != 0 ||
		screen_effect.tone.blue != 0 || screen_effect.tone.gray != 0) {
		// Tone is applied during sprite drawing via SetTone
		// For full-screen tone, we'd need a post-process pass
	}

	if (screen_effect.flash_time_left > 0) {
		Color flash_color = Flash::MakeColor(
			screen_effect.flash_color.red,
			screen_effect.flash_color.green,
			screen_effect.flash_color.blue,
			screen_effect.flash_current_level);
		if (flash_color.alpha > 0) {
			dst.FillRect(Rect{0, 0, dst.GetWidth(), dst.GetHeight()}, flash_color);
		}
	}
}

void FrameBuffer::WriteString(std::vector<uint8_t>& buffer, const std::string& str) {
	uint32_t len = static_cast<uint32_t>(str.size());
	buffer.insert(buffer.end(),
		reinterpret_cast<const uint8_t*>(&len),
		reinterpret_cast<const uint8_t*>(&len) + 4);
	if (len > 0) {
		buffer.insert(buffer.end(), str.data(), str.data() + len);
	}
}

std::string FrameBuffer::ReadString(const uint8_t*& ptr, const uint8_t* end) {
	if (ptr + 4 > end) return "";
	uint32_t len;
	std::memcpy(&len, ptr, 4);
	ptr += 4;
	if (ptr + len > end) return "";
	std::string str(reinterpret_cast<const char*>(ptr), len);
	ptr += len;
	return str;
}

void FrameBuffer::WriteTone(std::vector<uint8_t>& buffer, const Tone& tone) {
	buffer.insert(buffer.end(),
		reinterpret_cast<const uint8_t*>(&tone),
		reinterpret_cast<const uint8_t*>(&tone) + sizeof(Tone));
}

Tone FrameBuffer::ReadTone(const uint8_t*& ptr, const uint8_t* end) {
	Tone tone = {};
	if (ptr + sizeof(Tone) <= end) {
		std::memcpy(&tone, ptr, sizeof(Tone));
		ptr += sizeof(Tone);
	}
	return tone;
}

void FrameBuffer::WriteColor(std::vector<uint8_t>& buffer, const Color& color) {
	buffer.insert(buffer.end(),
		reinterpret_cast<const uint8_t*>(&color),
		reinterpret_cast<const uint8_t*>(&color) + sizeof(Color));
}

Color FrameBuffer::ReadColor(const uint8_t*& ptr, const uint8_t* end) {
	Color color = {};
	if (ptr + sizeof(Color) <= end) {
		std::memcpy(&color, ptr, sizeof(Color));
		ptr += sizeof(Color);
	}
	return color;
}

void FrameBuffer::WriteRect(std::vector<uint8_t>& buffer, const Rect& rect) {
	buffer.insert(buffer.end(),
		reinterpret_cast<const uint8_t*>(&rect),
		reinterpret_cast<const uint8_t*>(&rect) + sizeof(Rect));
}

Rect FrameBuffer::ReadRect(const uint8_t*& ptr, const uint8_t* end) {
	Rect rect = {};
	if (ptr + sizeof(Rect) <= end) {
		std::memcpy(&rect, ptr, sizeof(Rect));
		ptr += sizeof(Rect);
	}
	return rect;
}