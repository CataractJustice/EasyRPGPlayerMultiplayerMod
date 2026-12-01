#include "npc_sync.h"

#include <cstring>
#include <charconv>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "filefinder.h"
#include "main_data.h"
#include "game_event.h"
#include "game_map.h"
#include "multiplayer/connection.h"
#include "multiplayer/multiplayercharacter.h"
#include "multiplayer/multiplayerstate.h"
#include "multiplayer/packets/datapacket.h"
#include "multiplayer/settings.h"
#include "output.h"
#include "scene.h"

namespace {
	using Json = nlohmann::json;

	struct Rule {
		bool whitelist = false;
		std::set<int> events;
		std::set<int> allow_side_effects;

		bool Allows(int event_id) const
		{
			const bool listed = events.count(event_id) != 0;
			return whitelist ? listed : !listed;
		}

		bool AllowsMovementSideEffects(int event_id) const
		{
			return allow_side_effects.count(event_id) != 0
					|| (whitelist && events.count(event_id) != 0);
		}
	};

	const std::set<std::string> sync_types = {"position", "sprite", "activity"};
	std::map<std::string, Rule> default_rules;
	std::map<int, std::map<std::string, Rule>> map_rules;
	std::map<std::pair<int, unsigned char>, std::vector<unsigned char>> last_sent;
	std::map<std::pair<int, unsigned char>, std::vector<unsigned char>> received_states;
	std::map<int, std::pair<int, int>> last_positions;
	std::map<int, unsigned int> position_owners;
	std::map<int, unsigned int> metadata_owners;
	std::map<int, unsigned char> last_capabilities;
	std::map<std::pair<int, unsigned int>, std::uint64_t> event_sync_requests;
	std::map<int, bool> last_event_sync_requests;
	struct MovementIntent {
		std::uint64_t owner_id;
		unsigned int client_id;
		bool towards;
	};
	std::map<std::pair<int, unsigned int>, MovementIntent> movement_intents;
	std::map<int, unsigned char> last_movement_modes;
	unsigned int client_id = 0;
	int last_availability = -1;
	int rules_loaded = 0;

	enum MessageType : unsigned char {
		message_event_owner = 0,
		message_client_id = 1,
		message_state = 2,
		message_availability = 3,
		message_event_capabilities = 4,
		message_event_movement = 5,
		message_event_sync_request = 6
	};

	enum ControlChannel : unsigned char {
		control_position = 0,
		control_metadata = 1
	};

	enum StateType : unsigned char {
		state_position = 0,
		state_sprite = 1,
		state_activity = 2
	};

	bool IsActiveMapScene()
	{
		return getCurrentMapId() > 0 && Scene::instance && Scene::instance->type == Scene::Map;
	}

	unsigned int GetControlOwner(const std::map<int, unsigned int>& owners, int event_id)
	{
		auto owner = owners.find(event_id);
		return owner == owners.end() ? 0 : owner->second;
	}

	unsigned int ReadU16(const unsigned char* data)
	{
		return static_cast<unsigned int>(data[0]) |
			(static_cast<unsigned int>(data[1]) << 8);
	}

	unsigned int ReadU32(const unsigned char* data)
	{
		return ReadU16(data) | (ReadU16(data + 2) << 16);
	}

	void AppendU16(std::vector<unsigned char>& data, unsigned int value)
	{
		data.push_back(static_cast<unsigned char>(value & 0xff));
		data.push_back(static_cast<unsigned char>((value >> 8) & 0xff));
	}

	void AppendU32(std::vector<unsigned char>& data, unsigned int value)
	{
		AppendU16(data, value);
		AppendU16(data, value >> 16);
	}

	unsigned char StateTypeForName(const std::string& type)
	{
		if (type == "position") return state_position;
		if (type == "sprite") return state_sprite;
		return state_activity;
	}

	const std::string& StateName(unsigned char type)
	{
		static const std::string position = "position";
		static const std::string sprite = "sprite";
		static const std::string activity = "activity";
		return type == state_position ? position : type == state_sprite ? sprite : activity;
	}

	void SendDataPacket(const std::vector<unsigned char>& payload)
	{
		ODataPacket header;
		header.flags = DataPacketFlag::broadcastForMap;
		header.slot = DataPacketSlot::npcsync;
		std::vector<unsigned char> packet(sizeof(header) + payload.size());
		std::memcpy(packet.data(), &header, sizeof(header));
		std::memcpy(packet.data() + sizeof(header), payload.data(), payload.size());
		sendMessage(packet.data(), static_cast<unsigned int>(packet.size()));
	}

