#include "eventzchangepacket.h"

OEventZChangePacket::OEventZChangePacket(unsigned short eventId) : ODataPacket()
{
	this->eventId = eventId;
	this->slot = DataPacketSlot::eventzchange;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}