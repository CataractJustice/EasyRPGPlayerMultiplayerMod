#include "bitmap.h"
#include "drawable.h"
#include <set>
class PlayerTracker : Drawable {
	private:
	static BitmapRef trackerGraphic;
	std::set<uint64_t> targets;
	std::map<uint64_t, std::pair<int, int>> lastPositions;
	public:
	PlayerTracker();
	inline void Track(uint64_t playerId) {
		this->targets.emplace(playerId);
	}
	inline void Untrack(uint64_t playerId) {
		this->targets.erase(playerId);
	}
	void Draw(Bitmap& dst);
	void ResetLastPositions();
};
//global tracker renderer
extern std::unique_ptr<PlayerTracker> trackerRenderer;