#include "eventwalktowardspacket.h"

OEventWalkTowardsPacket::OEventWalkTowardsPacket(unsigned short eventId) : ODataPacket()
{
	this->eventId = eventId;
	this->slot = DataPacketSlot::eventwalktowards;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}