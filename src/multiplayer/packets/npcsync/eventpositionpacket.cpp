#include "eventpositionpacket.h"

OEventPositionPacket::OEventPositionPacket(unsigned short eventId, unsigned short x, unsigned short y) : ODataPacket()
{
	this->eventId = eventId;
	this->x = x;
	this->y = y;
	this->slot = DataPacketSlot::eventwalk;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}