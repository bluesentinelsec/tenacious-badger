# Media: bitmaps, sounds and models in memory, and the image, WAV and glTF
# files they are read from and written to.
set(TB_MEDIA_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap_bmp.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap_jpeg.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap_jpeg_pixels.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap_png.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap_png_write.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/bitmap_tga.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/hdr.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/icon.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/hdr_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/model.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/model_gltf.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/model_gltf_accessor.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/model_gltf_material.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/model_gltf_mesh.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/model_gltf_scene.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sound.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sound_edit.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sprite.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sprite_atlas.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sprite_file.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sprite_player.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/sprite_write.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/wav_codec.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/wav_reader.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/wav_writer.c"
    CACHE INTERNAL "Media sources")
target_sources(badger PRIVATE ${TB_MEDIA_SOURCES})
target_sources(badger_static PRIVATE ${TB_MEDIA_SOURCES})
