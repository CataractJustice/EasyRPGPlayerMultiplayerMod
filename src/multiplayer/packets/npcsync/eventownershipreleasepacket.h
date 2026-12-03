#pragma once
#include "../datapacket.h"

#pragma pack(push)
#pragma pack(1)
struct IEventOwnershipReleasePacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventOwnershipReleasePacket : ODataPacket
{
	unsigned short eventId;
	OEventOwnershipReleasePacket(unsigned short eventId);
};
#pragma pack(pop)
