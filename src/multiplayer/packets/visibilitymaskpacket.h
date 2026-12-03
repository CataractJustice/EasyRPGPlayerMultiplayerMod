#pragma once
#include "datapacket.h"
#pragma pack(push)
#pragma pack(1)
struct IVisibilityMaskPacket : IDataPacket
{
	unsigned int mask[24];
};

struct OVisibilityMaskPacket : ODataPacket
{
	unsigned int mask[24];
	OVisibilityMaskPacket(const unsigned int* mask);
};
#pragma pack(pop)