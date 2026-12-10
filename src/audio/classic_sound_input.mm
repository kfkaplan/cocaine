#include "audio/classic_sound_input.h"

#import <AVFoundation/AVFoundation.h>
#import <Cocoa/Cocoa.h>
#include <AudioToolbox/AudioToolbox.h>
#include <CoreAudio/CoreAudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace classic_sound {
namespace {
int audio_error(const char* operation, OSStatus status) {
  std::fprintf(stderr, "cocaine: microphone %s failed (%d)\n", operation, (int)status);
  return -230;
}

bool microphone_permission() {
  AVAuthorizationStatus status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
  if (status == AVAuthorizationStatusNotDetermined) {
    auto done = std::make_shared<std::atomic<bool>>(false);
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeAudio completionHandler:^(BOOL) {
      done->store(true);
    }];
    while (!done->load())
      CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.02, true);
    status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
  }
  if (status == AVAuthorizationStatusAuthorized) return true;
  std::fprintf(stderr, "cocaine: microphone access denied; enable microphone access in "
                       "System Settings > Privacy & Security > Microphone\n");
  return false;
}

class QueueInput final : public InputCapture {
 public:
  ~QueueInput() override { stop(); }

  int available() override {
    AudioDeviceID device = kAudioObjectUnknown;
    UInt32 size = sizeof(device);
    const AudioObjectPropertyAddress property{kAudioHardwarePropertyDefaultInputDevice,
        kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain};
    const OSStatus status = AudioObjectGetPropertyData(kAudioObjectSystemObject,
        &property, 0, nullptr, &size, &device);
    if (status) return audio_error("device lookup", status);
    if (device != kAudioObjectUnknown) return 0;
    std::fprintf(stderr, "cocaine: no default microphone is available\n");
    return -220;
  }

  int start(InputFormat format) override {
    stop();
    if (!microphone_permission()) return -54;
    if (const int error = available()) return error;
    format_ = format;
    AudioStreamBasicDescription description{};
    description.mSampleRate = format.rate;
    description.mFormatID = kAudioFormatLinearPCM;
    description.mFormatFlags = kAudioFormatFlagIsPacked;
    if (format.bits == 16)
      description.mFormatFlags |= kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsBigEndian;
    description.mChannelsPerFrame = format.channels;
    description.mBitsPerChannel = format.bits;
    description.mFramesPerPacket = 1;
    description.mBytesPerFrame = format.channels * (format.bits / 8);
    description.mBytesPerPacket = description.mBytesPerFrame;
    ring_.resize((size_t)format.rate * description.mBytesPerFrame * 4);
    const OSStatus created = AudioQueueNewInput(&description, input, this, nullptr,
                                               nullptr, 0, &queue_);
    if (created) return audio_error("creation", created);
    for (unsigned i = 0; i < 3; ++i) {
      AudioQueueBufferRef buffer = nullptr;
      OSStatus status = AudioQueueAllocateBuffer(queue_, 1024 * description.mBytesPerFrame, &buffer);
      if (!status) status = AudioQueueEnqueueBuffer(queue_, buffer, 0, nullptr);
      if (status) { stop(); return audio_error("buffer setup", status); }
    }
    running_.store(true);
    const OSStatus status = AudioQueueStart(queue_, nullptr);
    if (status) { stop(); return audio_error("start", status); }
    return 0;
  }

  int read(std::span<uint8_t> bytes, size_t& count, uint16_t& level) override {
    std::lock_guard lock(mutex_);
    count = 0;
    level = level_;
    if (error_) return error_;
    count = std::min<size_t>(bytes.size(), tail_ - head_);
    for (size_t i = 0; i < count; ++i) bytes[i] = ring_[(head_ + i) % ring_.size()];
    head_ += count;
    return 0;
  }

  int pause(bool paused) override {
    if (!queue_) return -229;
    const OSStatus status = paused ? AudioQueuePause(queue_) : AudioQueueStart(queue_, nullptr);
    return status ? audio_error(paused ? "pause" : "resume", status) : 0;
  }

  void stop() override {
    running_.store(false);
    if (queue_) {
      const OSStatus stopped = AudioQueueStop(queue_, true);
      if (stopped) audio_error("stop", stopped);
      const OSStatus status = AudioQueueDispose(queue_, true);
      queue_ = nullptr;
      if (status) audio_error("shutdown", status);
    }
    std::lock_guard lock(mutex_);
    head_ = tail_ = 0;
    level_ = 0;
    error_ = 0;
  }

