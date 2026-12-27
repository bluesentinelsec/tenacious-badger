# Read by CTest once it knows the cases: frames are generated for the window in
# front alone, so no other case opens one meanwhile.
foreach(case IN ITEMS it_shows_a_frame_between_two it_is_turned_off_and_on
        it_outlives_a_window_that_changes it_says_that_reflex_is_missing)
    set_tests_properties("dlss_generator_d3d12.${case}" PROPERTIES RUN_SERIAL TRUE)
endforeach()
