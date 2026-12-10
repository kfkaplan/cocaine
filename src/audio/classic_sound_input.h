#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace classic_sound {
struct InputFormat {
  uint32_t rate = 22050;
  uint16_t channels = 1;
  uint16_t bits = 8;
};

class InputCapture {
 public:
  virtual ~InputCapture() = default;
  virtual int available() = 0;
  virtual int start(InputFormat format) = 0;
  virtual int read(std::span<uint8_t> bytes, size_t& count, uint16_t& level) = 0;
  virtual int pause(bool paused) = 0;
  virtual void stop() = 0;
};

using InputFactory = std::function<std::unique_ptr<InputCapture>()>;
using InputDialog = std::function<int(std::vector<uint8_t>&, size_t)>;
std::unique_ptr<InputCapture> make_input_capture();
int record_input_dialog(std::vector<uint8_t>& samples, size_t max_samples);
int run_recording_dialog(std::vector<uint8_t>& samples, size_t max_samples,
                         std::unique_ptr<InputCapture> capture);
}  // namespace classic_sound
