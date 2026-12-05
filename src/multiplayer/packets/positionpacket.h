#pragma once
#include "datapacket.h"
#pragma pack(push)
#pragma pack(1)
struct IPositionPacket : IDataPacket
{
	unsigned short part0;
	unsigned char part1;
};

struct OPositionPacket : ODataPacket
{
	unsigned short part0;
	unsigned char part1;
	inline OPositionPacket(unsigned int x, unsigned int y, unsigned int covered, unsigned int facing, unsigned int transparency) 
	{
		part0 = 0;
		part1 = 0;
		flags = DataPacketFlag::saveForPlayer | DataPacketFlag::broadcastForMap;
		slot = DataPacketSlot::position;
		x &= 0b111111111u; //up to 500 (512)
		y &= 0b111111111u; //up to 500 (512)
		covered &= 1u; //0 or 1
		facing &= 3u; //0-3
		transparency &= 7u; //values 0-7
		part0 |= x; //9bits
		part0 |= (y & 0b001111111u) << 9u; //18-2 bits
		part1 |= (y >> 7u); //2 bits
		part1 |= covered << 2u; //3 bits
		part1 |= facing << 3u; //5 bits
		part1 |= transparency << 5u; // 
	}
	
};
#pragma pack(pop)

inline void unpackIPositionPacket(
    unsigned int& x,
    unsigned int& y,
    unsigned int& covered,
    unsigned int& facing,
    unsigned int& transparency,
	const IPositionPacket& packet
)
{
    x = packet.part0 & 0b111111111u;
    y = ((packet.part0 >> 9u) & 0b001111111u)
      | ((packet.part1 & 0b00000011u) << 7u);

    covered = (packet.part1 >> 2u) & 1u;
    facing = (packet.part1 >> 3u) & 3u;
    transparency = (packet.part1 >> 5u) & 7u;
}