#pragma once
#include "../datapacket.h"

#pragma pack(push)
#pragma pack(1)
struct OEventOwnershipReleaseAllPacket : ODataPacket
{
	OEventOwnershipReleaseAllPacket();
};
#pragma pack(pop)