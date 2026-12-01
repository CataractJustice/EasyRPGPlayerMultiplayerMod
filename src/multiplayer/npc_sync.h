#pragma once

class Game_Event;

namespace NpcSync {
	void Initialize();
	void MapChanged(int map_id);
	void SetClientId(unsigned int client_id);
	void HandleDataPacket(unsigned char* data, int length);
	void Update();
	bool ShouldControlEventMovement(int event_id);
}
