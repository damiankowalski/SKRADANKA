file(GLOB_RECURSE PENUMBRA_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h")

add_executable(PenumbraTests ${PENUMBRA_TEST_SOURCES})
penumbra_configure_target(PenumbraTests)
target_link_libraries(PenumbraTests PRIVATE Penumbra pn_doctest pn_enet)
target_compile_definitions(PenumbraTests PRIVATE
    PENUMBRA_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    PENUMBRA_DEMO_PROJECT_DIR="${PROJECT_SOURCE_DIR}/DemoProject"
    PENUMBRA_DOCS_DIR="${PROJECT_SOURCE_DIR}/docs")

# Each doctest test suite is registered separately so CTest reports them individually.
set(PENUMBRA_TEST_SUITES Core Scene Serialization Assets Animation Physics Audio Scripting Perception Navigation World Mission
    MissionOne Stim Automation InputScript Mcp Renderer Debug FogOfWar Fog Look Playtest Net)
foreach(suite ${PENUMBRA_TEST_SUITES})
    add_test(NAME Unit.${suite} COMMAND PenumbraTests --test-suite=${suite} --no-colors)
endforeach()
# A suite missing from the list would never run in CTest or CI (Mission once went unnoticed): refuse it.
foreach(source ${PENUMBRA_TEST_SOURCES})
    file(STRINGS "${source}" suite_lines REGEX "TEST_SUITE\\(\"[A-Za-z]+\"\\)")
    foreach(line ${suite_lines})
        string(REGEX MATCH "TEST_SUITE\\(\"([A-Za-z]+)\"\\)" match "${line}")
        if(match AND NOT CMAKE_MATCH_1 IN_LIST PENUMBRA_TEST_SUITES)
            message(FATAL_ERROR "${source}: test suite '${CMAKE_MATCH_1}' is not in PENUMBRA_TEST_SUITES (PenumbraTests/CMakeLists.txt)")
        endif()
    endforeach()
endforeach()
set_tests_properties(Unit.Renderer PROPERTIES LABELS gpu)

# End-to-end: the feature-test scene exercises every system and the whole Lua API in the real runtime.
add_test(NAME Scene.FeatureTest
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/FeatureTest.pscene
            --headless --warp --fixed-timestep 0.0166667 --exit-on-test --test-timeout 60 --width 320 --height 180)
# The demo level loads, simulates and renders without errors.
add_test(NAME Scene.StealthDemo
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --headless --warp --fixed-timestep 0.0166667
            --frames 120 --width 320 --height 180)
# The first mission's blockout, the biggest level: loads, simulates and renders without errors.
add_test(NAME Scene.Mission1Demo
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/Mission1.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 120 --width 320 --height 180)
# The audio lab driven as the owner plays it: keys, panel clicks by name, checks (docs/Automation.md "Driving the runtime").
add_test(NAME Scene.AudioLabDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/AudioLab.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 3000 --width 1280 --height 720
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/AudioLab.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The character lab driven as the owner plays it: the thief walks and sneaks, the panel plays clips, light and turns.
add_test(NAME Scene.CharacterLabDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/CharacterLab.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 3000 --width 960 --height 540
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/CharacterLab.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The sight lab driven as the owner plays it: the panel puts the thief on marks, a guard's eyes, crouching.
add_test(NAME Scene.SightLabDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/SightLab.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 2400 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/SightLab.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
set_tests_properties(Scene.FeatureTest Scene.StealthDemo Scene.Mission1Demo PROPERTIES LABELS gpu TIMEOUT 600)
# A gas bolt shot in the Stealth level as the owner shoots one: its cloud is a sphere of fog that fades and is gone.
# Small and short (the drive needs about 520 frames): on WARP the whole level is drawn every frame, and the Windows
# debug job is near its 90-minute limit.
add_test(NAME Scene.GasMistDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/Stealth.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 660 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/GasMist.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The picture lab driven as the owner looks at it: the gallery, a menu over a picture, the inventory's icons, a note.
# Only the HUD over an empty scene, and a few frames: cheap on WARP.
add_test(NAME Scene.PictureLabDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/PictureLab.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 120 --width 1280 --height 720
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/PictureLab.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The drives render every frame of a lab full of lights; on WARP (Windows CI without a GPU) that takes 5-10 minutes,
# up to 20 on a slow runner (the character lab's timed out at 1200 s twice on 2026-12-03 while the audio lab's,
# unchanged, took 517 s instead of 297). The character lab runs at 960 x 540 (smaller, its panel no longer fits), the
# sight lab and the tavern at 640 x 360: at 1280 x 720 the three took 95 minutes of the Windows debug job's limit on a
# slow runner (2026-12-18), which timed out; at 960 x 540 the labs still took 46 minutes on another.
# The drives check behaviour (where the thief goes, what the panels do), not pixels; the owner plays them full size.
# Manuel's note read in the first mission: F holds it up, W does not walk the thief off, F or Esc puts it down.
add_test(NAME Scene.ManuelsNoteDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/Mission1.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 600 --width 1280 --height 720
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/ManuelsNote.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The tavern walked as the owner plays it: in by the door, to the bar (which keeps him out), the hearth, the still.
add_test(NAME Scene.TavernDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/Tavern.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 1500 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Tavern.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The street outside the tavern: up the lane to its end, back to the sign, in through the tavern's door and out again.
add_test(NAME Scene.StreetDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/Street.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 1500 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Street.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The vertical slice from the menu to the catacombs, as the owner starts it: three scenes, the mission going with him.
add_test(NAME Scene.SliceDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/Menu.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 900 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Slice.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The catacombs as the owner walks them: the crypt and its key, the ossuary and its reliquary, up the tunnel to the garden.
add_test(NAME Scene.CatacombsDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/MayorsManor.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 2000 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Catacombs.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The manor's ground floor and yard as the owner walks them: the feast and its silver, the kitchen, the hall and its stairs,
# the yard, the front and the gate.
add_test(NAME Scene.ManorDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/MayorsManor.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 2000 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Manor.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The library and the first floor's corridor: the letter, the ledger read page by page and taken, the story's end.
add_test(NAME Scene.LibraryDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/MayorsManor.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 2000 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Library.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The first floor's other rooms: the bedroom opened with its key, the ring and the jewel box taken, the maids', the guest's.
add_test(NAME Scene.BedroomDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/MayorsManor.pscene --headless --warp
            --fixed-timestep 0.0166667 --frames 1500 --width 640 --height 360
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Bedroom.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The way out in the leftovers cart: refused without the ledger, the bell, the ride, the mission's end. Without drawing:
# it is 45 seconds of play in a whole level, and what it checks is the scripts (windowed it takes the screenshots).
add_test(NAME Scene.LeftoversCartDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/MayorsManor.pscene --headless --no-render
            --fixed-timestep 0.0166667 --frames 4200
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/LeftoversCart.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# Caught in the manor: back to the last checkpoint, then the whole mission over.
add_test(NAME Scene.CheckpointsDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/MayorsManor.pscene --headless --no-render
            --fixed-timestep 0.0166667 --frames 1500
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Checkpoints.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
# The garden door's lock picked with real keys: the letters in view from every side, a slip, giving up, the door open.
add_test(NAME Scene.LockpickDrive
    COMMAND PenumbraRuntime --project "${PROJECT_SOURCE_DIR}/DemoProject" --scene Scenes/MayorsManor.pscene --headless --no-render
            --fixed-timestep 0.0166667 --frames 900
            --drive "${PROJECT_SOURCE_DIR}/DemoProject/Drives/Lockpick.jsonl"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
set_tests_properties(Scene.LeftoversCartDrive Scene.CheckpointsDrive Scene.LockpickDrive PROPERTIES TIMEOUT 600)
set_tests_properties(Scene.AudioLabDrive Scene.CharacterLabDrive Scene.SightLabDrive Scene.GasMistDrive Scene.PictureLabDrive Scene.ManuelsNoteDrive Scene.TavernDrive Scene.StreetDrive Scene.SliceDrive Scene.CatacombsDrive Scene.ManorDrive Scene.LibraryDrive Scene.BedroomDrive PROPERTIES TIMEOUT 2400)
# The drives that draw were 80-94% of the Windows test time on WARP, so CI runs them once on Windows (release), in three
# jobs side by side (.github/workflows/ci.yml), one per label. A new drive that draws goes to the shortest job; the
# minutes are those of a release run on 2026-12-23.
set_tests_properties(Scene.CatacombsDrive Scene.SightLabDrive Scene.SliceDrive Scene.LibraryDrive PROPERTIES LABELS "gpu;drive-1") # 40 + the library
set_tests_properties(Scene.TavernDrive Scene.GasMistDrive Scene.AudioLabDrive Scene.ManuelsNoteDrive
    Scene.PictureLabDrive Scene.BedroomDrive PROPERTIES LABELS "gpu;drive-2") # 41 + the bedroom
set_tests_properties(Scene.CharacterLabDrive Scene.StreetDrive Scene.ManorDrive PROPERTIES LABELS "gpu;drive-3") # 46
if(PENUMBRA_BUILD_EDITOR)
    # An agent builds a level from scratch through the editor's headless command line.
    add_test(NAME Automation.EditorCLI
        COMMAND PenumbraEditor --headless --warp --exec "${PROJECT_SOURCE_DIR}/docs/examples/AgentQuickstart.jsonl"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/AgentQuickstart")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/AgentQuickstart")
    # The GUI editor starts, opens the demo project, renders its UI and exits cleanly.
    add_test(NAME Editor.Smoke
        COMMAND PenumbraEditor --warp --frames 30 --no-server --project "${PROJECT_SOURCE_DIR}/DemoProject"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/AgentQuickstart")
    # Claude Code / Claude Desktop drive the editor through "PenumbraEditor --mcp" over stdio.
    add_test(NAME Automation.McpStdio
        COMMAND ${CMAKE_COMMAND} -DEDITOR=$<TARGET_FILE:PenumbraEditor>
                -DSESSION=${CMAKE_CURRENT_SOURCE_DIR}/mcp/StdioSession.jsonl -P ${CMAKE_CURRENT_SOURCE_DIR}/mcp/StdioTest.cmake
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/AgentQuickstart")
    # The mood lab (docs/art/mood): four lighting variants of the cloister rendered to eight PNGs.
    add_test(NAME Automation.MoodLab
        COMMAND PenumbraEditor --headless --warp --exec "${PROJECT_SOURCE_DIR}/docs/art/mood/MoodLab.jsonl"
                --project "${PROJECT_SOURCE_DIR}/DemoProject"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/MoodLab")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/MoodLab/docs/art/mood/v3")
    set_tests_properties(Automation.EditorCLI Automation.McpStdio Editor.Smoke Automation.MoodLab PROPERTIES LABELS gpu TIMEOUT 600)
endif()

# AssetGen (Tools/AssetGen): seams, normal maps, provenance, the model allow-list, the texture catalog. Plain
# Python through uv, no model and no Apple Silicon needed; skipped where uv is not installed.
find_program(PENUMBRA_UV_EXECUTABLE uv)
if(PENUMBRA_UV_EXECUTABLE)
    add_test(NAME Tools.AssetGen
        COMMAND "${PENUMBRA_UV_EXECUTABLE}" run --project "${PROJECT_SOURCE_DIR}/Tools/AssetGen" --frozen
                python -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/AssetGen/tests"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(Tools.AssetGen PROPERTIES TIMEOUT 600)
    # AudioGen (Tools/AudioGen): loudness, true peak, loop seams, broken files, the listening room's feedback,
    # promotion, the model allow-list. numpy and scipy only, no model.
    add_test(NAME Tools.AudioGen
        COMMAND "${PENUMBRA_UV_EXECUTABLE}" run --project "${PROJECT_SOURCE_DIR}/Tools/AudioGen" --frozen
                python -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/AudioGen/tests"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(Tools.AudioGen PROPERTIES TIMEOUT 600)
else()
    message(STATUS "uv not found: the Tools.AssetGen and Tools.AudioGen tests are skipped (their README.md)")
endif()

# PropGen (Tools/PropGen): the mesh kit, the .glb writer, the props' checks, and the committed props matching their
# scripts. Python's standard library only.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME Tools.PropGen
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/PropGen/tests"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(Tools.PropGen PROPERTIES TIMEOUT 300)
    # The asset library (Tools/AssetLibrary): the scan, decisions, the page's server.
    add_test(NAME Tools.AssetLibrary
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/AssetLibrary/tests"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(Tools.AssetLibrary PROPERTIES TIMEOUT 300)
    # ArtStudio (Tools/ArtStudio): the pictures' store and versions, final pictures' provenance, requests turned into
    # mflux runs, the queue on a fake mflux, the page's server. No model.
    add_test(NAME Tools.ArtStudio
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/ArtStudio/tests"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(Tools.ArtStudio PROPERTIES TIMEOUT 300)
    # The benchmark (Tools/Playtest/benchmark.py): its report and the before/after comparison, on made-up statistics.
    add_test(NAME Tools.Benchmark
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/Playtest/tests"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(Tools.Benchmark PROPERTIES TIMEOUT 300)
    # A guard and a thief, two bots, play a short round over the network: a server and two clients as three processes, on a
    # line made worse on purpose (Tools/Playtest/duel.py, docs/Multiplayer.md). In real time, about 20 s.
    add_test(NAME Scene.DuelMatch
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Playtest/duel.py" match --seeds 1 --round-time 12
                --ping 60 --jitter 10 --loss 1 --runtime $<TARGET_FILE:PenumbraRuntime> --out "${CMAKE_BINARY_DIR}/DuelMatch"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    set_tests_properties(Scene.DuelMatch PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    # The same with the server that has no window, no graphics and no sound (PenumbraServer).
    add_test(NAME Scene.DuelServer
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Playtest/duel.py" match --seeds 1 --round-time 12
                --runtime $<TARGET_FILE:PenumbraRuntime> --server-program $<TARGET_FILE:PenumbraServer> --out "${CMAKE_BINARY_DIR}/DuelServer"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    set_tests_properties(Scene.DuelServer PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    # As on the internet: a code, a stranger without it, a player whose program dies and is started again.
    add_test(NAME Scene.DuelRejoin
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Playtest/duel.py" rejoin --map lab --no-shop --round-time 12
                --runtime $<TARGET_FILE:PenumbraRuntime> --server-program $<TARGET_FILE:PenumbraServer> --out "${CMAKE_BINARY_DIR}/DuelRejoin"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    set_tests_properties(Scene.DuelRejoin PROPERTIES TIMEOUT 400 RUN_SERIAL TRUE)
    # The duel driven as a person plays it, in each role, against a bot over the network.
    foreach(role thief guard)
        add_test(NAME Scene.DuelDrive.${role}
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Playtest/duel.py" drive --role ${role} --headless
                    --runtime $<TARGET_FILE:PenumbraRuntime> --out "${CMAKE_BINARY_DIR}/DuelDrive"
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
        set_tests_properties(Scene.DuelDrive.${role} PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    endforeach()
    foreach(role guard thief)
        add_test(NAME Scene.DuelDrive.shop.${role}
            COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Playtest/duel.py" drive --with-shop --role ${role} --headless
                    --runtime $<TARGET_FILE:PenumbraRuntime> --out "${CMAKE_BINARY_DIR}/DuelDriveShop"
            WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
        set_tests_properties(Scene.DuelDrive.shop.${role} PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    endforeach()
    add_test(NAME Scene.DuelDrive.house
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/Tools/Playtest/duel.py" drive --map house --role thief --headless
                --runtime $<TARGET_FILE:PenumbraRuntime> --out "${CMAKE_BINARY_DIR}/DuelDriveHouse"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}")
    set_tests_properties(Scene.DuelDrive.house PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    # The character import's work outside Blender (Tools/ImportCharacters.py): the material variants it adds.
    add_test(NAME Tools.ImportCharacters
        COMMAND "${Python3_EXECUTABLE}" -m unittest discover -s "${PROJECT_SOURCE_DIR}/Tools/tests"
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
    set_tests_properties(Tools.ImportCharacters PROPERTIES TIMEOUT 300)
else()
    message(STATUS "Python 3 not found: the Tools.* tests are skipped")
endif()