 private:
  static void input(void* context, AudioQueueRef queue, AudioQueueBufferRef buffer,
                    const AudioTimeStamp*, UInt32, const AudioStreamPacketDescription*) {
    auto& self = *static_cast<QueueInput*>(context);
    if (!self.running_.load()) return;
    const auto* bytes = static_cast<const uint8_t*>(buffer->mAudioData);
    {
      std::lock_guard lock(self.mutex_);
      unsigned peak = 0;
      for (size_t i = 0; i < buffer->mAudioDataByteSize; i += self.format_.bits / 8) {
        const int value = self.format_.bits == 8 ? (int(bytes[i]) - 128) * 256 :
            (int16_t)((uint16_t(bytes[i]) << 8) | bytes[i + 1]);
        peak = std::max(peak, (unsigned)std::abs(value));
      }
      self.level_ = (uint16_t)std::min(255u, peak * 255 / 32768);
      if (buffer->mAudioDataByteSize > self.ring_.size() - (self.tail_ - self.head_)) {
        if (!self.error_) std::fprintf(stderr, "cocaine: microphone recording buffer overflow\n");
        self.error_ = -230;
      } else {
        for (size_t i = 0; i < buffer->mAudioDataByteSize; ++i)
          self.ring_[self.tail_++ % self.ring_.size()] = bytes[i];
      }
    }
    if (!self.running_.load()) return;
    const OSStatus status = AudioQueueEnqueueBuffer(queue, buffer, 0, nullptr);
    if (status && self.running_.load()) {
      std::lock_guard lock(self.mutex_);
      if (!self.error_) self.error_ = audio_error("buffer enqueue", status);
    }
  }
  AudioQueueRef queue_ = nullptr;
  std::atomic<bool> running_{false};
  InputFormat format_;
  std::mutex mutex_;
  std::vector<uint8_t> ring_;
  uint64_t head_ = 0, tail_ = 0;
  uint16_t level_ = 0;
  int error_ = 0;
};
}  // namespace
}  // namespace classic_sound

@interface CocaineSoundRecorder : NSObject <NSWindowDelegate> {
 @public
  std::unique_ptr<classic_sound::InputCapture> capture_;
  std::vector<uint8_t>* samples_;
  size_t limit_;
  int result_;
  BOOL recording_, paused_;
  NSPanel* panel_;
  NSButton *record_, *pause_, *stop_, *play_, *save_;
  NSTextField *status_, *elapsed_, *remaining_;
  NSLevelIndicator* meter_;
  NSProgressIndicator* progress_;
  NSTimer* timer_;
  AVAudioPlayer* player_;
}
- (void)prepare;
- (void)tick;
- (void)cleanup;
@end

@implementation CocaineSoundRecorder
- (NSTextField*)label:(NSString*)text frame:(NSRect)frame {
  NSTextField* label = [NSTextField labelWithString:text];
  label.frame = frame;
  label.font = [NSFont fontWithName:@"Geneva" size:12] ?: [NSFont systemFontOfSize:12];
  label.textColor = NSColor.blackColor;
  [panel_.contentView addSubview:label];
  return label;
}

- (NSButton*)button:(NSString*)title x:(CGFloat)x y:(CGFloat)y action:(SEL)action {
  NSButton* button = [[NSButton alloc] initWithFrame:NSMakeRect(x, y, 100, 28)];
  button.title = title;
  button.bezelStyle = NSBezelStyleShadowlessSquare;
  button.font = [NSFont fontWithName:@"Geneva" size:12] ?: [NSFont systemFontOfSize:12];
  button.target = self;
  button.action = action;
  [panel_.contentView addSubview:button];
  return button;
}

