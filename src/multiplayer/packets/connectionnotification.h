#pragma once
#include "datapacket.h"
#pragma pack(push)
#pragma pack(1)
struct IConnectionNotificationPacket : IDataPacket
{
};

struct OConnectionNotificationPacket : ODataPacket
{
	OConnectionNotificationPacket();
};

#pragma pack(pop)