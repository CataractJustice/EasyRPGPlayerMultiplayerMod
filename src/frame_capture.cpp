#include "frame_capture.h"
#include "frame_buffer.h"
#include "spriteset_map.h"
#include "game_player.h"
#include "game_event.h"
#include "game_vehicle.h"
#include "game_screen.h"
#include "game_pictures.h"
#include "game_map.h"
#include "main_data.h"
#include "sprite_character.h"
#include "sprite_picture.h"
#include "sprite_timer.h"
#include "sprite_airshipshadow.h"
#include "multiplayer/multiplayercharacter.h"
#include "multiplayer/settings.h"
#include "cache.h"
#include "async_handler.h"
#include "scene_map.h"
#include "scene.h"
#include "player.h"
#include "output.h"
#include "game_clock.h"
#include <algorithm>

namespace FrameCapture {

std::vector<uint8_t> CreateFrameBuffer(uint32_t frame_number) {
	auto scene_map = std::dynamic_pointer_cast<Scene_Map>(Scene::Find(Scene::SceneType::Map));
	if (!scene_map || !scene_map->spriteset) {
		Output::Warning("[FrameCapture] No active map scene or spriteset");
		return {};
	}

	const Spriteset_Map* spriteset = scene_map->spriteset.get();
	const Game_Player* player = Main_Data::game_player.get();
	Game_Screen* screen = Main_Data::game_screen.get();
	Game_Pictures* pictures = Main_Data::game_pictures.get();

	// Collect events
	std::vector<Game_Event*> events;
	for (auto& ev : Game_Map::GetEvents()) {
		if (ev.IsActive()) {
			events.push_back(&ev);
		}
	}

	// Collect vehicles
	const Game_Vehicle* vehicles[3] = {
		Game_Map::GetVehicle(Game_Vehicle::Boat),
		Game_Map::GetVehicle(Game_Vehicle::Ship),
		Game_Map::GetVehicle(Game_Vehicle::Airship)
	};

	// Collect remote players
	std::vector<std::shared_ptr<MultiplayerCharacter>> remote_players;
	for (auto& [id, chara] : MultiplayerCharacter::characters) {
		if (chara && chara->IsConfirmed()) {
			remote_players.push_back(chara);
		}
	}

	FrameBuffer fb = CaptureFrameBuffer(spriteset, player, events, vehicles,
		screen, pictures, remote_players, frame_number);

	return fb.Serialize();
}

FrameBuffer CaptureFrameBuffer(
		const Spriteset_Map* spriteset,
		const Game_Player* player,
		const std::vector<Game_Event*>& events,
		const Game_Vehicle* vehicles[3],
		Game_Screen* screen,
		Game_Pictures* pictures,
		const std::vector<std::shared_ptr<MultiplayerCharacter>>& remote_players,
		uint32_t frame_number) {

	FrameBuffer fb;
	fb.frame_number = frame_number;
	fb.timestamp = frame_number; // Use frame number as timestamp since Game_Clock::GetFrameTime() doesn't have count()
	fb.map_id = static_cast<uint32_t>(Game_Map::GetMapId());
	fb.chipset_name = std::string(Game_Map::GetChipsetName());
	fb.parallax_name = std::string(Game_Map::Parallax::GetName());

	// Render state from spriteset
	fb.render_state.map_render_ox = spriteset->GetRenderOx();
	fb.render_state.map_render_oy = spriteset->GetRenderOy();
	fb.render_state.map_tiles_x = spriteset->GetMapTilesX();
	fb.render_state.map_tiles_y = spriteset->GetMapTilesY();
	fb.render_state.need_x_clone = spriteset->GetNeedXClone();
	fb.render_state.need_y_clone = spriteset->GetNeedYClone();
	fb.render_state.display_x = Game_Map::GetDisplayX();
	fb.render_state.display_y = Game_Map::GetDisplayY();
	fb.render_state.parallax_x = Game_Map::Parallax::GetX();
	fb.render_state.parallax_y = Game_Map::Parallax::GetY();

	// Screen effects
	const auto& sd = screen->GetSaveData();
	fb.screen_effect.tone = Tone{
		static_cast<int>(sd.tint_current_red * 128 / 100),
		static_cast<int>(sd.tint_current_green * 128 / 100),
		static_cast<int>(sd.tint_current_blue * 128 / 100),
		static_cast<int>(sd.tint_current_sat * 128 / 100)
	};
	fb.screen_effect.flash_color = screen->GetFlashColor();
	fb.screen_effect.flash_time_left = sd.flash_time_left;
	fb.screen_effect.flash_current_level = sd.flash_current_level;
	fb.screen_effect.flash_continuous = sd.flash_continuous;
	fb.screen_effect.shake_strength = sd.shake_strength;
	fb.screen_effect.shake_speed = sd.shake_speed;
	fb.screen_effect.shake_time_left = sd.shake_time_left;
	fb.screen_effect.shake_position = sd.shake_position;
	fb.screen_effect.shake_continuous = sd.shake_continuous;
	fb.screen_effect.weather_type = sd.weather;
	fb.screen_effect.weather_strength = sd.weather_strength;

	// Tilemap layers
	fb.tilemap_lower.ox = Game_Map::GetDisplayX() / (SCREEN_TILE_SIZE / TILE_SIZE);
	fb.tilemap_lower.oy = Game_Map::GetDisplayY() / (SCREEN_TILE_SIZE / TILE_SIZE);
	fb.tilemap_lower.render_ox = spriteset->GetRenderOx();
	fb.tilemap_lower.render_oy = spriteset->GetRenderOy();
	fb.tilemap_lower.z = Priority_TilesetBelow;
	fb.tilemap_lower.visible = true;
	fb.tilemap_lower.fast_blit = false;
	fb.tilemap_lower.tone = screen->GetTone();

	fb.tilemap_upper.ox = fb.tilemap_lower.ox;
	fb.tilemap_upper.oy = fb.tilemap_lower.oy;
	fb.tilemap_upper.render_ox = fb.tilemap_lower.render_ox;
	fb.tilemap_upper.render_oy = fb.tilemap_lower.render_oy;
	fb.tilemap_upper.z = Priority_TilesetAbove;
	fb.tilemap_upper.visible = true;
	fb.tilemap_upper.fast_blit = false;
	fb.tilemap_upper.tone = screen->GetTone();

	// Map tile data (for cross-map rendering)
	fb.map_tiles_x = Game_Map::GetTilesX();
	fb.map_tiles_y = Game_Map::GetTilesY();
	fb.map_data_down = Game_Map::GetMapDataDown();
	fb.map_data_up = Game_Map::GetMapDataUp();
	fb.map_passable_down = Game_Map::GetPassagesDown();
	fb.map_passable_up = Game_Map::GetPassagesUp();

	// Panorama
	fb.panorama.ox = Game_Map::Parallax::GetX();
	fb.panorama.oy = Game_Map::Parallax::GetY();
	fb.panorama.render_ox = 0;
	fb.panorama.render_oy = 0;
	fb.panorama.z = Priority_Background;
	fb.panorama.visible = !fb.parallax_name.empty();
	fb.panorama.bitmap_name = fb.parallax_name;

	// Helper lambda to capture sprite state
	auto capture_sprite = [&](const Sprite_Character* sprite, const Game_Character* character) {
		if (!sprite || !sprite->IsVisible() || !character->IsVisible()) return;

		FrameBufferSprite fbs;
		fbs.x = sprite->GetX();
		fbs.y = sprite->GetY();
		fbs.ox = sprite->GetOx();
		fbs.oy = sprite->GetOy();
		fbs.render_ox = sprite->GetRenderOx();
		fbs.render_oy = sprite->GetRenderOy();
		fbs.src_rect = sprite->GetSrcRect();
		fbs.sprite_rect = sprite->GetSpriteRect();
		fbs.zoom_x = sprite->GetZoomX();
		fbs.zoom_y = sprite->GetZoomY();
		fbs.angle = sprite->GetAngle();
		fbs.flip_x = sprite->GetFlipX();
		fbs.flip_y = sprite->GetFlipY();
		fbs.bush_depth = sprite->GetBushDepth();
		fbs.opacity_top = sprite->GetOpacity(0);
		fbs.opacity_bottom = sprite->GetOpacity(1);
		fbs.blend_type = sprite->GetBlendType();
		fbs.blend_color = sprite->GetBlendColor();
		fbs.tone = sprite->GetTone();
		fbs.flash_effect = sprite->GetFlashEffect();
		fbs.waver_depth = sprite->GetWaverDepth();
		fbs.waver_phase = sprite->GetWaverPhase();
		fbs.z = sprite->GetZ();
		fbs.visible = sprite->IsVisible();
		fbs.dirty = sprite->GetDirty();

		// Get bitmap name from character
		if (character->GetSpriteName().empty()) {
			// Tile-based character - uses chipset tile
			fbs.is_tile_character = true;
			fbs.resource_type = FrameBufferSprite::ResourceType::Tile;
			fbs.tile_id = character->GetTileId();
			fbs.bitmap_name = Game_Map::GetChipsetName();
		} else {
			fbs.is_tile_character = false;
			fbs.resource_type = FrameBufferSprite::ResourceType::Charset;
			fbs.tile_id = 0;
			fbs.bitmap_name = character->GetSpriteName();
		}

		fb.sprites.push_back(fbs);
	};

	// Capture all character sprites from spriteset
	for (const auto& char_sprite : spriteset->GetCharacterSprites()) {
		if (char_sprite && char_sprite->GetCharacter()) {
			capture_sprite(char_sprite.get(), char_sprite->GetCharacter());
		}
	}

	// Capture airship shadows
	for (const auto& shadow : spriteset->GetAirshipShadows()) {
		if (shadow && shadow->IsVisible()) {
			FrameBufferSprite fbs;
			fbs.x = shadow->GetX();
			fbs.y = shadow->GetY();
			fbs.ox = shadow->GetOx();
			fbs.oy = shadow->GetOy();
			fbs.render_ox = shadow->GetRenderOx();
			fbs.render_oy = shadow->GetRenderOy();
			fbs.src_rect = shadow->GetSrcRect();
			fbs.sprite_rect = shadow->GetSpriteRect();
			fbs.zoom_x = shadow->GetZoomX();
			fbs.zoom_y = shadow->GetZoomY();
			fbs.angle = shadow->GetAngle();
			fbs.flip_x = shadow->GetFlipX();
			fbs.flip_y = shadow->GetFlipY();
			fbs.bush_depth = 0;
			fbs.opacity_top = shadow->GetOpacity(0);
			fbs.opacity_bottom = shadow->GetOpacity(1);
			fbs.blend_type = shadow->GetBlendType();
			fbs.blend_color = shadow->GetBlendColor();
			fbs.tone = shadow->GetTone();
			fbs.flash_effect = shadow->GetFlashEffect();
			fbs.waver_depth = shadow->GetWaverDepth();
			fbs.waver_phase = shadow->GetWaverPhase();
			fbs.z = shadow->GetZ();
			fbs.visible = shadow->IsVisible();
			fbs.dirty = shadow->GetDirty();
			fbs.bitmap_name = "AirshipShadow";
			fbs.resource_type = FrameBufferSprite::ResourceType::AirshipShadow;
			fb.sprites.push_back(fbs);
		}
	}

	// Capture timer sprites
	if (spriteset->GetTimer1() && spriteset->GetTimer1()->IsVisible()) {
		FrameBufferSprite fbs;
		auto* spr = spriteset->GetTimer1();
		fbs.x = spr->GetX();
		fbs.y = spr->GetY();
		fbs.ox = spr->GetOx();
		fbs.oy = spr->GetOy();
		fbs.render_ox = spr->GetRenderOx();
		fbs.render_oy = spr->GetRenderOy();
		fbs.src_rect = spr->GetSrcRect();
		fbs.sprite_rect = spr->GetSpriteRect();
		fbs.zoom_x = spr->GetZoomX();
		fbs.zoom_y = spr->GetZoomY();
		fbs.angle = spr->GetAngle();
		fbs.flip_x = spr->GetFlipX();
		fbs.flip_y = spr->GetFlipY();
		fbs.bush_depth = 0;
		fbs.opacity_top = spr->GetOpacity(0);
		fbs.opacity_bottom = spr->GetOpacity(1);
		fbs.blend_type = spr->GetBlendType();
		fbs.blend_color = spr->GetBlendColor();
		fbs.tone = spr->GetTone();
		fbs.flash_effect = spr->GetFlashEffect();
		fbs.waver_depth = spr->GetWaverDepth();
		fbs.waver_phase = spr->GetWaverPhase();
		fbs.z = spr->GetZ();
		fbs.visible = spr->IsVisible();
		fbs.dirty = spr->GetDirty();
		fbs.bitmap_name = "Timer";
		fbs.resource_type = FrameBufferSprite::ResourceType::Timer;
		fb.sprites.push_back(fbs);
	}
	if (spriteset->GetTimer2() && spriteset->GetTimer2()->IsVisible()) {
		FrameBufferSprite fbs;
		auto* spr = spriteset->GetTimer2();
		fbs.x = spr->GetX();
		fbs.y = spr->GetY();
		fbs.ox = spr->GetOx();
		fbs.oy = spr->GetOy();
		fbs.render_ox = spr->GetRenderOx();
		fbs.render_oy = spr->GetRenderOy();
		fbs.src_rect = spr->GetSrcRect();
		fbs.sprite_rect = spr->GetSpriteRect();
		fbs.zoom_x = spr->GetZoomX();
		fbs.zoom_y = spr->GetZoomY();
		fbs.angle = spr->GetAngle();
		fbs.flip_x = spr->GetFlipX();
		fbs.flip_y = spr->GetFlipY();
		fbs.bush_depth = 0;
		fbs.opacity_top = spr->GetOpacity(0);
		fbs.opacity_bottom = spr->GetOpacity(1);
		fbs.blend_type = spr->GetBlendType();
		fbs.blend_color = spr->GetBlendColor();
		fbs.tone = spr->GetTone();
		fbs.flash_effect = spr->GetFlashEffect();
		fbs.waver_depth = spr->GetWaverDepth();
		fbs.waver_phase = spr->GetWaverPhase();
		fbs.z = spr->GetZ();
		fbs.visible = spr->IsVisible();
		fbs.dirty = spr->GetDirty();
		fbs.bitmap_name = "Timer";
		fbs.resource_type = FrameBufferSprite::ResourceType::Timer;
		fb.sprites.push_back(fbs);
	}

	// Capture screen sprite (weather, etc.)
	if (spriteset->GetScreenSprite() && spriteset->GetScreenSprite()->IsVisible()) {
		FrameBufferSprite fbs;
		auto* spr = spriteset->GetScreenSprite();
		fbs.x = spr->GetRenderOx(); // Screen uses render offsets for position
		fbs.y = spr->GetRenderOy();
		fbs.ox = spr->GetRenderOx();
		fbs.oy = spr->GetRenderOy();
		fbs.render_ox = spr->GetRenderOx();
		fbs.render_oy = spr->GetRenderOy();
		fbs.src_rect = Rect();
		fbs.sprite_rect = Rect();
		fbs.zoom_x = 1.0;
		fbs.zoom_y = 1.0;
		fbs.angle = 0.0;
		fbs.flip_x = false;
		fbs.flip_y = false;
		fbs.bush_depth = 0;
		fbs.opacity_top = 255;
		fbs.opacity_bottom = 128;
		fbs.blend_type = 0;
		fbs.blend_color = Color();
		fbs.tone = Tone();
		fbs.flash_effect = Color();
		fbs.waver_depth = 0;
		fbs.waver_phase = 0.0;
		fbs.z = spr->GetZ();
		fbs.visible = spr->IsVisible();
		fbs.dirty = false;
		fbs.bitmap_name = "Screen";
		fbs.resource_type = FrameBufferSprite::ResourceType::Screen;
		fb.sprites.push_back(fbs);
	}

	// Capture frame sprite (RPG2k3)
	if (spriteset->GetFrameSprite() && spriteset->GetFrameSprite()->IsVisible()) {
		FrameBufferSprite fbs;
		auto* spr = spriteset->GetFrameSprite();
		fbs.x = spr->GetRenderOx(); // Frame uses render offsets for position
		fbs.y = spr->GetRenderOy();
		fbs.ox = spr->GetRenderOx();
		fbs.oy = spr->GetRenderOy();
		fbs.render_ox = spr->GetRenderOx();
		fbs.render_oy = spr->GetRenderOy();
		fbs.src_rect = Rect();
		fbs.sprite_rect = Rect();
		fbs.zoom_x = 1.0;
		fbs.zoom_y = 1.0;
		fbs.angle = 0.0;
		fbs.flip_x = false;
		fbs.flip_y = false;
		fbs.bush_depth = 0;
		fbs.opacity_top = 255;
		fbs.opacity_bottom = 128;
		fbs.blend_type = 0;
		fbs.blend_color = Color();
		fbs.tone = Tone();
		fbs.flash_effect = Color();
		fbs.waver_depth = 0;
		fbs.waver_phase = 0.0;
		fbs.z = spr->GetZ();
		fbs.visible = spr->IsVisible();
		fbs.dirty = false;
		fbs.bitmap_name = "Frame";
		fbs.resource_type = FrameBufferSprite::ResourceType::Frame;
		fb.sprites.push_back(fbs);
	}

	// Capture pictures from Game_Pictures
	for (size_t i = 1; i <= static_cast<size_t>(Game_Pictures::GetDefaultNumberOfPictures()); ++i) {
		Game_Pictures::Picture* pic = pictures->GetPicturePtr(static_cast<int>(i));
		if (pic && !pic->data.name.empty()) {
			// Find the sprite for this picture
			auto scene_map = std::dynamic_pointer_cast<Scene_Map>(Scene::Find(Scene::SceneType::Map));
			if (scene_map) {
				DrawableList& dl = scene_map->GetDrawableList();
				for (auto* drawable : dl) {
					if (auto* spr_pic = dynamic_cast<Sprite_Picture*>(drawable)) {
						if (spr_pic->GetPictureId() == static_cast<int>(i) && spr_pic->IsVisible()) {
							FrameBufferSprite fbs;
							fbs.x = spr_pic->GetX();
							fbs.y = spr_pic->GetY();
							fbs.ox = spr_pic->GetOx();
							fbs.oy = spr_pic->GetOy();
							fbs.render_ox = spr_pic->GetRenderOx();
							fbs.render_oy = spr_pic->GetRenderOy();
							fbs.src_rect = spr_pic->GetSrcRect();
							fbs.sprite_rect = spr_pic->GetSpriteRect();
							fbs.zoom_x = spr_pic->GetZoomX();
							fbs.zoom_y = spr_pic->GetZoomY();
							fbs.angle = spr_pic->GetAngle();
							fbs.flip_x = spr_pic->GetFlipX();
							fbs.flip_y = spr_pic->GetFlipY();
							fbs.bush_depth = 0;
							fbs.opacity_top = spr_pic->GetOpacity(0);
							fbs.opacity_bottom = spr_pic->GetOpacity(1);
							fbs.blend_type = spr_pic->GetBlendType();
							fbs.blend_color = spr_pic->GetBlendColor();
							fbs.tone = spr_pic->GetTone();
							fbs.flash_effect = spr_pic->GetFlashEffect();
							fbs.waver_depth = spr_pic->GetWaverDepth();
							fbs.waver_phase = spr_pic->GetWaverPhase();
							fbs.z = spr_pic->GetZ();
							fbs.visible = spr_pic->IsVisible();
							fbs.dirty = spr_pic->GetDirty();
							fbs.bitmap_name = pic->data.name;
							fbs.resource_type = FrameBufferSprite::ResourceType::Picture;
							fb.sprites.push_back(fbs);
							break;
						}
					}
				}
			}
		}
	}

	// Capture remote players (MultiplayerCharacters)
	for (const auto& mp_char : remote_players) {
		if (mp_char && mp_char->sprite && mp_char->sprite->IsVisible()) {
			capture_sprite(mp_char->sprite.get(), mp_char.get());
			// Also capture nametag if it should be displayed (matching MultiplayerCharacter::Update logic)
			if (Settings::drawOtherNametags && mp_char->nametag_sprite && mp_char->IsConfirmed() && mp_char->IsVisible() && !mp_char->GetNametag().empty()) {
				FrameBufferSprite fbs;
				auto* spr = mp_char->nametag_sprite.get();
				fbs.x = spr->GetX();
				fbs.y = spr->GetY();
				fbs.ox = spr->GetOx();
				fbs.oy = spr->GetOy();
				fbs.render_ox = spr->GetRenderOx();
				fbs.render_oy = spr->GetRenderOy();
				fbs.src_rect = spr->GetSrcRect();
				fbs.sprite_rect = spr->GetSpriteRect();
				fbs.zoom_x = spr->GetZoomX();
				fbs.zoom_y = spr->GetZoomY();
				fbs.angle = spr->GetAngle();
				fbs.flip_x = spr->GetFlipX();
				fbs.flip_y = spr->GetFlipY();
				fbs.bush_depth = 0;
				fbs.opacity_top = spr->GetOpacity(0);
				fbs.opacity_bottom = spr->GetOpacity(1);
				fbs.blend_type = spr->GetBlendType();
				fbs.blend_color = spr->GetBlendColor();
				fbs.tone = spr->GetTone();
				fbs.flash_effect = spr->GetFlashEffect();
				fbs.waver_depth = spr->GetWaverDepth();
				fbs.waver_phase = spr->GetWaverPhase();
				fbs.z = spr->GetZ();
				// Use visible=true since we know it should be displayed
				fbs.visible = true;
				fbs.dirty = spr->GetDirty();
				// Store the nametag text and system name for rendering
				fbs.nametag_text = mp_char->GetNametag();
				fbs.system_name = mp_char->GetSystem();
				fbs.resource_type = FrameBufferSprite::ResourceType::Nametag;
				Output::Debug("[FrameCapture] Captured nametag: text='{}', system='{}', z={}, x={}, y={}, visible={}",
					fbs.nametag_text, fbs.system_name, fbs.z, fbs.x, fbs.y, fbs.visible);
				fb.sprites.push_back(fbs);
			}
		}
	}
	return fb;
}

bool DrawFrameFromBuffer(const std::vector<uint8_t>& buffer, Bitmap& dst) {
	if (buffer.empty()) return false;
	FrameBuffer fb = FrameBuffer::Deserialize(buffer);
	return DrawFrameFromBuffer(fb, dst);
}

bool DrawFrameFromBuffer(const FrameBuffer& buffer, Bitmap& dst) {
	buffer.DrawToBitmap(dst);
	return true;
}

// Base64 encoding helper
static const char* base64_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static std::string base64_encode(const std::string& input) {
	std::string output;
	output.reserve((input.size() + 2) / 3 * 4);
	
	for (size_t i = 0; i < input.size(); i += 3) {
		uint32_t triplet = (static_cast<uint8_t>(input[i]) << 16);
		if (i + 1 < input.size()) triplet |= (static_cast<uint8_t>(input[i + 1]) << 8);
		if (i + 2 < input.size()) triplet |= static_cast<uint8_t>(input[i + 2]);
		
		output.push_back(base64_chars[(triplet >> 18) & 0x3F]);
		output.push_back(base64_chars[(triplet >> 12) & 0x3F]);
		output.push_back(i + 1 < input.size() ? base64_chars[(triplet >> 6) & 0x3F] : '=');
		output.push_back(i + 2 < input.size() ? base64_chars[triplet & 0x3F] : '=');
	}
	
	return output;
}

static std::string base64_encode(const std::vector<uint8_t>& input) {
	std::string output;
	output.reserve((input.size() + 2) / 3 * 4);
	
	for (size_t i = 0; i < input.size(); i += 3) {
		uint32_t triplet = (input[i] << 16);
		if (i + 1 < input.size()) triplet |= (input[i + 1] << 8);
		if (i + 2 < input.size()) triplet |= input[i + 2];
		
		output.push_back(base64_chars[(triplet >> 18) & 0x3F]);
		output.push_back(base64_chars[(triplet >> 12) & 0x3F]);
		output.push_back(i + 1 < input.size() ? base64_chars[(triplet >> 6) & 0x3F] : '=');
		output.push_back(i + 2 < input.size() ? base64_chars[triplet & 0x3F] : '=');
	}
	
	return output;
}

std::string TestFrameCaptureSerializeDeserializeRender() {
	uint32_t frame_number = 0;
	auto scene_map = std::dynamic_pointer_cast<Scene_Map>(Scene::Find(Scene::SceneType::Map));
	if (!scene_map || !scene_map->spriteset) {
		Output::Warning("[FrameCaptureTest] No active map scene or spriteset");
		return {};
	}

	auto buffer = CreateFrameBuffer(frame_number);
	if (buffer.empty()) {
		Output::Warning("[FrameCaptureTest] CreateFrameBuffer returned empty buffer");
		return {};
	}

	FrameBuffer fb = FrameBuffer::Deserialize(buffer);
	if (fb.sprites.empty() && fb.map_data_down.empty() && fb.map_data_up.empty() && fb.panorama.bitmap_name.empty()) {
		Output::Warning("[FrameCaptureTest] Deserialized frame buffer appears empty");
		return {};
	}

	// Use actual screen dimensions (default 320x240) so tilemap rendering works correctly
	Bitmap dst(Player::screen_width, Player::screen_height, true);
	if (!DrawFrameFromBuffer(fb, dst)) {
		Output::Warning("[FrameCaptureTest] DrawFrameFromBuffer failed");
		return {};
	}

	std::ostringstream os;
	if (!dst.WritePNG(os)) {
		Output::Warning("[FrameCaptureTest] WritePNG failed");
		return {};
	}

	std::string png_data = os.str();
	return base64_encode(png_data);
}

// Test function: captures frame and returns raw serialized frame buffer as binary vector
std::vector<uint8_t> TestFrameCaptureRawBuffer() {
	uint32_t frame_number = 0;
	auto scene_map = std::dynamic_pointer_cast<Scene_Map>(Scene::Find(Scene::SceneType::Map));
	if (!scene_map || !scene_map->spriteset) {
		Output::Warning("[FrameCaptureTest] No active map scene or spriteset");
		return {};
	}

	auto buffer = CreateFrameBuffer(frame_number);
	if (buffer.empty()) {
		Output::Warning("[FrameCaptureTest] CreateFrameBuffer returned empty buffer");
		return {};
	}

	return buffer;
}

int EnsureFrameBufferResources(const std::vector<uint8_t>& buffer) {
	if (buffer.empty()) {
		return 0;
	}

	FrameBuffer fb = FrameBuffer::Deserialize(buffer);
	const auto requests = fb.GetResourceRequests();

	int pending = 0;
	for (const auto& req : requests) {
		const std::string& folder = req.first;
		const std::string& file = req.second;

		FileRequestAsync* request = AsyncHandler::RequestFile(folder, file);
		if (request->IsReady()) {
			// Already downloaded (or previously failed) - nothing to wait for.
			continue;
		}

		// Mark as graphic so the normal map transition logic doesn't block on it,
		// then start the (possibly async) download.
		request->SetGraphicFile(true);
		request->Start();

		if (!request->IsReady()) {
			++pending;
		}
	}

	return pending;
}

// Renders a frame buffer from binary data to PNG, returns base64 encoded PNG string
std::string RenderFrameBufferFromBinary(const std::vector<uint8_t>& buffer) {
	if (buffer.size() == 0) {
		Output::Warning("[FrameCapture] Empty buffer provided to RenderFrameBufferFromBinary");
		return {};
	}
	FrameBuffer fb = FrameBuffer::Deserialize(buffer);
	if (fb.sprites.empty() && fb.map_data_down.empty() && fb.map_data_up.empty() && fb.panorama.bitmap_name.empty()) {
		Output::Warning("[FrameCapture] Deserialized frame buffer appears empty");
		return {};
	}

	// Drop any cached placeholder (e.g. checkerboard) bitmaps for the resources
	// referenced by this buffer so they are re-read from the (now downloaded)
	// game filesystem instead of rendering a stale missing-graphic placeholder.
	{
		const auto requests = fb.GetResourceRequests();
		std::vector<std::string> sections;
		for (const auto& req : requests) {
			const std::string& section = req.first;
			if (std::find(sections.begin(), sections.end(), section) == sections.end()) {
				sections.push_back(section);
			}
		}
		for (const auto& section : sections) {
			Cache::Invalidate(section);
		}
	}

	// Use actual screen dimensions (default 320x240) so tilemap rendering works correctly
	Bitmap dst(Player::screen_width, Player::screen_height, true);
	if (!DrawFrameFromBuffer(fb, dst)) {
		Output::Warning("[FrameCapture] DrawFrameFromBuffer failed");
		return {};
	}

	std::ostringstream os;
	if (!dst.WritePNG(os)) {
		Output::Warning("[FrameCapture] WritePNG failed");
		return {};
	}

	std::string png_data = os.str();
	return base64_encode(png_data);
}

} // namespace FrameCapture

#ifdef __EMSCRIPTEN__
#include <emscripten/bind.h>

std::vector<uint8_t> CreateFrameBufferForJS() {
	return FrameCapture::CreateFrameBuffer(0);
}

std::string RenderFrameBufferFromBinaryForJS(const std::vector<uint8_t> data) {
	return FrameCapture::RenderFrameBufferFromBinary(data);
}

int EnsureFrameBufferResourcesForJS(const std::vector<uint8_t> data) {
	return FrameCapture::EnsureFrameBufferResources(data);
}

EMSCRIPTEN_BINDINGS(frame_capture_module) {
	emscripten::register_vector<uint8_t>("Uint8Array");
	emscripten::function("createFrameBuffer", &CreateFrameBufferForJS);
	emscripten::function("renderFrameBufferFromBinary", &RenderFrameBufferFromBinaryForJS);
	emscripten::function("ensureFrameBufferResources", &EnsureFrameBufferResourcesForJS);
}
#endif