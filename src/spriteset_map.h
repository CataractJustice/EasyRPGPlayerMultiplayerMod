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

#ifndef EP_SPRITESET_MAP_H
#define EP_SPRITESET_MAP_H

// Headers
#include <string>
#include "async_handler.h"
#include "frame.h"
#include "plane.h"
#include "screen.h"
#include "sprite_airshipshadow.h"
#include "sprite_character.h"
#include "sprite_timer.h"
#include "system.h"
#include "tilemap.h"

class Game_Character;
class FileRequestAsync;
class DrawableList;
struct FileRequestResult;

/**
 * Spriteset_Map class.
 */
class Spriteset_Map {
public:
	Spriteset_Map();

	void Refresh();

	void Update();

	/**
	 * Notifies that the map's chipset has changed.
	 */
	void ChipsetUpdated();

	/**
	 * Notifies that the map's parallax has changed.
	 */
	void ParallaxUpdated();

	/**
	 * Notifies that the System graphic has changed.
	 */
	void SystemGraphicUpdated();

	/**
	 * Substitutes tile in lower layer.
	 */
	void SubstituteDown(int old_id, int new_id);

	/**
	 * Substitutes tile in upper layer.
	 */
	void SubstituteUp(int old_id, int new_id);

	/**
	 * Replaces a single tile in lower layer at the given coordinates.
	 */
	void ReplaceDownAt(int x, int y, int tile_index, bool disable_autotile);

	/**
	 * Replaces a single tile in upper layer at the given coordinates.
	 */
	void ReplaceUpAt(int x, int y, int tile_index);

	/**
	 * @return true if we should clear the screen before drawing the map
	 */
	bool RequireClear(DrawableList& drawable_list);

	/**
	 * Determines the map render offset when Fake Resolution is used and sets the viewport of the screen for cropping.
	 */
	void CalculateMapRenderOffset();

	/**
	 * Determines the panorama offset when Fake Resolution is used.
	 */
	void CalculatePanoramaRenderOffset();

	/** @return x offset for the rendering of the tilemap and events */
	int GetRenderOx() const;

	/** @return y offset for the rendering of the tilemap and events */
	int GetRenderOy() const;

	/** @return whether horizontal map looping requires x clones */
	bool GetNeedXClone() const;

	/** @return whether vertical map looping requires y clones */
	bool GetNeedYClone() const;

	/** @return map width in pixels */
	int GetMapTilesX() const;

	/** @return map height in pixels */
	int GetMapTilesY() const;

	/** @return reference to tilemap */
	Tilemap* GetTilemap() const;

	/** @return reference to panorama plane */
	Plane* GetPanoramaPlane() const;

	/** @return reference to screen sprite */
	Screen* GetScreenSprite() const;

	/** @return reference to frame sprite (RPG2k3) */
	Frame* GetFrameSprite() const;

	/** @return timer1 sprite */
	Sprite_Timer* GetTimer1() const;

	/** @return timer2 sprite */
	Sprite_Timer* GetTimer2() const;

	/** @return character sprites */
	const std::vector<std::unique_ptr<Sprite_Character>>& GetCharacterSprites() const;

	/** @return airship shadow sprites */
	const std::vector<std::unique_ptr<Sprite_AirshipShadow>>& GetAirshipShadows() const;

protected:
	std::unique_ptr<Tilemap> tilemap;
	std::unique_ptr<Plane> panorama;
	std::string panorama_name;
	std::vector<std::unique_ptr<Sprite_Character>> character_sprites;
	std::vector<std::unique_ptr<Sprite_AirshipShadow>> airship_shadows;
	std::unique_ptr<Sprite_Timer> timer1;
	std::unique_ptr<Sprite_Timer> timer2;
	std::unique_ptr<Screen> screen;
	std::unique_ptr<Frame> frame;

	void CreateSprite(Game_Character* character, bool create_x_clone, bool create_y_clone);
	void CreateAirshipShadowSprite(bool create_x_clone, bool create_y_clone);

	void OnTilemapSpriteReady(FileRequestResult*);
	void OnPanoramaSpriteReady(FileRequestResult* result);

	FileRequestBinding panorama_request_id;
	FileRequestBinding tilemap_request_id;

	bool need_x_clone = false;
	bool need_y_clone = false;

	int map_render_ox = 0;
	int map_render_oy = 0;
	int map_tiles_x = 0;
	int map_tiles_y = 0;

	bool vehicle_loaded[3] = {};

	Tone last_tone;
};

inline int Spriteset_Map::GetRenderOx() const {
	return map_render_ox;
}

inline int Spriteset_Map::GetRenderOy() const {
	return map_render_oy;
}

inline bool Spriteset_Map::GetNeedXClone() const {
	return need_x_clone;
}

inline bool Spriteset_Map::GetNeedYClone() const {
	return need_y_clone;
}

inline int Spriteset_Map::GetMapTilesX() const {
	return map_tiles_x;
}

inline int Spriteset_Map::GetMapTilesY() const {
	return map_tiles_y;
}

inline Tilemap* Spriteset_Map::GetTilemap() const {
	return tilemap.get();
}

inline Plane* Spriteset_Map::GetPanoramaPlane() const {
	return panorama.get();
}

inline Screen* Spriteset_Map::GetScreenSprite() const {
	return screen.get();
}

inline Frame* Spriteset_Map::GetFrameSprite() const {
	return frame.get();
}

inline Sprite_Timer* Spriteset_Map::GetTimer1() const {
	return timer1.get();
}

inline Sprite_Timer* Spriteset_Map::GetTimer2() const {
	return timer2.get();
}

inline const std::vector<std::unique_ptr<Sprite_Character>>& Spriteset_Map::GetCharacterSprites() const {
	return character_sprites;
}

inline const std::vector<std::unique_ptr<Sprite_AirshipShadow>>& Spriteset_Map::GetAirshipShadows() const {
	return airship_shadows;
}
#endif
