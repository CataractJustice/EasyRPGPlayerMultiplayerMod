/*
 * This file is part of EasyRPG Player.
 *
 * EasyRPG Player is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * EasyRPG Player is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with EasyRPG Player. If not, see <http://www.gnu.org/licenses/>.
 */

#include "multiplayer/teleport_finder.h"

#include "bitmap.h"
#include "cache.h"
#include "color.h"
#include "drawable_mgr.h"
#include "font.h"
#include "game_event.h"
#include "game_map.h"
#include "game_player.h"
#include "game_screen.h"
#include "game_system.h"
#include "main_data.h"
#include "multiplayer/nametags.h"
#include "multiplayer/settings.h"
#include "multiplayer/typingbubble.h"
#include "player.h"
#include "scene.h"
#include "scene_map.h"
#include "text.h"
#include "utils.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>

namespace {

struct TeleportDirectionLabel {
	std::unique_ptr<Nametags::NametagSprite> sprite;
	std::string text;
	int width = 0;
	int height = 0;
};

struct TeleportGroup {
	int label_id = 0;
	int target_map_id = 0;
	double screen_x = 0.0;
	double screen_y = 0.0;
	int top_screen_y = 0;
};

std::map<int, TeleportDirectionLabel> teleport_labels;
std::map<int, std::string> map_location_names;
int label_map_id = 0;
std::string label_system_name;

std::string GetTeleportDestinationName(int map_id) {
	const auto location = map_location_names.find(map_id);
	if (location != map_location_names.end() && !location->second.empty()) {
		return location->second;
	}

	const std::string_view map_name = Game_Map::GetMapName(map_id);
	if (!map_name.empty()) {
		return std::string(map_name);
	}
	return std::to_string(map_id);
}

void SetLabelBitmap(TeleportDirectionLabel& label, const std::string& text, const std::string& system_name) {
	FontRef font = Font::Tiny();
	if (!font) {
		label.sprite->SetBitmap(nullptr);
		label.width = 0;
		label.height = 0;
		return;
	}

	const Rect text_size = Text::GetSize(*font, text);
	if (text_size.width <= 0 || text_size.height <= 0) {
		label.sprite->SetBitmap(nullptr);
		label.width = 0;
		label.height = 0;
		return;
	}

	BitmapRef system = Cache::System(system_name);
	if (!system) {
		system = Cache::SystemOrBlack();
	}

	BitmapRef bitmap = Bitmap::Create(text_size.width, text_size.height, Color(0, 0, 0, 0));
	if (!bitmap) {
		label.sprite->SetBitmap(nullptr);
		label.width = 0;
		label.height = 0;
		return;
	}

	Text::Draw(*bitmap, 0, 0, *font, *system, 0, text);
	label.sprite->SetBitmap(bitmap);
	label.sprite->SetOx(text_size.width / 2);
	label.sprite->SetOy(text_size.height);
	label.width = text_size.width;
	label.height = text_size.height;
	label.text = text;
}

bool IsOffscreen(int x, int y) {
	return x + 12 <= 0 || x - 12 >= Player::screen_width
		|| y <= 0 || y - 32 >= Player::screen_height;
}

int GetClosestWrappedCoordinate(int coordinate, int origin, int map_size, bool loops) {
	if (!loops || map_size <= 0) {
		return coordinate;
	}

	const int delta = coordinate - origin;
	return origin + Utils::PositiveModulo(delta + map_size / 2, map_size) - map_size / 2;
}

int GetTileDistance(int first, int second, int map_size, bool loops) {
	int distance = std::abs(first - second);
	if (loops && map_size > 0) {
		distance %= map_size;
		distance = std::min(distance, map_size - distance);
	}
	return distance;
}

bool AreAdjacent(const Multiplayer::ActiveTeleport& first, const Multiplayer::ActiveTeleport& second) {
	const int dx = GetTileDistance(first.event_x, second.event_x, Game_Map::GetTilesX(), Game_Map::LoopHorizontal());
	const int dy = GetTileDistance(first.event_y, second.event_y, Game_Map::GetTilesY(), Game_Map::LoopVertical());
	return dx <= 1 && dy <= 1;
}

std::vector<TeleportGroup> GroupAdjacentTeleports(
	const std::vector<Multiplayer::ActiveTeleport>& teleports,
	int player_x,
	int player_y) {
	std::vector<TeleportGroup> groups;
	std::vector<bool> visited(teleports.size(), false);
	const int map_width = Game_Map::GetTilesX() * TILE_SIZE;
	const int map_height = Game_Map::GetTilesY() * TILE_SIZE;

	for (size_t seed = 0; seed < teleports.size(); ++seed) {
		if (visited[seed]) {
			continue;
		}

		visited[seed] = true;
		std::vector<size_t> pending = { seed };
		TeleportGroup group;
		group.label_id = teleports[seed].event_id;
		group.target_map_id = teleports[seed].target_map_id;
		int top_screen_y = std::numeric_limits<int>::max();
		double total_x = 0.0;
		double total_y = 0.0;

		for (size_t current = 0; current < pending.size(); ++current) {
			const Multiplayer::ActiveTeleport& teleport = teleports[pending[current]];
			group.label_id = std::min(group.label_id, teleport.event_id);

			const int screen_x = GetClosestWrappedCoordinate(
				teleport.event_screen_x, player_x, map_width, Game_Map::LoopHorizontal());
			const int screen_y = GetClosestWrappedCoordinate(
				teleport.event_screen_y, player_y, map_height, Game_Map::LoopVertical());
			total_x += screen_x;
			total_y += screen_y;
			top_screen_y = std::min(top_screen_y, screen_y);

			for (size_t candidate = 0; candidate < teleports.size(); ++candidate) {
				if (visited[candidate]
					|| teleports[candidate].target_map_id != group.target_map_id
					|| !AreAdjacent(teleport, teleports[candidate])) {
					continue;
				}
				visited[candidate] = true;
				pending.push_back(candidate);
			}
		}

		const double count = static_cast<double>(pending.size());
		group.screen_x = total_x / count;
		group.screen_y = total_y / count;
		group.top_screen_y = top_screen_y;
		groups.push_back(group);
	}

	return groups;
}

void PlaceLabel(TeleportDirectionLabel& label, const TeleportGroup& group) {
	const int screen_w = Player::screen_width;
	const int screen_h = Player::screen_height;
	const int event_x = static_cast<int>(std::lround(group.screen_x));
	const int event_y = static_cast<int>(std::lround(group.screen_y));

	if (!IsOffscreen(event_x, event_y)) {
		label.sprite->SetX(std::clamp(event_x, label.width / 2 + 1, std::max(label.width / 2 + 1, screen_w - label.width / 2 - 1)));
		label.sprite->SetY(std::clamp(group.top_screen_y - 32 - 2, label.height + 1, std::max(label.height + 1, screen_h - 1)));
		return;
	}

	const double center_x = screen_w * 0.5;
	const double center_y = screen_h * 0.5;
	const double dx = group.screen_x - center_x;
	const double dy = group.screen_y - 32 - center_y;
	if (dx == 0.0 && dy == 0.0) {
		return;
	}

	constexpr double margin = 6.0;
	const double half_w = std::max(1.0, center_x - margin);
	const double half_h = std::max(1.0, center_y - margin);
	const double tx = dx != 0.0 ? half_w / std::abs(dx) : std::numeric_limits<double>::infinity();
	const double ty = dy != 0.0 ? half_h / std::abs(dy) : std::numeric_limits<double>::infinity();
	const double t = std::min(tx, ty);
	const int edge_x = static_cast<int>(std::lround(center_x + dx * t));
	const int edge_y = static_cast<int>(std::lround(center_y + dy * t));
	label.sprite->SetX(std::clamp(edge_x, label.width / 2 + 1, std::max(label.width / 2 + 1, screen_w - label.width / 2 - 1)));
	label.sprite->SetY(std::clamp(edge_y, label.height + 1, std::max(label.height + 1, screen_h - 1)));
}

} // namespace

