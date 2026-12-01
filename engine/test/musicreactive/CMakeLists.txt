add_executable(musicreactive_test WIN32
    musicreactive_test.cpp musicreactive_test.h
)
target_include_directories(musicreactive_test PRIVATE
    ../../../plugins/interfaces
    ../../audio/src
    ../../src
)

target_link_libraries(musicreactive_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::Multimedia
    Qt${QT_MAJOR_VERSION}::Test
    qlcplusaudio
    qlcplusengine
)
