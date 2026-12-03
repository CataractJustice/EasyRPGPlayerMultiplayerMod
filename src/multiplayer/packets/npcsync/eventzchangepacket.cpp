#include "eventzchangepacket.h"

OEventZChangePacket::OEventZChangePacket(unsigned short eventId, unsigned char layer) : ODataPacket()
{
	this->eventId = eventId;
	this->layer = layer;
	this->slot = DataPacketSlot::eventzchange;
	this->flags = 0;
}
