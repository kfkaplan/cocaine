#import <Cocoa/Cocoa.h>

#include "audio/classic_sound_input.h"

#include <algorithm>
#include <cstdio>

namespace {
struct Source {
  size_t pending = 0;
  unsigned starts = 0, stops = 0, pauses = 0;
  bool paused = false;
};
struct FakeCapture final : classic_sound::InputCapture {
  explicit FakeCapture(std::shared_ptr<Source> source) : source(std::move(source)) {}
  std::shared_ptr<Source> source;
  int available() override { return 0; }
  int start(classic_sound::InputFormat) override {
    ++source->starts; source->paused = false; return 0;
  }
  int read(std::span<uint8_t> bytes, size_t& count, uint16_t& level) override {
    count = source->paused ? 0 : std::min(bytes.size(), source->pending);
    std::fill_n(bytes.begin(), count, 128);
    source->pending -= count; level = 180; return 0;
  }
  int pause(bool paused) override {
    ++source->pauses; source->paused = paused; return 0;
  }
  void stop() override { ++source->stops; source->pending = 0; }
};

NSButton* button(NSWindow* window, NSString* title) {
  for (NSView* view in window.contentView.subviews)
    if ([view isKindOfClass:NSButton.class] && [((NSButton*)view).title isEqual:title])
      return (NSButton*)view;
  return nil;
}

bool exercise(bool cancel) {
  auto source = std::make_shared<Source>();
  std::vector<uint8_t> samples;
  auto* output = &samples;
  __block unsigned phase = 0, ticks = 0;
  __block BOOL failed = NO;
  const size_t limit = 11025;
  NSTimer* driver = [NSTimer timerWithTimeInterval:0.01 repeats:YES block:^(NSTimer*) {
    NSWindow* window = nil;
    for (NSWindow* candidate in NSApplication.sharedApplication.windows)
      if (candidate.visible && [candidate.title isEqual:@"Record Sound"]) window = candidate;
    if (++ticks > 300) {
      std::fprintf(stderr, "recorder test timed out in phase %u\n", phase);
      failed = YES;
      [NSApplication.sharedApplication abortModal];
      return;
    }
    if (!window) return;
    NSButton* record = button(window, @"Record"), *stop = button(window, @"Stop");
    NSButton* play = button(window, @"Play"), *save = button(window, @"Save");
    switch (phase) {
      case 0:
        if (!record.enabled || stop.enabled || play.enabled || save.enabled) failed = YES;
        [record performClick:nil]; ++phase;
        if (cancel) [button(window, @"Cancel") performClick:nil];
        break;
      case 1:
        source->pending = 2205; ++phase; break;
      case 2:
        if (output->size() != 2205) break;
        [button(window, @"Pause") performClick:nil]; ++phase; break;
      case 3:
        if (!source->paused || output->size() != 2205) failed = YES;
        [button(window, @"Resume") performClick:nil]; ++phase; break;
      case 4:
        source->pending = 2205; ++phase; break;
      case 5:
        if (output->size() != 4410) break;
        [stop performClick:nil];
        if (!save.enabled || !play.enabled || stop.enabled) failed = YES;
        [play performClick:nil];
        if (!stop.enabled || play.enabled) failed = YES;
        ++phase; break;
      case 6:
        [stop performClick:nil]; [record performClick:nil];
        if (!output->empty()) failed = YES;
        source->pending = limit + 2048; ++phase; break;
      case 7:
        if (output->size() != limit || stop.enabled) break;
        if (!save.enabled || !play.enabled) failed = YES;
        [save performClick:nil]; ++phase; break;
    }
  }];
  [NSRunLoop.mainRunLoop addTimer:driver forMode:NSModalPanelRunLoopMode];
  const int result = classic_sound::run_recording_dialog(samples, limit,
      std::make_unique<FakeCapture>(source));
  [driver invalidate];
  if (cancel)
    return !failed && result == -128 && source->starts == 1 && source->stops >= 1;
  return !failed && result == 0 && phase == 8 && source->starts == 2 &&
      source->pauses == 2 && samples.size() == limit &&
      std::all_of(samples.begin(), samples.end(), [](uint8_t b) { return b == 128; });
}
}

int main() {
  @autoreleasepool {
    CFDictionaryRef session = CGSessionCopyCurrentDictionary();
    if (!session) return 77;
    CFRelease(session);
    [NSApplication sharedApplication];
    if (!exercise(false) || !exercise(true)) return 1;
    std::puts("Recorder record/pause/resume/stop/preview/save, buffer limit and cancel passed");
    return 0;
  }
}
