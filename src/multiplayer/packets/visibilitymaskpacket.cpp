#include "visibilitymaskpacket.h"
#include <memory.h>
OVisibilityMaskPacket::OVisibilityMaskPacket(const unsigned int* mask) : ODataPacket()
{
	this->slot = DataPacketSlot::visibilitymask;
	this->flags = DataPacketFlag::broadcastForMap | DataPacketFlag::saveForPlayer;
	memcpy(this->mask, mask, sizeof(this->mask));
}