	Rule ReadRule(const Json& value, const std::string& type)
	{
		Rule rule;
		if (!value.is_object()) {
			Output::Warning("NPC sync config for {} must be an object", type);
			return rule;
		}

		if (value.contains("mode") && value["mode"].is_string()) {
			const std::string mode = value["mode"].get<std::string>();
			if (mode == "whitelist") {
				rule.whitelist = true;
			} else if (mode != "blacklist") {
				Output::Warning("Unknown NPC sync mode '{}' for {}", mode, type);
				rule.whitelist = true;
			}
		} else if (value.contains("mode")) {
			Output::Warning("NPC sync mode for {} must be a string", type);
			rule.whitelist = true;
		}

		if (value.contains("events")) {
			if (!value["events"].is_array()) {
				Output::Warning("NPC sync events for {} must be an array", type);
			} else {
				for (const auto& event : value["events"]) {
					if (!event.is_number_integer()) {
						Output::Warning("Ignoring non-integer NPC event id in {}", type);
						continue;
					}
					if (event.is_number_unsigned()) {
						const auto id = event.get<std::uint64_t>();
						if (id == 0 || id > 65535) {
							Output::Warning("Ignoring out-of-range NPC event id in {}", type);
							continue;
						}
						rule.events.insert(static_cast<int>(id));
						continue;
					}
					const auto id = event.get<std::int64_t>();
					if (id <= 0 || id > 65535) {
						Output::Warning("Ignoring out-of-range NPC event id in {}", type);
						continue;
					}
					rule.events.insert(static_cast<int>(id));
				}
			}
		}

		if (value.contains("allowSideEffects")) {
			if (!value["allowSideEffects"].is_array()) {
				Output::Warning("NPC sync allowSideEffects for {} must be an array", type);
			} else {
				for (const auto& event : value["allowSideEffects"]) {
					if (!event.is_number_integer()) {
						Output::Warning("Ignoring non-integer NPC side-effect event id in {}", type);
						continue;
					}
					if (event.is_number_unsigned()) {
						const auto id = event.get<std::uint64_t>();
						if (id == 0 || id > 65535) {
							Output::Warning("Ignoring out-of-range NPC side-effect event id in {}", type);
							continue;
						}
						rule.allow_side_effects.insert(static_cast<int>(id));
						continue;
					}
					const auto id = event.get<std::int64_t>();
					if (id <= 0 || id > 65535) {
						Output::Warning("Ignoring out-of-range NPC side-effect event id in {}", type);
						continue;
					}
					rule.allow_side_effects.insert(static_cast<int>(id));
				}
			}
		}
		return rule;
	}

	void ReadRuleSet(const Json& value, std::map<std::string, Rule>& rules)
	{
		if (!value.is_object()) {
			Output::Warning("NPC sync rule set must be an object");
			return;
		}
		for (auto it = value.begin(); it != value.end(); ++it) {
			if (!sync_types.count(it.key())) {
				Output::Warning("Ignoring unknown NPC sync type '{}'", it.key());
			}
		}
		for (const auto& type : sync_types) {
			if (value.contains(type)) {
				rules[type] = ReadRule(value[type], type);
			}
		}
	}

	const Rule& GetRule(int map_id, const std::string& type)
	{
		auto map = map_rules.find(map_id);
		if (map != map_rules.end()) {
			auto rule = map->second.find(type);
			if (rule != map->second.end()) {
				return rule->second;
			}
		}
		return default_rules.at(type);
	}

