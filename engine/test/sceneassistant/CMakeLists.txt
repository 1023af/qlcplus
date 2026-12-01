add_executable(sceneassistant_test WIN32
    ../common/resource_paths.h
    sceneassistant_test.cpp sceneassistant_test.h
)
target_include_directories(sceneassistant_test PRIVATE
    ../../../plugins/interfaces
    ../../src
)

target_link_libraries(sceneassistant_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::Test
    qlcplusengine
)
