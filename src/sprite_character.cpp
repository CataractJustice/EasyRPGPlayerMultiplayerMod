/*
 * This file is part of EasyRPG Player.
 *
 * EasyRPG Player is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * EasyRPG Player is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with EasyRPG Player. If not, see <http://www.gnu.org/licenses/>.
 */

// Headers
#include "sprite_character.h"
#include "cache.h"
#include "game_map.h"
#include "bitmap.h"
#include "output.h"
#include "player.h"
#include <cstring>

Sprite_Character::Sprite_Character(Game_Character* character, int x_offset, int y_offset) :
	character(character),
	tile_id(-1),
	character_index(0),
	chara_width(0),
	chara_height(0),
	x_offset(x_offset),
	y_offset(y_offset) {

	Update();
}

void Sprite_Character::Draw(Bitmap &dst) {
	if (UsesCharset()) {
		int row = character->GetFacing();
		auto frame = character->GetAnimFrame();
		if (frame >= lcf::rpg::EventPage::Frame_middle2) frame = lcf::rpg::EventPage::Frame_middle;
		SetSrcRect({frame * chara_width, row * chara_height, chara_width, chara_height});
	}

	SetFlashEffect(character->GetFlashColor());

	SetOpacity(character->GetOpacity() * fade_alpha / 255);

	SetX(character->GetScreenX() + x_offset);
	SetY(character->GetScreenY() + y_offset);

	int bush_split = 4 - character->GetBushDepth();
	SetBushDepth(bush_split > 3 ? 0 : GetHeight() / bush_split);

	if (cull_mask && UsesCharset()) {
		UpdateCullBitmap();
		if (cull_bitmap) {
			// Draw the masked frame in place of the original one, then restore.
			BitmapRef original_bitmap = GetBitmap();
			Rect original_src_rect = GetSrcRect();
			SetBitmap(cull_bitmap);
			Sprite::Draw(dst);
			SetBitmap(original_bitmap);
			SetSrcRect(original_src_rect);
			return;
		}
	}

	Sprite::Draw(dst);
}

void Sprite_Character::SetCullMask(const SpriteVisibilityMask* mask) {
	if (cull_mask == mask) {
		return;
	}
	cull_mask = mask;
	InvalidateCullBitmap();
}

void Sprite_Character::InvalidateCullBitmap() {
	cull_bitmap.reset();
	cull_bitmap_valid = false;
}

void Sprite_Character::UpdateCullBitmap() {
	const Rect frame_rect = GetSrcRect();
	if (!cull_mask ||
		frame_rect.width != VisibilityMaskWidth ||
		frame_rect.height != VisibilityMaskHeight) {
		cull_bitmap.reset();
		cull_bitmap_valid = false;
		return;
	}

	// Reuse the cached masked frame while the source frame is unchanged.
	if (cull_bitmap_valid && cull_bitmap && cull_bitmap_src_rect == frame_rect) {
		return;
	}

	BitmapRef source = GetBitmap();
	if (!source) {
		cull_bitmap.reset();
		cull_bitmap_valid = false;
		return;
	}

	const int w = frame_rect.width;
	const int h = frame_rect.height;

	// Reuse the existing buffer when the frame size is unchanged.
	if (!cull_bitmap || cull_bitmap->GetWidth() != w || cull_bitmap->GetHeight() != h) {
		cull_bitmap = Bitmap::Create(w, h, true);
	}
	cull_bitmap->Clear();

	const int bpp = cull_bitmap->bpp();
	const int m_pitch = cull_bitmap->pitch();
	const int s_pitch = source->pitch();
	void* m_pixels = cull_bitmap->pixels();
	const void* s_pixels = source->pixels();
	const unsigned char* mask = cull_mask->data();

	if (m_pixels && s_pixels && bpp > 0) {
		for (int y = 0; y < h; ++y) {
			for (int x = 0; x < w; ++x) {
				const int bit = x + y * VisibilityMaskWidth;
				if ((mask[bit / 8] >> (bit % 8)) & 1) {
					const char* src = static_cast<const char*>(s_pixels) +
						(frame_rect.y + y) * s_pitch + (frame_rect.x + x) * bpp;
					char* dst = static_cast<char*>(m_pixels) + y * m_pitch + x * bpp;
					memcpy(dst, src, bpp);
				}
			}
		}
	}

	cull_bitmap_src_rect = frame_rect;
	cull_bitmap_valid = true;
}

