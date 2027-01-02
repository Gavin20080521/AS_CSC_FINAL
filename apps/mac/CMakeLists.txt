# Calc.app, the Mac app (docs/07-mac-app.md): SwiftUI and AppKit for the window, calc_sheet for all
# the mathematics. Swift reaches calc_sheet through its C header (libs/sheet/c_interface). CMake's
# Makefile generator cannot compile Swift, so a custom command runs swiftc, which xcrun finds in
# Xcode or in the Command Line Tools. The app is signed only on this Mac ("ad hoc").

set(CALC_APP_VERSION 0.30.1)  # the step of docs/07-mac-app.md that the app has reached

set(app_bundle ${CMAKE_CURRENT_BINARY_DIR}/Calc.app)
set(app_executable ${app_bundle}/Contents/MacOS/Calc)
set(app_sources
    Sources/AxisNames.swift
    Sources/BeyondWindow.swift
    Sources/Borrowing.swift
    Sources/CalcApp.swift
    Sources/ComplexNumbers.swift
    Sources/Copying.swift
    Sources/CurveNames.swift
    Sources/DistributionModel.swift
    Sources/DistributionView.swift
    Sources/Distributions.swift
    Sources/FitModel.swift
    Sources/FitView.swift
    Sources/FormulaView.swift
    Sources/Graph.swift
    Sources/GraphDistributions.swift
    Sources/GraphModel.swift
    Sources/GraphPlaces.swift
    Sources/GraphPoints.swift
    Sources/GraphStatistics.swift
    Sources/GraphView.swift
    Sources/Help.swift
    Sources/HelpView.swift
    Sources/Keypad.swift
    Sources/KeypadView.swift
    Sources/LineEditor.swift
    Sources/LineField.swift
    Sources/Matrices.swift
    Sources/MenuBarIcon.swift
    Sources/Menus.swift
    Sources/NameList.swift
    Sources/NumberField.swift
    Sources/OneCalc.swift
    Sources/OpenList.swift
    Sources/Printing.swift
    Sources/QuickCalc.swift
    Sources/QuickCalcView.swift
    Sources/SelfTest.swift
    Sources/SelfTestApp.swift
    Sources/SelfTestComplex.swift
    Sources/SelfTestCopying.swift
    Sources/SelfTestDistributions.swift
    Sources/SelfTestFits.swift
    Sources/SelfTestHelp.swift
    Sources/SelfTestKeypad.swift
    Sources/SelfTestKeys.swift
    Sources/SelfTestMatrices.swift
    Sources/SelfTestPoints.swift
    Sources/SelfTestPrinting.swift
    Sources/SelfTestQuick.swift
    Sources/SelfTestSheets.swift
    Sources/SelfTestStatistics.swift
    Sources/SelfTestTables.swift
    Sources/SettingsView.swift
    Sources/Sheet.swift
    Sources/SheetListView.swift
    Sources/SheetModel.swift
    Sources/SheetView.swift
    Sources/Sheets.swift
    Sources/Shortcut.swift
    Sources/SliderRow.swift
    Sources/SliderSpan.swift
    Sources/Snapshot.swift
    Sources/Statistics.swift
    Sources/StatisticsView.swift
    Sources/Storage.swift
    Sources/TableData.swift
    Sources/TableGrid.swift
    Sources/TableModel.swift
    Sources/TableView.swift
    Sources/Theme.swift)
list(TRANSFORM app_sources PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
set(app_icon ${CMAKE_CURRENT_SOURCE_DIR}/Resources/Calc.icns)  # icon.swift beside it draws it

# No -g: with it, swiftc puts a Calc.dSYM folder into Contents/MacOS, which does not belong there.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(swift_flags -Onone)
else()
    set(swift_flags -O)
endif()

# For the processor of this Mac; a universal app (arm64 and x86_64 together) is not built.
configure_file(Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
add_custom_command(
    OUTPUT ${app_executable}
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${app_bundle}
    COMMAND ${CMAKE_COMMAND} -E make_directory
        ${app_bundle}/Contents/MacOS ${app_bundle}/Contents/Resources
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_BINARY_DIR}/Info.plist
        ${app_bundle}/Contents/Info.plist
    COMMAND ${CMAKE_COMMAND} -E copy ${app_icon} ${app_bundle}/Contents/Resources/Calc.icns
    COMMAND xcrun swiftc -parse-as-library -swift-version 5 -module-name Calc ${swift_flags}
        -target ${CMAKE_SYSTEM_PROCESSOR}-apple-macosx${CMAKE_OSX_DEPLOYMENT_TARGET}
        -I ${PROJECT_SOURCE_DIR}/libs/sheet/c_interface
        ${app_sources} $<TARGET_FILE:calc_sheet> $<TARGET_FILE:calc_graph>
        $<TARGET_FILE:calc_stats> $<TARGET_FILE:calc_expr> -lc++
        -o ${app_executable}
    COMMAND codesign --force --sign - ${app_bundle}
    DEPENDS ${app_sources} ${app_icon} ${CMAKE_CURRENT_BINARY_DIR}/Info.plist calc_sheet calc_graph
        calc_stats calc_expr
    COMMENT "Building Calc.app"
    VERBATIM
)
add_custom_target(calc_app ALL DEPENDS ${app_executable})

# For the test of the app (tests/CMakeLists.txt).
set(CALC_APP_EXECUTABLE ${app_executable} PARENT_SCOPE)
