#pragma once
#include "../datapacket.h"

#pragma pack(push)
#pragma pack(1)
struct IEventWalkRandomlyPacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventWalkRandomlyPacket : ODataPacket
{
	unsigned short eventId;
	OEventWalkRandomlyPacket(unsigned short eventId);
};
#pragma pack(pop)