	bool IsEnabled(const std::string& type, int event_id)
	{
		NpcSync::Initialize();
		bool setting_enabled = false;
		if (type == "position") {
			setting_enabled = Settings::npcSync;
		} else if (type == "sprite") {
			setting_enabled = Settings::npcSpriteSync;
		} else if (type == "activity") {
			setting_enabled = Settings::npcActivitySync;
		}
		const Rule& rule = GetRule(getCurrentMapId(), type);
		if (!setting_enabled || !rule.Allows(event_id)) {
			return false;
		}
		if (type == "position") {
			Game_Event* event = Game_Map::GetEvent(event_id);
			if (!event || !event->GetActivePage()) {
				return false;
			}
			switch (event->GetActivePage()->move_type) {
			case lcf::rpg::EventPage::MoveType_random:
				break;
			case lcf::rpg::EventPage::MoveType_stationary:
			case lcf::rpg::EventPage::MoveType_vertical:
				if (!Settings::npcStationaryVerticalMovementSync) {
					return false;
				}
				break;
			case lcf::rpg::EventPage::MoveType_toward:
			case lcf::rpg::EventPage::MoveType_away:
				if (!Settings::npcPlayerDependentMovementSync) {
					return false;
				}
				break;
			default:
				return false;
			}
			if (event->HasMovementSideEffects()
					&& !rule.AllowsMovementSideEffects(event_id)) {
				return false;
			}
		}
		return true;
	}

	void SendIfChanged(int event_id, unsigned char type, std::vector<unsigned char> state)
	{
		const auto key = std::make_pair(event_id, type);
		auto previous = last_sent.find(key);
		if (previous != last_sent.end() && previous->second == state) {
			return;
		}
		last_sent[key] = state;
		SendDataPacket(state);
	}

	bool ApplyState(Game_Event& event, int event_id, const std::vector<unsigned char>& state)
	{
		if (state.size() < 4 || state[0] != message_state ||
				static_cast<int>(ReadU16(state.data() + 1)) != event_id) {
			return false;
		}

		switch (state[3]) {
		case state_position: {
			if (state.size() != 15) {
				break;
			}
			const unsigned int direction = state[8];
			const unsigned int facing = state[9];
			const unsigned int jumping = state[10];
			const unsigned int x = ReadU16(state.data() + 4);
			const unsigned int y = ReadU16(state.data() + 6);
			if (direction > 7 || facing > 3 || jumping > 1) {
				break;
			}
			event.SetDirection(direction);
			event.SetFacing(facing);
			if (jumping) {
				if (event.GetX() != static_cast<int>(x) || event.GetY() != static_cast<int>(y) ||
						!event.IsJumping()) {
					event.SetBeginJumpX(ReadU16(state.data() + 11));
					event.SetBeginJumpY(ReadU16(state.data() + 13));
					event.SetX(x);
					event.SetY(y);
					event.SetJumping(true);
					event.SetRemainingStep(SCREEN_TILE_SIZE);
				}
			} else if (event.GetX() != static_cast<int>(x) || event.GetY() != static_cast<int>(y)) {
				int dx = static_cast<int>(x) - event.GetX();
				int dy = static_cast<int>(y) - event.GetY();
				if (Game_Map::LoopHorizontal()) {
					const int width = Game_Map::GetTilesX();
					if (dx > width / 2) dx -= width;
					else if (dx < -width / 2) dx += width;
				}
				if (Game_Map::LoopVertical()) {
					const int height = Game_Map::GetTilesY();
					if (dy > height / 2) dy -= height;
					else if (dy < -height / 2) dy += height;
				}
				const bool adjacent = dx == Game_Character::GetDxFromDirection(direction)
						&& dy == Game_Character::GetDyFromDirection(direction);
				event.SetX(x);
				event.SetY(y);
				event.SetJumping(false);
				event.SetRemainingStep(adjacent ? SCREEN_TILE_SIZE : 0);
			}
			last_positions[event_id] = {static_cast<int>(x), static_cast<int>(y)};
			return true;
		}
		case state_sprite: {
			if (state.size() < 8) {
				break;
			}
			const unsigned int name_length = state[7];
			if (name_length > 128 || state.size() != 8 + name_length ||
					state[5] > 1 || state[6] > 7) {
				break;
			}
			event.SetSpriteGraphic(std::string(
				reinterpret_cast<const char*>(state.data() + 8), name_length), state[4]);
			event.SetSpriteHidden(state[5] != 0);
			event.SetTransparency(state[6]);
			return true;
		}
		case state_activity:
			if (state.size() == 5 && state[4] <= 1) {
				event.SetActive(state[4] != 0);
				return true;
			}
			break;
		}
		Output::Warning("Rejected invalid binary NPC sync state for event {}", event_id);
		return false;
	}
}

