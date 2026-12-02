#pragma once
#include "../datapacket.h"
#pragma pack(push, 1)
struct IEventPositionPacket : IDataPacket
{
	unsigned short eventId, x, y;	
};

struct OEventPositionPacket : ODataPacket
{
	unsigned short eventId, x, y;
	OEventPositionPacket(unsigned short eventId, unsigned short x, unsigned short y);
};
#pragma pack(pop)