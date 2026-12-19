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
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>

namespace {

constexpr size_t kPathBufferSize = 500 * 500;
constexpr int kPathBitmapMargin = 128;
constexpr uint32_t kUnreachablePathDistance = std::numeric_limits<uint32_t>::max();
constexpr uint32_t kQueuedTileFlag = 0x80000000u;
constexpr uint32_t kQueueEnd = 0x3fffffffu;
constexpr uint32_t kQueueIndexMask = 0x3fffffffu;

struct PathBuffer {
	std::array<uint32_t, kPathBufferSize> values;

	PathBuffer() {
		values.fill(kUnreachablePathDistance);
	}
};

PathBuffer path_buffer;

template <typename Callback>
void ForEachNeighbor(int x, int y, Callback&& callback) {
	constexpr int offsets_x[] = { 0, 1, 0, -1 };
	constexpr int offsets_y[] = { -1, 0, 1, 0 };
	for (size_t direction = 0; direction < 4; ++direction) {
		int neighbor_x = Game_Map::RoundX(x + offsets_x[direction]);
		int neighbor_y = Game_Map::RoundY(y + offsets_y[direction]);
		if (!Game_Map::IsValid(neighbor_x, neighbor_y)) {
			continue;
		}
		callback(neighbor_x, neighbor_y);
	}
}

struct TeleportDirectionLabel {
	std::unique_ptr<Nametags::NametagSprite> sprite;
	std::string text;
	int width = 0;
	int height = 0;
	int target_map_id = 0;
	int event_x = 0;
	int event_y = 0;
};

struct TeleportGroup {
	int label_id = 0;
	int target_map_id = 0;
	int event_x = 0;
	int event_y = 0;
	double screen_x = 0.0;
	double screen_y = 0.0;
	int top_screen_y = 0;
};

struct TeleportPathState {
	int event_id = 0;
	int map_id = 0;
	int event_x = 0;
	int event_y = 0;
	int player_x = std::numeric_limits<int>::min();
	int player_y = std::numeric_limits<int>::min();
	int bitmap_display_x = std::numeric_limits<int>::min();
	int bitmap_display_y = std::numeric_limits<int>::min();
	BitmapRef bitmap;
	std::unique_ptr<Sprite> sprite;
};

std::map<int, TeleportDirectionLabel> teleport_labels;
std::map<int, std::string> map_location_names;
TeleportPathState teleport_path;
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
		group.event_x = teleports[seed].event_x;
		group.event_y = teleports[seed].event_y;
		int top_screen_y = std::numeric_limits<int>::max();
		double total_x = 0.0;
		double total_y = 0.0;

