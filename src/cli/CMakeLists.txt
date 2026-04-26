add_executable(sys_mon_cli
    main.cpp
    args.cpp
    tui.cpp
)

target_link_libraries(sys_mon_cli PRIVATE
    sys_mon
    ftxui::screen
    ftxui::dom
    ftxui::component
)

set_target_properties(sys_mon_cli PROPERTIES
    OUTPUT_NAME sys_mon
)