void Sprite_Character::Update() {
	if (tile_id != character->GetTileId() ||
		character_name != character->GetSpriteName() ||
		character_index != character->GetSpriteIndex() ||
		refresh_bitmap
	) {
		tile_id = character->GetTileId();
		character_name = character->GetSpriteName();
		character_index = character->GetSpriteIndex();
		refresh_bitmap = false;

		if (UsesCharset()) {
			FileRequestAsync* char_request = AsyncHandler::RequestFile("CharSet", character_name);
			char_request->SetGraphicFile(true);
			request_id = char_request->Bind(&Sprite_Character::OnCharSpriteReady, this);
			char_request->Start();
		} else {
			const auto chipset_name = Game_Map::GetChipsetName();
			if (chipset_name.empty()) {
				OnTileSpriteReady(nullptr);
			} else {
				FileRequestAsync *tile_request = AsyncHandler::RequestFile("ChipSet", Game_Map::GetChipsetName());
				tile_request->SetGraphicFile(true);
				request_id = tile_request->Bind(&Sprite_Character::OnTileSpriteReady, this);
				tile_request->Start();
			}
		}
	}

	SetVisible(character->IsVisible());
	SetZ(character->GetScreenZ(x_offset, y_offset));
}

Game_Character* Sprite_Character::GetCharacter() {
	return character;
}

void Sprite_Character::SetCharacter(Game_Character* new_character) {
	character = new_character;
}

bool Sprite_Character::UsesCharset() const {
	return !character_name.empty();
}

void Sprite_Character::OnTileSpriteReady(FileRequestResult*) {
	const auto chipset = Game_Map::GetChipsetName();

	BitmapRef tile;
	if (!chipset.empty()) {
		tile = Cache::Tile(Game_Map::GetChipsetName(), tile_id);
	}
	else {
		tile = Bitmap::Create(16, 16, true);
	}

	SetBitmap(tile);

	SetSrcRect({ 0, 0, TILE_SIZE, TILE_SIZE });
	SetOx(8);
	SetOy(16);

	Update();
}

void Sprite_Character::ChipsetUpdated() {
	if (UsesCharset()) {
		return;
	}
	refresh_bitmap = true;
}

Rect Sprite_Character::GetCharacterRect(std::string_view name, int index, const Rect bitmap_rect) {
	Rect rect;
	rect.width = 24 * (TILE_SIZE / 16) * 3;
	rect.height = 32 * (TILE_SIZE / 16) * 4;

	// Allow large 4x2 spriteset of 3x4 sprites
	// when the character name starts with a $ sign.
	// This is not exactly the VX Ace way because
	// VX Ace uses a single 1x1 spriteset of 3x4 sprites.
	if (!name.empty() && name.front() == '$') {
		if (!Player::HasEasyRpgExtensions()) {
			Output::Debug("Ignoring large charset {}. EasyRPG Extension not enabled.", name);
		} else {
			rect.width = bitmap_rect.width * (TILE_SIZE / 16) / 4;
			rect.height = bitmap_rect.height * (TILE_SIZE / 16) / 2;
		}
	}
	rect.x = (index % 4) * rect.width;
	rect.y = (index / 4) * rect.height;
	return rect;
}

void Sprite_Character::OnCharSpriteReady(FileRequestResult*) {
	SetBitmap(Cache::Charset(character_name));
	auto rect = GetCharacterRect(character_name, character_index, GetBitmap()->GetRect());
	chara_width = rect.width / 3;
	chara_height = rect.height / 4;
	SetOx(chara_width / 2);
	SetOy(chara_height);
	SetSpriteRect(rect);

	Update();
}
