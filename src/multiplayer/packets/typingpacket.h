#pragma once
#include "datapacket.h"

// Whether a player is typing a chat message (see typingbubble.h).
// Only sent to the players on the same map and never stored: it is a short lived
// signal. state 1: typing (repeated while the player keeps typing), 0: stopped.
#pragma pack(push)
#pragma pack(1)
struct ITypingPacket : IDataPacket
{
	unsigned char state;
};

struct OTypingPacket : ODataPacket
{
	unsigned char state;
	explicit OTypingPacket(bool typing)
	{
		this->flags = DataPacketFlag::broadcastForMap;
		this->slot = DataPacketSlot::typing;
		this->state = typing ? 1 : 0;
	}
};
#pragma pack(pop)
