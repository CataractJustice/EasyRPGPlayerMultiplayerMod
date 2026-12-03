#pragma once
#include "../datapacket.h"

struct IEventZChangePacket : IDataPacket
{
	unsigned short eventId;
	unsigned short layer;
};

struct OEventZChangePacket : ODataPacket
{
	unsigned short eventId;
	unsigned short layer;
	OEventZChangePacket(unsigned short eventId, unsigned short layer);
};
