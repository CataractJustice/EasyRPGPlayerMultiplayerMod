#include <iostream>
#include "connection.h"
#include "output.h"
#include "packets/basepacket.h"
#include "multiplayercharacter.h"
#include "packets/connectpacket.h"
#include "packets/inmappacket.h"
#include "packets/disconnectpacket.h"
#include "datapacketshandler.h"
#include "init.h"
#include "multiplayerstate.h"
#include "npc_sync.h"
#include "credentials.h"
#include "chat_integrated.h"
#ifdef __EMSCRIPTEN__
#include <emscripten/websocket.h>
EMSCRIPTEN_WEBSOCKET_T emsocket;

EM_BOOL onEmOpen(int eventType, const EmscriptenWebSocketOpenEvent *websocketEvent, void *userData) {
	return EM_TRUE;
}

EM_BOOL onEmClose(int eventType, const EmscriptenWebSocketCloseEvent *websocketEvent, void *userData) {
	emscripten_websocket_deinitialize();
	return EM_TRUE;
}

EM_BOOL onEmMessage(int eventType, const EmscriptenWebSocketMessageEvent *websocketEvent, void *userData) {
	onMessage(websocketEvent->data, websocketEvent->numBytes);
	return EM_TRUE;
}

#else
#include <queue>
#include <mutex>
#include <ixwebsocket/IXNetSystem.h>
#include <ixwebsocket/IXWebSocket.h>
#include <ixwebsocket/IXUserAgent.h>

ix::WebSocket* webSocketPtr;
std::queue<std::pair<unsigned char*, unsigned int>> packetQ;
std::mutex packetQLock;
#endif

Credentials g_credentials;

void onMessageAsync(unsigned char* data, unsigned int byteLength) 
{
	#ifndef __EMSCRIPTEN__
	packetQLock.lock();
	unsigned char* msgcopy = new unsigned char[byteLength];
	memcpy(msgcopy, data, byteLength);
	packetQ.push({msgcopy, byteLength});
	packetQLock.unlock();
	#endif
}

void Connect(std::string url, std::string game, Credentials credentials) 
{
	g_credentials = credentials;
	std::string connectionURL = url + "?game=" + game;
	#ifdef __EMSCRIPTEN__
	//create emscripten WS//
	EmscriptenWebSocketCreateAttributes ws_attrs = {
		connectionURL.c_str(),
		"binary",
		EM_TRUE
	};

	emsocket = emscripten_websocket_new(&ws_attrs);
	emscripten_websocket_set_onopen_callback(emsocket, NULL, onEmOpen);

	emscripten_websocket_set_onclose_callback(emsocket, NULL, onEmClose);
	emscripten_websocket_set_onmessage_callback(emsocket, NULL, onEmMessage);
	#else
	ix::initNetSystem();
	webSocketPtr = new ix::WebSocket();
	ix::WebSocket& webSocket = *webSocketPtr;
	webSocket.setUrl(connectionURL.c_str());
	webSocket.setHandshakeTimeout(5);
	webSocket.disablePerMessageDeflate();
	
	if (!g_credentials.authToken.empty()) {
		webSocket.setExtraHeaders({{"Cookie", "auth_token=" + g_credentials.authToken}});
	}
	
	Output::Debug("Multiplayer Setting WebSocket callbacks.");
	webSocket.setOnMessageCallback([](const ix::WebSocketMessagePtr& msg)
		{
			if (msg->type == ix::WebSocketMessageType::Message)
			{
				onMessageAsync((unsigned char*)(msg->str.c_str()), msg->str.length());
			}
			else if (msg->type == ix::WebSocketMessageType::Open)
			{
				Output::Debug("Multiplayer WebSocket open.");
			}
			else if (msg->type == ix::WebSocketMessageType::Error)
			{
				if(msg->errorInfo.http_status)
					Output::Warning("IXWebSocket error: {}", msg->errorInfo.reason);
				else
					Output::Warning("{}", "Unknow IXWebSocket error");
			} 
			else if(msg->type == ix::WebSocketMessageType::Close) 
			{
				Output::Debug("Multiplayer WebSocket connection closed: {}.", msg->closeInfo.reason);
			}
		}
	);

	Output::Debug("Multiplayer Starting WebSocket.");
	webSocket.start();
	#endif
}

int reconnectTimeout = 200;
const int sendStateTimeout = 60;
int sendStateTimeoutCounter = sendStateTimeout;

void ConnectionUpdate() 
{
	#ifndef __EMSCRIPTEN__
	while (true) 
	{
		std::pair<unsigned char*, unsigned int> packetPair = {0,0};
		packetQLock.lock();
		if(packetQ.size() == 0) 
		{
			packetQLock.unlock();
			break;
		}
		packetPair = packetQ.front();
		packetQ.pop();
		packetQLock.unlock();

		onMessage(packetPair.first, packetPair.second);
		delete[] packetPair.first;
	}
	#else
	unsigned short readyState = 0;
	static bool wasConnected = false;
	static bool sentInitialState = false;

	if (emsocket != 0 &&
		emscripten_websocket_get_ready_state(emsocket, &readyState)
			== EMSCRIPTEN_RESULT_SUCCESS &&
		readyState == 1) 
	{
		if (!wasConnected) {
			Chat_Integrated::setStatusConnection(true);
			EM_ASM({
				window.parent.EasyRPGMultiplayer.setConnection(true);
			});
			wasConnected = true;
			sendStateTimeoutCounter = sendStateTimeout;
			sentInitialState = false;
		}
		if (!sentInitialState) {
			if (sendStateTimeoutCounter > 0) {
				sendStateTimeoutCounter--;
			}
			if (sendStateTimeoutCounter <= 0) {
				if (getCurrentMapId() >= 0) {
					ChangeMap(getCurrentMapId());
				}
				sendAllSettings();
				sendConnectionNotification();
				sentInitialState = true;
			}
		}
	}
	else 
	{
		if (wasConnected) {
			Chat_Integrated::setStatusConnection(false);
			wasConnected = false;
		}
		reconnectTimeout--;
		if(reconnectTimeout <= 0) 
		{
			Connect(getServerURL(), getGameName(), g_credentials);
			reconnectTimeout = 300;
			EM_ASM({
				window.parent.EasyRPGMultiplayer.setConnection(false);
			});
		}
	}
	#endif
}

