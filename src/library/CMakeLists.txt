add_library(tbc-library STATIC
    tbc/buildinfo.cpp
    tbc/dropouts.cpp
    tbc/filters.cpp
    tbc/jsonio.cpp
    tbc/sqliteio.cpp
    tbc/tbcmetadata.cpp
    tbc/logging.cpp
    tbc/navigation.cpp
    tbc/sourceaudio.cpp
    tbc/sourcevideo.cpp
    tbc/vitsanalyser.cpp
    tbc/processingpool.cpp
    tbc/vbidecoder.cpp
    tbc/videoiddecoder.cpp
    tbc/timecodestream.cpp
    tbc/vitcdecoder.cpp
    tbc/vbi/nabts_page.cpp
    tbc/vbi/naplps_font.cpp
    tbc/vbi/teletext_page.cpp
    tbc/vbi/vbi_coding.cpp
    tbc/vbi/nabts_packet.cpp
    tbc/vbi/nabts_data_group.cpp
    tbc/vbi/nabts_record.cpp
    tbc/vbi/naplps_pdi.cpp
    tbc/vbi/naplps_code_env.cpp
    tbc/vbi/naplps_state.cpp
    tbc/vbi/naplps_interpreter.cpp
    tbc/vbi/naplps_raster.cpp
    tbc/vbi/teletext_decoder.cpp
)
if(WIN32)
    target_compile_definitions(tbc-library PRIVATE NOMINMAX)
endif()

# Only this one file sees the build identity (see the note in the top-level
# CMakeLists.txt). A new source id, build kind or version recompiles
# buildinfo.cpp and relinks, instead of recompiling every translation unit.
set_property(SOURCE tbc/buildinfo.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    "APP_BUILD=\"${APP_BUILD}\""
    "APP_SOURCE_ID=\"${APP_SOURCE_ID}\""
    "APP_VERSION=\"${APP_VERSION}\"")

target_include_directories(tbc-library PUBLIC filter tbc tbc/vbi)
target_include_directories(tbc-library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(tbc-library PRIVATE Qt::Core Qt::Sql)
