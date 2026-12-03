#pragma once
#include "../datapacket.h"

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
