#ifndef EP_MULTIPLAYER_CHATRATELIMIT_H
#define EP_MULTIPLAYER_CHATRATELIMIT_H

#include <string>

/**
 * Chat limits, two token buckets that a message has to pass both:
 *  - messages:   holds up to 8 and gains one every 10 seconds, a message uses one.
 *  - characters: holds up to 1500 and gains 24 every second, a message uses as
 *                many as it has characters.
 * A message can't be sent while a bucket has less than it needs. The tokens are
 * worked out from the time of the last message, no timers run in the background:
 *
 *   tokens = min(capacity, tokensAtLastMessage + secondsSinceLastMessage * refillPerSecond)
 *
 * The server applies the same rules to every account, this copy lets the game
 * tell the player to wait instead of sending a message that would be dropped.
 */
namespace ChatRateLimit {
	/** Number of characters (not bytes) of a UTF-8 text. */
	int CountCharacters(const std::string& utf8Text);

	/** Uses the tokens of a message with this many characters. Returns false, using nothing, when there aren't enough. */
	bool TryConsume(int characters);

	/** Seconds to wait until a message with this many characters can be sent, 0 when it can be sent now. */
	double SecondsUntilCanSend(int characters);

	/** The text shown to the player when a message was refused. */
	std::string WaitMessage(int characters);
}

#endif
