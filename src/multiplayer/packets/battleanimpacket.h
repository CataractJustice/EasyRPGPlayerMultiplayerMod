#pragma once
#include "datapacket.h"
#pragma pack(push)
#pragma pack(1)
struct IBattleAnimPacket : IDataPacket
{
	unsigned short animationId;
	unsigned char global;
	unsigned short startFrame;
};

struct OBattleAnimPacket : ODataPacket
{
	unsigned short animationId;
	unsigned char global;
	unsigned short startFrame;
	inline OBattleAnimPacket(unsigned short animationId, bool global, unsigned short startFrame)
	{
		this->animationId = animationId;
		this->global = global ? 1 : 0;
		this->startFrame = startFrame;
		this->slot = DataPacketSlot::pbattleanim;
		this->flags = DataPacketFlag::broadcastForMap;
	}
};
#pragma pack(pop)
