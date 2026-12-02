#include "eventwalkrandompacket.h"

OEventWalkRandomlyPacket::OEventWalkRandomlyPacket(unsigned short eventId) : ODataPacket()
{
	this->eventId = eventId;
	this->slot = DataPacketSlot::eventwalkrandom;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}