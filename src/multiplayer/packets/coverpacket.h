#pragma once
#include "datapacket.h"

// Tells the other players whether, in OUR game, something is drawn over our
// character where we stand (a bridge overlay, a star tile).
#pragma pack(push)
#pragma pack(1)
struct ICoverPacket : IDataPacket
{
	unsigned char covered;
};

struct OCoverPacket : ODataPacket
{
	unsigned char covered;
	OCoverPacket(bool covered)
	{
		this->covered = covered ? 1 : 0;
		this->slot = DataPacketSlot::cover;
		this->flags = DataPacketFlag::saveForPlayer | DataPacketFlag::broadcastForMap;
	}
};
#pragma pack(pop)
