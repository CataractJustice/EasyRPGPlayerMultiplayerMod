#include "sprite_visibility_mask.h"

#include "main_data.h"
#include "game_player.h"
#include "cache.h"
#include "bitmap.h"
#include "player.h"
#include "scene.h"
#include "scene_map.h"
#include "spriteset_map.h"
#include "sprite_character.h"
#include "game_event.h"
#include "npc_sync.h"
#include "tilemap_layer.h"
#include "drawable.h"
#include "drawable_list.h"

namespace {

bool RectsOverlap(const Rect& a, const Rect& b) {
	return a.x < b.x + b.width && a.x + a.width > b.x &&
		a.y < b.y + b.height && a.y + a.height > b.y;
}

} // namespace

std::optional<SpriteVisibilityMask> BuildPlayerSpriteVisibilityMask(bool disable_tile_culling) {
	auto& player = Main_Data::game_player;
	if (!player) {
		return std::nullopt;
	}

	// A tile-based character has no charset frame and therefore no 24x32 sprite.
	const std::string& sprite_name = player->GetSpriteName();
	if (sprite_name.empty()) {
		return std::nullopt;
	}

	BitmapRef charset = Cache::Charset(sprite_name);
	if (!charset) {
		return std::nullopt;
	}

	// Mirror Sprite_Character to find the size of a single frame.
	const Rect chara_rect = Sprite_Character::GetCharacterRect(
			sprite_name, player->GetSpriteIndex(), charset->GetRect());
	const int chara_width = chara_rect.width / 3;
	const int chara_height = chara_rect.height / 4;

	// Terminate early when the player sprite frame is not 24x32.
	if (chara_width != VisibilityMaskWidth || chara_height != VisibilityMaskHeight) {
		return std::nullopt;
	}

	// The map render offset is applied to sprites and tiles at draw time.
	int render_ox = 0;
	int render_oy = 0;
	auto scene_map = std::dynamic_pointer_cast<Scene_Map>(Scene::Find(Scene::SceneType::Map));
	if (scene_map && scene_map->spriteset) {
		render_ox = scene_map->spriteset->GetRenderOx();
		render_oy = scene_map->spriteset->GetRenderOy();
	}

	// Top-left corner of the player sprite on screen. This matches
	// Sprite_Character::Draw (origin at the character's feet) combined with
	// Sprite::BlitScreen (destination = position - origin + render offset).
	const int player_screen_x = player->GetScreenX() - chara_width / 2 + render_ox;
	const int player_screen_y = player->GetScreenY() - chara_height + render_oy;

	SpriteVisibilityMask mask{};

	if (!scene_map) {
		// No map scene: nothing is drawn above the player, so every pixel is visible.
		for (int y = 0; y < VisibilityMaskHeight; ++y) {
			for (int x = 0; x < VisibilityMaskWidth; ++x) {
				const int bit = x + y * VisibilityMaskWidth;
				mask[bit / 8] |= static_cast<uint8_t>(1u << (bit % 8));
			}
		}
		return mask;
	}

	// Nothing outside the player's 24x32 area plus a one-tile margin can occlude it.
	Rect clip(player_screen_x - TILE_SIZE, player_screen_y - TILE_SIZE,
			VisibilityMaskWidth + 2 * TILE_SIZE, VisibilityMaskHeight + 2 * TILE_SIZE);
	if (clip.x < 0) {
		clip.width += clip.x;
		clip.x = 0;
	}
	if (clip.y < 0) {
		clip.height += clip.y;
		clip.y = 0;
	}
	if (clip.x + clip.width > Player::screen_width) {
		clip.width = Player::screen_width - clip.x;
	}
	if (clip.y + clip.height > Player::screen_height) {
		clip.height = Player::screen_height - clip.y;
	}
	if (clip.width <= 0 || clip.height <= 0) {
		// Player is completely off-screen: nothing can occlude it.
		return mask;
	}

	// Reuse one full-screen scratch buffer instead of allocating per call.
	static BitmapRef occluders;
	if (!occluders ||
		occluders->GetWidth() != Player::screen_width ||
		occluders->GetHeight() != Player::screen_height) {
		occluders = Bitmap::Create(Player::screen_width, Player::screen_height, true);
	}
	occluders->ClearRect(clip);

	const Drawable::Z_t player_z = player->GetScreenZ(0, 0);
	const Drawable::Z_t min_z = player_z + 1;
	const Drawable::Z_t max_z = Priority_Weather - 1;

	auto& drawable_list = scene_map->GetDrawableList();
	if (drawable_list.IsDirty()) {
		drawable_list.Sort();
	}

	for (auto* drawable : drawable_list) {
		const Drawable::Z_t z = drawable->GetZ();
		if (z < min_z) {
			continue;
		}
		if (z > max_z) {
			break;
		}
		if (!drawable->IsVisible()) {
			continue;
		}

		if (auto* sprite = dynamic_cast<Sprite_Character*>(drawable)) {
			// Only event sprites are occluders, and only those that have
			// crossed the below/above layer boundary (in either direction) at
			// least once. Vehicles, the local player and multiplayer characters
			// are excluded.
			if (sprite->GetCharacter()->GetType() != Game_Character::Type::Event) {
				continue;
			}
			const auto* event = static_cast<const Game_Event*>(sprite->GetCharacter());
			if (!NpcSync::isEventOccluder(static_cast<uint16_t>(event->GetId()))) {
				continue;
			}

			// Skip sprites that cannot reach the player's neighbourhood.
			const int w = sprite->GetWidth();
			const int h = sprite->GetHeight();
			if (w <= 0 || h <= 0) {
				continue;
			}
			const Rect bounds(
				sprite->GetX() - sprite->GetOx() + sprite->GetRenderOx(),
				sprite->GetY() - sprite->GetOy() + sprite->GetRenderOy(),
				w, h);
			if (!RectsOverlap(bounds, clip)) {
				continue;
			}
			sprite->Draw(*occluders);
		} else if (auto* layer = dynamic_cast<TilemapSubLayer*>(drawable)) {
			// Only tiles touching the clip are drawn/tested.
			if (!disable_tile_culling) {
				layer->DrawClipped(*occluders, clip);
			}
		}
	}

	for (int y = 0; y < VisibilityMaskHeight; ++y) {
		for (int x = 0; x < VisibilityMaskWidth; ++x) {
			const int sx = player_screen_x + x;
			const int sy = player_screen_y + y;

			bool blocked = false;
			if (sx >= 0 && sx < Player::screen_width && sy >= 0 && sy < Player::screen_height) {
				blocked = occluders->GetColorAt(sx, sy).alpha != 0;
			}

			if (!blocked) {
				const int bit = x + y * VisibilityMaskWidth;
				mask[bit / 8] |= static_cast<uint8_t>(1u << (bit % 8));
			}
		}
	}

	return mask;
}