
target("TPProcess")
    set_kind("binary")
    -- Own name so the add-on sits beside the official Skyrim Together files instead of replacing them.
    set_basename("TPProcessButBetter")
    set_group("Client")

    if is_plat("windows") then
        add_ldflags("/subsystem:windows")
        -- libcef.dll comes from the official Skyrim Together Reborn folder (see main.cpp).
        add_ldflags("/DELAYLOAD:libcef.dll", { force = true })
        add_syslinks("delayimp")
    end

    add_includedirs(
        ".")
    add_headerfiles("*.h")
    add_files(
        "*.cpp",
        "process.rc")
    add_deps("UiProcess")
    add_packages("tiltedcore", "cef", "hopscotch-map")