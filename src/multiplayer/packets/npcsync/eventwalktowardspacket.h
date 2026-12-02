#include "../datapacket.h" 

struct IEventWalkTowardsPacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventWalkTowardsPacket : ODataPacket
{
	unsigned short eventId;
	OEventWalkTowardsPacket(unsigned short eventId);
};