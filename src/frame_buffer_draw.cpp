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
#include "player.h"
#include <algorithm>
#include <memory>

namespace {

// A frame is drawn the way it was taken: with the screen size of the player that took it, not with
// the size of the screen of whoever opens it. The drawing code below (tilemap, panorama, sprites)
// asks Player::screen_width / screen_height, so those are switched for the time of the drawing.
class ScreenSizeScope {
public:
	ScreenSizeScope(int width, int height) : old_width(Player::screen_width), old_height(Player::screen_height) {
		Player::screen_width = width;
		Player::screen_height = height;
	}
	~ScreenSizeScope() {
		Player::screen_width = old_width;
		Player::screen_height = old_height;
	}
	ScreenSizeScope(const ScreenSizeScope&) = delete;
	ScreenSizeScope& operator=(const ScreenSizeScope&) = delete;

private:
	int old_width;
	int old_height;
};

// A sprite is never scaled to more than this many pixels per side, whatever the buffer says
constexpr double MaxScaledSize = 4096.0;

double LimitZoom(double zoom, int source_size) {
	if (source_size > 0 && zoom * source_size > MaxScaledSize) {
		return MaxScaledSize / source_size;
	}
	return zoom;
}

} // namespace

void FrameBuffer::DrawToBitmap(Bitmap& dst) const {
	// Clear the destination
	dst.Clear();

	// Nothing that failed the checks in Deserialize is ever drawn
	if (!valid) {
		return;
	}

	ScreenSizeScope screen_size_scope(screen_width, screen_height);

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

	// Prepare tilemap layers if visible. They only know the tile window of the buffer, so they are
	// not tied to the map the viewer is standing on: no looping, and the substitutions come from
	// the buffer too.
	BitmapRef chipset = nullptr;
	auto make_layer = [&](int layer_index, const FrameBufferTilemapLayer& state, const std::vector<short>& data,
			const std::vector<unsigned char>& passable, const std::vector<unsigned char>& substitution) {
		auto layer = std::make_unique<TilemapLayer>(layer_index);
		layer->SetChipset(chipset);
		layer->SetOx(state.ox + shake_x);
		layer->SetOy(state.oy);
		layer->SetRenderOx(state.render_ox);
		layer->SetRenderOy(state.render_oy);
		layer->SetTone(state.tone);
		layer->SetFastBlit(state.fast_blit);
		layer->SetWidth(tiles.width);
		layer->SetHeight(tiles.height);
		layer->SetLoopOverride(false, false);
		layer->SetSubstitutions(substitution);
		layer->SetMapData(data);
		layer->SetPassable(passable);
		return layer;
	};

	std::unique_ptr<TilemapLayer> tilemap_lower_layer;
	std::unique_ptr<TilemapLayer> tilemap_upper_layer;
	const bool have_tiles = !chipset_name.empty() && tiles.width > 0 && tiles.height > 0;

	if (have_tiles && tilemap_lower.visible && !tiles.down.empty()) {
		chipset = Cache::Chipset(chipset_name);
		if (chipset) {
			tilemap_lower_layer = make_layer(0, tilemap_lower, tiles.down, tiles.passable_down, tiles.substitution_down);
		}
	}

	if (have_tiles && tilemap_upper.visible && !tiles.up.empty()) {
		if (!chipset) {
			chipset = Cache::Chipset(chipset_name);
		}
		if (chipset) {
			tilemap_upper_layer = make_layer(1, tilemap_upper, tiles.up, tiles.passable_up, tiles.substitution_up);
		}
	}

	// Z values for tilemap sub-layers (matching TilemapLayer constructor)
	// z_offset = 56 (64 - 8)
	constexpr Drawable::Z_t z_offset = 56;
	constexpr Drawable::Z_t Priority_TilesetAbove = 50ULL << z_offset;

	// Tilemap sub-layer Z values
	Drawable::Z_t lower_tilebelow_z = tilemap_lower.z; // Priority_TilesetBelow (20 << z_offset)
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

				// For Nametag: use full bitmap rect since we just created it
				Rect src_rect = sp->src_rect;
				Rect sprite_rect = sp->sprite_rect;
				if (sp->resource_type == FrameBufferSprite::ResourceType::Nametag) {
					src_rect = Rect{0, 0, bmp->GetWidth(), bmp->GetHeight()};
					sprite_rect = src_rect;
				}

				// The sprite rect is the part of the bitmap the sprite works on, and the bitmaps of the
				// tone, flash and flip effects are made from it. A sprite that Sprite is given an empty or
				// outside rect for would end up with an effect bitmap of no size (and a division by zero
				// when it is drawn), so it is dropped here. What is left of the rect must show something.
				sprite_rect.Adjust(bmp->GetWidth(), bmp->GetHeight());
				if (sprite_rect.IsEmpty() ||
						sprite_rect.x + sprite_rect.width > bmp->GetWidth() ||
						sprite_rect.y + sprite_rect.height > bmp->GetHeight() ||
						sprite_rect.GetSubRect(src_rect).IsEmpty()) {
					continue;
				}

				Sprite sprite;
				sprite.SetBitmap(bmp);
				sprite.SetSrcRect(src_rect);
				sprite.SetSpriteRect(sprite_rect);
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
				// An empty source rect means the whole bitmap
				const int source_width = src_rect.width > 0 ? std::min(src_rect.width, bmp->GetWidth()) : bmp->GetWidth();
				const int source_height = src_rect.height > 0 ? std::min(src_rect.height, bmp->GetHeight()) : bmp->GetHeight();
				sprite.SetZoomX(LimitZoom(sp->zoom_x, source_width));
				sprite.SetZoomY(LimitZoom(sp->zoom_y, source_height));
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
