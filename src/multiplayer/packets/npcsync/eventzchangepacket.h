#pragma once
#include "../datapacket.h"

struct IEventZChangePacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventZChangePacket : ODataPacket
{
	unsigned short eventId;
	OEventZChangePacket(unsigned short eventId);
};