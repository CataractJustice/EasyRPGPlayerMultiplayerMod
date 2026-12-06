#ifndef EP_FRAME_CAPTURE_H
#define EP_FRAME_CAPTURE_H

#include "frame_buffer.h"
#include <vector>
#include <memory>

class Bitmap;
class Spriteset_Map;
class Game_Player;
class Game_Event;
class Game_Vehicle;
class Game_Screen;
class Game_Pictures;
class Scene_Map;
class MultiplayerCharacter;

namespace FrameCapture {

// Captures the current frame state from the map scene
// Returns serialized frame buffer data
std::vector<uint8_t> CreateFrameBuffer(uint32_t frame_number = 0);

// Captures frame state from specific scene components (for testing/custom scenes)
FrameBuffer CaptureFrameBuffer(
    const Spriteset_Map* spriteset,
    const Game_Player* player,
    const std::vector<Game_Event*>& events,
    const Game_Vehicle* vehicles[3],
    Game_Screen* screen,
    Game_Pictures* pictures,
    const std::vector<std::shared_ptr<MultiplayerCharacter>>& remote_players,
    uint32_t frame_number = 0);

// Renders a frame buffer to a bitmap
// Returns true on success
bool DrawFrameFromBuffer(const std::vector<uint8_t>& buffer, Bitmap& dst);

// Renders a frame buffer object to a bitmap
bool DrawFrameFromBuffer(const FrameBuffer& buffer, Bitmap& dst);

// Test function: captures frame, serializes, deserializes, renders to bitmap, returns PNG bytes as string
std::string TestFrameCaptureSerializeDeserializeRender();

// Test function: captures frame and returns raw serialized frame buffer as binary vector
std::vector<uint8_t> TestFrameCaptureRawBuffer();

// Renders a frame buffer from binary data to PNG, returns base64 encoded PNG string
std::string RenderFrameBufferFromBinary(const std::vector<uint8_t>& buffer);

// Ensures all resources (charsets, chipsets, panoramas, pictures, system) referenced
// by the frame buffer are available locally. On platforms that load game assets
// asynchronously (e.g. Emscripten) missing resources are queued for download.
// Returns the number of resources still pending download (0 when ready to render).
int EnsureFrameBufferResources(const std::vector<uint8_t>& buffer);

} // namespace FrameCapture

#endif