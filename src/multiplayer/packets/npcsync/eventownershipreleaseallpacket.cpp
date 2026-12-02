#include "eventownershipreleaseallpacket.h"

OEventOwnershipReleaseAllPacket::OEventOwnershipReleaseAllPacket() : ODataPacket()
{
	this->slot = DataPacketSlot::eventownershipreleaseall;
	//Routing and storage should be handled by npc sync server module.
	this->flags = 0;
}