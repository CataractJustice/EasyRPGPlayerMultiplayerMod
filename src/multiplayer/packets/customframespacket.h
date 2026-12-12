#pragma once
#include "datapacket.h"
#include "../customframes.h"
#include <string>
#include <vector>

// Custom frames of a player (see customframes.h). Variable length: only `count`
// entries of `frames` are on the wire, each one byte: row * 12 + column on the
// charset grid. count 0 turns custom frames off.
#define max_custom_frames_sheet_name_length 64
#pragma pack(push)
#pragma pack(1)
struct ICustomFramesPacket : IDataPacket
{
	unsigned char count;
	char sheetname[max_custom_frames_sheet_name_length];
	unsigned char frames[CustomFrameSet::kMaxFrames];
};

struct OCustomFramesPacket : ODataPacket
{
	unsigned char count;
	char sheetname[max_custom_frames_sheet_name_length];
	unsigned char frames[CustomFrameSet::kMaxFrames];

	// An empty list makes the packet that turns custom frames off
	OCustomFramesPacket(const std::string& sheet, const std::vector<CustomFrame>& frame_list);

	// Number of bytes to send: the header and the used part of the packet
	unsigned int ByteLength() const;
};
#pragma pack(pop)

// Reads an incoming packet of `byteLength` bytes. Returns false when it is the
// wrong size or holds anything unusable (the output is then not changed).
// On success `frames` is empty when the packet turns custom frames off.
bool ParseCustomFramesPacket(const unsigned char* data, int byteLength, std::string& sheet, std::vector<CustomFrame>& frames);
