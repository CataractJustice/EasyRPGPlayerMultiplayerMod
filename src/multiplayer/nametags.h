#pragma once
#include <string>
#include "sprite.h"
class Game_Character;
namespace Nametags
{
	/** Distance in pixels from a character's feet (GetScreenY) to the bottom of its nametag */
	constexpr int OFFSET_Y = 26;
	/** Extra height per nametag when several characters stand on the same tile */
	constexpr int STACK_HEIGHT = 8;
	/** Frames a nametag takes to fade fully in or out */
	constexpr int FADE_FRAMES = 20;

	void UpdateNametagBitmap(Sprite& nametag_sprite, const std::string& nametag, const std::string& systemname, const Game_Character* character);

	/** True while a screen transition runs or the screen is erased */
	bool IsScreenTransitioning();

	/**
	 * Nametag sprite that is never drawn while the screen transitions. It
	 * vanishes the instant a map starts fading out and is left out of the
	 * transition's screen snapshots, so it can't show up early or at an old
	 * position while the next map fades in.
	 */
	class NametagSprite : public Sprite {
	public:
		void Draw(Bitmap& dst) override;
	};

	/**
	 * Fades a nametag or a character sprite in and out instead of making it
	 * pop. A character that moves more than one tile in a single frame
	 * (appearing, teleporting, receiving its first position) restarts the
	 * fade-in at the new place, so it never visibly jumps across the screen.
	 * Walking over the edge of a looping map is not a teleport and keeps it shown.
	 */
	class Fade {
	public:
		/**
		 * Call once per frame. Returns the opacity factor (0-255).
		 * Stays hidden while a screen transition (e.g. a map fade-in) runs,
		 * and only fades in once the screen is fully shown.
		 */
		int Update(bool visible, int tile_x, int tile_y);
		/** Hide immediately and fade in again later (e.g. on map change) */
		void Reset();
	private:
		int alpha = 0;
		bool has_position = false;
		int last_x = 0;
		int last_y = 0;
	};

	/** Shows the nametag sprite with the character opacity scaled by the fade */
	void ApplyFade(Sprite& nametag_sprite, int fade_alpha, int character_opacity);
}
