#pragma once

class Game_Event;

namespace NpcSync {
	void Initialize();
	void MapChanged(int map_id);
	void SetClientId(unsigned int client_id);
	void SetMapOwner(int map_id, unsigned int owner_id);
	void HandleState(int map_id, const unsigned char* data, unsigned int length);
	void Update();
	bool ShouldControlEventMovement(int event_id);
}
