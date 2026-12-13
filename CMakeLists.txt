cmake_minimum_required(VERSION 3.16)
project(Explorer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Without this a plain "cmake -B build" produces an unoptimised binary
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# DBus tells KDED to load or unload its automounter module, and OpenGL is the
# Control Panel's graphics benchmark
find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent Multimedia DBus OpenGL)
# Every file operation goes through KIO, nothing is reimplemented here
find_package(KF6KIO REQUIRED)
find_package(KF6CoreAddons REQUIRED)
# KConfig reads and writes the desktop's own config files in their format
find_package(KF6Config REQUIRED)
find_package(KF6WidgetsAddons REQUIRED)
find_package(KF6WindowSystem REQUIRED)
# Solid knows a places entry's block device, which stands in for a drive letter
# KFileMetaData fills the file Properties' Details tab; optional so the build
# still works where it is not installed, the tab then showing a shorter list
find_package(KF6FileMetaData QUIET)
find_package(KF6Solid REQUIRED)
find_package(AeroQt REQUIRED)
# The Control Panel's: zlib and OpenSSL time the benchmark's compression and
# encryption, and CUPS lists the printers in Devices and Printers
find_package(ZLIB REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(Cups REQUIRED)

add_executable(explorer
    src/main.cpp
    src/ui/win7ui.qrc
    src/aero/artwork.cpp
    src/aero/arrows.cpp
    src/aero/capacitybar.cpp
    src/aero/icons.cpp
    src/aero/listview.cpp
    src/aero/sounds.cpp
    src/aero/buttons.cpp
    src/aero/strips.cpp
    src/aero/taskdialog.cpp
    src/aero/text.cpp
    src/ui/AboutDialog.cpp
    src/ui/TabStrip.cpp
    src/ui/AccessDialogs.cpp
    src/data/AutoMount.cpp
    src/data/Branding.cpp
    src/data/ComputerInfo.cpp
    src/data/FileManagerService.cpp
    src/data/FrequentFolders.cpp
    src/data/SessionStore.cpp
    src/data/ActiveFolderService.cpp
    src/data/MenuEntries.cpp
    src/data/Settings.cpp
    src/model/Archives.cpp
    src/model/ComputerModel.cpp
    src/model/DirectoryModel.cpp
    src/model/DriveLabel.cpp
    src/model/FileOps.cpp
    src/model/GroupingProxy.cpp
    src/ui/ComputerView.cpp
    src/ui/FileProgressDialog.cpp
    src/ui/FileView.cpp
    src/ui/FileDrag.cpp
    src/ui/MapDriveDialog.cpp
    src/ui/MessageBoxes.cpp
    src/ui/MountDialog.cpp
    src/ui/OptionsDialog.cpp
    src/ui/PropertiesDialog.cpp
    src/ui/MainWindow.cpp
    src/ui/RemoteFiles.cpp
    src/ui/RunDialog.cpp
    src/ui/NavigationPane.cpp
    src/ui/CollectionView.cpp
    src/ui/PreviewPane.cpp
    src/ui/DetailsPane.cpp
    src/ui/DiskUsageDialog.cpp

    # The Control Panel, shown inside Explorer's windows as Win7's is, with
    # each of its folders in a control folder beside Explorer's own
    src/data/control/AppearanceAndPersonalization.cpp
    src/data/control/Branding.cpp
    src/data/control/Categories.cpp
    src/data/control/ClockLanguageRegion.cpp
    src/data/control/EaseOfAccess.cpp
    src/data/control/HardwareAndSound.cpp
    src/data/control/NetworkAndInternet.cpp
    src/data/control/OldSettings.cpp
    src/data/control/Programs.cpp
    src/data/control/SystemAndSecurity.cpp
    src/data/control/UserAccounts.cpp
    src/data/control/WindowsTimeZones.cpp
    src/model/control/PrinterScanner.cpp
    src/model/control/SysfsScanner.cpp
    src/model/control/WeiBenchmark.cpp
    src/ui/control/CategoryWidget.cpp
    src/ui/control/ControlPanelView.cpp
    src/ui/control/PageRegistry.cpp
    src/ui/control/dialogs/DateTimeDialog.cpp
    src/ui/control/dialogs/DevicePropertiesDialog.cpp
    src/ui/control/dialogs/LinverConfigDialog.cpp
    src/ui/control/dialogs/SoundDialog.cpp
    src/ui/control/pages/ActionCenterPage.cpp
    src/ui/control/pages/DevicesAndPrintersPage.cpp
    src/ui/control/pages/EaseOfAccessPage.cpp
    src/ui/control/pages/FirewallPage.cpp
    src/ui/control/pages/FontsPage.cpp
    src/ui/control/pages/InstalledUpdatesPage.cpp
    src/ui/control/pages/LinuxUpdatePage.cpp
    src/ui/control/pages/NetworkSharingPage.cpp
    src/ui/control/pages/PerformancePage.cpp
    src/ui/control/pages/PersonalizationPage.cpp
    src/ui/control/pages/PowerOptionsPage.cpp
    src/ui/control/pages/ProgramsFeaturesPage.cpp
    src/ui/control/pages/SystemPage.cpp
    src/ui/control/pages/UserAccountsPage.cpp
)

target_include_directories(explorer PRIVATE
    src/data
    src/model
    src/ui
    src
)

target_link_libraries(explorer PRIVATE
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Multimedia
    Qt6::DBus
    KF6::KIOCore
    KF6::KIOGui
    KF6::KIOWidgets
    KF6::KIOFileWidgets
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::WidgetsAddons
    KF6::WindowSystem
    KF6::Solid
    AeroQt
    $<$<BOOL:${KF6FileMetaData_FOUND}>:KF6::FileMetaData>
    Qt6::OpenGL
    ZLIB::ZLIB
    OpenSSL::Crypto
    Cups::Cups
)

if(KF6FileMetaData_FOUND)
    target_compile_definitions(explorer PRIVATE EXPLORER_HAS_FILEMETADATA)
endif()

option(BUILD_TESTING "Build Explorer tests" OFF)
if(BUILD_TESTING)
    enable_testing()
    add_executable(git-status-test tests/GitStatusTest.cpp)
    set_target_properties(git-status-test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(git-status-test PRIVATE src/model)
    add_test(NAME git-status COMMAND git-status-test)

    add_executable(search-query-test tests/SearchQueryTest.cpp)
    target_include_directories(search-query-test PRIVATE src/model)
    target_link_libraries(search-query-test PRIVATE Qt6::Core KF6::KIOCore)
    add_test(NAME search-query COMMAND search-query-test)

    add_executable(collections-test tests/CollectionsTest.cpp src/data/Settings.cpp)
    target_include_directories(collections-test PRIVATE src/model src/data)
    target_link_libraries(collections-test PRIVATE Qt6::Core)
    add_test(NAME collections COMMAND collections-test)

    add_executable(navigation-test tests/NavigationTest.cpp)
    target_include_directories(navigation-test PRIVATE src/model)
    target_link_libraries(navigation-test PRIVATE Qt6::Core)
    add_test(NAME navigation COMMAND navigation-test)

    add_executable(directory-model-test tests/DirectoryModelTest.cpp
        src/model/DirectoryModel.cpp src/data/Branding.cpp src/data/Settings.cpp src/aero/icons.cpp)
    target_include_directories(directory-model-test PRIVATE src src/model src/data)
    target_link_libraries(directory-model-test PRIVATE Qt6::Widgets Qt6::Concurrent
        KF6::KIOCore KF6::KIOWidgets KF6::KIOFileWidgets)
    add_test(NAME directory-model COMMAND directory-model-test)
    set_tests_properties(directory-model PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)

    add_executable(explorer-ui-test tests/ExplorerUiTest.cpp
        src/ui/TabStrip.cpp src/ui/FileDrag.cpp src/aero/text.cpp)
    target_include_directories(explorer-ui-test PRIVATE src)
    target_link_libraries(explorer-ui-test PRIVATE Qt6::Widgets)
    add_test(NAME explorer-ui COMMAND explorer-ui-test)
    set_tests_properties(explorer-ui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 15)

    add_executable(properties-dialog-test tests/PropertiesDialogTest.cpp src/ui/PreviewPane.cpp
        src/ui/PropertiesDialog.cpp src/ui/DiskUsageDialog.cpp src/ui/MessageBoxes.cpp
        src/ui/FileProgressDialog.cpp src/ui/DetailsPane.cpp src/ui/AccessDialogs.cpp
        src/model/DriveLabel.cpp src/model/FileOps.cpp src/data/Settings.cpp
        src/model/Archives.cpp src/data/Branding.cpp src/data/ComputerInfo.cpp
        src/aero/text.cpp src/aero/icons.cpp src/aero/arrows.cpp src/aero/artwork.cpp
        src/aero/buttons.cpp src/aero/strips.cpp
        src/aero/capacitybar.cpp src/aero/sounds.cpp src/aero/taskdialog.cpp)
    target_include_directories(properties-dialog-test PRIVATE src src/model src/data src/ui)
    target_link_libraries(properties-dialog-test PRIVATE Qt6::Widgets Qt6::Concurrent
        Qt6::Multimedia KF6::KIOCore KF6::KIOGui KF6::KIOWidgets KF6::KIOFileWidgets
        KF6::ConfigCore KF6::CoreAddons KF6::WidgetsAddons KF6::WindowSystem KF6::Solid
        AeroQt $<$<BOOL:${KF6FileMetaData_FOUND}>:KF6::FileMetaData>)
    if(KF6FileMetaData_FOUND)
        target_compile_definitions(properties-dialog-test PRIVATE EXPLORER_HAS_FILEMETADATA)
    endif()
    add_test(NAME properties-dialog COMMAND properties-dialog-test)
    set_tests_properties(properties-dialog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endif()

set_target_properties(explorer PROPERTIES
    OUTPUT_NAME explorer
    BUILD_RPATH "$ORIGIN"
    INSTALL_RPATH "$ORIGIN"
)

install(TARGETS explorer RUNTIME DESTINATION bin)
install(FILES linux-explorer.desktop DESTINATION share/applications)
# Plasma's shortcut daemon reads launch shortcuts from the desktop files in this
# folder, which is how Win+E opens Explorer on Computer, as it does on Win7
install(FILES linux-explorer.desktop DESTINATION share/kglobalaccel)
install(FILES linux-controlpanel.desktop DESTINATION share/applications)

# Lets the bus start Explorer for the folder and reveal requests other programs
# send, so it does what a desktop's file manager does without a window open.
# Named after Explorer rather than the shared name, as Dolphin's is after
# Dolphin, and /usr/local/share comes before /usr/share on the bus's search
# path, so with both installed this is the one the bus starts
if(IS_ABSOLUTE "${CMAKE_INSTALL_BINDIR}")
    set(EXPLORER_INSTALL_BINDIR "${CMAKE_INSTALL_BINDIR}")
elseif(CMAKE_INSTALL_BINDIR)
    set(EXPLORER_INSTALL_BINDIR "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_BINDIR}")
else()
    set(EXPLORER_INSTALL_BINDIR "${CMAKE_INSTALL_PREFIX}/bin")
endif()
configure_file(dbus/org.freedesktop.FileManager1.service.in
               ${CMAKE_CURRENT_BINARY_DIR}/io.github.actuallyaridan.LinuxExplorer.FileManager1.service
               @ONLY)
add_executable(explorer-local-files src/LocalFilesRunner.cpp)
target_link_libraries(explorer-local-files PRIVATE Qt6::Core Qt6::DBus)
install(TARGETS explorer-local-files RUNTIME DESTINATION bin)
configure_file(dbus/org.win7nux.LocalFiles.service.in org.win7nux.LocalFiles.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.win7nux.LocalFiles.service DESTINATION share/dbus-1/services)
install(FILES dbus/win7nux-local-files.desktop DESTINATION share/krunner/dbusplugins)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/io.github.actuallyaridan.LinuxExplorer.FileManager1.service
        DESTINATION share/dbus-1/services)
