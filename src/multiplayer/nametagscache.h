#pragma once
#include <string>
#include <cstdint>
void storeUserNametag(uint64_t userId, const std::string& nametag);
bool findStoredUserNametag(uint64_t userId, std::string& nametagOut);