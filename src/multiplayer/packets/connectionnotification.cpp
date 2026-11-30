#include "connectionnotification.h"

OConnectionNotificationPacket::OConnectionNotificationPacket() 
{
	this->flags = DataPacketFlag::broadcastForGame;
	this->slot = DataPacketSlot::connectionnotification;
}