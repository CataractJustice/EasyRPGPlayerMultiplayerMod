#include "../datapacket.h"

// Client side packet to request ownership of an event
struct OEventOwnershipRequestPacket : ODataPacket
{
	unsigned short eventId;
	OEventOwnershipRequestPacket(unsigned short eventId);
};