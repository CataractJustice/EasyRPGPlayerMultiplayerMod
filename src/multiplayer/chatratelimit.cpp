#include "chatratelimit.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace {
	constexpr double kMessageCapacity = 8.0;
	constexpr double kMessageRefillSeconds = 10.0;
	constexpr double kCharacterCapacity = 1500.0;
	constexpr double kCharacterRefillPerSecond = 24.0;

	struct Tokens {
		double messages;
		double characters;
	};

	Tokens saved = { kMessageCapacity, kCharacterCapacity };
	std::chrono::steady_clock::time_point lastMessage = std::chrono::steady_clock::now();

	Tokens TokensNow() {
		std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - lastMessage;
		double seconds = std::max(0.0, elapsed.count());
		return {
			std::min(kMessageCapacity, saved.messages + seconds / kMessageRefillSeconds),
			std::min(kCharacterCapacity, saved.characters + seconds * kCharacterRefillPerSecond)
		};
	}

	// A message longer than the whole bucket could never be sent, so it costs a full bucket
	double Cost(int characters) {
		return std::min(kCharacterCapacity, static_cast<double>(std::max(0, characters)));
	}
}

namespace ChatRateLimit {

int CountCharacters(const std::string& utf8Text) {
	int count = 0;
	for (unsigned char c : utf8Text) {
		if ((c & 0xC0) != 0x80) ++count; // not a continuation byte
	}
	return count;
}

bool TryConsume(int characters) {
	Tokens now = TokensNow();
	double cost = Cost(characters);
	if (now.messages < 1.0 || now.characters < cost) return false;
	saved = { now.messages - 1.0, now.characters - cost };
	lastMessage = std::chrono::steady_clock::now();
	return true;
}

double SecondsUntilCanSend(int characters) {
	Tokens now = TokensNow();
	double messageWait = std::max(0.0, (1.0 - now.messages) * kMessageRefillSeconds);
	double characterWait = std::max(0.0, (Cost(characters) - now.characters) / kCharacterRefillPerSecond);
	return std::max(messageWait, characterWait);
}

std::string WaitMessage(int characters) {
	int seconds = std::max(1, static_cast<int>(std::ceil(SecondsUntilCanSend(characters))));
	return "You are sending messages too fast, wait " + std::to_string(seconds) + " s.";
}

}
