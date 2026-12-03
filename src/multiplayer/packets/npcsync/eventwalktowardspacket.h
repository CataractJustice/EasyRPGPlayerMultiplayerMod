#pragma once
#include "../datapacket.h" 

#pragma pack(push)
#pragma pack(1)
struct IEventWalkTowardsPacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventWalkTowardsPacket : ODataPacket
{
	unsigned short eventId;
	OEventWalkTowardsPacket(unsigned short eventId);
};
#pragma pack(pop)