
target("ImmersiveElf")
    -- Own name so the add-on ships its own copy beside the official EarlyLoad.dll instead of needing or replacing it.
    set_basename("EarlyLoadButBetter")
    set_kind("shared")
    set_group("Client")
    add_includedirs(
        ".",
        "../../Libraries/")
    add_headerfiles("**.h")
    add_files(
        "**.cpp")