		for (size_t current = 0; current < pending.size(); ++current) {
			const Multiplayer::ActiveTeleport& teleport = teleports[pending[current]];
			if (teleport.event_id < group.label_id) {
				group.label_id = teleport.event_id;
				group.event_x = teleport.event_x;
				group.event_y = teleport.event_y;
			}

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

namespace {

bool IsTeleportSourceAt(int x, int y) {
	struct Search {
		int x;
		int y;
		bool found = false;
	} search{ x, y };

	const auto match_teleport_source = [](const ActiveTeleport& teleport, void* context) {
		auto& search = *static_cast<Search*>(context);
		if (Game_Map::RoundX(teleport.event_x) == search.x
			&& Game_Map::RoundY(teleport.event_y) == search.y) {
			search.found = true;
		}
	};
	GetActiveTeleports(match_teleport_source, &search);
	if (!search.found) {
		GetActiveSameMapTeleports(match_teleport_source, &search);
	}
	return search.found;
}

bool IsPathTilePassable(int x, int y) {
	return IsPassableByPlayer(x, y) || IsTeleportSourceAt(x, y);
}

void EnqueuePathIndex(size_t index, size_t& queue_head, size_t& queue_tail) {
	path_buffer.values[index] = kQueuedTileFlag | kQueueEnd;
	if (queue_tail == kPathBufferSize) {
		queue_head = index;
	} else {
		path_buffer.values[queue_tail] = kQueuedTileFlag | static_cast<uint32_t>(index);
	}
	queue_tail = index;
}

struct TeleportPathContext {
	int x;
	int y;
	int map_width;
	size_t* queue_head = nullptr;
	size_t* queue_tail = nullptr;
	uint32_t* distance = nullptr;
};

void AddTeleportDistance(const ActiveTeleport& teleport, void* context) {
	auto& path = *static_cast<TeleportPathContext*>(context);
	if (Game_Map::RoundX(teleport.target_x) != path.x
		|| Game_Map::RoundY(teleport.target_y) != path.y) {
		return;
	}

	const int source_x = Game_Map::RoundX(teleport.event_x);
	const int source_y = Game_Map::RoundY(teleport.event_y);
	if (!Game_Map::IsValid(source_x, source_y)) {
		return;
	}
	const size_t source_index = static_cast<size_t>(source_x + source_y * path.map_width);
	const uint32_t source_distance = path_buffer.values[source_index];
	if (source_distance < kQueuedTileFlag) {
		*path.distance = std::min(*path.distance, source_distance + 1);
	}
}

void AddTeleportDestination(const ActiveTeleport& teleport, void* context) {
	auto& path = *static_cast<TeleportPathContext*>(context);
	if (Game_Map::RoundX(teleport.event_x) != path.x
		|| Game_Map::RoundY(teleport.event_y) != path.y) {
		return;
	}

	const int target_x = Game_Map::RoundX(teleport.target_x);
	const int target_y = Game_Map::RoundY(teleport.target_y);
	if (!Game_Map::IsValid(target_x, target_y)
		|| !IsPathTilePassable(target_x, target_y)) {
		return;
	}

	const size_t target_index = static_cast<size_t>(target_x + target_y * path.map_width);
	if (path_buffer.values[target_index] != kUnreachablePathDistance) {
		return;
	}
	EnqueuePathIndex(target_index, *path.queue_head, *path.queue_tail);
}

} // namespace

bool IsPassableByPlayer(int x, int y) {
	if (!Main_Data::game_player) {
		return false;
	}

	x = Game_Map::RoundX(x);
	y = Game_Map::RoundY(y);
	if (!Game_Map::IsValid(x, y)) {
		return false;
	}

	for (const Game_Event& event : Game_Map::GetEvents()) {
		const lcf::rpg::EventPage* page = event.GetActivePage();
		if (!page || !event.IsActive() || event.GetThrough() || event.IsFlying()
			|| !event.IsInPosition(x, y)) {
			continue;
		}

		const auto move_type = page->move_type;
		if (move_type == lcf::rpg::EventPage::MoveType_random
			|| move_type == lcf::rpg::EventPage::MoveType_toward
			|| move_type == lcf::rpg::EventPage::MoveType_away) {
			continue;
		}

		if (event.GetLayer() == Main_Data::game_player->GetLayer()) {
			return false;
		}
	}

	bool passable = false;
	ForEachNeighbor(x, y, [&](int from_x, int from_y) {
		if (!passable && Game_Map::CheckWay(
			*Main_Data::game_player, from_x, from_y, x, y, false, {})) {
			passable = true;
		}
	});
	return passable;
}

void BuildPaths(int x, int y) {
	path_buffer.values.fill(kUnreachablePathDistance);

	const int map_width = Game_Map::GetTilesX();
	const int map_height = Game_Map::GetTilesY();
	if (map_width <= 0 || map_height <= 0
		|| static_cast<size_t>(map_width) * static_cast<size_t>(map_height) > kPathBufferSize
		|| !Main_Data::game_player) {
		return;
	}

	x = Game_Map::RoundX(x);
	y = Game_Map::RoundY(y);
	if (!Game_Map::IsValid(x, y)) {
		return;
	}

	const auto get_index = [map_width](int tile_x, int tile_y) {
		return static_cast<size_t>(tile_x + tile_y * map_width);
	};
	const size_t start_index = get_index(x, y);
	size_t queue_head = start_index;
	size_t queue_tail = start_index;
	path_buffer.values[start_index] = kQueuedTileFlag | kQueueEnd;

	while (queue_head != kPathBufferSize) {
		const size_t current_index = queue_head;
		const uint32_t queue_link = path_buffer.values[current_index] & kQueueIndexMask;
		queue_head = queue_link == kQueueEnd ? kPathBufferSize : queue_link;
		if (queue_head == kPathBufferSize) {
			queue_tail = kPathBufferSize;
		}

		const int current_x = static_cast<int>(current_index % map_width);
		const int current_y = static_cast<int>(current_index / map_width);
		uint32_t distance = 0;
		if (current_index != start_index) {
			distance = kUnreachablePathDistance;
			ForEachNeighbor(current_x, current_y, [&](int neighbor_x, int neighbor_y) {
				const uint32_t neighbor_distance = path_buffer.values[get_index(neighbor_x, neighbor_y)];
				if (neighbor_distance < kQueuedTileFlag
					&& Game_Map::CheckWay(
						*Main_Data::game_player, neighbor_x, neighbor_y, current_x, current_y, false, {})) {
					distance = std::min(distance, neighbor_distance + 1);
				}
			});
			TeleportPathContext incoming_teleport{ current_x, current_y, map_width, nullptr, nullptr, &distance };
			GetActiveSameMapTeleports(&AddTeleportDistance, &incoming_teleport);
		}
		path_buffer.values[current_index] = distance;

		ForEachNeighbor(current_x, current_y, [&](int neighbor_x, int neighbor_y) {
			const size_t neighbor_index = get_index(neighbor_x, neighbor_y);
			if (path_buffer.values[neighbor_index] != kUnreachablePathDistance
				|| !IsPathTilePassable(neighbor_x, neighbor_y)
				|| !Game_Map::CheckWay(
					*Main_Data::game_player, current_x, current_y, neighbor_x, neighbor_y, false, {})) {
				return;
			}

			EnqueuePathIndex(neighbor_index, queue_head, queue_tail);
		});

		TeleportPathContext outgoing_teleport{ current_x, current_y, map_width, &queue_head, &queue_tail, nullptr };
		GetActiveSameMapTeleports(&AddTeleportDestination, &outgoing_teleport);
	}
}

uint32_t GetPathDistance(int tileX, int tileY) {
	const int map_width = Game_Map::GetTilesX();
	const int map_height = Game_Map::GetTilesY();
	if (map_width <= 0 || map_height <= 0
		|| static_cast<size_t>(map_width) * static_cast<size_t>(map_height) > kPathBufferSize) {
		return kUnreachablePathDistance;
	}

	tileX = Utils::PositiveModulo(tileX, map_width);
	tileY = Utils::PositiveModulo(tileY, map_height);
	return path_buffer.values[static_cast<size_t>(tileX + tileY * map_width)];
}

namespace {

void VisitActiveTeleports(bool same_map_only, ActiveTeleportCallback callback, void* context) {
	if (!callback) {
		return;
	}
	const int current_map_id = Game_Map::GetMapId();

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
			teleport.target_x = com.parameters[1];
			teleport.target_y = com.parameters[2];
			if ((teleport.target_map_id == current_map_id) == same_map_only) {
				callback(teleport, context);
			}
			break;
		}
	}
}

void AppendActiveTeleport(const ActiveTeleport& teleport, void* context) {
	static_cast<std::vector<ActiveTeleport>*>(context)->push_back(teleport);
}

} // namespace

