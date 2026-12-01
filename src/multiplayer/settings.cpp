#include "settings.h"
#include "npc_sync.h"
#include <algorithm>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace Settings
{
	bool sfxSync = true;
	int sfxVolume = 100;
	int sfxDistance = 10;
	bool npcSync = true;
	bool npcStationaryVerticalMovementSync = false;
	bool npcPlayerDependentMovementSync = false;
	bool eventSync = false;
	bool npcSpriteSync = true;
	bool npcActivitySync = false;
	bool drawOwnNametag = false;
	bool drawOtherNametags = true;
	bool nametagSystemSync = true;
	bool chatBubbles = true;
	bool joinMessages = true;
	int chatBubbleFadeFrames = 60;
	int chatBubbleFramesBeforeFade = 60;
	int chatBubbleFloatSpeed = 4;
	int maxChatBubbleLength = 256;
	int maxChatBubbleWidthBeforeWrapping = 32;

	// Settings are stored in the browser's localStorage. Standalone builds have
	// no browser storage and keep the defaults for the session.

	// Reads a stored value as a number. Returns `fallback` when nothing usable
	// is stored (missing, not a number, storage unavailable).
	static int ReadStoredValue(const std::string& name, int fallback) {
#ifdef __EMSCRIPTEN__
		return EM_ASM_INT({
			try {
				const stored = window.localStorage.getItem("MultiplayerSettings[" + UTF8ToString($0) + "]");
				if (stored === null) return $1;
				if (stored === "true") return 1;
				if (stored === "false") return 0;
				const value = parseInt(stored, 10);
				return Number.isFinite(value) ? value : $1;
			} catch (e) {
				return $1;
			}
		}, name.c_str(), fallback);
#else
		(void)name;
		return fallback;
#endif
	}

	// Each type has its own overload: writing an int through a bool pointer
	// overwrote the three bytes after every bool setting.
	void LoadSetting(const std::string& name, bool* ptr) {
		*ptr = ReadStoredValue(name, *ptr ? 1 : 0) != 0;
	}

	// The stored value is clamped to [min, max], so old or hand edited values
	// can't put the setting out of range (e.g. a bubble fade time of 0 or garbage).
	void LoadSetting(const std::string& name, int* ptr, int min, int max) {
		*ptr = std::clamp(ReadStoredValue(name, *ptr), min, max);
	}

	void SaveSetting(const std::string& name, int value) {
#ifdef __EMSCRIPTEN__
		EM_ASM({
			try {
				window.localStorage.setItem("MultiplayerSettings[" + UTF8ToString($0) + "]", String($1));
			} catch (e) {}
		}, name.c_str(), value);
#else
		(void)name;
		(void)value;
#endif
	}

	void LoadAll() {
		for (const SettingItem& item : GetItems()) {
			if (item.type == SettingType::Switch && item.boolTarget) {
				LoadSetting(item.name, item.boolTarget);
			} else if (item.type == SettingType::Range && item.intTarget) {
				LoadSetting(item.name, item.intTarget, item.min, item.max);
			}
		}
	}

	const std::vector<SettingItem>& GetItems() {
		static const std::vector<SettingItem> items = {
			{ "SFX sync", "Lets you hear sound effects that other players produce", SettingType::Switch, &sfxSync },
			{ "SFX distance", "Maximum distance at which you can hear players", SettingType::Range, nullptr, &sfxDistance, 4, 32, 1 },
			{ "SFX volume", "Volume of the sound effects that other players produce", SettingType::Range, nullptr, &sfxVolume, 0, 100, 2 },
			{ "Event movement synchronisation", "Lets you and other players see NPCs at same positions", SettingType::Switch, &npcSync },
			{ "Sync stationary and vertical event movement", "Synchronize events that stand still or move vertically", SettingType::Switch, &npcStationaryVerticalMovementSync },
			{ "Sync player-dependent event movement", "Synchronize events that follow or avoid the closest player", SettingType::Switch, &npcPlayerDependentMovementSync },
			{ "Event sprite synchronisation", "Lets you and other players see NPCs with the same sprites", SettingType::Switch, &npcSpriteSync },
			{ "Event activity synchronisation", "Lets you and other players see same active NPCs", SettingType::Switch, &npcActivitySync },
			{ "Own nametag", "Lets you see your own nametag", SettingType::Switch, &drawOwnNametag },
			{ "Nametags", "Lets you see usernames of the players in game", SettingType::Switch, &drawOtherNametags },
			{ "Nametags system sync", "Render nametags with system colors that player is using", SettingType::Switch, &nametagSystemSync },
			{ "Global chat", "Toggle global chat visibility", SettingType::Action, nullptr, nullptr, 0, 0, 1, &ToggleGlobalChatVisibility },
			{ "Reconnect", "Disconnect, clear players & connect again", SettingType::Action, nullptr, nullptr, 0, 0, 1, &Reconnect },
			{ "Chat bubbles", "Show sent messages above players who sent them", SettingType::Switch, &chatBubbles },
			{ "Chat bubble show frames", "How long chat bubble should stay before fading away", SettingType::Range, nullptr, &chatBubbleFramesBeforeFade, 20, 240, 20 },
			{ "Chat bubble fade frames", "How long does it take chat bubble to fade", SettingType::Range, nullptr, &chatBubbleFadeFrames, 0, 240, 20 },
			{ "Chat bubble float speed", "How fast should chat bubble float up", SettingType::Range, nullptr, &chatBubbleFloatSpeed, 0, 16, 1 },
			{ "Chat bubble max length", "Max characters per chat bubble before truncating", SettingType::Range, nullptr, &maxChatBubbleLength, 16, 512, 8 },
			{ "Chat bubble max line length", "Max characters per chat bubble line before wrapping", SettingType::Range, nullptr, &maxChatBubbleWidthBeforeWrapping, 16, 256, 8 },
			{ "Join messages", "Show info messages about players connecting to the game", SettingType::Switch, &joinMessages}
		};
		return items;
	}

	ActionResult HandleAction(const SettingItem& item, Input::InputButton action) {
		switch (item.type) {
		case SettingType::Switch:
			if (item.boolTarget) {
				*item.boolTarget = !*item.boolTarget;
				SaveSetting(item.name, (int)*item.boolTarget);
				if (item.boolTarget == &npcSync) {
					if (npcSync) {
						NpcSync::RequestControl();
					} else {
						NpcSync::RelinquishControl();
					}
				}
			}
			return ActionResult::Handled;
		case SettingType::Range: {
			if (!item.intTarget) {
				return ActionResult::Handled;
			}
			if (action == Input::InputButton::LEFT) {
				*item.intTarget -= item.step;
			} else if (action == Input::InputButton::RIGHT) {
				*item.intTarget += item.step;
			}

			ActionResult result = (*item.intTarget < item.min || *item.intTarget > item.max) ? ActionResult::Buzzer : ActionResult::Cursor;

			if (*item.intTarget > item.max) *item.intTarget = item.max;
			if (*item.intTarget < item.min) *item.intTarget = item.min;

			SaveSetting(item.name, *item.intTarget);
			return result;
		}
		case SettingType::Action:
			return (item.action && item.action(action)) ? ActionResult::Handled : ActionResult::Buzzer;
		}
		return ActionResult::Handled;
	}
}