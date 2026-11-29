#include "chat_integrated.h"
#include <memory>
#include <vector>
#include <utility>
#include <regex>
#include "window_base.h"
#include "scene.h"
#include "bitmap.h"
#include "output.h"
#include "drawable_mgr.h"
#include "font.h"
#include "cache.h"
#include "input.h"
#include "utils.h"
#include "player.h"
#include "compiler.h"
#include "connection.h"
#include "packets/chatmsgpacket.h"
#include "packets/datapacket.h"

#include "options.h"
#include "rand.h"
#include "baseui.h"
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_clipboard.h>
#include "multiplayerstate.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace {
	using Chat_Integrated::CV_LOCAL;
	using Chat_Integrated::CV_GLOBAL;

	// Constants for chat input limits
	const unsigned int MAXCHARSINPUT_MESSAGE = 512;
	const unsigned int MAXMESSAGES = 100;

	struct ChatEntry {
		std::string colorA;
		std::string colorB;
		std::string colorC;
		Chat_Integrated::VisibilityType visibility;
		ChatEntry(std::string a, std::string b, std::string c, Chat_Integrated::VisibilityType v) {
			colorA = a;
			colorB = b;
			colorC = c;
			visibility = v;
		}
	};

	////////////////
	////////////////

	class DrawableTypeBox : public Drawable {
		Rect BOUNDS;
		const unsigned int typeBleed = 3;
		const unsigned int typePaddingHorz = 9;
		const unsigned int typePaddingVert = 6;
		const unsigned int labelPaddingHorz = 8;
		const unsigned int labelPaddingVert = 6;
		const unsigned int labelMargin = 40;

		BitmapRef typeText;
		BitmapRef label;
		BitmapRef caret;
		unsigned int caretIndexTail = 0;
		unsigned int caretIndexHead = 0;
		std::vector<unsigned int> typeCharOffsets;
		unsigned int scroll = 0;
		std::u32string currentText;
		bool hasFocus = false;
		unsigned int caretBlinkTimer = 0;
		bool caretVisible = true;

		unsigned int getLabelMargin() {
			return (label->GetRect().width > 1) ? labelMargin : 0;
		}
	public:
		DrawableTypeBox(int x, int y, int w, int h) : Drawable(2106632960, Drawable::Flags::Global), BOUNDS(x, y, w, h) {
			DrawableMgr::Register(this);

			std::string caretChar = "|";
			const unsigned int caretLeftKerning = 2;
			auto cRect = Text::GetSize(*Font::Default(), caretChar);
			caret = Bitmap::Create(cRect.width + 1 - caretLeftKerning, cRect.height + 1, true);
			Text::Draw(*caret, -caretLeftKerning, 0, *Font::Default(), *Cache::SystemOrBlack(), 0, caretChar);

			updateTypeText(std::u32string());
			setLabel("");
		}

		void Draw(Bitmap& dst) {
			const unsigned int labelPad = getLabelMargin();
			const unsigned int typeVisibleWidth = BOUNDS.width - typePaddingHorz * 2 - labelPad;
			auto rect = typeText->GetRect();
			Rect cutoffRect = Rect(scroll - typeBleed, rect.y, std::min<int>(typeVisibleWidth, rect.width - scroll) + typeBleed * 2, rect.height);

			dst.Blit(BOUNDS.x + labelPad + typePaddingHorz - typeBleed, BOUNDS.y + typePaddingVert, *typeText, cutoffRect, Opacity::Opaque());

			if (hasFocus && caretVisible) {
				dst.Blit(BOUNDS.x + labelPad + typePaddingHorz + typeCharOffsets[caretIndexHead] - scroll, BOUNDS.y + typePaddingVert, *caret, caret->GetRect(), Opacity::Opaque());
			}

			dst.Blit(BOUNDS.x + labelPaddingHorz, BOUNDS.y + labelPaddingVert, *label, label->GetRect(), Opacity::Opaque());

			const unsigned int caretStart = std::min<unsigned int>(caretIndexTail, caretIndexHead);
			const unsigned int caretEnd = std::max<unsigned int>(caretIndexTail, caretIndexHead);
			const unsigned int selectStart = BOUNDS.x + labelPad + typePaddingHorz + std::max<int>(typeCharOffsets[caretStart] - scroll, -typeBleed);
			const unsigned int selectEnd = BOUNDS.x + labelPad + typePaddingHorz + std::min<int>(typeCharOffsets[caretEnd] - scroll, typeVisibleWidth + typeBleed);
			Rect selectedRect = Rect(selectStart, BOUNDS.y + typePaddingVert, selectEnd - selectStart, BOUNDS.height - typePaddingVert * 2);
			dst.FillRect(selectedRect, Color(255, 255, 255, 100));
		};

		void refreshTheme() { }

		void updateTypeText(std::u32string text) {
			currentText = text;
			typeCharOffsets.clear();
			Rect accumulatedRect;
			const unsigned int nChars = text.size();
			for (int k = 0; k <= nChars; k++) {
				std::u32string textSoFar = text.substr(0, k);
				accumulatedRect = Text::GetSize(*Font::Default(), Utils::EncodeUTF(textSoFar));
				typeCharOffsets.push_back(accumulatedRect.width);
			}

			typeText = Bitmap::Create(accumulatedRect.width + 1, accumulatedRect.height + 1, true);
			Text::Draw(*typeText, 0, 0, *Font::Default(), *Cache::SystemOrBlack(), 0, Utils::EncodeUTF(text));
		}

		void seekCaret(unsigned int seekTail, unsigned int seekHead) {
			caretIndexTail = seekTail;
			caretIndexHead = seekHead;
			const unsigned int labelPad = getLabelMargin();
			const unsigned int typeVisibleWidth = BOUNDS.width - typePaddingHorz * 2 - labelPad;
			const unsigned int caretOffset = typeCharOffsets[caretIndexHead];
			const int relativeOffset = caretOffset - scroll;
			if (relativeOffset < 0) {
				scroll += relativeOffset;
			} else if (relativeOffset >= typeVisibleWidth) {
				scroll += relativeOffset - typeVisibleWidth;
			}
		}

		void setLabel(std::string l) {
			std::string prompt = (l != "") ? l + ":" : "";
			auto lRect = Text::GetSize(*Font::Default(), prompt);
			label = Bitmap::Create(lRect.width + 1, lRect.height + 1, true);
			Text::Draw(*label, 0, 0, *Font::Default(), *Cache::SystemOrBlack(), 1, prompt);
		}

		Rect getFormBounds() {
			const unsigned int labelPad = getLabelMargin();
			return Rect(BOUNDS.x + labelPad, BOUNDS.y, BOUNDS.width - labelPad, BOUNDS.height);
		}

		void setFocus(bool focus) {
			hasFocus = focus;
			if (focus) {
				SetVisible(true);
				caretBlinkTimer = 0;
				caretVisible = true;
				void* window = DisplayUi ? DisplayUi->GetNativeWindow() : nullptr;
				if (window) {
					SDL_StartTextInput(static_cast<SDL_Window*>(window));
					SDL_Rect rect = {static_cast<int>(BOUNDS.x), static_cast<int>(BOUNDS.y), static_cast<int>(BOUNDS.width), static_cast<int>(BOUNDS.height)};
					SDL_SetTextInputArea(static_cast<SDL_Window*>(window), &rect, 0);
				}
			} else {

				SetVisible(false);
				void* window = DisplayUi ? DisplayUi->GetNativeWindow() : nullptr;
				if (window) {
					SDL_StopTextInput(static_cast<SDL_Window*>(window));
				}
			}
		}

		void updateCaretBlink() {
			if (!hasFocus) return;
			caretBlinkTimer++;
			if (caretBlinkTimer >= 30) {
				caretVisible = !caretVisible;
				caretBlinkTimer = 0;
			}
		}

		void handleTextInput(const char* text) {
			std::u32string utf32 = Utils::DecodeUTF32(text);
			for (char32_t ch : utf32) {
				if (ch == '\n' || ch == '\r') continue;
				if (currentText.size() >= MAXCHARSINPUT_MESSAGE) continue;
				currentText.insert(currentText.begin() + caretIndexHead, ch);
				caretIndexHead++;
				caretIndexTail = caretIndexHead;
			}
			updateTypeText(currentText);
			seekCaret(caretIndexTail, caretIndexHead);
		}

		void handleKeyDown(SDL_Keycode key, SDL_Keymod mod) {
			bool shift = (mod & SDL_KMOD_SHIFT) != 0;
			bool ctrl = (mod & SDL_KMOD_CTRL) != 0;

			switch (key) {
				case SDLK_SPACE:
					if (currentText.size() < MAXCHARSINPUT_MESSAGE) {
						// Replace selected text if necessary
						if (caretIndexTail != caretIndexHead) {
							unsigned int start = std::min(caretIndexTail, caretIndexHead);
							unsigned int end = std::max(caretIndexTail, caretIndexHead);
						
							currentText.erase(start, end - start);
							caretIndexHead = start;
						}
					
						// Insert space at cursor
						currentText.insert(currentText.begin() + caretIndexHead, U' ');
						caretIndexHead++;
						caretIndexTail = caretIndexHead;
					
						updateTypeText(currentText);
						seekCaret(caretIndexTail, caretIndexHead);
					}
					break;

				case SDLK_LEFT:
					if (caretIndexHead > 0) {
						caretIndexHead--;
						if (!shift) caretIndexTail = caretIndexHead;
						seekCaret(caretIndexTail, caretIndexHead);
					}
					break;
				case SDLK_RIGHT:
					if (caretIndexHead < currentText.size()) {
						caretIndexHead++;
						if (!shift) caretIndexTail = caretIndexHead;
						seekCaret(caretIndexTail, caretIndexHead);
					}
					break;
				case SDLK_HOME:
					caretIndexHead = 0;
					if (!shift) caretIndexTail = caretIndexHead;
					seekCaret(caretIndexTail, caretIndexHead);
					break;
				case SDLK_END:
					caretIndexHead = currentText.size();
					if (!shift) caretIndexTail = caretIndexHead;
					seekCaret(caretIndexTail, caretIndexHead);
					break;
				case SDLK_BACKSPACE:
					if (caretIndexTail != caretIndexHead) {
						unsigned int start = std::min(caretIndexTail, caretIndexHead);
						unsigned int end = std::max(caretIndexTail, caretIndexHead);
						currentText.erase(start, end - start);
						caretIndexHead = start;
						caretIndexTail = start;
					} else if (caretIndexHead > 0) {
						currentText.erase(caretIndexHead - 1, 1);
						caretIndexHead--;
						caretIndexTail = caretIndexHead;
					}
					updateTypeText(currentText);
					seekCaret(caretIndexTail, caretIndexHead);
					break;
				case SDLK_DELETE:
					if (caretIndexTail != caretIndexHead) {
						unsigned int start = std::min(caretIndexTail, caretIndexHead);
						unsigned int end = std::max(caretIndexTail, caretIndexHead);
						currentText.erase(start, end - start);
						caretIndexHead = start;
						caretIndexTail = start;
					} else if (caretIndexHead < currentText.size()) {
						currentText.erase(caretIndexHead, 1);
					}
					updateTypeText(currentText);
					seekCaret(caretIndexTail, caretIndexHead);
					break;
				case SDLK_C:
					if (ctrl && caretIndexTail != caretIndexHead) {
						unsigned int start = std::min(caretIndexTail, caretIndexHead);
						unsigned int end = std::max(caretIndexTail, caretIndexHead);
						std::u32string selected = currentText.substr(start, end - start);
						std::string utf8 = Utils::EncodeUTF(selected);
						SDL_SetClipboardText(utf8.c_str());
					}
					break;
				case SDLK_V:
					if (ctrl) {
						char* clipboard = SDL_GetClipboardText();
						if (clipboard) {
							handleTextInput(clipboard);
							SDL_free(clipboard);
						}
					}
					break;
				case SDLK_X:
					if (ctrl && caretIndexTail != caretIndexHead) {
						unsigned int start = std::min(caretIndexTail, caretIndexHead);
						unsigned int end = std::max(caretIndexTail, caretIndexHead);
						std::u32string selected = currentText.substr(start, end - start);
						std::string utf8 = Utils::EncodeUTF(selected);
						SDL_SetClipboardText(utf8.c_str());
						currentText.erase(start, end - start);
						caretIndexHead = start;
						caretIndexTail = start;
						updateTypeText(currentText);
						seekCaret(caretIndexTail, caretIndexHead);
					}
					break;
				case SDLK_A:
					if (ctrl) {
						caretIndexTail = 0;
						caretIndexHead = currentText.size();
						seekCaret(caretIndexTail, caretIndexHead);
					}
					break;
			}
		}

		std::u32string getText() const {
			return currentText;
		}

		void setText(std::u32string text) {
			currentText = text;
			caretIndexHead = text.size();
			caretIndexTail = caretIndexHead;
			updateTypeText(currentText);
			seekCaret(caretIndexTail, caretIndexHead);
		}

		void clearText() {
			currentText.clear();
			caretIndexHead = 0;
			caretIndexTail = 0;
			updateTypeText(currentText);
			seekCaret(caretIndexTail, caretIndexHead);
		}

		void setMaxChars(unsigned int maxChars) {
			// This is handled in the chat logic
			(void)maxChars;
		}
	};

	////////////////
	////////////////

	class DrawableOnlineStatus : public Drawable {
		Rect BOUNDS;
		const unsigned int paddingHorz = 8;
		const unsigned int paddingVert = 6;

		BitmapRef connStatus;
		BitmapRef roomStatus;
	public:
		DrawableOnlineStatus(int x, int y, int w, int h) : Drawable(2106632960, Drawable::Flags::Global), BOUNDS(x, y, w, h) {
			DrawableMgr::Register(this);
			setConnectionStatus(false);
			setRoomStatus(0);
		}

		void Draw(Bitmap& dst) {
			dst.Blit(BOUNDS.x + paddingHorz, BOUNDS.y + paddingVert, *connStatus, connStatus->GetRect(), Opacity::Opaque());
			auto rRect = roomStatus->GetRect();
			dst.Blit(BOUNDS.x + BOUNDS.width - paddingHorz - rRect.width, BOUNDS.y + paddingVert, *roomStatus, rRect, Opacity::Opaque());
		};

		void refreshTheme() { }

		void setConnectionStatus(bool status) {
			std::string connLabel = status ? "Connected" : "Disconnected";
			auto cRect = Text::GetSize(*Font::Default(), connLabel);
			connStatus = Bitmap::Create(cRect.width + 1, cRect.height + 1, true);
			Text::Draw(*connStatus, 0, 0, *Font::Default(), *Cache::SystemOrBlack(), 2, connLabel);
		}

		void setRoomStatus(unsigned int roomID) {
			std::string roomLabel = "Room #" + std::to_string(roomID);
			auto rRect = Text::GetSize(*Font::Default(), roomLabel);
			roomStatus = Bitmap::Create(rRect.width + 1, rRect.height + 1, true);
			Text::Draw(*roomStatus, 0, 0, *Font::Default(), *Cache::SystemOrBlack(), 2, roomLabel);
		}
	};

	////////////////
	////////////////

	class DrawableChatLog : public Drawable {
		struct DrawableChatEntry {
			ChatEntry* messageData;
			BitmapRef renderGraphic;
			bool dirty;
			DrawableChatEntry(ChatEntry* msg) {
				messageData = msg;
				renderGraphic = nullptr;
				dirty = true;
			}
		};

		Rect BOUNDS;
		const unsigned int messageMargin = 3;
		const unsigned int scrollFrame = 4;
		const unsigned int scrollBleed = 16;

		Window_Base scrollBox;
		std::vector<DrawableChatEntry> messages;
		int scrollPosition = 0;
		unsigned int scrollContentHeight = 0;
		unsigned short visibilityFlags = CV_LOCAL | CV_GLOBAL;
		BitmapRef currentTheme;

		void buildMessageGraphic(DrawableChatEntry& msg) {
			struct Glyph {
				Utils::TextRet data;
				Rect dims;
				unsigned short color;
			};
			using GlyphLine = std::vector<Glyph>;
			auto extractGlyphs = [](const std::string& str, unsigned short color, GlyphLine& line, unsigned int& width) {
				const auto* iter = str.data();
				const auto* end = str.data() + str.size();
				while (iter != end) {
					auto resp = Utils::TextNext(iter, end, 0);
					iter = resp.next;

					Rect chRect;
					if (resp.is_exfont) chRect = Text::GetSize(*Font::exfont, " ");
					else chRect = Text::GetSize(*Font::Tiny(), resp.ch, false);

					line.push_back({resp, chRect, color});
					width += chRect.width;
				}
			};
			auto findFirstGlyphOf = [](GlyphLine& line, char32_t ch) -> int {
				unsigned int nGlyphs = line.size();
				for (int i = 0; i < nGlyphs; i++) {
					if (line[i].data.ch == ch) return i;
				}
				return -1;
			};
			auto findLastGlyphOf = [](GlyphLine& line, char32_t ch) -> int {
				unsigned int nGlyphs = line.size();
				for (int i = nGlyphs - 1; i >= 0; i--) {
					if (line[i].data.ch == ch) return i;
				}
				return -1;
			};
			auto moveGlyphsToNext = [](GlyphLine& curr, GlyphLine& next, unsigned int& currWidth, unsigned int& nextWidth, unsigned int amount) {
				for (int i = 0; i < amount; i++) {
					auto& glyph = curr.back();
					unsigned int deltaWidth = glyph.dims.width;
					next.insert(next.begin(), glyph);
					nextWidth += deltaWidth;
					curr.pop_back();
					currWidth -= deltaWidth;
				}
			};
			auto getLineHeight = [](GlyphLine& line) -> unsigned int {
				unsigned int height = 0;
				unsigned int nGlyphs = line.size();
				for (int i = 0; i < nGlyphs; i++) {
					height = std::max<unsigned int>(height, line[i].dims.height);
				}
				return height;
			};

			const unsigned int maxWidth = BOUNDS.width - scrollFrame - messageMargin * 2;

			std::vector<std::pair<GlyphLine, unsigned int>> lines;
			unsigned int totalWidth = 0;
			unsigned int totalHeight = 0;

			GlyphLine glyphsCurrent;
			GlyphLine glyphsNext;
			unsigned int widthCurrent = 0;
			unsigned int widthNext = 0;

			extractGlyphs(msg.messageData->colorA, 1, glyphsCurrent, widthCurrent);
			extractGlyphs(msg.messageData->colorB, 2, glyphsCurrent, widthCurrent);
			extractGlyphs(msg.messageData->colorC, 0, glyphsCurrent, widthCurrent);

			do {
				while (widthCurrent > maxWidth) {
					int lastSpace = findLastGlyphOf(glyphsCurrent, ' ');
					if (lastSpace != -1 && lastSpace < glyphsCurrent.size() - 1) {
						moveGlyphsToNext(glyphsCurrent, glyphsNext, widthCurrent, widthNext, glyphsCurrent.size() - lastSpace - 1);
					} else {
						moveGlyphsToNext(glyphsCurrent, glyphsNext, widthCurrent, widthNext, 1);
					}
				}
				int lineBreak = findFirstGlyphOf(glyphsCurrent, '\n');
				if (lineBreak != -1) {
					moveGlyphsToNext(glyphsCurrent, glyphsNext, widthCurrent, widthNext, glyphsCurrent.size() - lineBreak - 1);
				}
				lines.push_back(std::make_pair(glyphsCurrent, totalHeight));
				totalWidth = std::max<unsigned int>(totalWidth, widthCurrent);
				totalHeight += getLineHeight(glyphsCurrent);
				glyphsCurrent = glyphsNext;
				glyphsNext.clear();
				widthCurrent = widthNext;
				widthNext = 0;
			} while (glyphsCurrent.size() > 0);

			BitmapRef text_img = Bitmap::Create(totalWidth + 1, totalHeight + 1, true);
			int nLines = lines.size();
			for (int i = 0; i < nLines; i++) {
				auto& line = lines[i];
				int glyphOffset = 0;
				for (int j = 0; j < line.first.size(); j++) {
					auto& glyph = line.first[j];
					auto ret = glyph.data;
					if (EP_UNLIKELY(!ret)) continue;
					glyphOffset += Text::Draw(*text_img, glyphOffset, line.second, *Font::Tiny(), *currentTheme, glyph.color, ret.ch, ret.is_exfont).x;
				}
			}
			msg.renderGraphic = text_img;
			msg.dirty = false;
		}

		void assertScrollBounds() {
			const unsigned int maxScroll = std::max<int>(0, scrollContentHeight - BOUNDS.height);
			scrollPosition = std::max<int>(scrollPosition, 0);
			scrollPosition = std::min<int>(scrollPosition, maxScroll);
		}

		void updateScrollBar() {
			if (scrollContentHeight <= BOUNDS.height) {
				scrollBox.SetX(BOUNDS.x + BOUNDS.width);
				return;
			}
			scrollBox.SetX(BOUNDS.x + BOUNDS.width - scrollFrame);
			const float ratio = BOUNDS.height / float(scrollContentHeight);
			const unsigned int barHeight = BOUNDS.height * ratio;
			const unsigned int barY = scrollPosition * ratio;
			scrollBox.SetHeight(barHeight);
			scrollBox.SetY(BOUNDS.y + BOUNDS.height - barY - barHeight);
		}

		void refreshScroll() {
			assertScrollBounds();
			updateScrollBar();
		}

		bool messageVisible(DrawableChatEntry& msg, unsigned short v) {
			return (msg.messageData->visibility & v) > 0;
		}
	public:
		DrawableChatLog(int x, int y, int w, int h) : Drawable(2106632960, Drawable::Flags::Global), BOUNDS(x, y, w, h), scrollBox(0, 0, scrollFrame + scrollBleed, 0, Drawable::Flags::Global) {
			DrawableMgr::Register(this);
			scrollBox.SetZ(2106632960);
			scrollBox.SetVisible(true);
			currentTheme = Cache::SystemOrBlack();
		}

		void setHeight(unsigned int h) {
			BOUNDS.height = h;
			refreshScroll();
		}

		void Draw(Bitmap& dst) {
			int nextHeight = -scrollPosition;
			unsigned int nMessages = messages.size();
			for (int i = nMessages - 1; i >= 0; i--) {
				DrawableChatEntry& dmsg = messages[i];
				if (!messageVisible(dmsg, visibilityFlags)) continue;
				auto rect = dmsg.renderGraphic->GetRect();
				nextHeight += rect.height;
				if (nextHeight <= 0) continue;
				const unsigned int topOffscreen = std::max<int>(nextHeight - BOUNDS.height, 0);
				Rect cutoffRect = Rect(rect.x, rect.y + topOffscreen, rect.width, std::min<unsigned int>(rect.height, nextHeight) - topOffscreen);
				if (messages[i].dirty) buildMessageGraphic(dmsg);
				dst.Blit(BOUNDS.x + messageMargin, BOUNDS.y + BOUNDS.height - nextHeight + topOffscreen, *(dmsg.renderGraphic), cutoffRect, Opacity::Opaque());
				if (nextHeight > BOUNDS.height) break;
			}
		};

		void refreshTheme() {
			auto newTheme = Cache::SystemOrBlack();
			if (newTheme == currentTheme) return;
			currentTheme = newTheme;
			scrollBox.SetWindowskin(currentTheme);
			for (int i = 0; i < messages.size(); i++) {
				messages[i].dirty = true;
			}
		}

		void addChatEntry(ChatEntry* messageData) {
			DrawableChatEntry dMsg = DrawableChatEntry(messageData);
			buildMessageGraphic(dMsg);
			messages.push_back(dMsg);

			if (messageVisible(dMsg, visibilityFlags)) {
				scrollContentHeight += dMsg.renderGraphic->GetRect().height;
				refreshScroll();
			}
		}

		void removeChatEntry(ChatEntry* messageData) {
			unsigned int nMsgs = messages.size();
			for (int i = 0; i < nMsgs; i++) {
				DrawableChatEntry& dMsg = messages[i];
				if (dMsg.messageData == messageData) {
					if (messageVisible(dMsg, visibilityFlags)) {
						scrollContentHeight -= dMsg.renderGraphic->GetRect().height;
						refreshScroll();
					}
					messages.erase(messages.begin() + i);
					break;
				}
			}
		}

		void setScroll(int s) {
			scrollPosition = s;
			refreshScroll();
		}

		void scroll(int delta) {
			setScroll(scrollPosition + delta);
		}

		void showScrollBar(bool v) {
			scrollBox.SetVisible(v);
		}

		void toggleVisibilityFlag(Chat_Integrated::VisibilityType v) {
			unsigned short newVisibilityFlags = visibilityFlags ^ v;
			unsigned int newContentHeight = 0;
			int preAnchorY = -scrollPosition;
			int postAnchorY = -scrollPosition;
			bool anchored = false;

			for (int i = messages.size() - 1; i >= 0; i--) {
				bool preVis = messageVisible(messages[i], visibilityFlags);
				bool postVis = messageVisible(messages[i], newVisibilityFlags);
				unsigned int msgHeight = messages[i].renderGraphic->GetRect().height;
				if (postVis) newContentHeight += msgHeight;

				if (!anchored) {
					if (preVis) preAnchorY += msgHeight;
					if (postVis) postAnchorY += msgHeight;
					bool validAnchor = preVis && postVis;
					if (validAnchor && preAnchorY > 0) {
						anchored = true;
					}
				}
			}
			scrollContentHeight = newContentHeight;
			int scrollDelta = postAnchorY - preAnchorY;
			scrollPosition += scrollDelta;
			refreshScroll();
			visibilityFlags = newVisibilityFlags;
		}
	};

	////////////////
	////////////////

	class DrawableChat : public Drawable {
		const unsigned int panelBleed = 16;
		const unsigned int panelFrame = 4;
		const unsigned int statusHeight = 24;
		const unsigned int typeHeight = 24;
		const unsigned int fullscreenIconMargin = 10;

		DrawableChatLog dLog;
		DrawableTypeBox dType;
		DrawableOnlineStatus dStatus;
		Window_Base backPanel;

		void updateTypePanel() {
			if (dType.IsVisible()) {
				const int f = -8;
				const auto formRect = dType.getFormBounds();
				backPanel.SetCursorRect(Rect(f + formRect.x - SCREEN_TARGET_WIDTH, f + formRect.y + panelBleed, formRect.width, formRect.height));
			} else {
				backPanel.SetCursorRect(Rect(0, 0, 0, 0));
			}
		}
	public:
		DrawableChat() : Drawable(2106632960, Drawable::Flags::Global),
			backPanel(SCREEN_TARGET_WIDTH, -panelBleed, CHAT_WIDTH + panelBleed, SCREEN_TARGET_HEIGHT + panelBleed * 2, Drawable::Flags::Global),
			dLog(SCREEN_TARGET_WIDTH + panelFrame, statusHeight, CHAT_WIDTH - panelFrame, SCREEN_TARGET_HEIGHT - statusHeight),
			dType(SCREEN_TARGET_WIDTH + panelFrame, SCREEN_TARGET_HEIGHT - typeHeight, CHAT_WIDTH - panelFrame, typeHeight),
			dStatus(SCREEN_TARGET_WIDTH + panelFrame, 0, CHAT_WIDTH - panelFrame - fullscreenIconMargin, statusHeight) {
			DrawableMgr::Register(this);
			backPanel.SetZ(2106632959);
			dType.SetVisible(false);
		}

		void Draw(Bitmap& dst) { }

		void addLogEntry(ChatEntry* msg) {
			dLog.addChatEntry(msg);
		}

		void removeLogEntry(ChatEntry* msg) {
			dLog.removeChatEntry(msg);
		}

		void setStatusConnection(bool conn) {
			dStatus.setConnectionStatus(conn);
		}

		void setStatusRoom(unsigned int roomID) {
			dStatus.setRoomStatus(roomID);
		}

		void refreshTheme() {
			backPanel.SetWindowskin(Cache::SystemOrBlack());
			dLog.refreshTheme();
			dType.refreshTheme();
			dStatus.refreshTheme();
		}

		void updateTypeText(std::u32string text, unsigned int caretSeekTail, unsigned int caretSeekHead) {
			dType.updateTypeText(text);
			dType.seekCaret(caretSeekTail, caretSeekHead);
		}

		void updateTypeCaret(unsigned int caretSeekTail, unsigned int caretSeekHead) {
			dType.seekCaret(caretSeekTail, caretSeekHead);
		}

		void showTypeLabel(std::string label) {
			dType.setLabel(label);
			updateTypePanel();
		}

		void scrollUp() {
			dLog.scroll(+4);
		}

		void scrollDown() {
			dLog.scroll(-4);
		}

		void setFocus(bool focused) {
			dType.setFocus(focused);
			updateTypePanel();
			dLog.showScrollBar(focused);
			if (focused) {
				dLog.setHeight(SCREEN_TARGET_HEIGHT - statusHeight - typeHeight);
			} else {
				dLog.setHeight(SCREEN_TARGET_HEIGHT - statusHeight);
				dLog.setScroll(0);
			}
		}

		void toggleVisibilityFlag(Chat_Integrated::VisibilityType v) {
			dLog.toggleVisibilityFlag(v);
		}

		DrawableTypeBox& getTypeBox() {
			return dType;
		}
	};

	////////////////
	////////////////

	bool chatFocused = false;

	std::unique_ptr<DrawableChat> chatBox;
	std::vector<std::unique_ptr<ChatEntry>> chatLog;

	void addLogEntry(std::string a, std::string b, std::string c, Chat_Integrated::VisibilityType v) {
		chatLog.push_back(std::make_unique<ChatEntry>(a, b, c, v));
		chatBox->addLogEntry(chatLog.back().get());
		if (chatLog.size() > MAXMESSAGES) {
			chatBox->removeLogEntry(chatLog.front().get());
			chatLog.erase(chatLog.begin());
		}
	}

	void processAndSendMessage(std::u32string text) {
		std::string utf8text = Utils::EncodeUTF(text);
		if (utf8text.empty()) return;

		// Send chat message
		if (utf8text[0] == '!') {
			utf8text = utf8text.substr(1);
			// Global chat
			OChatMsgPacket msgPacket(utf8text, getClientUsername(), DataPacketFlag::broadcastForGame);
			sendMessage((unsigned char*)&msgPacket, sizeof(msgPacket));
		} else {
			// Local chat
			OChatMsgPacket msgPacket(utf8text, getClientUsername(), DataPacketFlag::broadcastForMap);
			sendMessage((unsigned char*)&msgPacket, sizeof(msgPacket));
		}
		chatBox->getTypeBox().clearText();
	}

	void initialize() {
		chatBox = std::make_unique<DrawableChat>();
	}

	void setFocus(bool focused) {
		chatFocused = focused;
		chatBox->setFocus(focused);
		#ifdef __EMSCRIPTEN__
		EM_ASM({
			window.parent.EasyRPGMultiplayer.focusChatInput();
		});
		#endif
	}

	void inputsFocusUnfocus() {
		if (Input::IsSystemTriggered(Input::InputButton::CHAT_FOCUS)) {
			setFocus(true);
		} else if (Input::IsSystemTriggered(Input::InputButton::CHAT_UNFOCUS)) {
			setFocus(false);
		}
	}

	void inputsLog() {
		if (!chatFocused) return;
		if (Input::IsSystemPressed(Input::InputButton::CHAT_UP)) {
			chatBox->scrollUp();
		}
		if (Input::IsSystemPressed(Input::InputButton::CHAT_DOWN)) {
			chatBox->scrollDown();
		}
		if (Input::IsSystemTriggered(Input::InputButton::CHAT_TOGGLE_GLOBAL)) {
			chatBox->toggleVisibilityFlag(CV_GLOBAL);
		}
	}

	void processInputs() {
		inputsFocusUnfocus();
		inputsLog();

		if (chatFocused) {
			chatBox->getTypeBox().updateCaretBlink();
		}
	}
}

