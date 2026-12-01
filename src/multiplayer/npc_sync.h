#pragma once
#include <cstdint>

class Game_Event;
class Game_Character;

namespace NpcSync {
	void Initialize();
	void MapChanged(int map_id);
	void SetClientId(unsigned int client_id);
	void SetAvailability(bool available);
	void HandleDataPacket(unsigned char* data, int length);
	void Update();
	bool ShouldControlEventMovement(int event_id);
	bool ShouldUseClosestPlayerTarget(int event_id);
	bool IsEventSyncEnabled(int event_id);
	bool ClientWantsEventSync(int event_id, std::uint64_t player_id);
	Game_Character* GetClosestPlayerMovementTarget(
		int event_id, const Game_Character& character, bool& towards);
	Game_Character* GetClosestPlayer(const Game_Character& character);
}