void sendMessage(unsigned char* data, unsigned int byteLength) 
{
	#ifdef __EMSCRIPTEN__
	unsigned short readyState = 0;

	if (emsocket != 0 &&
		emscripten_websocket_get_ready_state(emsocket, &readyState)
			== EMSCRIPTEN_RESULT_SUCCESS &&
		readyState == 1) {

		emscripten_websocket_send_binary(emsocket, data, byteLength);
	}
	#else
	webSocketPtr->sendBinary(ix::IXWebSocketSendData((char*)data, byteLength));
	#endif
}

namespace
{
	// connect, inmap and disconnect packets: who, and (newer servers) for which room.
	struct RoomPacketInfo
	{
		uint64_t accountId = 0;
		bool hasRoom = false;
		unsigned int mapId = 0;
	};

	// Older servers don't send the room: the packet ends after the account id.
	constexpr unsigned int LEGACY_ROOM_PACKET_SIZE = sizeof(IncomingPacket) + sizeof(uint64_t);

	bool ReadRoomPacket(const unsigned char* data, unsigned int byteLength, RoomPacketInfo& info)
	{
		static_assert(sizeof(ConnectPacket) == sizeof(InMapPacket) && sizeof(InMapPacket) == sizeof(DisconnectPacket),
			"connect, inmap and disconnect packets share one layout");
		if(byteLength == sizeof(InMapPacket))
		{
			InMapPacket packet;
			memcpy(&packet, data, byteLength);
			info.accountId = packet.accountId;
			info.mapId = packet.mapId;
			info.hasRoom = true;
			return true;
		}
		if(byteLength == LEGACY_ROOM_PACKET_SIZE)
		{
			memcpy(&info.accountId, data + sizeof(IncomingPacket), sizeof(uint64_t));
			return true;
		}
		return false;
	}

	// Packets can arrive after we moved to another room (they were sent while we
	// were still in the old one). The room they carry tells those apart.
	bool IsForOtherRoom(const RoomPacketInfo& info)
	{
		return info.hasRoom && info.mapId != getCurrentMapId();
	}
}

void onMessage(unsigned char* data, unsigned int byteLength)
{
	if(byteLength < sizeof(IncomingPacket))
	{
		Output::Warning("Rejected multiplayer packet with invalid header");
		return;
	}
	IncomingPacket packet;
	memcpy(&packet, data, sizeof(packet));
	switch (packet.type)
	{
	case IPacketType::connect:
	case IPacketType::inmap:
	{
		RoomPacketInfo info;
		if(!ReadRoomPacket(data, byteLength, info)) return;
		if(IsForOtherRoom(info)) return;
		// With the room known the player is certainly here. Without it (older
		// server) they only count as here once they send data for this room.
		MultiplayerCharacter::MakeCharacter(info.accountId, info.hasRoom);
	}
	break;

	case IPacketType::disconnect:
	{
		RoomPacketInfo info;
		if(!ReadRoomPacket(data, byteLength, info)) return;
		// Someone leaving the room we already left: nobody to remove here
		if(IsForOtherRoom(info)) return;
		if (MultiplayerCharacter::GetPlayer(info.accountId)) {
			ShowConnectionInfo(info.accountId, false);
		}
		MultiplayerCharacter::RemovePlayer(info.accountId);
	}
	break;

	case IPacketType::mdata:
	{
		if(sizeof(IDataPacket) > byteLength) return;
		Output::Debug("Data packet received");
		HandleDataPacket(data, byteLength);
	}
	break;
	
	case IPacketType::id: 
	{
		//Multiplayer to-do: save id if it ever going to be needed.
	}
	break;

	case IPacketType::npcowner:
	{
		if(byteLength != 7) return;
		unsigned short map_id = 0;
		unsigned int owner_id = 0;
		memcpy(&map_id, data + 1, sizeof(map_id));
		memcpy(&owner_id, data + 3, sizeof(owner_id));
		NpcSync::SetMapOwner(map_id, owner_id);
	}
	break;

	case IPacketType::npcstate:
	{
		if(byteLength < 9) return;
		unsigned short map_id = 0;
		memcpy(&map_id, data + 1, sizeof(map_id));
		NpcSync::HandleState(map_id, data + 7, byteLength - 7);
	}
	break;

	case IPacketType::clientid:
	{
		if(byteLength != 5) return;
		unsigned int client_id = 0;
		memcpy(&client_id, data + 1, sizeof(client_id));
		NpcSync::SetClientId(client_id);
	}
	break;
	}
}

void ConnectionClose()
{
	#ifdef __EMSCRIPTEN__
	#else
	webSocketPtr->stop();
	#endif
}

void ConnectionReconnect()
{
	#ifdef __EMSCRIPTEN__
	// Closes the sockets, ConnectionUpdate opens a new connection
	emscripten_websocket_deinitialize();
	#else
	if (webSocketPtr) {
		webSocketPtr->stop();
		webSocketPtr->start();
	}
	#endif
}