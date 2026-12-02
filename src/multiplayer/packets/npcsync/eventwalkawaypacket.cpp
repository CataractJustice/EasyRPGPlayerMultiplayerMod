#include "eventwalkawaypacket.h"

OEventWalkAwayPacket::OEventWalkAwayPacket(unsigned short eventId) : ODataPacket()
{
	this->eventId = eventId;
	this->slot = DataPacketSlot::eventwalkaway;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}