namespace Multiplayer {

std::vector<ActiveTeleport> GetActiveTeleports() {
	std::vector<ActiveTeleport> teleports;

	const auto& events = Game_Map::GetEvents();
	for (const Game_Event& event : events) {
		const lcf::rpg::EventPage* page = event.GetActivePage();
		if (!page) {
			continue;
		}

		for (const lcf::rpg::EventCommand& com : page->event_commands) {
			if (com.code != static_cast<int32_t>(lcf::rpg::EventCommand::Code::Teleport)
				|| com.parameters.size() < 3) {
				continue;
			}

			ActiveTeleport teleport;
			teleport.event_id = event.GetId();
			teleport.event_x = event.GetX();
			teleport.event_y = event.GetY();
			teleport.event_screen_x = event.GetScreenX();
			teleport.event_screen_y = event.GetScreenY();
			teleport.target_map_id = com.parameters[0];
			if (teleport.target_map_id != Game_Map::GetMapId()) {
				teleports.push_back(teleport);
			}
			break;
		}
	}

	return teleports;
}

void SetMapLocationName(int map_id, const std::string& location_name) {
	if (map_id > 0 && !location_name.empty()) {
		map_location_names[map_id] = location_name;
	}
}

void UpdateTeleportDirections() {
	auto scene_map = Scene::Find(Scene::SceneType::Map);
	if (!scene_map || !Main_Data::game_player) {
		return;
	}

	MapDrawableListScope scope;
	if (!Settings::teleportDirections) {
		teleport_labels.clear();
		label_map_id = Game_Map::GetMapId();
		return;
	}

	const int map_id = Game_Map::GetMapId();
	if (label_map_id != map_id) {
		teleport_labels.clear();
		label_map_id = map_id;
	}

	const std::string system_name(Main_Data::game_system->GetSystemName());
	const bool system_changed = system_name != label_system_name;
	label_system_name = system_name;

	const std::vector<ActiveTeleport> teleports = GetActiveTeleports();
	const std::vector<TeleportGroup> groups = GroupAdjacentTeleports(
		teleports, Main_Data::game_player->GetScreenX(), Main_Data::game_player->GetScreenY());
	std::set<int> active_label_ids;
	for (const TeleportGroup& group : groups) {
		const std::string text = GetTeleportDestinationName(group.target_map_id);
		auto [it, inserted] = teleport_labels.try_emplace(group.label_id);
		TeleportDirectionLabel& label = it->second;
		if (inserted) {
			label.sprite = std::make_unique<Nametags::NametagSprite>();
		}
		if (inserted || label.text != text || system_changed) {
			SetLabelBitmap(label, text, system_name);
		}
		active_label_ids.insert(group.label_id);
		label.sprite->SetVisible(true);
		label.sprite->SetZ(Priority_Maximum - 1);
		label.sprite->SetTone(Main_Data::game_screen->GetTone());
		PlaceLabel(label, group);
	}

	for (auto it = teleport_labels.begin(); it != teleport_labels.end();) {
		if (active_label_ids.find(it->first) == active_label_ids.end()) {
			it = teleport_labels.erase(it);
		} else {
			++it;
		}
	}
}

void ClearTeleportDirections() {
	auto scene_map = Scene::Find(Scene::SceneType::Map);
	if (scene_map) {
		MapDrawableListScope scope;
		teleport_labels.clear();
	} else {
		teleport_labels.clear();
	}
	label_map_id = 0;
}

} // namespace Multiplayer