std::vector<ActiveTeleport> GetActiveTeleports() {
	std::vector<ActiveTeleport> teleports;
	VisitActiveTeleports(false, &AppendActiveTeleport, &teleports);
	return teleports;
}

std::vector<ActiveTeleport> GetActiveSameMapTeleports() {
	std::vector<ActiveTeleport> teleports;
	VisitActiveTeleports(true, &AppendActiveTeleport, &teleports);
	return teleports;
}

void GetActiveSameMapTeleports(ActiveTeleportCallback callback, void* context) {
	VisitActiveTeleports(true, callback, context);
}

void GetActiveTeleports(ActiveTeleportCallback callback, void* context) {
	VisitActiveTeleports(false, callback, context);
}

namespace {

struct TeleportPathPredecessor {
	int x = 0;
	int y = 0;
	int map_width = 0;
	uint32_t distance = 0;
	bool found = false;
	int predecessor_x = 0;
	int predecessor_y = 0;
};

void FindTeleportPathPredecessor(const ActiveTeleport& teleport, void* context) {
	auto& search = *static_cast<TeleportPathPredecessor*>(context);
	if (search.found
		|| Game_Map::RoundX(teleport.target_x) != search.x
		|| Game_Map::RoundY(teleport.target_y) != search.y) {
		return;
	}

	const int source_x = Game_Map::RoundX(teleport.event_x);
	const int source_y = Game_Map::RoundY(teleport.event_y);
	if (!Game_Map::IsValid(source_x, source_y)) {
		return;
	}
	const uint32_t source_distance = path_buffer.values[
		static_cast<size_t>(source_x + source_y * search.map_width)];
	if (source_distance < kQueuedTileFlag && source_distance + 1 == search.distance) {
		search.found = true;
		search.predecessor_x = source_x;
		search.predecessor_y = source_y;
	}
}

bool FindWalkingPathPredecessor(
	Game_Player& player,
	int x,
	int y,
	uint32_t distance,
	int& predecessor_x,
	int& predecessor_y) {
	bool found = false;
	ForEachNeighbor(x, y, [&](int neighbor_x, int neighbor_y) {
		const uint32_t neighbor_distance = GetPathDistance(neighbor_x, neighbor_y);
		if (found || neighbor_distance >= kQueuedTileFlag
			|| neighbor_distance + 1 != distance
			|| !Game_Map::CheckWay(
				player, neighbor_x, neighbor_y, x, y, false, {})) {
			return;
		}
		predecessor_x = neighbor_x;
		predecessor_y = neighbor_y;
		found = true;
	});
	return found;
}

template <typename Callback>
bool VisitTeleportPathSegments(Game_Player& player, Callback&& callback) {
	const int map_width = Game_Map::GetTilesX();
	const int map_height = Game_Map::GetTilesY();
	if (map_width <= 0 || map_height <= 0) {
		return false;
	}

	int current_x = teleport_path.event_x;
	int current_y = teleport_path.event_y;
	bool connected_to_target = false;
	for (size_t step = 0; step <= static_cast<size_t>(map_width) * map_height; ++step) {
		const uint32_t distance = GetPathDistance(current_x, current_y);
		if (distance == kUnreachablePathDistance || distance >= kQueuedTileFlag) {
			return false;
		}
		if (distance == 0) {
			return true;
		}

		int predecessor_x = 0;
		int predecessor_y = 0;
		const bool walking_predecessor = FindWalkingPathPredecessor(
			player, current_x, current_y, distance, predecessor_x, predecessor_y);
		if (!walking_predecessor) {
			TeleportPathPredecessor search{ current_x, current_y, map_width, distance };
			GetActiveSameMapTeleports(&FindTeleportPathPredecessor, &search);
			if (!search.found) {
				return false;
			}
			predecessor_x = search.predecessor_x;
			predecessor_y = search.predecessor_y;
		}

		bool connected_to_predecessor = false;
		if (walking_predecessor && distance > 1) {
			int ignored_x = 0;
			int ignored_y = 0;
			connected_to_predecessor = FindWalkingPathPredecessor(
				player, predecessor_x, predecessor_y, distance - 1, ignored_x, ignored_y);
		}
		if (walking_predecessor) {
			callback(predecessor_x, predecessor_y, current_x, current_y,
				connected_to_predecessor, connected_to_target);
		}

		current_x = predecessor_x;
		current_y = predecessor_y;
		connected_to_target = walking_predecessor;
	}
	return false;
}

bool BuildTeleportPathDistances() {
	Game_Player* player = Main_Data::game_player.get();
	if (!player || Game_Map::GetMapId() != teleport_path.map_id) {
		return false;
	}

	const int map_width = Game_Map::GetTilesX();
	const int map_height = Game_Map::GetTilesY();
	if (map_width <= 0 || map_height <= 0
		|| static_cast<size_t>(map_width) * static_cast<size_t>(map_height) > kPathBufferSize) {
		return false;
	}

	const int start_x = Game_Map::RoundX(player->GetX());
	const int start_y = Game_Map::RoundY(player->GetY());
	const int target_x = Game_Map::RoundX(teleport_path.event_x);
	const int target_y = Game_Map::RoundY(teleport_path.event_y);
	BuildPaths(start_x, start_y);
	if (GetPathDistance(target_x, target_y) == kUnreachablePathDistance) {
		return false;
	}
	teleport_path.player_x = start_x;
	teleport_path.player_y = start_y;
	teleport_path.event_x = target_x;
	teleport_path.event_y = target_y;
	return true;
}

void PlotPathPixel(Bitmap& bitmap, int x, int y, const Color& color) {
	if (x >= 0 && x < bitmap.GetWidth() && y >= 0 && y < bitmap.GetHeight()) {
		bitmap.FillRect(Rect(x, y, 1, 1), color);
	}
}

void DrawPathOutlineSegment(
	Bitmap& bitmap,
	int x0,
	int y0,
	int x1,
	int y1,
	bool start_continues,
	bool end_continues) {
	const auto for_each_line_pixel = [&](auto&& callback) {
		int x = x0;
		int y = y0;
		const int dx = std::abs(x1 - x0);
		const int sx = x < x1 ? 1 : -1;
		const int dy = -std::abs(y1 - y0);
		const int sy = y < y1 ? 1 : -1;
		int error = dx + dy;
		while (true) {
			callback(x, y);
			if (x == x1 && y == y1) {
				break;
			}
			const int doubled_error = 2 * error;
			if (doubled_error >= dy) {
				error += dy;
				x += sx;
			}
			if (doubled_error <= dx) {
				error += dx;
				y += sy;
			}
		}
	};

	const int sx = x0 < x1 ? 1 : -1;
	const int sy = y0 < y1 ? 1 : -1;
	const bool horizontal = x0 != x1;
	for_each_line_pixel([&](int x, int y) {
		if (x < -2 || x >= bitmap.GetWidth() + 2
			|| y < -2 || y >= bitmap.GetHeight() + 2) {
			return;
		}
		for (int offset_y = -1; offset_y <= 1; ++offset_y) {
			for (int offset_x = -1; offset_x <= 1; ++offset_x) {
				if (horizontal) {
					if ((x == x0 && start_continues && offset_x == -sx)
						|| (x == x1 && end_continues && offset_x == sx)) {
						continue;
					}
				} else if ((y == y0 && start_continues && offset_y == -sy)
					|| (y == y1 && end_continues && offset_y == sy)) {
					continue;
				}
				PlotPathPixel(bitmap, x + offset_x, y + offset_y, Color(0, 0, 0, 255));
			}
		}
	});
}

void DrawPathCenterline(Bitmap& bitmap, int x0, int y0, int x1, int y1) {
	int x = x0;
	int y = y0;
	const int dx = std::abs(x1 - x0);
	const int sx = x < x1 ? 1 : -1;
	const int dy = -std::abs(y1 - y0);
	const int sy = y < y1 ? 1 : -1;
	int error = dx + dy;

	while (true) {
		PlotPathPixel(bitmap, x, y, Color(255, 255, 255, 255));
		if (x == x1 && y == y1) {
			break;
		}
		const int doubled_error = 2 * error;
		if (doubled_error >= dy) {
			error += dy;
			x += sx;
		}
		if (doubled_error <= dx) {
			error += dx;
			y += sy;
		}
	}
}

int GetPathScreenX(int tile_x, int player_screen_x) {
	const int map_width = Game_Map::GetTilesX() * TILE_SIZE;
	const int screen_x = tile_x * TILE_SIZE - Game_Map::GetDisplayX() / TILE_SIZE + TILE_SIZE / 2;
	return GetClosestWrappedCoordinate(screen_x, player_screen_x, map_width, Game_Map::LoopHorizontal());
}

int GetPathScreenY(int tile_y, int player_screen_y) {
	const int map_height = Game_Map::GetTilesY() * TILE_SIZE;
	const int screen_y = tile_y * TILE_SIZE - Game_Map::GetDisplayY() / TILE_SIZE + TILE_SIZE / 2;
	return GetClosestWrappedCoordinate(screen_y, player_screen_y, map_height, Game_Map::LoopVertical());
}

bool EnsureTeleportPathDrawable() {
	if (Player::screen_width <= 0 || Player::screen_height <= 0) {
		return false;
	}
	if (!teleport_path.bitmap
		|| teleport_path.bitmap->GetWidth() != Player::screen_width + 2 * kPathBitmapMargin
		|| teleport_path.bitmap->GetHeight() != Player::screen_height + 2 * kPathBitmapMargin) {
		teleport_path.bitmap = Bitmap::Create(
			Player::screen_width + 2 * kPathBitmapMargin,
			Player::screen_height + 2 * kPathBitmapMargin,
			Color(0, 0, 0, 0));
		if (!teleport_path.bitmap) {
			return false;
		}
	}
	if (!teleport_path.sprite) {
		teleport_path.sprite = std::make_unique<Sprite>();
		teleport_path.sprite->SetZ(Priority_Player - 1);
		teleport_path.sprite->SetBitmap(teleport_path.bitmap);
	}
	teleport_path.sprite->SetVisible(true);
	return true;
}

bool RenderTeleportPath() {
	if (!EnsureTeleportPathDrawable()) {
		return false;
	}
	teleport_path.bitmap->Clear();

	Game_Player* player = Main_Data::game_player.get();
	const int player_screen_x = player->GetScreenX();
	const int player_screen_y = player->GetScreenY(false);
	const auto for_each_segment = [&](auto&& draw_segment) {
		return VisitTeleportPathSegments(*player,
			[&](int from_x, int from_y, int to_x, int to_y,
				bool start_continues, bool end_continues) {
				const int x0 = GetPathScreenX(from_x, player_screen_x) + kPathBitmapMargin;
				const int y0 = GetPathScreenY(from_y, player_screen_y) + kPathBitmapMargin;
				const int x1 = GetPathScreenX(to_x, player_screen_x) + kPathBitmapMargin;
				const int y1 = GetPathScreenY(to_y, player_screen_y) + kPathBitmapMargin;
				draw_segment(x0, y0, x1, y1, start_continues, end_continues);
			});
	};
	if (!for_each_segment([&](int x0, int y0, int x1, int y1, bool start_continues, bool end_continues) {
		DrawPathOutlineSegment(
			*teleport_path.bitmap, x0, y0, x1, y1, start_continues, end_continues);
	}) || !for_each_segment([&](int x0, int y0, int x1, int y1, bool, bool) {
		DrawPathCenterline(*teleport_path.bitmap, x0, y0, x1, y1);
	})) {
		return false;
	}

	teleport_path.sprite->SetBitmap(teleport_path.bitmap);
	teleport_path.bitmap_display_x = Game_Map::GetDisplayX();
	teleport_path.bitmap_display_y = Game_Map::GetDisplayY();
	teleport_path.sprite->SetX(-kPathBitmapMargin);
	teleport_path.sprite->SetY(-kPathBitmapMargin);
	return true;
}

int GetPathCameraDelta(int current, int anchor, int map_size, bool loops) {
	int delta = current / TILE_SIZE - anchor / TILE_SIZE;
	if (loops && map_size > 0) {
		const int map_pixels = map_size * TILE_SIZE;
		delta = GetClosestWrappedCoordinate(delta, 0, map_pixels, true);
	}
	return delta;
}

void ResetTeleportPath() {
	teleport_path = TeleportPathState{};
}

void AppendJsonString(std::string& json, std::string_view value) {
	static constexpr char hex[] = "0123456789abcdef";
	json.push_back('"');
	for (const unsigned char character : value) {
		switch (character) {
		case '"': json += "\\\""; break;
		case '\\': json += "\\\\"; break;
		case '\b': json += "\\b"; break;
		case '\f': json += "\\f"; break;
		case '\n': json += "\\n"; break;
		case '\r': json += "\\r"; break;
		case '\t': json += "\\t"; break;
		default:
			if (character < 0x20) {
				json += "\\u00";
				json.push_back(hex[character >> 4]);
				json.push_back(hex[character & 0x0f]);
			} else {
				json.push_back(static_cast<char>(character));
			}
		}
	}
	json.push_back('"');
}

} // namespace

