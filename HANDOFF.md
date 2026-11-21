# OpenTune VoiceOver handoff

## Current checkpoint

Use the `voiceover-handoff` branch. The portable handoff starts at `8acbe61`, based on upstream OpenTune 1.8.2 at `237d6c2`. Subsequent changes build on that handoff. Run `git log -2 --oneline` and `git status --short` from this directory before changing anything.

The standalone app is the main development target. The blind user works on a Mac with VoiceOver and uses Logic Pro. OpenDyne is note-oriented and is the user's usual starting point. OpenTune is oriented toward the continuous pitch curve. Both share part of the piano roll.

## Working paths

- `Source/Standalone/PluginEditor.cpp`, `KeyboardTuningCommands.h` and `UI/MenuBarComponent.cpp` connect standalone menu commands, shortcuts, track mix and navigation.
- `Source/StandaloneArrangement.cpp` contains track and clip selection and time lookup.
- `Source/Standalone/UI/PianoRollComponent.cpp`, `UI/PianoRoll/PianoRollToolHandler.cpp` and `UI/PianoRoll/PianoRollTimeMap.h` handle note selection, edits and clip-to-project time mapping.
- `Source/Utils/NoteAudition.cpp` and `Source/PluginProcessor.cpp` handle vocal audition and arrangement playback. Keep the audio render path real-time safe.
- `Source/Utils/LocalizationManager.h` contains interface and announcement translations.

The outer folder contains `獨立版操作.txt` for the user's current workflow and `開始使用.txt` for the Audio Unit and Mac build information. Run `bash ./Build-Standalone.command` from that outer folder on macOS. It needs Apple's command-line tools, Python 3 and network access for pinned dependencies. Read `Build-cache/standalone-build.log` if building fails. The bundle is under `Build-cache/au/OpenTuneStandalone_artefacts/Release/Standalone/OpenTune.app`. Run `bash ./Open-Standalone.command` to reopen it. For Audio Unit builds use `Build-for-Logic.command` in the outer folder when needed.

## Workflow to preserve

- Command + Shift + I imports one vocal recording and opens its notes. Command + number selects a track, Command + L opens the current clip, and Command + N or Command + Shift + N chooses a note.
- Command + G seeks to a specific time. Command + Shift + J/L and Command + Option + J/L jump by 5 and 30 seconds. Command + T reads the playhead. Explicit seeks update the vocal note focus and note navigation moves the playhead to the note start.
- Holding K or L previews only the selected vocal note as its pitch changes. Releasing commits the change. Escape during the hold cancels it. Space plays the arrangement, including backing tracks, from the selected note or explicit seek point. Command + Z undoes the pitch change.
- File → Track mix controls mute, solo and gain on the selected track. Command + Shift + M reads its mix state. The track panel also has per-track VoiceOver labels.
- The branch includes earlier shared accessibility and Audio Unit capture changes. Keep the Logic integration working when editing shared code.

## 用耳朵比較一粒音

在 Mac 獨立版按 Command 加 L 開啟人聲片段，按 Command 加 N 選一粒音。短按 L 升一音分，短按 K 降一音分。按住可連續調，放手套用。要查這粒音與原唱相差多少，按 I。按住 K 或 L 時也可按 I，聽取當前試調值。

按 Command 加 Shift 加 P，先聽原唱，停四分之一秒，再聽同一粒音的修音版本。每段最多四秒，也可從 File 選單選 Compare original and tuned note。正在播伴奏時會先暫停合奏。若修音仍在渲染，保持音符焦點，完成後會自動比較。按空白鍵可轉回工程播放，聽人聲和伴奏一起播。比較只作試聽。

## Verification

The user reported that playback and tuning focus following appeared to work, and that holding L audibly raised the pitch. Cloud checks passed for `StandaloneClipNavigationTests`, `AccessibleNoteControlTests` and `HeldVocalPreviewTests` during development, plus syntax checks for changed standalone UI files. The track mix update was checked for packaging and shortcut mapping. Actual macOS VoiceOver focus and speech for the track mix menu and panel still need a Mac check. Native macOS and Logic integration were not built or run in the Linux workspace.

The CMake test option is `OPENTUNE_BUILD_TESTS=ON`. Configure a test build using the same Mac dependencies and options as the build scripts, add that option, build the relevant targets, and run the above cases with CTest. Test with two tracks and at least two vocal clips. Verify selection, a seek across clips, held pitch audition, playback with the accompaniment, track mix feedback and undo.

The original/tuned comparison is built as one audio-thread audition from identical source ranges. The first half is dry. The second uses the settled canonical render and the note volume envelope. Cloud checks cover the order, pause, duration cap, source offset, playback cancellation, and cent edits in both schemes. Verify Command + Shift + P and File → Compare original and tuned note with macOS VoiceOver, including immediately after releasing L while a new render is pending. Also try switching notes or starting arrangement playback during the wait.

## Next task

Prioritise detailed vocal tuning. After the comparison is verified on the user's Mac, review the existing note start/end and pitch drift controls by keyboard, then prototype live trackpad pitch adjustment with VoiceOver. Test the full two-track import, chorus seek, tune, compare, playback and aligned vocal export back to Logic. Arrangement clip editing follows this workflow. Begin that later stage with clip range readout and splitting at the playhead, then moving and trimming clips.
