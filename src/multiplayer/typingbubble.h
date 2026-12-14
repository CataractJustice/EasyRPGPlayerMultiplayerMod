// typingbubble.h
#ifndef TYPING_BUBBLE_H
#define TYPING_BUBBLE_H

#include "sprite.h"
#include "game_character.h"

class DrawableList;

// Plain text dots (like the chat bubbles) above a character, shown while that
// player is typing a chat message: ".", "..", "...", ".", "..", "..." over and over.
// When they stop without sending, the dots count down one by one to nothing.
class TypingBubble {
public:
	explicit TypingBubble(const Game_Character* character);

	// true: the player is typing (the dots keep cycling). false: stopped (the dots count down)
	void SetActive(bool active);
	void Update();
	// No dot left, can be removed
	bool IsFinished() const;

private:
	void Place();

	Sprite sprite;
	BitmapRef dotImages[3];   // ".", "..", "..." (index = dots - 1)
	const Game_Character* character;
	bool ready = false;
	bool active = true;
	int shown = 1;            // how many dots are shown now (0-3)
	int stepFrames = 0;       // frames since the number of dots last changed
	int sinceRefresh = 0;     // frames since the player was last reported typing
};

// While alive, sprites are created in and removed from the map scene's drawable list.
struct MapDrawableListScope {
	MapDrawableListScope();
	~MapDrawableListScope();
	MapDrawableListScope(const MapDrawableListScope&) = delete;
	MapDrawableListScope& operator=(const MapDrawableListScope&) = delete;
private:
	DrawableList* oldList = nullptr;
	bool changed = false;
};

// The local player's typing bubble and the signal sent to the other players.
// All of these do nothing while the "Typing status animation" setting is off.
void NotifyOwnTyping();   // call whenever the player types into the chat
void StopOwnTyping();     // the player stopped typing (text emptied): fade out
void CancelOwnTyping();   // a message was sent: gone at once (the message arrives instead)
void UpdateOwnTyping();   // once per frame

#endif // TYPING_BUBBLE_H
