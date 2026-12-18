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

#ifndef EP_MULTIPLAYER_TELEPORT_FINDER_H
#define EP_MULTIPLAYER_TELEPORT_FINDER_H

#include <cstdint>
#include <string>
#include <vector>
#include <lcf/rpg/eventcommand.h>

namespace Multiplayer {

/**
 * A currently active map teleport found on the current map.
 *
 * Represents an event whose active page contains a map transfer
 * (Teleport) command, meaning the player can be teleported to a
 * different map by interacting with (or triggering) this event.
 */
struct ActiveTeleport {
	/** Event ID on the current map. */
	int event_id = 0;
	/** Event X position in tiles. */
	int event_x = 0;
	/** Event Y position in tiles. */
	int event_y = 0;
	/** Event X screen position in pixels. */
	int event_screen_x = 0;
	/** Event Y screen position in pixels. */
	int event_screen_y = 0;
	/** Map ID the player is teleported to. */
	int target_map_id = 0;
};

/**
 * Gets a list of currently active teleports to a different map.
 *
 * Scans all events on the current map and returns those whose active
 * page contains a map transfer (Teleport) command.
 *
 * @return vector of ActiveTeleport items.
 */
std::vector<ActiveTeleport> GetActiveTeleports();

/** Updates a location name received from the frontend's maps.json index. */
void SetMapLocationName(int map_id, const std::string& location_name);

/** Updates the visible location labels for this frame. */
void UpdateTeleportDirections();

/** Removes labels owned by the current map scene. */
void ClearTeleportDirections();

} // namespace Multiplayer

#endif