- (void)prepare {
  result_ = -128;
  panel_ = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 480, 288)
      styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
      backing:NSBackingStoreBuffered defer:NO];
  panel_.title = @"Record Sound";
  panel_.backgroundColor = [NSColor colorWithDeviceWhite:0.91 alpha:1];
  panel_.delegate = self;
  [self label:@"Input level:" frame:NSMakeRect(20, 242, 90, 20)];
  meter_ = [[NSLevelIndicator alloc] initWithFrame:NSMakeRect(112, 244, 348, 16)];
  meter_.levelIndicatorStyle = NSLevelIndicatorStyleContinuousCapacity;
  meter_.minValue = 0;
  meter_.maxValue = 255;
  meter_.warningValue = 210;
  meter_.criticalValue = 245;
  [panel_.contentView addSubview:meter_];
  elapsed_ = [self label:@"" frame:NSMakeRect(20, 206, 220, 20)];
  remaining_ = [self label:@"" frame:NSMakeRect(240, 206, 220, 20)];
  remaining_.alignment = NSTextAlignmentRight;
  progress_ = [[NSProgressIndicator alloc] initWithFrame:NSMakeRect(20, 182, 440, 14)];
  progress_.indeterminate = NO;
  progress_.minValue = 0;
  progress_.maxValue = limit_;
  [panel_.contentView addSubview:progress_];
  status_ = [self label:@"Click Record to begin." frame:NSMakeRect(20, 146, 440, 22)];
  record_ = [self button:@"Record" x:20 y:100 action:@selector(record:)];
  pause_ = [self button:@"Pause" x:130 y:100 action:@selector(pause:)];
  stop_ = [self button:@"Stop" x:240 y:100 action:@selector(stop:)];
  play_ = [self button:@"Play" x:350 y:100 action:@selector(play:)];
  [self label:@"Mono - 22.05 kHz - 8-bit. Limited by the app's buffer."
      frame:NSMakeRect(20, 68, 440, 20)];
  NSBox* divider = [[NSBox alloc] initWithFrame:NSMakeRect(20, 54, 440, 1)];
  divider.boxType = NSBoxSeparator;
  [panel_.contentView addSubview:divider];
  NSButton* cancel = [self button:@"Cancel" x:240 y:16 action:@selector(cancel:)];
  cancel.keyEquivalent = @"\e";
  save_ = [self button:@"Save" x:350 y:16 action:@selector(save:)];
  save_.keyEquivalent = @"\r";
  [self updateControls];
  __weak CocaineSoundRecorder* weak = self;
  timer_ = [NSTimer timerWithTimeInterval:0.02 repeats:YES block:^(NSTimer*) {
    [weak tick];
  }];
  [NSRunLoop.mainRunLoop addTimer:timer_ forMode:NSModalPanelRunLoopMode];
}

- (void)updateControls {
  const BOOL playing = player_ != nil;
  record_.enabled = !recording_ && !playing;
  pause_.enabled = recording_;
  pause_.title = paused_ ? @"Resume" : @"Pause";
  stop_.enabled = recording_ || playing;
  play_.enabled = !recording_ && !playing && !samples_->empty();
  save_.enabled = !recording_ && !playing && !samples_->empty();
  elapsed_.stringValue = [NSString stringWithFormat:@"Recorded: %.1f seconds",
      double(samples_->size()) / 22050];
  remaining_.stringValue = [NSString stringWithFormat:@"Available: %.1f seconds",
      double(limit_ - samples_->size()) / 22050];
  progress_.doubleValue = samples_->size();
}

- (void)fail:(int)error {
  std::fprintf(stderr, "cocaine: sound recording dialog failed (%d)\n", error);
  result_ = error;
  [NSApplication.sharedApplication stopModalWithCode:NSModalResponseAbort];
}

- (int)drain {
  for (;;) {
    std::array<uint8_t, 8192> bytes{};
    size_t count = 0;
    uint16_t level = 0;
    const int error = capture_->read(bytes, count, level);
    if (error) return error;
    if (count > bytes.size()) return -50;
    meter_.doubleValue = level;
    const size_t amount = std::min(count, limit_ - samples_->size());
    samples_->insert(samples_->end(), bytes.begin(), bytes.begin() + amount);
    if (!count || samples_->size() == limit_) return 0;
  }
}

- (void)record:(id)sender {
  (void)sender;
  const int error = capture_->start({});
  if (error) { [self fail:error]; return; }
  samples_->clear();
  recording_ = YES;
  paused_ = NO;
  status_.stringValue = @"Recording...";
  [self updateControls];
}

- (void)pause:(id)sender {
  (void)sender;
  const int error = capture_->pause(!paused_);
  if (error) { [self fail:error]; return; }
  paused_ = !paused_;
  status_.stringValue = paused_ ? @"Recording paused." : @"Recording...";
  [self updateControls];
}

