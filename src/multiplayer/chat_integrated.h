#pragma once
#include <string>
#include <SDL3/SDL_events.h>

/**
 * Integrated (in-game) chat panel.
 *
 * Shared by both builds: the panel, message log, typing box and status line
 * are drawn by this module.
 *
 * Browser build (__EMSCRIPTEN__): display only. The web chat in the frontend
 * owns text input, keyboard/clipboard handling, message submission, the
 * username prompt and networking. It forwards what it shows through
 * addMessage(), setInputState() and showInfo().
 *
 * Standalone build: self-contained. The panel handles typing
 * (ProcessTextInput/ProcessKeyDown), the username prompt, sends chat packets
 * and shows received messages (gotMessage).
 */
namespace Chat_Integrated {
	enum VisibilityType {
		CV_LOCAL = 1,
		CV_GLOBAL = 2
	};

	/**
	 * Runtime switch for the integrated chat. Set from the command line
	 * (--integrated-chat / --no-integrated-chat) before the UI is created.
	 * While disabled the chat is never created and all other functions no-op.
	 */
	bool IsEnabled();
	void SetEnabled(bool enabled);

	void refresh();
	void update();

	void gotMessage(std::string name, std::string trip, std::string msg, std::string src);
	void setStatusConnection(bool status);
	void setStatusRoom(unsigned int roomID);
	void toggleGlobalChat();

	/** Scroll the message log smoothly by arrow key steps, positive goes up (older) */
	void ScrollLog(int steps);
	/**
	 * Mouse wheel at x (main surface coordinates). Scrolls the message log and
	 * returns true when the pointer is over the chat panel, so the game can
	 * ignore that wheel movement. notches: positive goes up.
	 */
	bool ProcessMouseWheel(int x, float notches);
	/**
	 * Touch drag (main surface coordinates). A finger that goes down on the chat
	 * panel and moves up or down scrolls the message log, like on a phone.
	 * phase: 0 = finger down, 1 = finger moved, 2 = finger up / cancelled.
	 * Returns true while the finger is dragging the log, so the game can ignore it.
	 */
	bool ProcessTouchDrag(int phase, long long fingerId, int x, int y);

	/** Show an informational/error line in the chat log */
	void showInfo(std::string msg);
	void clearMessages();

	bool HasInstance();
	bool GetFocus();
	void SetFocus(bool focused);

#ifdef __EMSCRIPTEN__
	/** A message displayed by the web chat */
	void addMessage(std::string author, std::string message, bool isGlobal, bool isPersonal);
	/**
	 * State of the web chat input (or username prompt) to display.
	 * visible: the web chat shows this input even without focus (username form).
	 * focused: the web input has the keyboard (caret shown).
	 * anchor/caret are character (code point) indices: the selection runs
	 * from anchor to caret, no selection when they are equal.
	 */
	void setInputState(bool visible, bool focused, std::string label, std::string text, int anchor, int caret);
	/** Ask the web chat to focus its input (Tab in game) */
	void RequestInputFocus();
#else
	void ProcessTextInput(SDL_Event& evnt);
	void ProcessKeyDown(SDL_Event& evnt);
#endif
}
