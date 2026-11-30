#include "nametagscache.h"
#include <unordered_map>
#include <mutex>

std::unordered_map<uint64_t, std::string> cachedUsernames;
std::mutex cachedUsernamesMutex;

void storeUserNametag(uint64_t userId, const std::string& nametag)
{
	std::lock_guard<std::mutex> lock(cachedUsernamesMutex);
	cachedUsernames[userId] = nametag;
}

bool findStoredUserNametag(uint64_t userId, std::string& nametagOut)
{
	std::lock_guard<std::mutex> lock(cachedUsernamesMutex);

	auto it = cachedUsernames.find(userId);
	if (it == cachedUsernames.cend())
		return false;

	nametagOut = it->second;
	return true;
}