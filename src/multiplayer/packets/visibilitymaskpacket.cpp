#include "visibilitymaskpacket.h"
#include <memory.h>
OVisibilityMaskPacket::OVisibilityMaskPacket(const unsigned int* mask) : ODataPacket()
{
	memcpy(this->mask, mask, sizeof(this->mask));
	this->flags = DataPacketFlag::broadcastForMap | DataPacketFlag::saveForPlayer;
	this->slot = DataPacketSlot::visibilitymask;
}