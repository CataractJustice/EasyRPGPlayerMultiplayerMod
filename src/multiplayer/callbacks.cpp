#include <cstdlib>
#include <string>
#include "connection.h"
#include "packets/nametagpacket.h"
#include "packets/chatmsgpacket.h"
#include "settings.h"
#include "multiplayerstate.h"
#include "init.h"
#include "multiplayercharacter.h"
#include "output.h"
#include "main_data.h"
#include "game_system.h"
#include "nametagscache.h"
#ifdef CHAT_INTEGRATED
#include "chat_integrated.h"
#endif
#ifdef __EMSCRIPTEN__
#include <emscripten/bind.h>
void sendName(const std::string& username) {
	if(username.length() > max_nametag_byte_length - 1) return;
	ONametagPacket nametagPacket(username);
	sendMessage((unsigned char*)&nametagPacket, sizeof(nametagPacket));
	setClientUsername(username);
}

void sendChatMessage(const std::string& text, const std::string nametag, bool isGlobal) {
	if(text.length() > max_chat_message_length - 1) return;
	unsigned char flags = isGlobal ? DataPacketFlag::broadcastForGame : DataPacketFlag::broadcastForMap;
	OChatMsgPacket chatPacket(text, nametag, flags);
    sendMessage((unsigned char*)&chatPacket, sizeof(chatPacket));
	if(Settings::chatBubbles) CreateOwnTextBubble(text);
}

void setShowOwnNametag(bool show) 
{
	setShouldDisplayOwnNametag(show);
}

int getMapPlayerCount() 
{
	return MultiplayerCharacter::GetPlayerCount();
}

//This is used to set multiplayer character nametag and chaches the nametag even if no character was present
void setUserNametagById(const std::string& userId64, const std::string& username) 
{
	char* end = nullptr;
	const uint64_t userId = std::strtoull(userId64.c_str(), &end, 10);
	if (userId64.empty() || end == userId64.c_str() || *end != '\0')
	{
		return;
	}
	storeUserNametag(userId, username);
	// The name arrives after a web request: by then the player may have left the room
	// or the room may have changed. Look the player up without adding anything:
	// `characters[userId]` would add an empty entry for them and the game would
	// crash using it in the next frame.
	auto character = MultiplayerCharacter::GetPlayer(userId);
	if (!character)
	{
		return;
	}
	character->SetNametag(username);
}

std::string getSystemGraphicName() 
{
	return std::string(Main_Data::game_system->GetSystemName());
}

void showConnectionMessageInChat(const std::string& username) 
{
	Chat_Integrated::showInfo(username + " joined.");
}

EMSCRIPTEN_BINDINGS(my_module) {
    emscripten::function("sendName", &sendName);
    emscripten::function("sendChatMessage", &sendChatMessage);
	emscripten::function("setShowOwnNametag", &setShowOwnNametag);
	emscripten::function("setOwnSprite", &setCustomSprite);
	emscripten::function("unsetOwnSprite", &restoreRealSprite);
	emscripten::function("getMapPlayerCount", &getMapPlayerCount);
	emscripten::function("setUserNametagById", &setUserNametagById);
#ifdef CHAT_INTEGRATED
	// Integrated chat display, fed by the web chat (frontend integrated-chat.js)
	emscripten::function("addChatMessage", &Chat_Integrated::addMessage);
	emscripten::function("setChatInputState", &Chat_Integrated::setInputState);
	emscripten::function("showChatInfo", &Chat_Integrated::showInfo);
	emscripten::function("clearChatMessages", &Chat_Integrated::clearMessages);
	// Chat keys pressed while the web chat input has the keyboard
	emscripten::function("scrollChat", &Chat_Integrated::ScrollLog);
	emscripten::function("toggleChatGlobalVisibility", &Chat_Integrated::toggleGlobalChat);
	emscripten::function("getSystemGraphicName", &getSystemGraphicName);
	emscripten::function("showConnectionMessageInChat", &showConnectionMessageInChat);
#endif
}
#endif