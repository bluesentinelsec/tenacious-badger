# Read by CTest once it knows the cases: an X server lets one program at a time hold the
# mouse, and refuses the next.
set_tests_properties(platform_window.the_mouse_is_set_up
    platform_x11_window.relative_mouse_mode_follows_the_keyboard
    platform_x11_window.relative_mouse_mode_reports_raw_motion
    PROPERTIES RESOURCE_LOCK mouse)
