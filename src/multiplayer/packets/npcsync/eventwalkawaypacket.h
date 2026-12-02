#include "../datapacket.h"

struct IEventWalkAwayPacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventWalkAwayPacket : ODataPacket
{
	unsigned short eventId;
	OEventWalkAwayPacket(unsigned short eventId);
};