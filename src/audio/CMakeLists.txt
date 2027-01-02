set(TB_AUDIO_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/audio.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_decode.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_music.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/audio_unit.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dsp/dsp.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dsp/dsp_dot_${TB_KERNEL}.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dsp/dsp_envelope.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dsp/dsp_filter.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dsp/dsp_oscillator.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/dsp/resampler.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mixer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/mixer_render.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/spatial_audio.c"
    CACHE INTERNAL "Sound: signal processing, the mixer and the audio facade")
target_sources(badger PRIVATE ${TB_AUDIO_SOURCES})
target_sources(badger_static PRIVATE ${TB_AUDIO_SOURCES})
