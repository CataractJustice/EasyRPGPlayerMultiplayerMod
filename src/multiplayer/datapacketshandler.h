#include <cstdint>

struct IDataPacket;

void HandleDataPacket(unsigned char* packet, int byteLength);
void ShowConnectionInfo(uint64_t accountId, bool joined);