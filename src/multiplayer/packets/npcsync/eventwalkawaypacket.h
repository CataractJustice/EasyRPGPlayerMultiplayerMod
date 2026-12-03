#pragma once
#include "../datapacket.h"

#pragma pack(push)
#pragma pack(1)
struct IEventWalkAwayPacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventWalkAwayPacket : ODataPacket
{
	unsigned short eventId;
	OEventWalkAwayPacket(unsigned short eventId);
};
#pragma pack(pop)