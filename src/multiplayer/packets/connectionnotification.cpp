#include "connectionnotification.h"

OConnectionNotificationPacket::OConnectionNotificationPacket() : ODataPacket()
{
	this->flags = DataPacketFlag::broadcastForGame;
	this->slot = DataPacketSlot::connectionnotification;
}