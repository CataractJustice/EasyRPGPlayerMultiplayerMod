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

#include "game_event.h"
#include "game_map.h"
#include "game_character.h"

namespace Multiplayer {

std::vector<ActiveTeleport> GetActiveTeleports() {
	std::vector<ActiveTeleport> teleports;

	const auto& events = Game_Map::GetEvents();
	for (const Game_Event& event : events) {
		int num_pages = event.GetNumPages();
		for (int page_idx = 0; page_idx < num_pages; ++page_idx) {
			const lcf::rpg::EventPage* page = event.GetPage(page_idx);
			if (page == nullptr) {
				continue;
			}

			const std::vector<lcf::rpg::EventCommand>& commands = page->event_commands;
			for (const lcf::rpg::EventCommand& com : commands) {
				if (com.code != static_cast<int32_t>(lcf::rpg::EventCommand::Code::Teleport)) {
					continue;
				}
				if (com.parameters.size() < 3) {
					continue;
				}

				ActiveTeleport teleport;
				teleport.event_id = event.GetId();
				teleport.event_x = event.GetX();
				teleport.event_y = event.GetY();
				teleport.target_map_id = com.parameters[0];
				teleports.push_back(teleport);
			}
		}
	}

	return teleports;
}

} // namespace Multiplayer
