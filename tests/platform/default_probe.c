/* Calls each function of the default platform adapter, the one a platform
 * without an adapter of its own is built with. Every function must report
 * "not implemented" and end the process, so each case here is expected to
 * end the process: ExpectPlatformDefault.cmake runs each as a child process and
 * checks how it ends. They are not registered with CTest directly.
 *
 * A case is named after the function it calls. The script reads the public
 * headers for the functions, so a function that is added to a platform
 * interface without a case here fails the test. */
#include "badger/audio_device.h"
#include "badger/crash.h"
#include "badger/d3dcompiler.h"
#include "badger/dxc.h"
#include "badger/environment.h"
#include "badger/gamepad.h"
#include "badger/library.h"
#include "badger/message_box.h"
#include "badger/midi_port.h"
#include "badger/platform.h"
#include "badger/process.h"
#include "badger/random.h"
#include "badger/shutdown.h"
#include "badger/stack.h"
#include "badger/system.h"
#include "badger/terminal.h"
#include "badger/thread.h"
#include "badger/watch.h"
#include "badger/window.h"

#include "badger/test.h"

static void do_nothing(void *argument)
{
    (void)argument;
}

TB_TEST(platform_default, tb_platform_abort)
{
    tb_platform_abort();
}

TB_TEST(platform_default, tb_platform_write_error)
{
    tb_platform_write_error("x", 1);
}

TB_TEST(platform_default, tb_crash_catch)
{
    tb_crash_catch();
}

TB_TEST(platform_default, tb_crash_report_abort)
{
    tb_crash_report_abort(0);
}

TB_TEST(platform_default, tb_crash_write_dumps)
{
    (void)tb_crash_write_dumps(NULL);
}

TB_TEST(platform_default, tb_d3dcompiler_open)
{
    tb_d3dcompiler *compiler = NULL;

    (void)tb_d3dcompiler_open(&compiler, NULL);
}

TB_TEST(platform_default, tb_d3dcompiler_close)
{
    tb_d3dcompiler_close(NULL);
}

TB_TEST(platform_default, tb_d3dcompiler_compile)
{
    const tb_d3dcompiler_request request = {0};
    tb_d3dcompiler_output output = {0};

    (void)tb_d3dcompiler_compile(NULL, &request, &output, NULL);
}

TB_TEST(platform_default, tb_d3dcompiler_release)
{
    tb_d3dcompiler_output output = {0};

    tb_d3dcompiler_release(&output);
}

TB_TEST(platform_default, tb_d3dcompiler_version)
{
    (void)tb_d3dcompiler_version(NULL);
}

TB_TEST(platform_default, tb_dxc_open)
{
    tb_dxc *dxc = NULL;

    (void)tb_dxc_open(&dxc, NULL);
}

TB_TEST(platform_default, tb_dxc_close)
{
    tb_dxc_close(NULL);
}

TB_TEST(platform_default, tb_dxc_compile)
{
    const tb_dxc_request request = {0};
    tb_dxc_output output = {0};

    (void)tb_dxc_compile(NULL, &request, &output, NULL);
}

TB_TEST(platform_default, tb_dxc_release)
{
    tb_dxc_output output = {0};

    tb_dxc_release(&output);
}

TB_TEST(platform_default, tb_dxc_version)
{
    (void)tb_dxc_version(NULL);
}

TB_TEST(platform_default, tb_midi_system_open)
{
    tb_midi_system *system = NULL;

    (void)tb_midi_system_open(NULL, &system, NULL);
}

TB_TEST(platform_default, tb_audio_system_open)
{
    tb_audio_system *system = NULL;

    (void)tb_audio_system_open(&system, NULL);
}

TB_TEST(platform_default, tb_audio_system_close)
{
    tb_audio_system_close(NULL);
}

TB_TEST(platform_default, tb_audio_system_get_info)
{
    tb_audio_system_info info = TB_ZERO;

    tb_audio_system_get_info(NULL, &info);
}

TB_TEST(platform_default, tb_audio_system_list_devices)
{
    (void)tb_audio_system_list_devices(NULL, NULL, 0);
}

