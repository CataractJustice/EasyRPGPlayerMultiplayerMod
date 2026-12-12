#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Custom frames: a character shown as an ordered list of frames taken from one
// charset sheet, instead of the usual "one sprite, 4 directions x 3 frames".
// Made for sheets that hold objects or odd animations. It sits next to the normal
// sprite (sheet + index) and only replaces how it is drawn while it is active.
//
// Frames are cells of the RPG Maker charset grid, never free rectangles: a sheet
// is 12 frames wide and 8 tall (4 x 2 sprites of 3 x 4 frames), so the usual
// 288x256 sheet has 24x32 frames. The size of a cell comes from the sheet itself.
//
// Nothing here is saved: it lives on the Game_Character (the local player's one in
// multiplayerstate) and is gone on reload.

struct CustomFrame
{
	// Frame column (0-11) and row (0-7) on the sheet
	int col = 0;
	int row = 0;

	bool operator==(const CustomFrame& other) const
	{
		return col == other.col && row == other.row;
	}
};

struct CustomFrameSet
{
	static constexpr int kMaxFrames = 16;
	static constexpr int kColumns = 12;
	static constexpr int kRows = 8;
	// Ticks a character has to stand still before it goes back to the first frame.
	// Other players move in steps that arrive over the network, so this is not 0.
	static constexpr int kIdleDelay = 6;

	// Sheet the frames come from, as in a CharSet name (no extension)
	std::string sheet;
	std::vector<CustomFrame> frames;
	// Changes every time the set changes, so sprites know to reload
	int version = 0;
	// Frame shown right now
	int cursor = 0;

	bool Active() const
	{
		return !sheet.empty() && !frames.empty();
	}

	// Frames come from other players, so they are checked before use
	static bool IsValid(const CustomFrame& frame)
	{
		return frame.col >= 0 && frame.col < kColumns && frame.row >= 0 && frame.row < kRows;
	}

	// Returns false and changes nothing when the input is not usable
	bool Set(const std::string& new_sheet, const std::vector<CustomFrame>& new_frames)
	{
		if (new_sheet.empty() || new_frames.empty() || new_frames.size() > kMaxFrames)
		{
			return false;
		}
		for (const auto& frame : new_frames)
		{
			if (!IsValid(frame))
			{
				return false;
			}
		}
		if (sheet == new_sheet && frames == new_frames)
		{
			// Same set again (e.g. sent again to someone who joins): keep animating
			return true;
		}
		sheet = new_sheet;
		frames = new_frames;
		cursor = 0;
		idle_ticks = 0;
		tick = 0;
		++version;
		return true;
	}

	void Clear()
	{
		if (sheet.empty() && frames.empty())
		{
			return;
		}
		sheet.clear();
		frames.clear();
		cursor = 0;
		idle_ticks = 0;
		tick = 0;
		++version;
	}

	// Called once per game tick.
	// stopping: the character is not moving or jumping.
	// always_animate: animation type that never rests (continuous).
	// ticks_per_frame: how long a frame is shown while walking.
	void Update(bool stopping, bool always_animate, int ticks_per_frame)
	{
		if (frames.size() <= 1)
		{
			cursor = 0;
			return;
		}
		if (stopping)
		{
			if (idle_ticks < kIdleDelay)
			{
				++idle_ticks;
			}
		}
		else
		{
			idle_ticks = 0;
		}
		const bool walking = always_animate || idle_ticks < kIdleDelay;
		if (!walking)
		{
			// Standing: first frame
			cursor = 0;
			tick = 0;
			return;
		}
		if (++tick >= ticks_per_frame)
		{
			tick = 0;
			cursor = (cursor + 1) % static_cast<int>(frames.size());
		}
	}

	const CustomFrame& Current() const
	{
		// Callers check Active() first; the cursor is kept in range
		return frames[static_cast<size_t>(cursor) % frames.size()];
	}

private:
	int idle_ticks = 0;
	int tick = 0;
};