void Chat_Integrated::refresh() {
	if (chatBox == nullptr) {
		initialize();
	} else {
		chatBox->refreshTheme();
	}
}

void Chat_Integrated::update() {
	if (chatBox == nullptr) return;
	processInputs();
}

void Chat_Integrated::gotMessage(std::string name, std::string trip, std::string msg, std::string src) {
	if (chatBox == nullptr) return;
	addLogEntry(
		(src == "G" ? "G←" : "") + name,
		":\n",
		"\u00A0" + msg,
		src == "G" ? CV_GLOBAL : CV_LOCAL
	);
}

void Chat_Integrated::gotInfo(std::string msg) {
	if (chatBox == nullptr) return;
	auto leadingSpaces = msg.find_first_not_of(' ');
	auto trim = msg.substr(leadingSpaces != std::string::npos ? leadingSpaces : 0);
	addLogEntry("", trim, "", CV_LOCAL);
}

void Chat_Integrated::setStatusConnection(bool status) {
	if (chatBox == nullptr) return;
	chatBox->setStatusConnection(status);
}

void Chat_Integrated::setStatusRoom(unsigned int roomID) {
	if (chatBox == nullptr) return;
	chatBox->setStatusRoom(roomID);
}

void Chat_Integrated::toggleGlobalChat() {
	if (chatBox == nullptr) return;
	chatBox->toggleVisibilityFlag(CV_GLOBAL);
}

bool Chat_Integrated::HasInstance() {
	return chatBox != nullptr;
}

bool Chat_Integrated::GetFocus() {
	return chatFocused;
}

void Chat_Integrated::SetFocus(bool focused) {
	setFocus(focused);
}

void Chat_Integrated::ProcessTextInput(SDL_Event& evnt) {
	if (chatBox == nullptr) return;
	chatBox->getTypeBox().handleTextInput(evnt.text.text);
}

void Chat_Integrated::ProcessKeyDown(SDL_Event& evnt) {
	if (chatBox == nullptr) return;
	bool shift = (evnt.key.mod & SDL_KMOD_SHIFT) != 0;
	if((evnt.key.key == SDLK_RETURN || evnt.key.key == SDLK_KP_ENTER) && !shift) 
	{
		processAndSendMessage(chatBox->getTypeBox().getText());
		return;
	}
	chatBox->getTypeBox().handleKeyDown(evnt.key.key, evnt.key.mod);
}