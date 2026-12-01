add_executable(audioenvelope_test WIN32
    audioenvelope_test.cpp audioenvelope_test.h
)
target_include_directories(audioenvelope_test PRIVATE
    ../../../plugins/interfaces
    ../../audio/src
    ../../src
)

target_link_libraries(audioenvelope_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::Test
    qlcplusengine
)