- (void)stop:(id)sender {
  (void)sender;
  if (recording_) {
    if (!paused_) {
      const int error = [self drain];
      if (error) { [self fail:error]; return; }
    }
    capture_->stop();
  }
  [player_ stop];
  player_ = nil;
  recording_ = paused_ = NO;
  meter_.doubleValue = 0;
  status_.stringValue = samples_->size() == limit_ ?
      @"Recording buffer full. Play or save the sound." : @"Stopped.";
  [self updateControls];
}

- (void)play:(id)sender {
  (void)sender;
  const size_t padded_size = samples_->size() + (samples_->size() & 1);
  NSMutableData* wave = [NSMutableData dataWithLength:44 + padded_size];
  auto* bytes = static_cast<uint8_t*>(wave.mutableBytes);
  auto put16 = [&](size_t p, uint16_t n) { bytes[p] = n; bytes[p + 1] = n >> 8; };
  auto put32 = [&](size_t p, uint32_t n) { put16(p, n); put16(p + 2, n >> 16); };
  std::memcpy(bytes, "RIFF", 4); put32(4, 36 + padded_size);
  std::memcpy(bytes + 8, "WAVEfmt ", 8); put32(16, 16);
  put16(20, 1); put16(22, 1); put32(24, 22050); put32(28, 22050);
  put16(32, 1); put16(34, 8);
  std::memcpy(bytes + 36, "data", 4); put32(40, samples_->size());
  std::copy(samples_->begin(), samples_->end(), bytes + 44);
  NSError* error = nil;
  player_ = [[AVAudioPlayer alloc] initWithData:wave error:&error];
  if (!player_ || ![player_ play]) {
    std::fprintf(stderr, "cocaine: recording preview failed: %s\n",
        error ? error.localizedDescription.UTF8String : "audio playback could not start");
    [self fail:-230];
    return;
  }
  status_.stringValue = @"Playing...";
  [self updateControls];
}

- (void)save:(id)sender {
  (void)sender;
  result_ = 0;
  [NSApplication.sharedApplication stopModalWithCode:NSModalResponseOK];
}

- (void)cancel:(id)sender {
  (void)sender;
  result_ = -128;
  [NSApplication.sharedApplication stopModalWithCode:NSModalResponseCancel];
}

- (BOOL)windowShouldClose:(NSWindow*)window {
  (void)window;
  [self cancel:nil];
  return NO;
}

- (void)tick {
  if (recording_ && !paused_) {
    const int error = [self drain];
    if (error) { [self fail:error]; return; }
    if (samples_->size() == limit_) [self stop:nil];
  }
  if (player_ && !player_.playing) {
    player_ = nil;
    status_.stringValue = @"Playback finished.";
  }
  [self updateControls];
}

- (void)cleanup {
  [timer_ invalidate];
  timer_ = nil;
  capture_->stop();
  [player_ stop];
  player_ = nil;
  [panel_ orderOut:nil];
}
@end

namespace classic_sound {
std::unique_ptr<InputCapture> make_input_capture() {
  return std::make_unique<QueueInput>();
}

int run_recording_dialog(std::vector<uint8_t>& samples, size_t max_samples,
                         std::unique_ptr<InputCapture> capture) {
  if (![NSThread isMainThread]) {
    std::fprintf(stderr, "cocaine: sound recording dialog requires the main thread\n");
    return -4;
  }
  if (!capture || !max_samples) {
    std::fprintf(stderr, "cocaine: sound recording dialog has no capture source or buffer space\n");
    return -50;
  }
  [NSApplication sharedApplication];
  CocaineSoundRecorder* recorder = [[CocaineSoundRecorder alloc] init];
  recorder->capture_ = std::move(capture);
  recorder->samples_ = &samples;
  recorder->limit_ = std::min<size_t>(max_samples, 60 * 22050);
  samples.clear();
  [recorder prepare];
  [recorder->panel_ center];
  [recorder->panel_ makeKeyAndOrderFront:nil];
  [NSApplication.sharedApplication runModalForWindow:recorder->panel_];
  [recorder cleanup];
  return recorder->result_;
}

int record_input_dialog(std::vector<uint8_t>& samples, size_t max_samples) {
  return run_recording_dialog(samples, max_samples, make_input_capture());
}
}  // namespace classic_sound
