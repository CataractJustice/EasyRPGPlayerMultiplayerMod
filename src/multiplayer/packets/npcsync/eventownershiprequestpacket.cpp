#include "eventownershiprequestpacket.h"

OEventOwnershipRequestPacket::OEventOwnershipRequestPacket(unsigned short eventId) : ODataPacket()
{
	this->eventId = eventId;
	this->slot = DataPacketSlot::eventownershiprequest;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}