TB_TEST(platform_default, tb_audio_device_open)
{
    const tb_audio_device_desc desc = {0};
    tb_audio_device *device = NULL;

    (void)tb_audio_device_open(NULL, &desc, &device, NULL);
}

TB_TEST(platform_default, tb_audio_device_close)
{
    tb_audio_device_close(NULL);
}

TB_TEST(platform_default, tb_audio_device_start)
{
    tb_audio_device_start(NULL);
}

TB_TEST(platform_default, tb_audio_device_stop)
{
    tb_audio_device_stop(NULL);
}

TB_TEST(platform_default, tb_audio_device_get_format)
{
    tb_audio_format format = {0};

    tb_audio_device_get_format(NULL, &format);
}

TB_TEST(platform_default, tb_audio_device_get_latency)
{
    tb_audio_device_latency latency = {0};

    tb_audio_device_get_latency(NULL, &latency);
}

TB_TEST(platform_default, tb_audio_device_next_event)
{
    tb_audio_device_event event = TB_ZERO;

    (void)tb_audio_device_next_event(NULL, &event);
}

TB_TEST(platform_default, tb_gamepad_system_open)
{
    tb_gamepad_system *system = NULL;

    (void)tb_gamepad_system_open(&system, NULL);
}

TB_TEST(platform_default, tb_gamepad_system_close)
{
    tb_gamepad_system_close(NULL);
}

TB_TEST(platform_default, tb_gamepad_system_poll)
{
    tb_gamepad_system_poll(NULL);
}

TB_TEST(platform_default, tb_gamepad_system_next_event)
{
    tb_gamepad_event event = TB_ZERO;

    (void)tb_gamepad_system_next_event(NULL, &event);
}

TB_TEST(platform_default, tb_gamepad_system_add_mappings)
{
    (void)tb_gamepad_system_add_mappings(NULL, NULL, 0);
}

TB_TEST(platform_default, tb_gamepad_system_set_vibration)
{
    tb_gamepad_system_set_vibration(NULL, 1.0f);
}

TB_TEST(platform_default, tb_gamepad_system_set_focus)
{
    tb_gamepad_system_set_focus(NULL, true);
}

TB_TEST(platform_default, tb_gamepad_get_state)
{
    tb_gamepad_state state = {0};

    tb_gamepad_get_state(NULL, 0, &state);
}

TB_TEST(platform_default, tb_gamepad_get_info)
{
    tb_gamepad_info info = TB_ZERO;

    tb_gamepad_get_info(NULL, 0, &info);
}

TB_TEST(platform_default, tb_gamepad_rumble)
{
    const tb_gamepad_rumble_desc rumble = {0};

    (void)tb_gamepad_rumble(NULL, 0, &rumble);
}

TB_TEST(platform_default, tb_library_open)
{
    tb_library *library = NULL;

    (void)tb_library_open("library", TB_LIBRARY_SEARCH_SYSTEM, &library, NULL);
}

TB_TEST(platform_default, tb_library_close)
{
    tb_library_close(NULL);
}

TB_TEST(platform_default, tb_library_find_function)
{
    tb_library_function function = NULL;

    (void)tb_library_find_function(NULL, "function", &function, NULL);
}

TB_TEST(platform_default, tb_library_find_data)
{
    void *data = NULL;

    (void)tb_library_find_data(NULL, "data", &data, NULL);
}

