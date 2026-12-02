require "premake-ps5"

newaction {
    trigger = "clean",
    description = "Remove generated workspace and build files",
    execute = function()
        os.execute('cmd /c "if exist workspaces rmdir /s /q workspaces"')
        os.execute('cmd /c "if exist build rmdir /s /q build"')
    end
}

workspace "CourseDevProject"
    location "workspaces"
    configurations { "Debug", "Release" }
    platforms { "x64", "Prospero" }
    startproject "CourseDevProject"

project "CourseDevProject"
    kind "ConsoleApp"
    language "C++"
    cppdialect "C++20"
    files { "src/**.cpp", "src/**.h", "src/**.hpp" }
    targetdir ("build/%{cfg.platform}/bin/%{cfg.buildcfg}")
    warnings "Extra"
    flags { "FatalWarnings" }

    if os.isdir("./include") then
        includedirs { "./include" }
        files { "./include/**.h" }
    end

filter "configurations:Debug"
    symbols "On"
    optimize "Off"
    defines { "DEBUG" }

filter "configurations:Release"
    symbols "Off"
    optimize "Full"
    defines { "NDEBUG" }

filter "platforms:x64"
    system "windows"
    architecture "x86_64"
    defines { "PLATFORM_WINDOWS" }

    if os.isdir("./lib/x64/Debug") or os.isdir("./lib/x64/Release") then
        libdirs { "./lib/x64/%{cfg.buildcfg}" }
    end

    if os.isdir("./src/imgui/win") then
        files { "./src/imgui/win/*.cpp" }
        includedirs { "./src/imgui/win" }
    end

    if os.isfile("./lib/x64/Debug/devapp-lib.lib") or os.isfile("./lib/x64/Release/devapp-lib.lib") then
        links { "devapp-lib" }
    end

    links { "xinput" }

filter "platforms:Prospero"
    system "prospero"
    toolset "clang"
    cppdialect "C++20"
    defines { "PLATFORM_PROSPERO" }

    local prosperoSdk = os.getenv("SCE_PROSPERO_SDK_DIR")
    if prosperoSdk and prosperoSdk ~= "" then
        includedirs {
            prosperoSdk .. "/host_tools/lib/clang/include",
            prosperoSdk .. "/target/include",
            prosperoSdk .. "/target/include/_cxxvers/facade",
            prosperoSdk .. "/target/include/_cxxvers/v2",
            prosperoSdk .. "/target/include_common",
            prosperoSdk .. "/host_tools/include"
        }
        libdirs { prosperoSdk .. "/target/lib" }
    end

    if os.isdir("./lib/prospero/Debug") or os.isdir("./lib/prospero/Release") then
        libdirs { "./lib/prospero/%{cfg.buildcfg}" }
        links { "devapp-lib_stub_weak" }
    end

    links {
        "ScePad_stub_weak",
        "SceUserService_stub_weak",
        "SceSaveData_stub_weak"
    }

    if os.isdir("./src/imgui/prospero") then
        files { "./src/imgui/prospero/*.cpp" }
        includedirs { "./src/imgui/prospero" }
    end

filter {}
