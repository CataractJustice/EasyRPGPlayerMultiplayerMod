#include "eventownershipreleasepacket.h"

OEventOwnershipReleasePacket::OEventOwnershipReleasePacket(unsigned short eventId) : ODataPacket()
{
	this->eventId = eventId;
	this->slot = DataPacketSlot::eventownershiprelease;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}
