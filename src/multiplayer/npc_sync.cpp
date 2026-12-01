#include "npc_sync.h"

#include <cstring>
#include <charconv>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "filefinder.h"
#include "game_event.h"
#include "game_map.h"
#include "multiplayer/connection.h"
#include "multiplayer/multiplayerstate.h"
#include "multiplayer/settings.h"
#include "output.h"

namespace {
	using Json = nlohmann::json;

	struct Rule {
		bool whitelist = false;
		std::set<int> events;

		bool Allows(int event_id) const
		{
			const bool listed = events.count(event_id) != 0;
			return whitelist ? listed : !listed;
		}
	};

	const std::set<std::string> sync_types = {"position", "sprite", "activity"};
	std::map<std::string, Rule> default_rules;
	std::map<int, std::map<std::string, Rule>> map_rules;
	std::map<std::pair<int, std::string>, std::string> last_sent;
	std::map<std::pair<int, std::string>, Json> received_states;
	unsigned int client_id = 0;
	unsigned int map_owner_id = 0;
	int rules_loaded = 0;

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
		return setting_enabled && GetRule(getCurrentMapId(), type).Allows(event_id);
	}

	void SendState(int event_id, const Json& state)
	{
		const std::string payload = state.dump();
		std::vector<unsigned char> packet(3 + payload.size());
		packet[0] = 2;
		packet[1] = static_cast<unsigned char>(event_id & 0xff);
		packet[2] = static_cast<unsigned char>((event_id >> 8) & 0xff);
		std::memcpy(packet.data() + 3, payload.data(), payload.size());
		sendMessage(packet.data(), static_cast<unsigned int>(packet.size()));
	}

	void SendIfChanged(int event_id, const std::string& type, Json state)
	{
		state["type"] = type;
		const std::string encoded = state.dump();
		const auto key = std::make_pair(event_id, type);
		auto previous = last_sent.find(key);
		if (previous != last_sent.end() && previous->second == encoded) {
			return;
		}
		last_sent[key] = encoded;
		SendState(event_id, state);
	}

	bool ReadInteger(const Json& state, const char* key, int min, int max, int& value)
	{
		auto field = state.find(key);
		if (field == state.end() || !field->is_number_integer()) {
			return false;
		}
		if (field->is_number_unsigned()) {
			const auto parsed = field->get<std::uint64_t>();
			if (parsed > static_cast<std::uint64_t>(max)) {
				return false;
			}
			value = static_cast<int>(parsed);
			return true;
		}
		const auto parsed = field->get<std::int64_t>();
		if (parsed < min || parsed > max) return false;
		value = static_cast<int>(parsed);
		return true;
	}

	bool ApplyState(Game_Event& event, int event_id, const std::string& type, const Json& state)
	{
		if (type == "position") {
			int x = 0;
			int y = 0;
			int direction = 0;
			int facing = 0;
			int remaining = 0;
			int begin_x = 0;
			int begin_y = 0;
			if (!ReadInteger(state, "x", 0, 65535, x) ||
					!ReadInteger(state, "y", 0, 65535, y) ||
					!ReadInteger(state, "direction", 0, 7, direction) ||
					!ReadInteger(state, "facing", 0, 3, facing) ||
					!ReadInteger(state, "remaining", 0, SCREEN_TILE_SIZE, remaining) ||
					!ReadInteger(state, "beginX", 0, 65535, begin_x) ||
					!ReadInteger(state, "beginY", 0, 65535, begin_y) ||
					!state.contains("jumping") || !state["jumping"].is_boolean()) {
				Output::Warning("Rejected invalid NPC position state for event {}", event_id);
				return false;
			}
			event.SetX(x);
			event.SetY(y);
			event.SetDirection(direction);
			event.SetFacing(facing);
			event.SetJumping(state["jumping"].get<bool>());
			event.SetBeginJumpX(begin_x);
			event.SetBeginJumpY(begin_y);
			event.SetRemainingStep(remaining);
		} else if (type == "sprite") {
			if (!state.contains("name") || !state["name"].is_string() ||
					!state.contains("index") || !state["index"].is_number_integer() ||
					!state.contains("hidden") || !state["hidden"].is_boolean()) {
				Output::Warning("Rejected invalid NPC sprite state for event {}", event_id);
				return false;
			}
			const std::string name = state["name"].get<std::string>();
			int index = 0;
			int transparency = 0;
			if (name.size() > 128 || !ReadInteger(state, "index", 0, 255, index) ||
					!ReadInteger(state, "transparency", 0, 7, transparency)) {
				Output::Warning("Rejected out-of-range NPC sprite state for event {}", event_id);
				return false;
			}
			event.SetSpriteGraphic(name, index);
			event.SetSpriteHidden(state["hidden"].get<bool>());
			event.SetTransparency(transparency);
		} else if (type == "activity") {
			if (!state.contains("active") || !state["active"].is_boolean()) {
				Output::Warning("Rejected invalid NPC activity state for event {}", event_id);
				return false;
			}
			event.SetActive(state["active"].get<bool>());
		}
		return true;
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
		map_owner_id = 0;
		last_sent.clear();
		received_states.clear();
	}

	void SetClientId(unsigned int id)
	{
		client_id = id;
		last_sent.clear();
	}

	void SetMapOwner(int map_id, unsigned int owner_id)
	{
		if (map_id != getCurrentMapId()) {
			return;
		}
		const bool became_owner = owner_id != 0 && owner_id == client_id && map_owner_id != owner_id;
		map_owner_id = owner_id;
		if (became_owner) {
			last_sent.clear();
		}
	}

	void HandleState(int map_id, const unsigned char* data, unsigned int length)
	{
		if (map_id != getCurrentMapId() || length < 3) {
			return;
		}
		const int event_id = data[0] | (static_cast<int>(data[1]) << 8);
		if (event_id <= 0) {
			return;
		}
		const std::string payload(reinterpret_cast<const char*>(data + 2), length - 2);
		Json state = Json::parse(payload, nullptr, false);
		if (state.is_discarded() || !state.is_object() || !state.contains("type") || !state["type"].is_string()) {
			Output::Warning("Rejected malformed NPC sync state for event {}", event_id);
			return;
		}

		const std::string type = state["type"].get<std::string>();
		if (!sync_types.count(type)) {
			return;
		}
		Initialize();
		if (!GetRule(getCurrentMapId(), type).Allows(event_id)) {
			return;
		}
		const auto key = std::make_pair(event_id, type);
		received_states[key] = state;
		if (!IsEnabled(type, event_id)) {
			return;
		}
		Game_Event* event = Game_Map::GetEvent(event_id);
		if (!event) {
			return;
		}
		if (!ApplyState(*event, event_id, type, state)) {
			received_states.erase(key);
			return;
		}
	}

	void Update()
	{
		if (getCurrentMapId() <= 0) {
			return;
		}
		if (client_id == 0 || map_owner_id != client_id) {
			for (const auto& entry : received_states) {
				Game_Event* event = Game_Map::GetEvent(entry.first.first);
				if (event && IsEnabled(entry.first.second, entry.first.first)) {
					ApplyState(*event, entry.first.first, entry.first.second, entry.second);
				}
			}
			return;
		}

		for (auto& event : Game_Map::GetEvents()) {
			const int event_id = event.GetId();
			if (IsEnabled("position", event_id)) {
				SendIfChanged(event_id, "position", {
					{"x", event.GetX()},
					{"y", event.GetY()},
					{"direction", event.GetDirection()},
					{"facing", event.GetFacing()},
					{"jumping", event.IsJumping()},
					{"remaining", event.GetRemainingStep()},
					{"beginX", event.GetBeginJumpX()},
					{"beginY", event.GetBeginJumpY()}
				});
			}
			if (IsEnabled("sprite", event_id)) {
				SendIfChanged(event_id, "sprite", {
					{"name", event.GetSpriteName()},
					{"index", event.GetSpriteIndex()},
					{"hidden", event.IsSpriteHidden()},
					{"transparency", event.GetTransparency()}
				});
			}
			if (IsEnabled("activity", event_id)) {
				SendIfChanged(event_id, "activity", {
					{"active", event.IsActive()}
				});
			}
		}
	}

	bool ShouldControlEventMovement(int event_id)
	{
		return !IsEnabled("position", event_id) || map_owner_id == 0 || map_owner_id == client_id;
	}
}
