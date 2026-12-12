#pragma once

#include <cstdint>
#include <array>
#include <span>
#include <string>

constexpr uint32_t kSessionLowLatency = 1u;
constexpr uint32_t kSessionClassicCursorHidden = 2u;
constexpr uint32_t kSessionClassicFullscreen = 4u;
constexpr size_t kSessionPacingWords = 3 + 256;
constexpr size_t kSessionPacingSize = kSessionPacingWords * sizeof(uint32_t);

struct SessionCursor {
  bool custom = false;
  int16_t h = 0, v = 0;
  std::array<uint8_t, 1024> rgba{};
};

bool publish_session_cursor(uint32_t* control, std::span<const uint8_t> rgba,
                            int16_t h = 0, int16_t v = 0);
bool read_session_cursor(const uint32_t* control, uint32_t& generation, SessionCursor& cursor);

bool initial_low_latency_pacing();
std::string session_pacing_path(const std::string& session);
uint32_t* create_session_pacing(const std::string& session, bool initial, std::string& error);
uint32_t* open_session_pacing(const std::string& session, bool writable, std::string& error);
