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

## 調音符起點、終點和音高漂移

按 Command 加 L 回到人聲的 Notes 清單，按 Command 加 N 選一粒音。U 把這粒音的起點提前，O 把起點延後。Shift 加 U 把終點提前，Shift 加 O 把終點延後。每次調整原始錄音時間 10 毫秒。有時間伸縮時，工程時間的變幅會跟隨伸縮比例。這些操作改變修音涵蓋的範圍。碰到相鄰音符時，兩粒音共用的邊界可一起移動。Command 加 Z 可撤銷。按 I 可讀出工程上的開始、結束和長度。

OpenDyne 的 Shift 加 K 減少這粒音的音高漂移，Shift 加 L 增加，每次一個百分點。例如尾音自然向下滑，減少漂移可以減輕這段慢慢下滑的走勢。漂移作用於整粒音的慢速變化。在 File 選單的 Adjust selected note 子選單也能找到這些操作。有聲導覽會讀出調整結果。安靜調音時可按 I 查詢，按 Command 加 Shift 加 P 比較原唱和修音。

## 用觸控板試調音高

選一粒人聲後，按 Command 加 Shift 加 T，程式會循環試聽那粒音。將手指在觸控板上往上滑以提高音高，往下滑以降低音高。使用平時移動滑鼠指標的一指動作，無須先找到音符或按住觸控板。抬起手指可停在當前音高。按 Return 套用，Escape 取消。按空白鍵套用並回到合奏播放。按 I 可讀出當前音高與相對原唱的音分。整次套用可用一次 Command 加 Z 撤銷。

若 VoiceOver 的觸控板手勢已接管指標，或指標到了螢幕邊緣，在同一個試調模式可以改用上下方向鍵，每次一音分，加 Shift 每次十音分。原有的按住 K 或 L 也可以獨立使用。只在試調時讀取指標移動，焦點離開 Notes 就取消未套用的試調。觸控板模式沿用 K/L 的變速試聽，放手指後仍可聽，正式修音可用比較指令重聽。

## 將修好的人聲放回 Logic Pro

在獨立版按 Command 加數字選人聲軌，例如人聲在第二軌就按 Command 加 2。按 Command 加 Shift 加 E，或在 File 選單的 Export Audio 選「從工程起點匯出所選軌道」。儲存視窗的標題包含軌號、片段數量及第一個片段的名稱（如有）。選好檔名並儲存後，完成訊息會報出軌號、WAV 長度和儲存位置。

WAV 是 44.1 kHz 單聲道，由 OpenTune 工程零秒一直到所選軌最後一個片段結束，保留人聲片段之間和之前的空白。伴奏在另一軌時，可以繼續開着伴奏。假如 OpenTune 的零秒對應 Logic 工程的第一小節，便把匯出的 WAV 放回第一小節。如果原先只從副歌開始送入 OpenTune，就放回 Logic 裏當時副歌的起點。

## Verification

The user reported that playback and tuning focus following appeared to work, and that holding L audibly raised the pitch. Cloud checks passed for `StandaloneClipNavigationTests`, `AccessibleNoteControlTests` and `HeldVocalPreviewTests` during development, plus syntax checks for changed standalone UI files. The track mix update was checked for packaging and shortcut mapping. Actual macOS VoiceOver focus and speech for the track mix menu and panel still need a Mac check. Native macOS and Logic integration were not built or run in the Linux workspace.

The CMake test option is `OPENTUNE_BUILD_TESTS=ON`. Configure a test build using the same Mac dependencies and options as the build scripts, add that option, build the relevant targets, and run the above cases with CTest. Test with two tracks and at least two vocal clips. Verify selection, a seek across clips, held pitch audition, playback with the accompaniment, track mix feedback and undo.

The original/tuned comparison is built as one audio-thread audition from identical source ranges. The first half is dry. The second uses the settled canonical render and the note volume envelope. Cloud checks cover the order, pause, duration cap, source offset, playback cancellation, and cent edits in both schemes. Verify Command + Shift + P and File → Compare original and tuned note with macOS VoiceOver, including immediately after releasing L while a new render is pending. Also try switching notes or starting arrangement playback during the wait.

Linux regression checks cover Notes shortcut-to-command mapping, start and end edits in both schemes, shared and minimum boundaries, OpenDyne drift steps, relative pointer movement, keyboard increments, pitch limits and the audible preview pitch. The standalone editor/menu and the shared piano roll were syntax-checked for their respective build paths. Real macOS pointer delivery with VoiceOver Trackpad Commander and system speech, as well as acoustic evaluation with a singer, remain unverified.

The Linux `AlignedTrackExportTests` fixture prepares vocal and accompaniment inputs through the import preparation code, seeks on the vocal track, publishes deterministic corrected samples into the render cache, then writes and reads a real WAV. It checks every sample of a trimmed, attenuated vocal starting at two seconds, the silent lead-in, exclusion of the accompaniment, file length, stable selection after a track switch or removal, and rejection of missing audio. The fixture exercises cached output; singer audio, live neural rendering and the native macOS save dialog and VoiceOver focus are pending real-device checks.

## Next task

A local pitch-curve edit for only the end of a sustained note is the next vocal refinement to consider. Arrangement clip editing follows the vocal workflow, starting with clip range readout and splitting at the playhead. Confirm the two-track workflow and re-import at the matching origin in Logic on macOS when the user chooses to test.
