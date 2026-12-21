find_package(Qt6 REQUIRED COMPONENTS Widgets)
set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(psarc_gui_core STATIC
  archivemodel.cpp archivemodel.h worker.cpp worker.h progressdialog.cpp progressdialog.h
  prefsdialog.cpp prefsdialog.h guiutil.cpp guiutil.h createdialog.cpp createdialog.h
  mainwindow.cpp mainwindow.h logger.cpp logger.h searchproxy.cpp searchproxy.h sizeformat.cpp sizeformat.h)
target_include_directories(psarc_gui_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(psarc_gui_core PUBLIC psarc Qt6::Widgets)

add_executable(psarc-gui main.cpp)
set_target_properties(psarc-gui PROPERTIES OUTPUT_NAME psarcinator-gui)
target_link_libraries(psarc-gui PRIVATE psarc_gui_core)
if(WIN32 OR APPLE)
  set_target_properties(psarc-gui PROPERTIES WIN32_EXECUTABLE ON MACOSX_BUNDLE ON)
endif()
install(TARGETS psarc-gui RUNTIME DESTINATION bin BUNDLE DESTINATION Applications)
