#include "scene.h"
#include "window.h"
#include "window_base.h"
#include "window_help.h"
#include "window_selectable.h"
#include "font.h"
#include "input.h"
#include "settings.h"

namespace Game_Multiplayer
{
	class Window_Multiplayer : public Window_Selectable {
		public:
		Window_Multiplayer(int ix, int iy, int iwidth, int iheight);
		void Update() override;
		void Refresh();

		void Action(Input::InputButton action);

		private:
		void DrawItems();
		void DrawItem(int index);
	};

	class Scene_MultiplayerSettings : public Scene {
		public:

		Scene_MultiplayerSettings();
		void Start() override;
		void vUpdate() override;

		private:

		std::unique_ptr<Window_Multiplayer> settings_window;
		std::unique_ptr<Window_Help> help_window;
		std::string last_language;
	};
} // namespace Game_Multiplayer