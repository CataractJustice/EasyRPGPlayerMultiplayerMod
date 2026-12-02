#include "../datapacket.h"

struct IEventOwnershipReleasePacket : IDataPacket
{
	unsigned short eventId;
};

struct OEventOwnershipReleasePacket : ODataPacket
{
	unsigned short eventId;
	OEventOwnershipReleasePacket(unsigned short eventId);
};