std::string GetTeleportPathTargets() {
	if (!Settings::teleportDirections || !Scene::Find(Scene::SceneType::Map)) {
		return "[]";
	}

	std::string result = "[";
	bool first = true;
	for (const auto& [event_id, label] : teleport_labels) {
		if (!label.sprite || !label.sprite->IsVisible() || label.width <= 0) {
			continue;
		}
		if (!first) {
			result += ",";
		}
		first = false;
		result += "{\"id\":";
		result += std::to_string(event_id);
		result += ",\"mapId\":";
		result += std::to_string(label.target_map_id);
		result += ",\"mapName\":";
		AppendJsonString(result, GetTeleportDestinationName(label.target_map_id));
		result += ",\"x\":";
		result += std::to_string(label.event_x);
		result += ",\"y\":";
		result += std::to_string(label.event_y);
		result += "}";
	}
	result += "]";
	return result;
}

std::string SetTeleportPathTarget(int event_id) {
	if (event_id <= 0 || !Settings::teleportDirections) {
		return "not_found";
	}
	const auto label = teleport_labels.find(event_id);
	if (label == teleport_labels.end() || !label->second.sprite
		|| !label->second.sprite->IsVisible() || label->second.width <= 0) {
		return "not_found";
	}
	if (!Scene::Find(Scene::SceneType::Map) || !Main_Data::game_player) {
		return "unavailable";
	}

	MapDrawableListScope scope;
	ResetTeleportPath();
	teleport_path.event_id = event_id;
	teleport_path.map_id = Game_Map::GetMapId();
	teleport_path.event_x = label->second.event_x;
	teleport_path.event_y = label->second.event_y;
	if (!BuildTeleportPathDistances()) {
		ResetTeleportPath();
		return "unreachable";
	}
	if (!RenderTeleportPath()) {
		ResetTeleportPath();
		return "unavailable";
	}
	return "ok";
}