namespace NpcSync {
	void Initialize()
	{
		for (const auto& type : sync_types) {
			default_rules.try_emplace(type, Rule{});
		}
		if (rules_loaded) {
			return;
		}
		auto game_filesystem = FileFinder::Game();
		if (!game_filesystem) {
			return;
		}
		rules_loaded = 1;

		auto input = game_filesystem.OpenInputStream("NPCSync.json");
		if (!input) {
			return;
		}
		Json config = Json::parse(input, nullptr, false);
		if (config.is_discarded() || !config.is_object()) {
			Output::Warning("NPCSync.json is not a valid JSON object");
			return;
		}

		if (config.contains("defaults")) {
			ReadRuleSet(config["defaults"], default_rules);
		}
		if (!config.contains("maps")) {
			return;
		}
		if (!config["maps"].is_object()) {
			Output::Warning("NPCSync.json 'maps' must be an object");
			return;
		}

		for (auto it = config["maps"].begin(); it != config["maps"].end(); ++it) {
			int map_id = 0;
			const std::string& map_key = it.key();
			auto parsed = std::from_chars(map_key.data(), map_key.data() + map_key.size(), map_id);
			if (parsed.ec != std::errc{} || parsed.ptr != map_key.data() + map_key.size()) {
				Output::Warning("Ignoring invalid map id '{}' in NPCSync.json", it.key());
				continue;
			}
			if (map_id <= 0 || !it.value().is_object()) {
				Output::Warning("Ignoring invalid NPC sync rules for map {}", it.key());
				continue;
			}
			ReadRuleSet(it.value(), map_rules[map_id]);
		}
	}

	void MapChanged(int map_id)
	{
		if (map_id == getCurrentMapId()) {
			return;
		}
		position_owners.clear();
		metadata_owners.clear();
		last_capabilities.clear();
		last_event_sync_requests.clear();
		last_movement_modes.clear();
		last_availability = -1;
		last_sent.clear();
		received_states.clear();
		last_positions.clear();
		movement_intents.clear();
		event_sync_requests.clear();
	}

	void SetClientId(unsigned int id)
	{
		client_id = id;
		last_availability = -1;
		last_capabilities.clear();
		last_event_sync_requests.clear();
		last_movement_modes.clear();
		last_sent.clear();
	}

	void SetAvailability(bool available)
	{
		const int value = available ? 1 : 0;
		if (client_id == 0) {
			last_availability = -1;
		} else if (last_availability != value) {
			SendDataPacket({message_availability, static_cast<unsigned char>(value)});
			last_availability = value;
		}
		last_capabilities.clear();
		last_event_sync_requests.clear();
		last_movement_modes.clear();
	}

