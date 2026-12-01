add_executable(audioreactive_test WIN32
    audioreactive_test.cpp audioreactive_test.h
)
target_include_directories(audioreactive_test PRIVATE
    ../../../plugins/interfaces
    ../../audio/src
    ../../src
)

target_link_libraries(audioreactive_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::Test
    qlcplusaudio
    qlcplusengine
)
