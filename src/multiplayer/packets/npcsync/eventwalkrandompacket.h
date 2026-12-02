#include "../datapacket.h"

struct IEventWalkRandomlyPacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventWalkRandomlyPacket : ODataPacket
{
	unsigned short eventId;
	OEventWalkRandomlyPacket(unsigned short eventId);
};