	void HandleDataPacket(unsigned char* data, int length)
	{
		if (length < static_cast<int>(sizeof(IDataPacket))) {
			return;
		}
		IDataPacket header;
		std::memcpy(&header, data, sizeof(header));
		if (header.slot != DataPacketSlot::npcsync) {
			return;
		}
		const unsigned int payload_length = static_cast<unsigned int>(length - sizeof(header));
		const unsigned char* payload = data + sizeof(header);
		if (payload_length == 0) {
			return;
		}

		if (payload[0] == message_client_id) {
			if (header.scope == DataPacketScope::direct && payload_length == 5) {
				SetClientId(ReadU32(payload + 1));
			}
			return;
		}
		if (header.scope != DataPacketScope::map || header.mapId != static_cast<unsigned int>(getCurrentMapId())) {
			return;
		}

		if (payload[0] == message_event_movement) {
			if (payload_length != 8) {
				return;
			}
			const int event_id = static_cast<int>(ReadU16(payload + 1));
			const unsigned int movement_client_id = ReadU32(payload + 3);
			const unsigned char movement = payload[7];
			if (event_id == 0 || movement_client_id == 0 || movement > 2) {
				return;
			}
			const auto key = std::make_pair(event_id, movement_client_id);
			if (movement == 0) {
				movement_intents.erase(key);
			} else {
				movement_intents[key] = {
					header.ownerId,
					movement_client_id,
					movement == 1
				};
			}
			return;
		}

		if (payload[0] == message_event_sync_request) {
			if (payload_length != 8) {
				return;
			}
			const int event_id = static_cast<int>(ReadU16(payload + 1));
			const unsigned int request_client_id = ReadU32(payload + 3);
			const unsigned char wants_sync = payload[7];
			if (event_id == 0 || request_client_id == 0 || wants_sync > 1) {
				return;
			}
			const auto key = std::make_pair(event_id, request_client_id);
			if (wants_sync == 0) {
				event_sync_requests.erase(key);
			} else {
				event_sync_requests[key] = header.ownerId;
			}
			return;
		}

		if (payload[0] == message_event_owner) {
			if (payload_length != 8 || ReadU16(payload + 1) == 0 || payload[3] > control_metadata) {
				return;
			}
			const int event_id = static_cast<int>(ReadU16(payload + 1));
			const unsigned int owner_id = ReadU32(payload + 4);
			auto& owners = payload[3] == control_position ? position_owners : metadata_owners;
			owners[event_id] = owner_id;
			if (owner_id == client_id) {
				last_sent.clear();
			}
			return;
		}

		if (payload[0] != message_state || payload_length < 4) {
			return;
		}
		const int event_id = static_cast<int>(ReadU16(payload + 1));
		const unsigned char state_type = payload[3];
		if (event_id == 0 || state_type > state_activity) {
			return;
		}
		if (state_type == state_position &&
				(payload_length != 15 || payload[8] > 7 || payload[9] > 3 || payload[10] > 1)) {
			Output::Warning("Rejected malformed NPC position packet for event {}", event_id);
			return;
		}
		const std::string& type = StateName(state_type);
		Initialize();
		if (!GetRule(getCurrentMapId(), type).Allows(event_id)) {
			return;
		}
		const auto key = std::make_pair(event_id, state_type);
		std::vector<unsigned char> state(payload, payload + payload_length);
		Game_Event* event = Game_Map::GetEvent(event_id);
		if (state_type == state_position) {
			if (!event) {
				received_states[key] = std::move(state);
			} else if (!IsEnabled(type, event_id)) {
				received_states.erase(key);
			} else if ((event->IsMoving() || event->IsJumping()) &&
					(event->GetX() != static_cast<int>(ReadU16(payload + 4)) ||
					event->GetY() != static_cast<int>(ReadU16(payload + 6)))) {
				received_states[key] = std::move(state);
			} else {
				received_states.erase(key);
				ApplyState(*event, event_id, state);
			}
			return;
		}
		received_states[key] = state;
		if (event && IsEnabled(type, event_id) && !ApplyState(*event, event_id, state)) {
			received_states.erase(key);
		}
	}

