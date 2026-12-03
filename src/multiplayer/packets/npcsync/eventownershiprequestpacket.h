#pragma once
#include "../datapacket.h"

#pragma pack(push)
#pragma pack(1)
// Client side packet to request ownership of an event
struct OEventOwnershipRequestPacket : ODataPacket
{
	unsigned short eventId;
	OEventOwnershipRequestPacket(unsigned short eventId);
};
#pragma pack(pop)