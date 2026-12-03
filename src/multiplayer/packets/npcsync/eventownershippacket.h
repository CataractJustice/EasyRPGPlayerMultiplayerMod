#pragma once
#include "../datapacket.h"
#pragma pack(push)
#pragma pack(1)
// Server side packet to inform clients that they now own an event
struct IEventOwnershipPacket : IDataPacket
{
	unsigned short eventId;
};
#pragma pack(pop)