void ClearTeleportPath() {
	if (Scene::Find(Scene::SceneType::Map)) {
		MapDrawableListScope scope;
		ResetTeleportPath();
	} else {
		ResetTeleportPath();
	}
}

void UpdateTeleportPath() {
	if (teleport_path.event_id == 0) {
		return;
	}
	if (!Scene::Find(Scene::SceneType::Map) || !Main_Data::game_player
		|| Game_Map::GetMapId() != teleport_path.map_id) {
		ClearTeleportPath();
		return;
	}

	const auto label = teleport_labels.find(teleport_path.event_id);
	if (label == teleport_labels.end() || !label->second.sprite
		|| !label->second.sprite->IsVisible() || label->second.width <= 0) {
		ClearTeleportPath();
		return;
	}

	MapDrawableListScope scope;
	Game_Player* player = Main_Data::game_player.get();
	const int player_x = Game_Map::RoundX(player->GetX());
	const int player_y = Game_Map::RoundY(player->GetY());
	const int target_x = Game_Map::RoundX(label->second.event_x);
	const int target_y = Game_Map::RoundY(label->second.event_y);
	const bool path_changed = player_x != teleport_path.player_x
		|| player_y != teleport_path.player_y
		|| target_x != teleport_path.event_x
		|| target_y != teleport_path.event_y;
	if (path_changed) {
		teleport_path.event_x = target_x;
		teleport_path.event_y = target_y;
		if (!BuildTeleportPathDistances()) {
			ClearTeleportPath();
			return;
		}
	}

	const int display_x = Game_Map::GetDisplayX();
	const int display_y = Game_Map::GetDisplayY();
	const bool bitmap_size_changed = !teleport_path.bitmap
		|| teleport_path.bitmap->GetWidth() != Player::screen_width + 2 * kPathBitmapMargin
		|| teleport_path.bitmap->GetHeight() != Player::screen_height + 2 * kPathBitmapMargin;
	if (path_changed || bitmap_size_changed) {
		if (!RenderTeleportPath()) {
			ClearTeleportPath();
		}
		return;
	}

	const int camera_dx = GetPathCameraDelta(
		display_x, teleport_path.bitmap_display_x,
		Game_Map::GetTilesX(), Game_Map::LoopHorizontal());
	const int camera_dy = GetPathCameraDelta(
		display_y, teleport_path.bitmap_display_y,
		Game_Map::GetTilesY(), Game_Map::LoopVertical());
	if (std::abs(camera_dx) >= kPathBitmapMargin
		|| std::abs(camera_dy) >= kPathBitmapMargin) {
		if (!RenderTeleportPath()) {
			ClearTeleportPath();
		}
		return;
	}

	const int sprite_x = -kPathBitmapMargin - camera_dx;
	const int sprite_y = -kPathBitmapMargin - camera_dy;
	if (teleport_path.sprite->GetX() != sprite_x) {
		teleport_path.sprite->SetX(sprite_x);
	}
	if (teleport_path.sprite->GetY() != sprite_y) {
		teleport_path.sprite->SetY(sprite_y);
	}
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
		label.target_map_id = group.target_map_id;
		label.event_x = group.event_x;
		label.event_y = group.event_y;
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
		ResetTeleportPath();
	} else {
		teleport_labels.clear();
		ResetTeleportPath();
	}
	label_map_id = 0;
}

} // namespace Multiplayer
