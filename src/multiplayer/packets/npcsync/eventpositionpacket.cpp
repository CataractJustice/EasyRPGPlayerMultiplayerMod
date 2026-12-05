#include "eventpositionpacket.h"

OEventPositionPacket::OEventPositionPacket(unsigned int eventId, unsigned int x, unsigned int y) : ODataPacket()
{
	packedEventIdAndPosition = 0;
	packedEventIdAndPosition |= eventId;
	packedEventIdAndPosition |= x << 14u;
	packedEventIdAndPosition |= y << 23u;
	this->slot = DataPacketSlot::eventwalk;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}