TB_TEST(platform_default, tb_library_bind)
{
    (void)tb_library_bind(NULL, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_process_get_arguments)
{
    char program[] = "program";
    char *values[] = {program, NULL};
    tb_arguments arguments = TB_ARGUMENTS_INIT;

    (void)tb_process_get_arguments(1, values, &arguments);
}

TB_TEST(platform_default, tb_process_release_arguments)
{
    tb_arguments arguments = TB_ARGUMENTS_INIT;

    tb_process_release_arguments(&arguments);
}

TB_TEST(platform_default, tb_process_write_output_to)
{
    (void)tb_process_write_output_to("output.log");
}

TB_TEST(platform_default, tb_process_write)
{
    (void)tb_process_write(TB_PROCESS_OUTPUT, "", 0);
}

TB_TEST(platform_default, tb_process_read_input)
{
    char bytes[8] = {0};
    size_t length = 0;

    (void)tb_process_read_input(bytes, sizeof(bytes), &length);
}

TB_TEST(platform_default, tb_process_current_directory)
{
    (void)tb_process_current_directory(NULL, 0);
}

TB_TEST(platform_default, tb_process_set_current_directory)
{
    (void)tb_process_set_current_directory(".");
}

TB_TEST(platform_default, tb_process_input_is_terminal)
{
    (void)tb_process_input_is_terminal();
}

TB_TEST(platform_default, tb_process_output_is_terminal)
{
    (void)tb_process_output_is_terminal();
}

TB_TEST(platform_default, tb_process_error_is_terminal)
{
    (void)tb_process_error_is_terminal();
}

TB_TEST(platform_default, tb_process_is_discarded)
{
    (void)tb_process_is_discarded(TB_PROCESS_OUTPUT);
}

TB_TEST(platform_default, tb_process_enable_escapes)
{
    (void)tb_process_enable_escapes(TB_PROCESS_OUTPUT);
}

TB_TEST(platform_default, tb_process_run)
{
    tb_process_command command = TB_PROCESS_COMMAND_INIT;
    tb_process_outcome outcome = TB_PROCESS_OUTCOME_INIT;

    command.program = "program";
    (void)tb_process_run(&command, &outcome);
}

TB_TEST(platform_default, tb_platform_clock_nanoseconds)
{
    (void)tb_platform_clock_nanoseconds();
}

TB_TEST(platform_default, tb_platform_utc_nanoseconds)
{
    (void)tb_platform_utc_nanoseconds();
}

TB_TEST(platform_default, tb_environment_get)
{
    size_t length = 0;

    (void)tb_environment_get("PATH", NULL, 0, &length);
}

TB_TEST(platform_default, tb_environment_set)
{
    (void)tb_environment_set("TB_PROBE", "value");
}

TB_TEST(platform_default, tb_environment_unset)
{
    (void)tb_environment_unset("TB_PROBE");
}

static bool visit_nothing(const char *name, const char *value, void *context)
{
    (void)name;
    (void)value;
    (void)context;
    return true;
}

TB_TEST(platform_default, tb_environment_visit)
{
    (void)tb_environment_visit(visit_nothing, NULL);
}

TB_TEST(platform_default, tb_shutdown_acquire)
{
    (void)tb_shutdown_acquire();
}

TB_TEST(platform_default, tb_shutdown_release)
{
    tb_shutdown_release();
}

TB_TEST(platform_default, tb_shutdown_requested)
{
    (void)tb_shutdown_requested();
}

TB_TEST(platform_default, tb_shutdown_request_count)
{
    (void)tb_shutdown_request_count();
}

TB_TEST(platform_default, tb_shutdown_wait)
{
    (void)tb_shutdown_wait(0);
}

TB_TEST(platform_default, tb_shutdown_request)
{
    tb_shutdown_request(TB_SHUTDOWN_REQUESTED);
}

TB_TEST(platform_default, tb_shutdown_clear)
{
    tb_shutdown_clear();
}

TB_TEST(platform_default, tb_shutdown_set_limit)
{
    tb_shutdown_set_limit(1);
}

static void hear_nothing(tb_shutdown_reason reason, void *context)
{
    (void)reason;
    (void)context;
}

TB_TEST(platform_default, tb_shutdown_listen)
{
    (void)tb_shutdown_listen(hear_nothing, NULL);
}

TB_TEST(platform_default, tb_shutdown_unlisten)
{
    tb_shutdown_unlisten(hear_nothing, NULL);
}

TB_TEST(platform_default, tb_stack_capture)
{
    void *frames[1] = {0};

    (void)tb_stack_capture(frames, 1, 0);
}

TB_TEST(platform_default, tb_stack_describe)
{
    tb_stack_location location = {0};

    tb_stack_describe(NULL, &location);
}

TB_TEST(platform_default, tb_platform_sleep)
{
    tb_platform_sleep(1);
}

TB_TEST(platform_default, tb_platform_wait_until)
{
    tb_platform_wait_until(1);
}

TB_TEST(platform_default, tb_platform_atomic_size_add)
{
    tb_platform_atomic_size atomic = {0};

    (void)tb_platform_atomic_size_add(&atomic, 1);
}

TB_TEST(platform_default, tb_platform_atomic_size_subtract)
{
    tb_platform_atomic_size atomic = {0};

    (void)tb_platform_atomic_size_subtract(&atomic, 1);
}

TB_TEST(platform_default, tb_platform_atomic_size_load)
{
    tb_platform_atomic_size atomic = {0};

    (void)tb_platform_atomic_size_load(&atomic);
}

TB_TEST(platform_default, tb_platform_atomic_size_store)
{
    tb_platform_atomic_size atomic = {0};

    tb_platform_atomic_size_store(&atomic, 1);
}

TB_TEST(platform_default, tb_platform_atomic_size_exchange)
{
    tb_platform_atomic_size atomic = {0};

    (void)tb_platform_atomic_size_exchange(&atomic, 1);
}

TB_TEST(platform_default, tb_platform_atomic_size_compare_exchange)
{
    tb_platform_atomic_size atomic = {0};
    size_t expected = 0;

    (void)tb_platform_atomic_size_compare_exchange(&atomic, &expected, 1);
}

TB_TEST(platform_default, tb_platform_atomic_u32_load)
{
    tb_platform_atomic_u32 atomic = {0};

    (void)tb_platform_atomic_u32_load(&atomic);
}

TB_TEST(platform_default, tb_platform_atomic_u32_store)
{
    tb_platform_atomic_u32 atomic = {0};

    tb_platform_atomic_u32_store(&atomic, 1);
}

TB_TEST(platform_default, tb_platform_atomic_u32_exchange)
{
    tb_platform_atomic_u32 atomic = {0};

    (void)tb_platform_atomic_u32_exchange(&atomic, 1);
}

TB_TEST(platform_default, tb_platform_atomic_u32_compare_exchange)
{
    tb_platform_atomic_u32 atomic = {0};
    uint32_t expected = 0;

    (void)tb_platform_atomic_u32_compare_exchange(&atomic, &expected, 1);
}

TB_TEST(platform_default, tb_platform_atomic_pointer_load)
{
    tb_platform_atomic_pointer atomic = {0};

    (void)tb_platform_atomic_pointer_load(&atomic);
}

TB_TEST(platform_default, tb_platform_atomic_pointer_store)
{
    tb_platform_atomic_pointer atomic = {0};

    tb_platform_atomic_pointer_store(&atomic, NULL);
}

TB_TEST(platform_default, tb_platform_atomic_pointer_exchange)
{
    tb_platform_atomic_pointer atomic = {0};

    (void)tb_platform_atomic_pointer_exchange(&atomic, NULL);
}

TB_TEST(platform_default, tb_platform_atomic_pointer_compare_exchange)
{
    tb_platform_atomic_pointer atomic = {0};
    void *expected = NULL;

    (void)tb_platform_atomic_pointer_compare_exchange(&atomic, &expected, NULL);
}

TB_TEST(platform_default, tb_message_box_show)
{
    (void)tb_message_box_show(
        TB_TEMPORARY(tb_message_box_desc, .title = "title", .message = "message"), NULL);
}

TB_TEST(platform_default, tb_random_bytes)
{
    unsigned char byte = 0;

    (void)tb_random_bytes(&byte, 1);
}

TB_TEST(platform_default, tb_system_get_processors)
{
    tb_system_processors processors = {0};

    tb_system_get_processors(&processors);
}

TB_TEST(platform_default, tb_system_list_processors)
{
    size_t count = 0;

    (void)tb_system_list_processors(NULL, 0, &count);
}

TB_TEST(platform_default, tb_system_get_processor_times)
{
    tb_system_processor_times times = {0};

    (void)tb_system_get_processor_times(&times);
}

TB_TEST(platform_default, tb_system_list_processor_times)
{
    size_t count = 0;

    (void)tb_system_list_processor_times(NULL, 0, &count);
}

TB_TEST(platform_default, tb_system_get_memory)
{
    tb_system_memory memory = {0};

    (void)tb_system_get_memory(&memory);
}

TB_TEST(platform_default, tb_system_get_process_usage)
{
    tb_system_process_usage usage = {0};

    (void)tb_system_get_process_usage(&usage);
}

TB_TEST(platform_default, tb_system_list_processes)
{
    size_t count = 0;

    (void)tb_system_list_processes(NULL, 0, &count);
}

TB_TEST(platform_default, tb_system_get_os)
{
    tb_system_os os = TB_ZERO;

    (void)tb_system_get_os(&os);
}

TB_TEST(platform_default, tb_system_get_uptime)
{
    uint64_t nanoseconds = 0;

    (void)tb_system_get_uptime(&nanoseconds);
}

TB_TEST(platform_default, tb_thread_create)
{
    tb_thread thread = {0};

    tb_thread_create(&thread, do_nothing, NULL);
}

TB_TEST(platform_default, tb_thread_create_with_options)
{
    tb_thread thread = {0};

    tb_thread_create_with_options(&thread, NULL, do_nothing, NULL);
}

TB_TEST(platform_default, tb_thread_join)
{
    tb_thread thread = {0};

    tb_thread_join(&thread);
}

TB_TEST(platform_default, tb_thread_current_id)
{
    (void)tb_thread_current_id();
}

TB_TEST(platform_default, tb_thread_current_name)
{
    char name[TB_THREAD_NAME_CAPACITY] = {0};

    (void)tb_thread_current_name(name, sizeof(name));
}

TB_TEST(platform_default, tb_thread_can_be_confined)
{
    (void)tb_thread_can_be_confined();
}

TB_TEST(platform_default, tb_thread_current_processor)
{
    (void)tb_thread_current_processor();
}

TB_TEST(platform_default, tb_mutex_lock)
{
    tb_mutex mutex = {0};

    tb_mutex_lock(&mutex);
}

TB_TEST(platform_default, tb_mutex_try_lock)
{
    tb_mutex mutex = {0};

    (void)tb_mutex_try_lock(&mutex);
}

TB_TEST(platform_default, tb_mutex_unlock)
{
    tb_mutex mutex = {0};

    tb_mutex_unlock(&mutex);
}

TB_TEST(platform_default, tb_condition_wait)
{
    tb_condition condition = {0};
    tb_mutex mutex = {0};

    tb_condition_wait(&condition, &mutex);
}

TB_TEST(platform_default, tb_condition_wait_for)
{
    tb_condition condition = {0};
    tb_mutex mutex = {0};

    (void)tb_condition_wait_for(&condition, &mutex, 1);
}

TB_TEST(platform_default, tb_condition_wake_one)
{
    tb_condition condition = {0};

    tb_condition_wake_one(&condition);
}

TB_TEST(platform_default, tb_condition_wake_all)
{
    tb_condition condition = {0};

    tb_condition_wake_all(&condition);
}

TB_TEST(platform_default, tb_semaphore_signal)
{
    tb_semaphore semaphore = TB_ZERO;

    tb_semaphore_signal(&semaphore, 1);
}

TB_TEST(platform_default, tb_semaphore_wait)
{
    tb_semaphore semaphore = TB_ZERO;

    tb_semaphore_wait(&semaphore);
}

TB_TEST(platform_default, tb_semaphore_try_wait)
{
    tb_semaphore semaphore = TB_ZERO;

    (void)tb_semaphore_try_wait(&semaphore);
}

TB_TEST(platform_default, tb_semaphore_wait_for)
{
    tb_semaphore semaphore = TB_ZERO;

    (void)tb_semaphore_wait_for(&semaphore, 0);
}

TB_TEST(platform_default, tb_thread_local_create)
{
    tb_thread_local local = {0};

    tb_thread_local_create(&local, NULL);
}

TB_TEST(platform_default, tb_thread_local_destroy)
{
    tb_thread_local local = {0};

    tb_thread_local_destroy(&local);
}

TB_TEST(platform_default, tb_thread_local_get)
{
    tb_thread_local local = {0};

    (void)tb_thread_local_get(&local);
}

TB_TEST(platform_default, tb_thread_local_set)
{
    tb_thread_local local = {0};

    tb_thread_local_set(&local, NULL);
}

TB_TEST(platform_default, tb_thread_relax)
{
    tb_thread_relax();
}

TB_TEST(platform_default, tb_thread_yield)
{
    tb_thread_yield();
}

#include "badger/file.h"

TB_TEST(platform_default, tb_file_open)
{
    (void)tb_file_open(TB_LITERAL(tb_path_view){0}, 0, NULL);
}

TB_TEST(platform_default, tb_file_read)
{
    (void)tb_file_read(NULL, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_file_write)
{
    (void)tb_file_write(NULL, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_file_read_at)
{
    (void)tb_file_read_at(NULL, 0, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_file_write_at)
{
    (void)tb_file_write_at(NULL, 0, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_file_seek)
{
    (void)tb_file_seek(NULL, 0, (tb_file_origin)0, NULL);
}

TB_TEST(platform_default, tb_file_tell)
{
    (void)tb_file_tell(NULL, NULL);
}

TB_TEST(platform_default, tb_file_size)
{
    (void)tb_file_size(NULL, NULL);
}

TB_TEST(platform_default, tb_file_flush)
{
    (void)tb_file_flush(NULL);
}

TB_TEST(platform_default, tb_file_try_lock)
{
    (void)tb_file_try_lock(NULL);
}

TB_TEST(platform_default, tb_file_close)
{
    (void)tb_file_close(NULL);
}

TB_TEST(platform_default, tb_fs_query)
{
    (void)tb_fs_query(TB_LITERAL(tb_path_view){0}, NULL);
}

TB_TEST(platform_default, tb_fs_make_directory)
{
    (void)tb_fs_make_directory(TB_LITERAL(tb_path_view){0});
}

TB_TEST(platform_default, tb_fs_remove)
{
    (void)tb_fs_remove(TB_LITERAL(tb_path_view){0});
}

TB_TEST(platform_default, tb_fs_rename)
{
    (void)tb_fs_rename(TB_LITERAL(tb_path_view){0}, TB_LITERAL(tb_path_view){0});
}

TB_TEST(platform_default, tb_fs_set_read_only)
{
    (void)tb_fs_set_read_only(TB_LITERAL(tb_path_view){0}, true);
}

TB_TEST(platform_default, tb_directory_open)
{
    (void)tb_directory_open(TB_LITERAL(tb_path_view){0}, NULL);
}

TB_TEST(platform_default, tb_directory_next)
{
    (void)tb_directory_next(NULL, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_directory_close)
{
    (void)tb_directory_close(NULL);
}

TB_TEST(platform_default, tb_fs_get_location)
{
    (void)tb_fs_get_location((tb_fs_location)0, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_fs_temp_file)
{
    (void)tb_fs_temp_file(TB_LITERAL(tb_path_view){0}, NULL, 0, NULL);
}

TB_TEST(platform_default, tb_fs_temp_directory)
{
    (void)tb_fs_temp_directory(TB_LITERAL(tb_path_view){0}, NULL, 0);
}

TB_TEST(platform_default, tb_fs_native_style)
{
    (void)tb_fs_native_style();
}

#include "badger/virtual_memory.h"

TB_TEST(platform_default, tb_vm_get_info)
{
    (void)tb_vm_get_info();
}

TB_TEST(platform_default, tb_vm_reserve)
{
    (void)tb_vm_reserve(0, NULL);
}

TB_TEST(platform_default, tb_vm_commit)
{
    (void)tb_vm_commit(NULL, 0, 0);
}

TB_TEST(platform_default, tb_vm_decommit)
{
    (void)tb_vm_decommit(NULL, 0, 0);
}

TB_TEST(platform_default, tb_vm_release)
{
    (void)tb_vm_release(NULL);
}

TB_TEST(platform_default, tb_vm_allocate_large)
{
    (void)tb_vm_allocate_large(0, NULL);
}

TB_TEST(platform_default, tb_window_system_open)
{
    tb_window_system *system = NULL;

    (void)tb_window_system_open(NULL, &system, NULL);
}

TB_TEST(platform_default, tb_window_system_close)
{
    tb_window_system_close(NULL);
}

TB_TEST(platform_default, tb_window_system_backend)
{
    (void)tb_window_system_backend(NULL);
}

TB_TEST(platform_default, tb_window_system_display_count)
{
    (void)tb_window_system_display_count(NULL);
}

TB_TEST(platform_default, tb_window_system_display)
{
    tb_display display = TB_ZERO;

    tb_window_system_display(NULL, 0, &display);
}

TB_TEST(platform_default, tb_window_system_poll)
{
    tb_window_event event = TB_ZERO;

    (void)tb_window_system_poll(NULL, &event);
}

TB_TEST(platform_default, tb_window_system_wait)
{
    tb_window_system_wait(NULL, 0);
}

TB_TEST(platform_default, tb_window_system_wake)
{
    tb_window_system_wake(NULL);
}

TB_TEST(platform_default, tb_window_system_set_refresh)
{
    tb_window_system_set_refresh(NULL, NULL, NULL);
}

TB_TEST(platform_default, tb_window_create)
{
    tb_window *window = NULL;

    (void)tb_window_create(NULL, NULL, &window, NULL);
}

TB_TEST(platform_default, tb_window_destroy)
{
    tb_window_destroy(NULL);
}

TB_TEST(platform_default, tb_window_configure)
{
    const tb_window_options options = {0};

    (void)tb_window_configure(NULL, &options, NULL);
}

TB_TEST(platform_default, tb_window_state_of)
{
    tb_window_state state = TB_ZERO;

    tb_window_state_of(NULL, &state);
}

TB_TEST(platform_default, tb_window_native_of)
{
    tb_window_native native = TB_ZERO;

    tb_window_native_of(NULL, &native);
}

TB_TEST(platform_default, tb_window_confirm)
{
    bool confirmed = false;

    (void)tb_window_confirm(NULL, "title", "message", &confirmed);
}

TB_TEST(platform_default, tb_window_present_pixels)
{
    const tb_window_pixels pixels = {0};

    (void)tb_window_present_pixels(NULL, &pixels, NULL);
}

TB_TEST(platform_default, tb_window_backend_name)
{
    (void)tb_window_backend_name(TB_WINDOW_BACKEND_AUTOMATIC);
}

TB_TEST(platform_default, tb_window_system_key_label)
{
    char label[8] = {0};
    (void)tb_window_system_key_label(NULL, TB_KEY_A, label, sizeof(label));
}

TB_TEST(platform_default, tb_key_name)
{
    (void)tb_key_name(TB_KEY_ESCAPE);
}

TB_TEST(platform_default, tb_window_set_relative_mouse)
{
    (void)tb_window_set_relative_mouse(NULL, true, NULL);
}

TB_TEST(platform_default, tb_window_set_cursor)
{
    tb_window_set_cursor(NULL, TB_CURSOR_TEXT);
}

TB_TEST(platform_default, tb_window_show_cursor)
{
    tb_window_show_cursor(NULL, false);
}

TB_TEST(platform_default, tb_mouse_button_name)
{
    (void)tb_mouse_button_name(TB_MOUSE_BUTTON_LEFT);
}

TB_TEST(platform_default, tb_watch_open)
{
    tb_watch *watch = NULL;

    (void)tb_watch_open(TB_LITERAL(tb_path_view){".", 1}, NULL, &watch);
}

TB_TEST(platform_default, tb_watch_close)
{
    tb_watch_close(NULL);
}

TB_TEST(platform_default, tb_watch_next)
{
    tb_watch_event event = TB_ZERO;

    (void)tb_watch_next(NULL, 0, &event);
}

TB_TEST(platform_default, tb_clipboard_query)
{
    (void)tb_clipboard_query(NULL, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT);
}

TB_TEST(platform_default, tb_clipboard_read)
{
    void *bytes = NULL;
    size_t length = 0;

    (void)tb_clipboard_read(NULL, TB_CLIPBOARD_SYSTEM, TB_CLIPBOARD_TEXT, &bytes, &length);
}

TB_TEST(platform_default, tb_clipboard_write)
{
    (void)tb_clipboard_write(NULL, TB_CLIPBOARD_SYSTEM, NULL, 0);
}

TB_TEST(platform_default, tb_clipboard_change_count)
{
    (void)tb_clipboard_change_count(NULL, TB_CLIPBOARD_SYSTEM);
}

TB_TEST(platform_default, tb_terminal_open)
{
    tb_terminal *terminal = NULL;

    (void)tb_terminal_open(NULL, &terminal, NULL);
}
