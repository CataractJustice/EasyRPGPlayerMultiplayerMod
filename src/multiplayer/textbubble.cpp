// text_bubble.cpp
#include "textbubble.h"
#include "game_character.h"
#include "sprite.h"
#include "game_player.h"
#include "main_data.h"
#include "drawable_mgr.h"
#include "scene_map.h"
#include "game_system.h"
#include "game_screen.h"
#include "cache.h"
#include "multiplayercharacter.h"
#include "settings.h"
#include "utils.h"
#include <algorithm>
#include <vector>

const int textBubbleOffset = 42;

TextBubble::TextBubble(const std::string& textUntruncated, const Game_Character* character)
	: sprite(), text(textUntruncated), frame(0), character(character) {

	const int maxTextBubbleLength = Settings::maxChatBubbleLength;
	const int maxLineCharLength = Settings::maxChatBubbleWidthBeforeWrapping;
	const int lineHeight = 8;

	std::vector<std::string> lines;
	std::string currentLine;
	int totalChars = 0;
	int lineChars = 0;

	const char* iter = textUntruncated.data();
	const char* const end = iter + textUntruncated.size();
	while (iter < end && totalChars < maxTextBubbleLength) {
		const char* start = iter;
		auto ret = Utils::UTF8Next(iter, end);
		iter = ret.next;
		if (!ret) {
			continue;
		}
		if (ret.ch == U'\n') {
			lines.push_back(currentLine);
			currentLine.clear();
			lineChars = 0;
			totalChars++;
			continue;
		}
		currentLine.append(start, ret.next - start);
		totalChars++;
		lineChars++;
		if (lineChars >= maxLineCharLength) {
			lines.push_back(currentLine);
			currentLine.clear();
			lineChars = 0;
		}
	}
	bool truncated = (iter < end);
	if (truncated) {
		currentLine += "...";
	}
	if (!currentLine.empty()) {
		lines.push_back(currentLine);
	}
	if (lines.empty()) {
		lines.push_back("");
	}

	FontRef font = Font::Tiny();
	if (!font) {
		return;
	}

	// Compute bitmap size from lines.
	int maxLineWidth = 0;
	for (const auto& l : lines) {
		Rect r = Text::GetSize(*font, l);
		if (r.width > maxLineWidth) {
			maxLineWidth = r.width;
		}
	}
	constexpr int padding = 0;
	int w = maxLineWidth + padding * 2;
	int h = (int)lines.size() * lineHeight + padding * 2;
	if (w <= 0 || h <= 0) {
		return;
	}

	BitmapRef bmp = Bitmap::Create(w, h, Color(0, 0, 0, 0));
	if (!bmp) {
		return;
	}

	const MultiplayerCharacter* MPChar = dynamic_cast<const MultiplayerCharacter*>(character);
	BitmapRef system = nullptr;
	if (MPChar) {
		system = Cache::System(MPChar->GetSystem());
		if (!system) {
			system = Cache::SystemOrBlack();
		}
	} else {
		system = Cache::SystemOrBlack();
	}

	for (size_t i = 0; i < lines.size(); i++) {
		Rect r = Text::GetSize(*font, lines[i]);
		int x = (w - r.width) / 2 + padding;
		int y = (int)i * lineHeight + padding;
		Text::Draw(*bmp, x, y, *font, *system, 0, lines[i]);
	}

	sprite.SetBitmap(bmp);
	sprite.SetOx(w / 2);
	sprite.SetOy(h);
	sprite.SetX(character->GetScreenX());
	sprite.SetY(character->GetScreenY() - textBubbleOffset);
	originalY = sprite.GetY();
	sprite.SetZ(Priority_EventsAbove + 1000);
	sprite.SetTone(Main_Data::game_screen->GetTone());
	sprite.SetFlashEffect(character->GetFlashColor());
}

TextBubble::~TextBubble() {}

void TextBubble::Update() 
{
	frame++;
	if(frame == Settings::chatBubbleFramesBeforeFade) 
	{
		originalY = sprite.GetY();
	}
	if(frame > Settings::chatBubbleFramesBeforeFade) 
	{
		int framesFading = frame - Settings::chatBubbleFramesBeforeFade;
		sprite.SetY(originalY - framesFading * Settings::chatBubbleFloatSpeed / 8);
		if(Settings::chatBubbleFadeFrames > 0)
		{
			// Kept inside 0-255, the last frames of a fade can round past it
			sprite.SetOpacity(std::clamp(255 - framesFading * 255 / Settings::chatBubbleFadeFrames, 0, 255));
		}
		else
		{
			sprite.SetOpacity(0);
		}
	}
	else 
	{
		sprite.SetY(character->GetScreenY() - textBubbleOffset);
		sprite.SetX(character->GetScreenX());
	}
}

bool TextBubble::GetShouldBeDestroyed() 
{
	return frame > Settings::chatBubbleFadeFrames + Settings::chatBubbleFramesBeforeFade;
}

void TextBubble::FadeNow() 
{
	originalY = sprite.GetY();
	this->frame = frame < Settings::chatBubbleFramesBeforeFade ? Settings::chatBubbleFramesBeforeFade : frame;
	// A float speed of 0 means the bubble doesn't float: nothing to skip ahead
	if (Settings::chatBubbleFloatSpeed > 0) {
		this->frame += 4 * 8 / Settings::chatBubbleFloatSpeed;
	}
}
