#pragma once
#include "../datapacket.h"
#pragma pack(push)
#pragma pack(1)
struct IEventPositionPacket : IDataPacket
{
	unsigned int packedEventIdAndPosition;
};

struct OEventPositionPacket : ODataPacket
{
	unsigned int packedEventIdAndPosition;
	OEventPositionPacket(unsigned int eventId, unsigned int x, unsigned int y);
};

inline void unpackIEventPositionPacket(unsigned int& eventId, unsigned int& x, unsigned int& y, const IEventPositionPacket& packet) 
{
	eventId = packet.packedEventIdAndPosition & (0b11111111111111u);
	x = (packet.packedEventIdAndPosition >> 14u) & 0b111111111u;
	y = (packet.packedEventIdAndPosition >> 23u) & 0b111111111u;
}
#pragma pack(pop)