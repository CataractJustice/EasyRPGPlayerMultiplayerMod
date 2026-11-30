#pragma once
#include "game_player.h"
#include "game_party.h"
#include "sprite.h"
#include "sprite_character.h"
#include "packets/actorinfopacket.h"
#include "async_handler.h"
#include <map>
#include <set>
#include <queue>
#include <string>
#include <memory>
#include <cstdint>
#include "textbubble.h"
#include "nametags.h"

class MultiplayerCharacter : public Game_PlayerBase
{
private:
    uint64_t id;
	std::string nametag;
	std::string systemname;
	std::queue<std::pair<int, int>> moveQueue;
	int flashR, flashG, flashB, flashP, flashT;
	Game_Actor* actors[ACTOR_SLOTS];
    std::vector<std::unique_ptr<TextBubble>> text_bubbles;

	FileRequestBinding system_request_id;

	void OnSystemGraphicReady(FileRequestResult* result);

	// Older servers announce players with "in map"/"connect" packets that don't
	// say which room they are for, so one for the room we just left could
	// create a character in the new room. Such a player never sends data for our
	// current room: a character from such a packet is only shown once data for
	// the current room has arrived. Newer servers name the room in the packet,
	// those characters start confirmed.
	bool confirmed = false;

public:
	inline void Confirm() { confirmed = true; }
	inline bool IsConfirmed() const { return confirmed; }

	std::unique_ptr<Sprite_Character> sprite;
	std::unique_ptr<Sprite> nametag_sprite;
	Nametags::Fade nametag_fade;
	Nametags::Fade sprite_fade;

	MultiplayerCharacter(uint64_t id);
	~MultiplayerCharacter() override;

	// confirmed: the player is known to be in the current room (see `confirmed`)
	static void MakeCharacter(uint64_t id, bool confirmed = false);

	void MultiplayerMove(int x, int y);

	void UpdateNextMovementAction() override;

	void Update();

	float GetDistanceToPlayer();

	void PlaySound(lcf::rpg::Sound sound);

	void UpdateActor(IActorInfoPacket* packet, int actorIndex);

	inline void SetFlash(int r, int g, int b, int power, int frames) 
	{
		flashR = r;
		flashG = g;
		flashB = b;
		flashP = power;
		flashT = frames;
	}

	void SetSystem(const std::string& systemname);
	inline const std::string& GetSystem() const { return this->systemname; }

	void SetNametag(const std::string& nametag);
	inline const std::string& GetNametag() const { return this->nametag; }

	static void UpdateCharacters();
	static void ClearCharacters();
	static void RemovePlayer(uint64_t id);

	std::unique_ptr<Game_Party>& GetPlayerParty();
	std::set<uint64_t> GetMyCoopParty();
	
	static std::shared_ptr<MultiplayerCharacter> GetPlayer(uint64_t id);
	
	static std::map<uint64_t, std::shared_ptr<MultiplayerCharacter>> characters;

	static std::vector<Game_Actor*> GetAllParties();

	static void OnMapDispose();
	void CreateMessageBubble(const std::string text);
	static int GetPlayerCount();
};
