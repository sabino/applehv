cmake_minimum_required(VERSION 3.16)
project(applehv VERSION 0.1.0 LANGUAGES C)
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
option(APPLEHV_SANITIZERS "Enable AddressSanitizer and UBSan" OFF)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic -Werror)
  if(APPLEHV_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
  endif()
endif()
add_library(applehv_core STATIC core/bus.c core/clock.c core/lab.c)
target_include_directories(applehv_core PUBLIC include)
add_executable(applehv-lab apps/lab.c)
target_link_libraries(applehv-lab PRIVATE applehv_core)
add_executable(applehv-host-probe apps/host_probe.c)
add_executable(applehv-core-tests tests/core_test.c)
target_link_libraries(applehv-core-tests PRIVATE applehv_core)
enable_testing()
add_executable(applehv-rsb-snapshot-tests tests/rsb_snapshot_test.c
  platform/common/pinephone-handoff/rsb_snapshot.c)
target_include_directories(applehv-rsb-snapshot-tests PRIVATE
  platform/common/pinephone-handoff)
add_test(NAME rsb-handoff-readonly-bounds COMMAND applehv-rsb-snapshot-tests)
add_executable(applehv-early-uart-tests tests/early_uart_test.c
  platform/native/pinephone-xnu-console/early_uart.c)
target_include_directories(applehv-early-uart-tests PRIVATE
  platform/native/pinephone-xnu-console)
add_test(NAME early-uart-mapping-timeout COMMAND applehv-early-uart-tests)
add_executable(applehv-boot-selector-tests tests/boot_selector_test.c
  platform/baremetal/boot-selector/menu.c
  platform/baremetal/boot-selector/render.c
  platform/baremetal/boot-selector/run.c)
target_include_directories(applehv-boot-selector-tests PRIVATE
  platform/baremetal/boot-selector)
add_test(NAME boot-selector-countdown-bounds COMMAND applehv-boot-selector-tests)
add_executable(applehv-battery-native-tests tests/battery_native_test.c
  platform/native/pinephone-xnu-input/axp803_battery.c)
target_include_directories(applehv-battery-native-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME battery-native-registry-lifetime COMMAND applehv-battery-native-tests)
add_executable(applehv-camera-manual-input-tests tests/camera_manual_input_test.c
  platform/native/pinephone-xnu-input/camera_manual_input.c)
target_include_directories(applehv-camera-manual-input-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-production-manual-input COMMAND applehv-camera-manual-input-tests)
add_executable(applehv-usb-input-tests tests/usb_input_test.c
  platform/native/pinephone-xnu-input/usb_input.c)
target_include_directories(applehv-usb-input-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME usb-input-field-restoration COMMAND applehv-usb-input-tests)
add_executable(applehv-camera-gate0-tests tests/camera_gate0_test.c
  platform/native/pinephone-xnu-input/camera_gate0.c)
target_include_directories(applehv-camera-gate0-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-gate0-identity COMMAND applehv-camera-gate0-tests)
add_executable(applehv-camera-capture-tests tests/camera_capture_test.c
  platform/native/pinephone-xnu-input/camera_capture.c)
target_include_directories(applehv-camera-capture-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-capture-registers-stats COMMAND applehv-camera-capture-tests)
add_executable(applehv-camera-preview-tests tests/camera_preview_test.c
  platform/native/pinephone-xnu-input/camera_preview.c
  platform/native/pinephone-xnu-input/camera_counter.c)
target_include_directories(applehv-camera-preview-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-preview-color-bounds COMMAND applehv-camera-preview-tests)
add_executable(applehv-camera-bridge-tests tests/camera_bridge_test.c
  platform/native/pinephone-xnu-input/camera_bridge.c
  platform/native/pinephone-xnu-input/camera_still.c
  platform/native/pinephone-xnu-input/camera_preview.c)
target_include_directories(applehv-camera-bridge-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-bridge-ownership-completion COMMAND applehv-camera-bridge-tests)
add_executable(applehv-camera-still-tests tests/camera_still_test.c
  platform/native/pinephone-xnu-input/camera_bridge.c
  platform/native/pinephone-xnu-input/camera_preview.c
  platform/native/pinephone-xnu-input/camera_still.c)
target_include_directories(applehv-camera-still-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-still-thumbnail-ownership COMMAND applehv-camera-still-tests)
add_executable(applehv-camera-native-stream-tests tests/camera_native_stream_test.c
  platform/native/pinephone-xnu-input/camera_bridge.c
  platform/native/pinephone-xnu-input/camera_preview.c
  platform/native/pinephone-xnu-input/camera_still.c)
target_include_directories(applehv-camera-native-stream-tests PRIVATE
  platform/native/pinephone-xnu-input)
target_compile_options(applehv-camera-native-stream-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME camera-native-h1isp-stream COMMAND applehv-camera-native-stream-tests)
add_executable(applehv-camera-sensor-tests tests/camera_sensor_test.c
  platform/native/pinephone-xnu-input/camera_sensor.c)
target_include_directories(applehv-camera-sensor-tests PRIVATE
  platform/native/pinephone-xnu-input)
target_compile_options(applehv-camera-sensor-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME camera-h1isp-ov5640-controls COMMAND applehv-camera-sensor-tests)
add_executable(applehv-camera-native-jpeg-tests tests/camera_native_jpeg_test.c
  platform/native/pinephone-xnu-input/camera_native_jpeg.c)
target_include_directories(applehv-camera-native-jpeg-tests PRIVATE
  platform/native/pinephone-xnu-input)
target_compile_options(applehv-camera-native-jpeg-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME camera-native-compressed-iosurface COMMAND applehv-camera-native-jpeg-tests)
add_executable(applehv-camera-kernel-jpeg-tests tests/camera_kernel_jpeg_test.c
  platform/native/pinephone-xnu-input/camera_kernel_jpeg.c)
target_include_directories(applehv-camera-kernel-jpeg-tests PRIVATE
  platform/native/pinephone-xnu-input)
target_compile_options(applehv-camera-kernel-jpeg-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME camera-kernel-jpeg-bounds COMMAND applehv-camera-kernel-jpeg-tests)
add_executable(applehv-camera-kernel-jpeg-bridge-tests tests/camera_kernel_jpeg_bridge_test.c
  platform/native/pinephone-xnu-input/camera_kernel_jpeg_bridge.c
  platform/native/pinephone-xnu-input/camera_kernel_jpeg.c)
target_include_directories(applehv-camera-kernel-jpeg-bridge-tests PRIVATE
  platform/native/pinephone-xnu-input)
target_compile_options(applehv-camera-kernel-jpeg-bridge-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME camera-kernel-jpeg-ownership COMMAND applehv-camera-kernel-jpeg-bridge-tests)
add_executable(applehv-camera-bitmap-queue-tests tests/camera_bitmap_queue_test.c
  platform/native/pinephone-xnu-input/camera_bitmap_queue.c)
target_include_directories(applehv-camera-bitmap-queue-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-bitmap-display-ownership COMMAND applehv-camera-bitmap-queue-tests)
add_executable(applehv-camera-memory-tests tests/camera_memory_test.c
  platform/native/pinephone-xnu-input/camera_memory.c)
add_executable(applehv-camera-encode-tests tests/camera_encode_test.c
  platform/native/pinephone-xnu-input/camera_encode.c
  platform/native/pinephone-xnu-input/camera_still.c)
target_include_directories(applehv-camera-encode-tests PRIVATE platform/native/pinephone-xnu-input)
target_compile_options(applehv-camera-encode-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME applehv-camera-encode-tests COMMAND applehv-camera-encode-tests)
target_include_directories(applehv-camera-memory-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-cached-ring-mapping COMMAND applehv-camera-memory-tests)
add_executable(applehv-camera-session-tests tests/camera_session_test.c
  platform/native/pinephone-xnu-input/camera_session.c
  platform/native/pinephone-xnu-input/camera_capture.c)
target_include_directories(applehv-camera-session-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME camera-continuous-dma-ownership COMMAND applehv-camera-session-tests)
add_executable(applehv-spinlock-install-tests tests/spinlock_install_test.c
  platform/native/pinephone-xnu-compat/spinlock_install.c)
target_include_directories(applehv-spinlock-install-tests PRIVATE
  platform/native/pinephone-xnu-compat)
add_test(NAME spinlock-install-transaction COMMAND applehv-spinlock-install-tests)
add_executable(applehv-activation-patch-tests tests/activation_patch_test.c
  platform/native/pinephone-xnu-compat/activation_patch.c)
target_include_directories(applehv-activation-patch-tests PRIVATE
  platform/native/pinephone-xnu-compat)
add_test(NAME activation-patch-transaction COMMAND applehv-activation-patch-tests)
add_test(NAME core-contracts COMMAND applehv-core-tests)
add_test(NAME synthetic-lab COMMAND applehv-lab)
set_tests_properties(synthetic-lab PROPERTIES PASS_REGULAR_EXPRESSION "SYNTHETIC_LAB_PASS")
add_test(NAME host-probe-report COMMAND applehv-host-probe)
add_executable(applehv-a64-rtc-tests tests/a64_rtc_test.c
  platform/native/pinephone-xnu-a64-rtc/rtc.c)
target_include_directories(applehv-a64-rtc-tests PRIVATE
  platform/native/pinephone-xnu-a64-rtc)
add_test(NAME a64-rtc-calendar COMMAND applehv-a64-rtc-tests)
add_executable(applehv-native-gic-provider-tests
  tests/native_gic_provider_test.c
  platform/native/pinephone-xnu-gic/gic_core.c)
target_include_directories(applehv-native-gic-provider-tests PRIVATE
  platform/native/pinephone-xnu-gic)
add_test(NAME native-gic-provider-gate COMMAND applehv-native-gic-provider-tests)
add_executable(applehv-storage-transfer-tests tests/storage_transfer_test.c
  platform/native/pinephone-xnu-storage/transfer.c)
target_include_directories(applehv-storage-transfer-tests PRIVATE
  platform/native/pinephone-xnu-storage)
add_test(NAME storage-transfer-contract COMMAND applehv-storage-transfer-tests)
add_executable(applehv-storage-window-tests tests/storage_window_test.c
  platform/native/pinephone-xnu-storage/window.c
  platform/native/pinephone-xnu-storage/transfer.c)
target_include_directories(applehv-storage-window-tests PRIVATE
  platform/native/pinephone-xnu-storage)
add_test(NAME storage-window-isolation COMMAND applehv-storage-window-tests)
add_executable(applehv-storage-cow-tests tests/storage_cow_test.c
  platform/native/pinephone-xnu-storage/cow.c
  platform/native/pinephone-xnu-storage/transfer.c)
target_include_directories(applehv-storage-cow-tests PRIVATE
  platform/native/pinephone-xnu-storage)
add_test(NAME storage-volatile-overlay COMMAND applehv-storage-cow-tests)
add_executable(applehv-storage-order-tests tests/storage_order_test.c
  platform/native/pinephone-xnu-storage/order.c)
target_include_directories(applehv-storage-order-tests PRIVATE
  platform/native/pinephone-xnu-storage)
add_test(NAME storage-sync-ordering COMMAND applehv-storage-order-tests)
add_executable(applehv-mmc-capacity-tests tests/mmc_capacity_test.c
  platform/baremetal/pinephone-a32-mmc-probe/mmc_transport.c)
target_include_directories(applehv-mmc-capacity-tests PRIVATE
  platform/baremetal/pinephone-a32-mmc-probe)
add_test(NAME mmc-sdsc-capacity COMMAND applehv-mmc-capacity-tests)
add_executable(applehv-emmc-transport-tests tests/emmc_transport_test.c
  platform/native/pinephone-xnu-storage/emmc_transport.c)
target_include_directories(applehv-emmc-transport-tests PRIVATE
  platform/native/pinephone-xnu-storage)
add_test(NAME emmc-read-only-transport COMMAND applehv-emmc-transport-tests)
add_executable(applehv-emmc-board-tests tests/emmc_board_test.c
  platform/native/pinephone-xnu-storage/emmc_board.c)
target_include_directories(applehv-emmc-board-tests PRIVATE
  platform/native/pinephone-xnu-storage)
add_test(NAME emmc-board-preparation COMMAND applehv-emmc-board-tests)
add_executable(applehv-console-tee-tests tests/console_tee_test.c
  platform/native/pinephone-xnu-console/console.c)
add_test(NAME native-console-tee COMMAND applehv-console-tee-tests)
add_executable(applehv-console-boot-guard-tests tests/console_boot_guard_test.c
  platform/native/pinephone-xnu-console/boot_guard.c)
add_test(NAME native-console-boot-guard COMMAND applehv-console-boot-guard-tests)
add_executable(applehv-console-journal-tests tests/console_journal_test.c
  platform/native/pinephone-xnu-console/journal.c)
target_include_directories(applehv-console-journal-tests PRIVATE
  platform/native/pinephone-xnu-console)
add_test(NAME native-console-journal COMMAND applehv-console-journal-tests)
add_executable(applehv-native-display-tests tests/native_display_test.c
  platform/native/pinephone-xnu-display/display.c)
target_include_directories(applehv-native-display-tests PRIVATE
  platform/native/pinephone-xnu-display)
add_test(NAME native-display-copy COMMAND applehv-native-display-tests)
add_executable(applehv-native-display-perf-tests tests/native_display_perf_test.c)
add_test(NAME native-display-perf COMMAND applehv-native-display-perf-tests)
add_executable(applehv-native-spinlock-launch-tests tests/native_spinlock_launch_test.c
  platform/native/pinephone-xnu-compat/spinlock_launch.c)
add_test(NAME native-spinlock-launch COMMAND applehv-native-spinlock-launch-tests)
add_executable(applehv-native-ui-replay-tests tests/native_ui_replay_test.c
  platform/native/pinephone-xnu-input/ui_replay.c)
add_test(NAME native-ui-replay COMMAND applehv-native-ui-replay-tests)
add_executable(applehv-native-audio-ring-tests tests/native_audio_ring_test.c
  platform/native/pinephone-xnu-audio/ring.c)
target_include_directories(applehv-native-audio-ring-tests PRIVATE
  platform/native/pinephone-xnu-audio)
add_test(NAME native-audio-ring COMMAND applehv-native-audio-ring-tests)
add_executable(applehv-native-buttons-tests tests/native_buttons_test.c
  platform/native/pinephone-xnu-input/buttons.c)
target_include_directories(applehv-native-buttons-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME native-buttons COMMAND applehv-native-buttons-tests)
add_executable(applehv-poweroff-tests tests/poweroff_test.c
  platform/native/pinephone-xnu-input/poweroff.c)
target_include_directories(applehv-poweroff-tests PRIVATE
  platform/native/pinephone-xnu-input)
target_compile_options(applehv-poweroff-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME native-poweroff-request COMMAND applehv-poweroff-tests)
add_executable(applehv-usb-transfers-tests tests/usb_transfers_test.c
  platform/native/pinephone-xnu-usb/transfers.c)
target_include_directories(applehv-usb-transfers-tests PRIVATE
  platform/native/pinephone-xnu-usb)
target_compile_options(applehv-usb-transfers-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME native-usb-transfers COMMAND applehv-usb-transfers-tests)
add_executable(applehv-usb-receive-evidence-tests tests/usb_receive_evidence_test.c
  platform/native/pinephone-xnu-usb/receive_evidence.c)
target_include_directories(applehv-usb-receive-evidence-tests PRIVATE
  platform/native/pinephone-xnu-usb)
target_compile_options(applehv-usb-receive-evidence-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME native-usb-receive-evidence COMMAND applehv-usb-receive-evidence-tests)
add_executable(applehv-usb-lifecycle-tests tests/usb_lifecycle_test.c
  platform/native/pinephone-xnu-usb/lifecycle.c)
target_include_directories(applehv-usb-lifecycle-tests PRIVATE
  platform/native/pinephone-xnu-usb)
target_compile_options(applehv-usb-lifecycle-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME native-usb-unpublished-lifecycle COMMAND applehv-usb-lifecycle-tests)
add_executable(applehv-musb-observe-tests tests/usb_musb_observe_test.c
  platform/native/pinephone-xnu-usb/musb_observe.c)
target_include_directories(applehv-musb-observe-tests PRIVATE
  platform/native/pinephone-xnu-usb)
target_compile_definitions(applehv-musb-observe-tests PRIVATE AHV_MUSB_OBSERVE_HOST_TEST)
target_compile_options(applehv-musb-observe-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME native-musb-observation COMMAND applehv-musb-observe-tests)
add_executable(applehv-usb-clock-lease-tests tests/usb_clock_lease_test.c
  platform/native/pinephone-xnu-usb/clock_lease.c)
target_include_directories(applehv-usb-clock-lease-tests PRIVATE
  platform/native/pinephone-xnu-usb)
add_test(NAME native-musb-clock-lease COMMAND applehv-usb-clock-lease-tests)
add_executable(applehv-final-reset-watchdog-tests tests/a53_reset_watchdog_test.c
  platform/native/pinephone-xnu-a53-lifecycle/reset_watchdog.c)
target_include_directories(applehv-final-reset-watchdog-tests PRIVATE
  platform/native/pinephone-xnu-a53-lifecycle)
target_compile_definitions(applehv-final-reset-watchdog-tests PRIVATE AHV_RESET_WATCHDOG_HOST_TEST)
add_test(NAME final-reset-watchdog-masks COMMAND applehv-final-reset-watchdog-tests)
add_executable(applehv-physical-buttons-tests tests/physical_buttons_test.c
  platform/native/pinephone-xnu-input/buttons.c
  platform/native/pinephone-xnu-input/physical_buttons.c)
target_include_directories(applehv-physical-buttons-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME physical-buttons COMMAND applehv-physical-buttons-tests)
add_executable(applehv-native-button-hid-tests tests/native_button_hid_test.c
  platform/native/pinephone-xnu-input/buttons.c
  platform/native/pinephone-xnu-input/hid.c)
target_include_directories(applehv-native-button-hid-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME native-button-hid COMMAND applehv-native-button-hid-tests)
add_executable(applehv-native-input-service-tests
  tests/native_input_service_test.c
  platform/native/pinephone-xnu-input/service.c
  platform/native/pinephone-xnu-input/buttons.c
  platform/native/pinephone-xnu-input/hid.c)
target_include_directories(applehv-native-input-service-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME native-input-service COMMAND applehv-native-input-service-tests)
add_executable(applehv-goodix-touch-tests
  tests/goodix_touch_test.c
  platform/native/pinephone-xnu-input/goodix.c)
target_include_directories(applehv-goodix-touch-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME goodix-touch-transport COMMAND applehv-goodix-touch-tests)
add_executable(applehv-gt917s-config-tests tests/gt917s_config_test.c
  platform/native/pinephone-xnu-input/gt917s_config.c)
target_include_directories(applehv-gt917s-config-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME gt917s-config COMMAND applehv-gt917s-config-tests)
add_executable(applehv-mt44-touch-tests tests/mt44_touch_test.c
  platform/native/pinephone-xnu-input/mt44.c
  platform/native/pinephone-xnu-input/goodix.c)
target_include_directories(applehv-mt44-touch-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME mt44-touch-payload COMMAND applehv-mt44-touch-tests)
add_executable(applehv-touch-bridge-tests tests/touch_bridge_test.c
  platform/native/pinephone-xnu-input/touch_bridge.c
  platform/native/pinephone-xnu-input/mt44.c
  platform/native/pinephone-xnu-input/goodix.c)
target_include_directories(applehv-touch-bridge-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME touch-bridge-events COMMAND applehv-touch-bridge-tests)
add_executable(applehv-axp803-battery-tests tests/axp803_battery_test.c
  platform/native/pinephone-xnu-input/axp803_battery.c)
target_include_directories(applehv-axp803-battery-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME axp803-read-only-battery COMMAND applehv-axp803-battery-tests)
add_executable(applehv-twi0-probe-tests tests/twi0_probe_test.c
  platform/native/pinephone-xnu-input/twi0_probe.c)
target_include_directories(applehv-twi0-probe-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME twi0-probe COMMAND applehv-twi0-probe-tests)
add_executable(applehv-z2-spi-tests tests/z2_spi_test.c
  platform/native/pinephone-xnu-input/z2_spi.c)
target_include_directories(applehv-z2-spi-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME z2-spi-first-ack COMMAND applehv-z2-spi-tests)
add_executable(applehv-a64-pio-tests tests/a64_pio_test.c
  platform/native/pinephone-xnu-input/a64_pio.c)
target_include_directories(applehv-a64-pio-tests PRIVATE
  platform/native/pinephone-xnu-input)
add_test(NAME a64-pio-touch-pins COMMAND applehv-a64-pio-tests)
add_executable(applehv-framebuffer-console-tests tests/framebuffer_console_test.c
  platform/common/framebuffer-console/framebuffer_console.c)
target_include_directories(applehv-framebuffer-console-tests PRIVATE
  platform/common/framebuffer-console)
add_test(NAME framebuffer-console COMMAND applehv-framebuffer-console-tests)
add_executable(applehv-a32-display-handoff-tests tests/a32_display_handoff_test.c
  platform/baremetal/pinephone-a32-display-handoff/handoff.c)
target_include_directories(applehv-a32-display-handoff-tests PRIVATE
  platform/baremetal/pinephone-a32-display-handoff)
add_test(NAME a32-display-handoff COMMAND applehv-a32-display-handoff-tests)
add_executable(applehv-a53-cache-geometry-tests tests/a53_cache_geometry_test.c
  platform/native/pinephone-xnu-a53-cache/geometry.c)
target_include_directories(applehv-a53-cache-geometry-tests PRIVATE
  platform/native/pinephone-xnu-a53-cache)
add_test(NAME a53-cache-geometry COMMAND applehv-a53-cache-geometry-tests)
add_executable(applehv-camera-launch-tests tests/camera_launch_test.c
  platform/native/pinephone-xnu-input/camera_launch.c
  platform/native/pinephone-xnu-compat/activation_patch.c)
target_compile_definitions(applehv-camera-launch-tests PRIVATE AHV_CAMERA_LAUNCH_HOST_TEST=1)
target_include_directories(applehv-camera-launch-tests PRIVATE
  tests/fixtures/camera-launch platform/native/pinephone-xnu-compat)
target_compile_options(applehv-camera-launch-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME camera-task-local-install COMMAND applehv-camera-launch-tests)
add_executable(applehv-camera-native-launch-tests tests/camera_launch_test.c
  platform/native/pinephone-xnu-input/camera_launch.c
  platform/native/pinephone-xnu-compat/activation_patch.c)
target_compile_definitions(applehv-camera-native-launch-tests PRIVATE
  AHV_CAMERA_LAUNCH_HOST_TEST=1 AHV_CAMERA_LAUNCH_EXPECTED_NAME="mediaserverd")
target_include_directories(applehv-camera-native-launch-tests PRIVATE
  tests/fixtures/camera-launch platform/native/pinephone-xnu-compat)
target_compile_options(applehv-camera-native-launch-tests PRIVATE -Wall -Wextra -Werror)
add_test(NAME camera-mediaserverd-install COMMAND applehv-camera-native-launch-tests)