	void Update()
	{
		if (getCurrentMapId() <= 0) {
			return;
		}
		const bool available = IsActiveMapScene();
		if (client_id != 0) {
			const int availability = available ? 1 : 0;
			if (last_availability != availability) {
				SendDataPacket({message_availability, static_cast<unsigned char>(availability)});
				last_availability = availability;
			}
			if (!available) {
				last_capabilities.clear();
				last_event_sync_requests.clear();
				last_movement_modes.clear();
			}
		}

		for (auto it = received_states.begin(); it != received_states.end();) {
			Game_Event* event = Game_Map::GetEvent(it->first.first);
			if (!event) {
				++it;
				continue;
			}
			const std::string& type = StateName(it->first.second);
			if (!IsEnabled(type, it->first.first)) {
				it = received_states.erase(it);
				continue;
			}
			if (it->first.second == state_position) {
				const unsigned int x = ReadU16(it->second.data() + 4);
				const unsigned int y = ReadU16(it->second.data() + 6);
				if ((event->IsMoving() || event->IsJumping()) &&
						(event->GetX() != static_cast<int>(x) || event->GetY() != static_cast<int>(y))) {
					++it;
					continue;
				}
				ApplyState(*event, it->first.first, it->second);
				it = received_states.erase(it);
			} else {
				ApplyState(*event, it->first.first, it->second);
				++it;
			}
		}

		std::set<int> active_events;
		for (auto& event : Game_Map::GetEvents()) {
			const int event_id = event.GetId();
			active_events.insert(event_id);
			if (available && client_id != 0) {
				unsigned char capabilities = 0;
				if (IsEnabled("position", event_id)) {
					capabilities |= 1;
				}
				if (IsEnabled("sprite", event_id) || IsEnabled("activity", event_id)) {
					capabilities |= 2;
				}
				const auto previous_capabilities = last_capabilities.find(event_id);
				if (previous_capabilities == last_capabilities.end()
						? capabilities != 0
						: previous_capabilities->second != capabilities) {
					std::vector<unsigned char> report{message_event_capabilities};
					AppendU16(report, event_id);
					report.push_back(capabilities);
					SendDataPacket(report);
				}
				last_capabilities[event_id] = capabilities;

				const bool wants_event_sync = IsEnabled("position", event_id);
				const auto previous_event_sync = last_event_sync_requests.find(event_id);
				if (wants_event_sync || (previous_event_sync != last_event_sync_requests.end()
						&& previous_event_sync->second != wants_event_sync)) {
					std::vector<unsigned char> report{message_event_sync_request};
					AppendU16(report, event_id);
					AppendU32(report, client_id);
					report.push_back(wants_event_sync ? 1 : 0);
					SendDataPacket(report);
				}
				last_event_sync_requests[event_id] = wants_event_sync;

				unsigned char movement = 0;
				if (Settings::npcPlayerDependentMovementSync && IsEnabled("position", event_id)) {
					const auto* page = event.GetActivePage();
					if (page && page->move_type == lcf::rpg::EventPage::MoveType_toward) {
						movement = 1;
					} else if (page && page->move_type == lcf::rpg::EventPage::MoveType_away) {
						movement = 2;
					}
				}
				const auto previous_movement = last_movement_modes.find(event_id);
				if (movement != 0 || (previous_movement != last_movement_modes.end()
						&& previous_movement->second != movement)) {
					std::vector<unsigned char> report{message_event_movement};
					AppendU16(report, event_id);
					AppendU32(report, client_id);
					report.push_back(movement);
					SendDataPacket(report);
				}
				last_movement_modes[event_id] = movement;
			}

			const std::pair<int, int> position{event.GetX(), event.GetY()};
			const auto previous = last_positions.find(event_id);
			const bool new_tile = previous != last_positions.end() && previous->second != position;
			last_positions[event_id] = position;
			const bool controls_position = client_id != 0
					&& GetControlOwner(position_owners, event_id) == client_id;
			const bool controls_metadata = client_id != 0
					&& GetControlOwner(metadata_owners, event_id) == client_id;
			if (controls_position && new_tile && (event.IsMoving() || event.IsJumping())
					&& IsEnabled("position", event_id)) {
				std::vector<unsigned char> state{message_state};
				AppendU16(state, event_id);
				state.push_back(state_position);
				AppendU16(state, event.GetX());
				AppendU16(state, event.GetY());
				state.push_back(event.GetDirection());
				state.push_back(event.GetFacing());
				state.push_back(event.IsJumping() ? 1 : 0);
				AppendU16(state, event.GetBeginJumpX());
				AppendU16(state, event.GetBeginJumpY());
				SendDataPacket(state);
			}
			if (controls_metadata && IsEnabled("sprite", event_id)) {
				const std::string name = event.GetSpriteName();
				if (name.size() <= 128) {
					std::vector<unsigned char> state{message_state};
					AppendU16(state, event_id);
					state.push_back(state_sprite);
					state.push_back(event.GetSpriteIndex());
					state.push_back(event.IsSpriteHidden() ? 1 : 0);
					state.push_back(event.GetTransparency());
					state.push_back(static_cast<unsigned char>(name.size()));
					state.insert(state.end(), name.begin(), name.end());
					SendIfChanged(event_id, state_sprite, std::move(state));
				}
			}
			if (controls_metadata && IsEnabled("activity", event_id)) {
				std::vector<unsigned char> state{message_state};
				AppendU16(state, event_id);
				state.push_back(state_activity);
				state.push_back(event.IsActive() ? 1 : 0);
				SendIfChanged(event_id, state_activity, std::move(state));
			}
		}
		for (auto it = last_positions.begin(); it != last_positions.end();) {
			if (!active_events.count(it->first)) {
				it = last_positions.erase(it);
			} else {
				++it;
			}
		}
		for (auto it = last_capabilities.begin(); it != last_capabilities.end();) {
			if (!active_events.count(it->first)) {
				it = last_capabilities.erase(it);
			} else {
				++it;
			}
		}
		for (auto it = last_event_sync_requests.begin(); it != last_event_sync_requests.end();) {
			if (!active_events.count(it->first)) {
				it = last_event_sync_requests.erase(it);
			} else {
				++it;
			}
		}
		for (auto it = last_movement_modes.begin(); it != last_movement_modes.end();) {
			if (!active_events.count(it->first)) {
				it = last_movement_modes.erase(it);
			} else {
				++it;
			}
		}
	}

