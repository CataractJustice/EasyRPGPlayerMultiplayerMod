#include "../datapacket.h"
// Server side packet to inform clients that they now own an event
struct IEventOwnershipPacket : IDataPacket
{
	unsigned short eventId;
};