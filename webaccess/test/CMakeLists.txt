add_executable(webaccessescaping_test WIN32 MACOSX_BUNDLE
    ../src/commonjscss.cpp
    webaccessescaping_test.cpp webaccessescaping_test.h
)
target_include_directories(webaccessescaping_test PRIVATE
    ../src
)
target_link_libraries(webaccessescaping_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Test
)

add_executable(webaccessupload_test WIN32 MACOSX_BUNDLE
    ../src/webaccessupload.cpp
    webaccessupload_test.cpp webaccessupload_test.h
)
target_include_directories(webaccessupload_test PRIVATE
    ../src
)
target_link_libraries(webaccessupload_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Test
)

add_executable(webaccesssecurity_test WIN32 MACOSX_BUNDLE
    ../src/webaccesssecurity.cpp
    webaccesssecurity_test.cpp webaccesssecurity_test.h
)
target_include_directories(webaccesssecurity_test PRIVATE
    ../src
)
target_link_libraries(webaccesssecurity_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Test
)

add_executable(webaccesslive_test WIN32 MACOSX_BUNDLE
    ../src/webaccesslive.cpp
    ../src/livecommandline.cpp
    ../src/scriptlighting.cpp
    ../src/showsync.cpp
    ../src/theatrecueengine.cpp
    ../src/audiolab.cpp
    webaccesslive_test.cpp webaccesslive_test.h
)
target_include_directories(webaccesslive_test PRIVATE
    ../src
    ../../engine/src
    ../../engine/audio/src
    ../../plugins/interfaces
)
target_link_libraries(webaccesslive_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Gui
    Qt${QT_MAJOR_VERSION}::Network
    Qt${QT_MAJOR_VERSION}::Test
    qlcplusengine
)

add_executable(theatrecueengine_test WIN32 MACOSX_BUNDLE
    ../src/theatrecueengine.cpp
    theatrecueengine_test.cpp theatrecueengine_test.h
)
target_include_directories(theatrecueengine_test PRIVATE ../src)
target_link_libraries(theatrecueengine_test PRIVATE
    Qt${QT_MAJOR_VERSION}::Core
    Qt${QT_MAJOR_VERSION}::Test
)
