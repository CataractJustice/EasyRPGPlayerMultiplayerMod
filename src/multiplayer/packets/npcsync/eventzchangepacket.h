#pragma once
#include "../datapacket.h"

#pragma pack(push)
#pragma pack(1)
struct IEventZChangePacket : IDataPacket
{
	unsigned short eventId;
	unsigned char layer;
};

struct OEventZChangePacket : ODataPacket
{
	unsigned short eventId;
	unsigned char layer;
	OEventZChangePacket(unsigned short eventId, unsigned char layer);
};
#pragma pack(pop)