#pragma once
#include <string>
#include <SDL3/SDL_events.h>

namespace Chat_Integrated {
	enum VisibilityType {
		CV_LOCAL = 1,
		CV_GLOBAL = 2
	};

	void refresh();
	void update();

	void gotMessage(std::string name, std::string trip, std::string msg, std::string src);
	void gotInfo(std::string msg);
	void setStatusConnection(bool status);
	void setStatusRoom(unsigned int roomID);
	void toggleGlobalChat();

	bool HasInstance();
	bool GetFocus();
	void SetFocus(bool focused);
	void ProcessTextInput(SDL_Event& evnt);
	void ProcessKeyDown(SDL_Event& evnt);
	void setChatInputState(bool focused, const std::string& inputText, int caretPosition, int selectionStart, int selectionEnd);
	void fireMessage();
}