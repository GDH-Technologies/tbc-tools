add_executable(testmetadatasave
    testmetadatasave.cpp
    ../tbcsource.cpp
)

target_include_directories(testmetadatasave PRIVATE
    ..
    # tbc-chroma keeps FFTW's include path private, and its headers include
    # fftw3.h; tbc-analyse adds the path the same way
    ${FFTW_INCLUDE_DIR}
)

target_link_libraries(testmetadatasave PRIVATE
    Qt::Core Qt::Gui Qt::Widgets
    tbc-library tbc-chroma tbc-segments-core
)

add_test(NAME testmetadatasave COMMAND testmetadatasave)
set_tests_properties(testmetadatasave PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    TIMEOUT 60)
