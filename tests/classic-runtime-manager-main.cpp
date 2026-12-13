#include "classic-runtime-tests.h"

int main() {
#if defined(COCAINE_TEST_CLASSIC_MEMORY)
  if (alert_trace_test() != 0 || grow_zone_test() != 0 ||
      memory_reservation_test() != 0 || application_limit_test() != 0 ||
      os_trap_patching_test() != 0)
    return 1;
#elif defined(COCAINE_TEST_CLASSIC_RESOURCES)
  if (resource_disk_size_test() != 0 || resource_attributes_test() != 0 ||
      open_df_directory_test() != 0)
    return 1;
#elif defined(COCAINE_TEST_CLASSIC_QUICKDRAW)
  if (monochrome_bitmap_test() != 0 || text_width_test() != 0 || port_size_test() != 0 ||
      pixel_pattern_test() != 0)
    return 1;
#elif defined(COCAINE_TEST_CLASSIC_WINDOW_DIALOG)
  if (dialog_residency_hints_test() != 0 || new_dialog_test() != 0 || new_control_test() != 0 ||
      new_window_storage_test() != 0 || new_window_test() != 0 ||
      dialog_backend_test() != 0)
    return 1;
#elif defined(COCAINE_TEST_CLASSIC_SOUND)
  if (sound_input_test() != 0 || sound_recording_test() != 0 ||
      sound_manager_version_callback_test() != 0)
    return 1;
#elif defined(COCAINE_TEST_CLASSIC_FILE)
  if (standard_file_test() != 0)
    return 1;
#else
#error "A Classic runtime manager test suite must be selected"
#endif
  return 0;
}
