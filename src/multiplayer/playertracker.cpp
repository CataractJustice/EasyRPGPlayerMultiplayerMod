#include "playertracker.h"
#include <cmath>
#include "cache.h"
#include "text.h"
#include "font.h"
#include "multiplayercharacter.h"
#include "drawable_mgr.h"


BitmapRef PlayerTracker::trackerGraphic;
PlayerTracker::PlayerTracker() : Drawable(Priority_Window, Drawable::Flags::Global) {
	if(!PlayerTracker::trackerGraphic.get()) {
		Rect rect = Font::Default()->GetSize('$s');
		PlayerTracker::trackerGraphic = Bitmap::Create(rect.width, rect.height);
		Text::Draw(*PlayerTracker::trackerGraphic, 0, 0, *Font::Default(), *Cache::SystemOrBlack(), 0, "$s");
	}
	DrawableMgr::Register(this);
}
void PlayerTracker::Draw(Bitmap& dst) {
	for(uint64_t playerId : this->targets) {
		auto target = MultiplayerCharacter::GetPlayer(playerId);

		if(lastPositions.find(playerId) == lastPositions.cend() && target.get() == nullptr) continue;
		std::pair<int, int>& lastPosition = lastPositions[playerId];
		if(target.get()) {
			lastPosition = std::pair<int, int>(target->GetSpriteX(), target->GetSpriteY());
		}
		Rect rect = PlayerTracker::trackerGraphic->GetRect();
		float x = lastPosition.first - Main_Data::game_player->GetSpriteX();
		float y = lastPosition.second - Main_Data::game_player->GetSpriteY();
		float l = std::sqrt(x*x + y*y);
		float r = TILE_SIZE*1.3f;
		float a = M_PI - std::atan2(x, y);
		dst.RotateZoomOpacityBlit(Main_Data::game_player->GetScreenX() + x / l * r, Main_Data::game_player->GetScreenY() + y / l * r - TILE_SIZE, rect.width/2, rect.height/2, *PlayerTracker::trackerGraphic, rect, a, 1, 1, Opacity::Opaque());
	}
}
void PlayerTracker::ResetLastPositions() {
	this->lastPositions.clear();
}
std::unique_ptr<PlayerTracker> trackerRenderer;