	bool ShouldControlEventMovement(int event_id)
	{
		if (!IsActiveMapScene()) {
			return false;
		}
		if (!IsEnabled("position", event_id)) {
			return true;
		}
		const unsigned int owner_id = GetControlOwner(position_owners, event_id);
		return owner_id == 0 || client_id == 0 || owner_id == client_id;
	}

	bool ShouldUseClosestPlayerTarget(int event_id)
	{
		return Settings::npcPlayerDependentMovementSync && IsEnabled("position", event_id);
	}

	bool IsEventSyncEnabled(int event_id)
	{
		return IsEnabled("position", event_id);
	}

	bool ClientWantsEventSync(int event_id, std::uint64_t player_id)
	{
		for (const auto& request : event_sync_requests) {
			if (request.first.first == event_id && request.second == player_id) {
				return true;
			}
		}
		return false;
	}

	Game_Character* GetClosestPlayerMovementTarget(
			int event_id, const Game_Character& character, bool& towards)
	{
		if (!ShouldUseClosestPlayerTarget(event_id)) {
			return nullptr;
		}

		Game_Character* closest = nullptr;
		std::uint64_t closest_id = 0;
		std::uint64_t closest_distance = 0;
		const int map_width = Game_Map::GetTilesX();
		const int map_height = Game_Map::GetTilesY();
		auto distance_squared = [&](const Game_Character& player) {
			int dx = std::abs(character.GetX() - player.GetX());
			int dy = std::abs(character.GetY() - player.GetY());
			if (Game_Map::LoopHorizontal() && map_width > 0) {
				dx %= map_width;
				dx = std::min(dx, map_width - dx);
			}
			if (Game_Map::LoopVertical() && map_height > 0) {
				dy %= map_height;
				dy = std::min(dy, map_height - dy);
			}
			return static_cast<std::uint64_t>(dx) * dx
					+ static_cast<std::uint64_t>(dy) * dy;
		};
		auto consider = [&](Game_Character* player, std::uint64_t id, bool move_towards) {
			if (!player) {
				return;
			}
			const auto distance = distance_squared(*player);
			if (!closest || distance < closest_distance
					|| (distance == closest_distance && id < closest_id)) {
				closest = player;
				closest_id = id;
				closest_distance = distance;
				towards = move_towards;
			}
		};

		Game_Event* event = Game_Map::GetEvent(event_id);
		const auto* page = event ? event->GetActivePage() : nullptr;
		if (page && page->move_type == lcf::rpg::EventPage::MoveType_toward) {
			consider(Main_Data::game_player.get(), client_id, true);
		} else if (page && page->move_type == lcf::rpg::EventPage::MoveType_away) {
			consider(Main_Data::game_player.get(), client_id, false);
		}

		for (const auto& entry : movement_intents) {
			const auto& intent = entry.second;
			if (entry.first.first != event_id || intent.client_id == client_id) {
				continue;
			}
			Game_Character* player = nullptr;
			auto remote = MultiplayerCharacter::GetPlayer(intent.owner_id);
			if (remote && remote->IsConfirmed()) {
				player = remote.get();
			}
			consider(player, intent.client_id, intent.towards);
		}
		return closest;
	}

	Game_Character* GetClosestPlayer(const Game_Character& character)
	{
		Game_Character* closest = Main_Data::game_player.get();
		if (!closest) {
			return nullptr;
		}

		const int map_width = Game_Map::GetTilesX();
		const int map_height = Game_Map::GetTilesY();
		auto distance_squared = [&](const Game_Character& player) {
			int dx = std::abs(character.GetX() - player.GetX());
			int dy = std::abs(character.GetY() - player.GetY());
			if (Game_Map::LoopHorizontal() && map_width > 0) {
				dx %= map_width;
				dx = std::min(dx, map_width - dx);
			}
			if (Game_Map::LoopVertical() && map_height > 0) {
				dy %= map_height;
				dy = std::min(dy, map_height - dy);
			}
			return static_cast<std::uint64_t>(dx) * dx
					+ static_cast<std::uint64_t>(dy) * dy;
		};

		auto closest_distance = distance_squared(*closest);
		for (const auto& entry : MultiplayerCharacter::characters) {
			const auto& player = entry.second;
			if (!player || !player->IsConfirmed()) {
				continue;
			}
			const auto distance = distance_squared(*player);
			if (distance < closest_distance) {
				closest = player.get();
				closest_distance = distance;
			}
		}
		return closest;
	}
}
