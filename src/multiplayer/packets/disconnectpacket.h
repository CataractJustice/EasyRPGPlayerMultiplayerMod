#pragma once
#include "basepacket.h"
#include <cstdint>
#pragma pack(push)
#pragma pack(1)
struct DisconnectPacket : IncomingPacket 
{
    uint64_t accountId;
    // Room the receiver was in when the server sent this (see mdata IDataPacket::mapId).
    unsigned int mapId;
};
#pragma pack(pop)