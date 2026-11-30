enable_language(OBJC)

add_executable(aoku main.c canvas.c bitmaps.c shapes.c menu.c player.c
  select.c modselect.c scene.c hud.c hud_legacy.c hud_argon.c
  hud_triangles.c hud_shared.c hud_counters.c hud_meters.c hud_texts.c
  keys.c skin.c spectrum.c sound.c tempo.c
  nightcore.c resources.c dialog.c dialogbutton.c playmenu.c collections.c backgrounds.c hitsounds.c stars.c countries.c gpu.m online.m
  volume.c loader.c textbox.c settings.c settings_data.c bindings.c bindings_data.c clipboard.m
  archive.c intro.c presence.c results.c account.c login.c websocket.c
  risers.c spinner.c creation.c)
target_link_libraries(aoku PRIVATE
  aoku_core aoku_library civue::civue ciren::ciren cirface::cirface
  quarrel::rpc
  "-framework ImageIO" "-framework CoreGraphics" "-framework Metal"
  "-framework Foundation" "-framework AudioToolbox" "-framework CoreAudio" "-framework AppKit"
  curl compression z)
target_compile_options(aoku PRIVATE ${AOKU_WARNINGS}
  $<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc>)
set_target_properties(aoku PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
  MACOSX_BUNDLE ON
  OUTPUT_NAME Aoku
  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/cmake/Info.plist
  MACOSX_BUNDLE_GUI_IDENTIFIER com.vexcited.aoku
  MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
  MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
aoku_links_realm(aoku)

# macos remembers what the user allowed an app by its signature. the ad hoc
# one changes with every build, a real identity keeps it. the Developer ID of
# the keychain is taken when there is one.
execute_process(COMMAND security find-identity -v -p codesigning
  OUTPUT_VARIABLE AOKU_IDENTITIES ERROR_QUIET)
set(AOKU_OWN_IDENTITY -)
if(AOKU_IDENTITIES MATCHES "\"(Developer ID Application: [^\"]+)\"")
  set(AOKU_OWN_IDENTITY "${CMAKE_MATCH_1}")
endif()

set(AOKU_SIGN_IDENTITY "${AOKU_OWN_IDENTITY}" CACHE STRING
  "The codesign identity Aoku is signed with, - for the ad hoc one.")
if(NOT AOKU_SIGN_IDENTITY)
  set(AOKU_SIGN_IDENTITY -)
endif()

# no timestamp, which is asked of apple and fails a build without a network.
add_custom_command(TARGET aoku POST_BUILD
  COMMAND codesign --force --timestamp=none --sign "${AOKU_SIGN_IDENTITY}"
    $<TARGET_BUNDLE_DIR:aoku>
  VERBATIM)

add_executable(test_keys ${CMAKE_SOURCE_DIR}/tests/keys.c keys.c)
target_include_directories(test_keys PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_keys PRIVATE aoku_library cirface::cirface)
target_compile_options(test_keys PRIVATE ${AOKU_WARNINGS})
aoku_links_realm(test_keys)
add_test(NAME keys COMMAND test_keys)
set_tests_properties(keys PROPERTIES TIMEOUT 60)

add_executable(test_tempo ${CMAKE_SOURCE_DIR}/tests/tempo.c tempo.c
  nightcore.c)
target_include_directories(test_tempo PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(test_tempo PRIVATE aoku_core ciren::ciren)
target_compile_options(test_tempo PRIVATE ${AOKU_WARNINGS})
add_test(NAME tempo COMMAND test_tempo)
set_tests_properties(tempo PROPERTIES TIMEOUT 120)

# the site is the test's own: nothing is asked of the network.
add_executable(test_account ${CMAKE_SOURCE_DIR}/tests/account.c account.c)
target_include_directories(test_account PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(test_account PRIVATE ${AOKU_C2Y} ${AOKU_WARNINGS})
add_test(NAME account COMMAND test_account)
set_tests_properties(account PROPERTIES TIMEOUT 60)

# what aoku sends, against the bytes lazer was seen to send. the site is
# the test's own here too.
add_executable(test_wire ${CMAKE_SOURCE_DIR}/tests/wire.c online.m websocket.c)
target_include_directories(test_wire PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(test_wire PRIVATE AOKU_WIRE
  AOKU_WIRE_DATA="${CMAKE_SOURCE_DIR}/tests/wire")
target_compile_options(test_wire PRIVATE ${AOKU_C2Y} ${AOKU_WARNINGS}
  $<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc>)
target_link_libraries(test_wire PRIVATE "-framework Foundation"
  "-framework AppKit" curl compression z)
add_test(NAME wire COMMAND test_wire)
set_tests_properties(wire PROPERTIES TIMEOUT 60)

# the sounds, the font and the pictures of osu!'s own: ppy/osu-resources as
# its master is, under CC-BY-NC 4.0. what aoku uses of it is built into aoku,
# the way lazer has all of it built into its own resources, and none of it
# is copied into this repository.
FetchContent_Declare(osu-resources
  GIT_REPOSITORY https://github.com/ppy/osu-resources.git GIT_TAG master
  GIT_SHALLOW ON)
FetchContent_MakeAvailable(osu-resources)
set(resources ${osu-resources_SOURCE_DIR}/osu.Game.Resources)

# the icons lazer takes from Font Awesome are in its framework, under MIT:
# ppy/osu-framework as its master is. the whole of it is 700 MB of tests and
# libraries, so only its fonts are checked out.
FetchContent_Declare(osu-framework
  DOWNLOAD_COMMAND git clone --depth 1 --filter=blob:none --sparse
    --branch master https://github.com/ppy/osu-framework.git <SOURCE_DIR>
  COMMAND git -C <SOURCE_DIR> sparse-checkout set
    osu.Framework/Resources/Fonts
  UPDATE_COMMAND "")
FetchContent_MakeAvailable(osu-framework)
set(framework ${osu-framework_SOURCE_DIR}/osu.Framework/Resources)

set(built
  Samples/Gameplay/normal-hitnormal.wav Samples/Gameplay/normal-hitwhistle.wav
  Samples/Gameplay/normal-hitfinish.wav Samples/Gameplay/normal-hitclap.wav
  Samples/Gameplay/normal-slidertick.wav Samples/Gameplay/failsound.wav
  Samples/Gameplay/restart.wav Samples/Gameplay/pause-loop.mp3
  Samples/Gameplay/catch-banana.wav Textures/Gameplay/osu/blinds-panel.png
  Samples/Gameplay/nightcore-hat.wav Samples/Gameplay/nightcore-clap.wav
  Samples/Gameplay/nightcore-kick.wav Samples/Gameplay/nightcore-finish.wav
  Samples/Menu/osu-logo-select.wav Samples/Menu/button-hover.wav
  Samples/Menu/button-play-select.wav Samples/Menu/back-to-logo.wav
  Samples/Menu/button-default-select.wav Samples/Menu/button-daily-select.wav
  Samples/Menu/back-to-top.wav Samples/Menu/osu-logo-swoosh.wav
  Samples/Menu/osu-logo-heartbeat.wav Samples/Menu/osu-logo-downbeat.wav
  Samples/UI/button-select.wav Samples/UI/toolbar-hover.wav
  Samples/UI/toolbar-select.wav Samples/UI/button-hover.wav
  Samples/UI/overlay-pop-in.wav Samples/UI/overlay-pop-out.wav
  Samples/UI/cursor-tap.wav Samples/UI/default-hover.wav
  Samples/UI/default-select.wav Samples/UI/screen-back.wav
  Samples/UI/tabselect-select.wav
  Samples/UI/dropdown-open.wav Samples/UI/dropdown-close.wav
  Samples/UI/check-on.wav Samples/UI/check-off.wav
  Samples/UI/generic-error.wav Samples/UI/notch-tick.wav
  Samples/UI/settings-pop-in.wav Samples/UI/button-sidebar-hover.wav
  Samples/UI/button-sidebar-select.wav
  Samples/SongSelect/confirm-selection.wav
  Samples/SongSelect/leaderboard-score.wav
  Samples/SongSelect/random-spin.wav Samples/SongSelect/select-random.wav
  Samples/SongSelect/select-difficulty.wav
  Samples/SongSelect/select-expand.wav Samples/SongSelect/select-group.wav
  Samples/UI/menu-open.wav Samples/UI/menu-close.wav
  Samples/UI/menu-sub-open.wav Samples/UI/menu-open-select.wav
  Samples/Keyboard/key-press-1.mp3 Samples/Keyboard/key-press-2.mp3
  Samples/Keyboard/key-press-3.mp3 Samples/Keyboard/key-press-4.mp3
  Samples/Keyboard/key-delete.mp3
  Samples/Keyboard/key-caps.mp3 Samples/Keyboard/key-confirm.mp3
  Samples/Keyboard/key-movement.mp3 Samples/Keyboard/key-invalid.wav
  Samples/Keyboard/select-char.wav Samples/Keyboard/select-word.wav
  Samples/Keyboard/select-all.wav Samples/Keyboard/deselect.wav
  Samples/UI/dialog-pop-in.wav Samples/UI/dialog-pop-out.wav
  Samples/UI/dialog-ok-select.wav Samples/UI/dialog-cancel-select.wav
  Samples/UI/dialog-dangerous-select.wav
  Samples/UI/dialog-dangerous-tick.wav
  Samples/UI/overlay-big-pop-in.wav Samples/UI/overlay-big-pop-out.wav
  Samples/UI/default-select-disabled.wav
  Samples/SongSelect/mod-column-pop-in.wav
  Samples/SongSelect/mod-select-overlay-pop-out.wav
  Samples/Results/applause-a.wav Samples/Results/applause-b.wav
  Samples/Results/applause-c.wav Samples/Results/applause-d.wav
  Samples/Results/applause-s.wav Samples/Results/badge-dink.wav
  Samples/Results/badge-dink-max.wav Samples/Results/rank-impact-fail-d.wav
  Samples/Results/rank-impact-fail.wav Samples/Results/rank-impact-pass.wav
  Samples/Results/rank-impact-pass-ss.wav
  Samples/Results/score-panel-focus.wav
  Samples/Results/score-panel-top-appear.wav
  Samples/Results/score-tick.wav Samples/Results/score-tick-lesser.wav
  Samples/Results/statistics-panel-pop-in.wav
  Samples/Results/statistics-panel-pop-out.wav
  Samples/Results/swoosh-up.wav
  Fonts/Torus/Torus-Light.bin Fonts/Torus/Torus-Light_0.png
  Fonts/Torus/Torus-Regular.bin Fonts/Torus/Torus-Regular_0.png
  Fonts/Torus/Torus-SemiBold.bin Fonts/Torus/Torus-SemiBold_0.png
  Fonts/Torus/Torus-Bold.bin Fonts/Torus/Torus-Bold_0.png
  Fonts/Torus-Alternate/Torus-Alternate-Light.fnt
  Fonts/Torus-Alternate/Torus-Alternate-Light_0.png
  Fonts/Torus-Alternate/Torus-Alternate-Regular.fnt
  Fonts/Torus-Alternate/Torus-Alternate-Regular_0.png
  Fonts/Torus-Alternate/Torus-Alternate-SemiBold.fnt
  Fonts/Torus-Alternate/Torus-Alternate-SemiBold_0.png
  Fonts/Torus-Alternate/Torus-Alternate-Bold.fnt
  Fonts/Torus-Alternate/Torus-Alternate-Bold_0.png
  Fonts/Venera/Venera-Bold.bin Fonts/Venera/Venera-Bold_0.png
  Textures/Icons/settings.png Textures/Icons/home.png
  Textures/Icons/RulesetOsu.png Textures/Icons/RulesetTaiko.png
  Textures/Icons/RulesetCatch.png Textures/Icons/RulesetMania.png
  Textures/Icons/news.png Textures/Icons/changelog-b.png
  Textures/Icons/wiki.png Textures/Icons/ranking.png
  Textures/Icons/beatmap.png Textures/Icons/chat.png
  Textures/Icons/global.png Textures/Icons/music.png
  Textures/Icons/notification.png Textures/Icons/prev-circle.png
  Textures/Icons/LeftCircle.png
  Textures/Icons/EditCircle.png Textures/Icons/cross-circle.png
  Textures/Icons/reel.png Textures/Icons/online.png
  Textures/Icons/tournament.png Textures/Icons/heart.png
  Textures/Icons/star.png Textures/Icons/player.png
  Textures/Icons/Logo.png Textures/Icons/daily-challenge.png
  Textures/Icons/play.png Textures/Icons/clock.png
  Textures/Icons/metronome.png Textures/Icons/BeatmapDetails/mod-icon.png
  Textures/Icons/BeatmapDetails/mod-icon-extender.png
  Textures/Cursor/menu-cursor.png Textures/Cursor/menu-cursor-additive.png
  Textures/Cursor/cursortrail.png
  Textures/Online/avatar-guest.png Textures/Menu/menu-background-1.jpg
  Textures/Menu/menu-background-2.jpg Textures/Menu/menu-background-3.jpg
  Textures/Menu/menu-background-4.jpg Textures/Menu/menu-background-5.jpg
  Textures/Menu/menu-background-6.jpg Textures/Menu/menu-background-7.jpg
  Textures/Menu/menu-background-8.jpg
  Textures/Intro/Welcome/menu-background.jpg
  Textures/Backgrounds/bg1.jpg Textures/Backgrounds/bg2.jpg
  Textures/Backgrounds/registration.jpg Textures/Menu/dev-build-footer.png
  Textures/KeyCounter/key-up.png Textures/KeyCounter/key-glow.png
  Textures/Icons/hare.png Textures/Icons/tortoise.png
  Textures/Icons/skin-b.png Textures/Icons/input.png
  Textures/Icons/user-interface.png Textures/Icons/gameplay-c.png
  Textures/Icons/audio.png Textures/Icons/graphics.png
  Textures/Icons/maintenance.png
  Textures/Icons/Editor/select.png)

# lazer's intros: the beatmap and song of each as lazer imports them, the
# pictures they show and the voices they say.
list(APPEND built
  Tracks/triangles.osz Tracks/circles.osz Tracks/welcome.osz
  Textures/Intro/Triangles/logo-background.png
  Textures/Intro/Triangles/logo-highlight.png
  Textures/Intro/Welcome/welcome_text.png
  Samples/Intro/welcome.mp3 Samples/Intro/seeya.mp3
  Samples/Intro/Welcome/welcome.mp3 Samples/Intro/Welcome/welcome_piano.mp3
  Samples/Intro/Welcome/seeya.mp3)

# what Torus cannot write lazer writes with the first face it added that
# can: Inter, then Noto, all of it.
file(GLOB noto RELATIVE ${resources} ${resources}/Fonts/Noto/*.bin
  ${resources}/Fonts/Noto/*.png ${resources}/Fonts/Inter/Inter-Regular.bin
  ${resources}/Fonts/Inter/Inter-Regular_*.png)
list(APPEND built ${noto})

# the faces and weights a text of a layout can be set to.
file(GLOB faces RELATIVE ${resources}
  ${resources}/Fonts/Venera/Venera-Light* ${resources}/Fonts/Venera/Venera-Black*
  ${resources}/Fonts/Inter/Inter-Light.bin
  ${resources}/Fonts/Inter/Inter-Light_*.png
  ${resources}/Fonts/Inter/Inter-SemiBold.bin
  ${resources}/Fonts/Inter/Inter-SemiBold_*.png
  ${resources}/Fonts/Inter/Inter-Bold.bin
  ${resources}/Fonts/Inter/Inter-Bold_*.png)
list(APPEND built ${faces})

# the sounds of a play: those of lazer's own skins, bank by bank, and the
# ones its classic skin has for a legacy skin that lacks them.
file(GLOB hits RELATIVE ${resources}
  ${resources}/Samples/Gameplay/normal-*.wav
  ${resources}/Samples/Gameplay/soft-*.wav
  ${resources}/Samples/Gameplay/drum-*.wav
  ${resources}/Samples/Gameplay/spinner*.wav
  ${resources}/Samples/Gameplay/combobreak.mp3
  ${resources}/Samples/Gameplay/Argon/normal-*.wav
  ${resources}/Samples/Gameplay/Argon/soft-*.wav
  ${resources}/Samples/Gameplay/Argon/drum-*.wav
  ${resources}/Samples/Gameplay/Argon/spinner*.wav
  ${resources}/Samples/Gameplay/Argon/combobreak.wav
  ${resources}/Samples/Gameplay/ArgonPro/*.wav
  ${resources}/Skins/Legacy/normal-*.wav ${resources}/Skins/Legacy/soft-*.wav
  ${resources}/Skins/Legacy/drum-*.wav ${resources}/Skins/Legacy/spinner*.wav
  ${resources}/Skins/Legacy/combobreak.mp3)
list(APPEND built ${hits})
list(REMOVE_DUPLICATES built)

# lazer's classic skin, which draws what a skin of osu! lacks. only what
# osu! itself is drawn with, the other modes are left out.
file(GLOB classic RELATIVE ${resources} ${resources}/Skins/Legacy/*.png)
list(FILTER classic EXCLUDE REGEX
  "/(mania|taiko|fruit|pippidon|lighting|comboburst|ranking|mode-)")
list(APPEND built ${classic})

# the small ranks, which a layout can show during a play.
file(GLOB ranks RELATIVE ${resources} ${resources}/Skins/Legacy/ranking-*-small*)
list(APPEND built ${ranks})

# lazer's retro skin, the same way.
file(GLOB retro RELATIVE ${resources} ${resources}/Skins/Retro/*.png)
list(FILTER retro EXCLUDE REGEX
  "/(mania|taiko|fruit|pippidon|lighting|comboburst|ranking|mode-)")
list(APPEND built ${retro})

# the icons of every mod and the flags of every country, for the scores.
file(GLOB pictures RELATIVE ${resources}
  ${resources}/Textures/Icons/Mods/*.png ${resources}/Textures/Flags/*.png)
list(APPEND built ${pictures})

# the digits of argon's counters.
file(GLOB counters RELATIVE ${resources}
  ${resources}/Textures/Gameplay/Fonts/argon-counter-*.png)
list(APPEND built ${counters})

set(built_framework
  Fonts/FontAwesome5/FontAwesome-Solid.fnt
  Fonts/FontAwesome5/FontAwesome-Regular.fnt)
file(GLOB awesome RELATIVE ${framework}
  ${framework}/Fonts/FontAwesome5/FontAwesome-Solid_*.png
  ${framework}/Fonts/FontAwesome5/FontAwesome-Regular_*.png)
list(APPEND built_framework ${awesome})

# a table of them, each file embedded where it is in the checkout.
set(table "#include \"resources.h\"\n\n")
set(rows "")
set(count 0)
foreach(from resources framework)
  if("${from}" STREQUAL "resources")
    set(names ${built})
  else()
    set(names ${built_framework})
  endif()

  foreach(name ${names})
    if(EXISTS ${${from}}/${name})
      string(APPEND table
        "static const uint8_t r${count}[] = {\n#embed \"${${from}}/${name}\"\n};\n")
      string(APPEND rows "  {\"${name}\", r${count}, sizeof r${count}},\n")
      math(EXPR count "${count} + 1")
    else()
      message(WARNING "aoku: lazer has no ${name}, aoku goes without")
    endif()
  endforeach()
endforeach()
string(APPEND table
  "\nconst resource RESOURCES[] = {\n${rows}};\n"
  "const uint32_t RESOURCE_COUNT = ${count};\n")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/built.c CONTENT "${table}"
  @ONLY)
target_sources(aoku PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/built.c)
target_include_directories(aoku PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
