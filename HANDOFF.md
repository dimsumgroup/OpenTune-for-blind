# OpenTune VoiceOver handoff

## Current checkpoint

Use the `voiceover-handoff` branch. The original portable handoff was `8acbe61`, based on upstream OpenTune 1.8.2 at `237d6c2`. The complete clip-editing feature checkpoint is `f11622b`. Official upstream OpenTune `V1.8.3` (`979efb5`) has now been merged onto the VoiceOver workflow along with fixes for 10 standalone keyboard/VoiceOver bugs. Run `git log --oneline` and `git status --short` from this directory before changing anything. Earlier upstream history is outside its shallow boundary.

The standalone app is the main development target. The blind user works on a Mac with VoiceOver and uses Logic Pro. OpenDyne is note-oriented and is the user's usual starting point. OpenTune is oriented toward the continuous pitch curve. Both share part of the piano roll.

Start with [the Mac test checklist](VERIFYING.zh-Hant.md). The last identifiable user-tested workflow was the early standalone version with keyboard tuning and playhead/note focus following. The exact tested commit is unknown. Treat later functionality as awaiting Mac confirmation even where Linux checks passed. Earlier Logic AU reports included intermittent empty note lists on recapture and after losing focus. There is no later user confirmation that this is resolved.

To continue in another coding tool, open this `OpenTune/` directory as the Git working tree. Keep the outer folder together for the Mac wrappers and runtime assets. The official upstream repository is `https://github.com/YuFeng926/OpenTune`.

## Working paths

- `Source/Standalone/PluginEditor.cpp`, `KeyboardTuningCommands.h` and `UI/MenuBarComponent.cpp` connect standalone menu commands, shortcuts, track mix and navigation.
- `Source/StandaloneArrangement.cpp` contains track and clip selection and time lookup.
- `Source/Standalone/UI/PianoRollComponent.cpp`, `UI/PianoRoll/PianoRollToolHandler.cpp` and `UI/PianoRoll/PianoRollTimeMap.h` handle note selection, edits and clip-to-project time mapping.
- `Source/Utils/NoteAudition.cpp` and `Source/PluginProcessor.cpp` handle vocal audition and arrangement playback. Keep the audio render path real-time safe.
- `Source/Utils/LocalizationManager.h` contains interface and announcement translations.

`Build-Standalone.command` and `Open-Standalone.command` are included directly in the repository root. On macOS, run `bash ./Build-Standalone.command` (or pass `--universal` for a Universal2 binary, `--clean` for a clean rebuild). It only requires Xcode Command Line Tools (`xcode-select --install`), Python 3 and network access: missing `cmake` (>= 3.22) and `ninja` are bootstrapped automatically into `Build-cache/build-tools/`, and `scripts/github_actions/fetch-models.py` configures macOS `/etc/ssl/cert.pem` and a `curl` fallback so python.org Python installations do not fail SSL verification. Read `Build-cache/standalone-build.log` if building fails. The resulting bundle is at `Build-cache/standalone-build/OpenTuneStandalone_artefacts/Release/Standalone/OpenTune.app`, and `bash ./Open-Standalone.command` clears quarantine attributes and launches it. For Audio Unit / VST3 builds, run the `all` mode of the macOS CI workflow or build the AU/VST3 targets separately.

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

這個快捷鍵匯出的 WAV 是 44.1 kHz 單聲道，由 OpenTune 工程零秒一直到所選軌最後一個片段結束，保留人聲片段之間和之前的空白。伴奏在另一軌時，可以繼續開着伴奏。假如 OpenTune 的零秒對應 Logic 工程的第一小節，便把匯出的 WAV 放回第一小節。如果原先只從副歌開始送入 OpenTune，就放回 Logic 裏當時副歌的起點。

## 用觸控板或鍵盤畫音高曲線

1. 選取一粒音
按 Command 加數字選人聲軌，Command 加 L 開啟人聲片段，Command 加 N 選下一粒音。按 Command 加 Shift 加 C 開始畫這粒音的音高曲線。

2. 用觸控板畫線
用一隻手指做平時移動滑鼠指標的動作。程式從這粒音可聽部分的開頭開始，向右移是向音尾前進，向左移是返回音頭。向上移提高音高，向下移降低音高。水平移動會在經過的位置畫出同一個目標音高；向右上方斜移會畫出上滑音。指標在進入模式時的位置就是操作起點，無須在畫面尋找音符。要跳到中段才落筆，可以先用右方向鍵移到想改的位置，再移動手指。畫過的位置可以往回重畫。

3. 用鍵盤落點
左右方向鍵每次移一個音高分析格，加 Shift 每次移十格。上下方向鍵每次調一音分，加 Shift 每次調十音分。K 和 L 也可降低和提高。按 A 在當前位置固定一個點。程式會連接相鄰的點。例如只改中段，可以在中段之前按 A，在中段把音高推高，再在中段之後按 A 固定原有的音高。按 I 可讀出當前的工程時間及調整音分。若 VoiceOver 的觸控板手勢接管了指標，整個流程亦可用這組鍵完成。

4. 在草稿內逐點修改
在畫線模式，按左方括號（[）跳到上一個已畫的點，右方括號（]）跳到下一個。每次跳點會讀出工程時間和音分。按上下方向鍵可微調這個點，按 Mac 鍵盤的 Delete 可刪除它，游標會留在同一時間。如果兩旁仍有點，程式會重新連接它們。按 I 可再聽一次時間和音分。

按 Command 加 Z 撤銷上一次草稿修改，Command 加 Shift 加 Z 重做。連續移動觸控板指標算一筆。停約 0.4 秒再移動會開始新一筆。按住觸控板拖動時，放開就結束這一筆。用方向鍵純粹前後移動找位置，之後依然可以撤銷上一筆畫線。

5. 比較原唱、草稿和前後音
畫線或調尾音期間，按 P 可從頭到尾試聽這粒人聲的草稿。按 Shift 加 P 會先播同一段原唱，停四分之一秒，再播草稿。想聽這粒音與前後兩粒音怎樣接起來，按 H。程式會連同片段內上一粒和下一粒可聽的人聲一起播。在第一粒或最後一粒音，只會加入有的那一邊。Shift 加 H 會先播這段原唱，再播帶草稿的同一段。這些試聽保留游標位置，可以聽完即改。按 F1 可聽快捷鍵提示；若 Mac 將 F1 設為亮度鍵，可按 Fn 加 F1。

在畫線或尾音模式按空白鍵，可從草稿游標開始，聽人聲跟伴奏合奏。每次最多四秒，到人聲片段結尾便停。播到一半再按空白鍵會停播。聽完後，方向鍵仍然調整剛才的位置。試聽沿用各軌的音量、靜音和獨奏設定。想只聽人聲草稿可按 P。

離開 Notes 去查看選單、其他軌道或切到別的應用程式時，草稿會暫停試聽。回到 OpenTune 後按 Command 加 Shift 加 D，可返回原來的片段、音符和編輯時間。VoiceOver 會報出時間和調整音分，草稿內的撤銷及重做也會保留。在 File 的 Adjust selected note 子選單也可找到 Return to vocal draft。

每次可保留一份草稿，限於目前開着的工程。按 Return 把草稿套用到工程，再儲存即可留待下次開啟。按 Escape 放棄草稿。套用後，Command 加 Z 可撤銷整次修音。若原來的片段被刪除、重新分析、裁剪或切換了 Tune／Dyne 模式，返回時會提示重新開始。

6. 只調尾音
選一粒音，按 Command 加 Shift 加 Y。預設從這粒音可聽部分約四分之三處開始。左右鍵調尾段起點，上下鍵或 K、L 調尾端升降的音分。這個調整從起點逐漸加到尾端，可保留原本的滑音和顫音。尾音模式可撤銷或重做起點與音分的修改。按 I 讀出起點和尾端音分，Return 套用，Escape 取消。

7. 片段及 Logic 匯出
Command 加 Shift 加 R 讀出所選片段的軌號、片段編號、起點、終點及長度。
Command 加 G 可輸入工程時間。Command 加 Shift 加 X 在播放頭附近的音高分析格分割所選片段，並讀出實際分割時間。分割點兩邊各需超過 0.1 秒，並且片段已完成音高分析。已做時間伸縮的片段受原版分割功能限制。Command 加 Z 可撤銷分割。
Command 加 Option 加 E 匯出所選軌道為 48 kHz WAV。Command 加 Shift 加 E 匯出 44.1 kHz WAV。兩者都從工程零秒開始。48 kHz 片段和總混音亦可從 File、Export Audio、48 kHz 選取。

## 用 VoiceOver 導覽及編輯片段

在獨立版按 Command 加左或右方括號，在目前軌道按時間次序選上一個或下一個片段。程式會讀出軌號、名稱、起點和長度，播放頭移到片段起點。在編曲介面按 Command 加 L 可開啟該片段的 Notes。如果已在 Notes，音符焦點會跟着切換。片段快捷鍵和對應選單項目位於 File → Clip navigation and editing。

按 Command 加 Shift 加 F 搜尋全工程的片段。可輸入部分名稱或工程時間，例如 1:20，以查找覆蓋該時間的片段。留空顯示所有片段，按軌道及時間排序。按 Tab 到結果選單，用方向鍵選擇，然後確認。按 Command 加 Option 加 R 可改名，例如「主歌」或「副歌」。改名可用 Command 加 Z 撤銷，儲存工程便會記住名稱。

按 Command 加 Option 加 U 或 O，分別把目前片段的起點提前或推後 10 毫秒。加按 Shift 則調整終點。每次報出新的片段範圍，可用 Command 加 Z 撤銷。當音源已到盡頭或片段長度已達下限，程式會提示。

按 Command 加 Shift 加 U 或 O，試聽片段起點或終點。程式播放邊界前後各最多 0.75 秒，包含同一軌上接着的片段和空白。搬動邊界後可立即重聽。試聽用現有的單聲道預聽通道，聽完可按空白鍵回到工程播放。

## 從選單使用 Tune 和 Dyne 的音符工具

開啟 Notes 並選一粒音。在 File → Adjust selected note 可讀出時間及參數、試聽、恢復原唱音高、分割合併音符、微調音量及開啟 EQ。Dyne 另有調變和漂移。讀音符資料時，兩種模式都會讀出音量。File 選單亦可執行 Tune 的自動校正或 Dyne 的音高吸附。EQ 打開後可用 Tab 巡覽已有名稱的控制項。

如已開啟實驗性功能，可從 File 的時間工具子選單選上一個／下一個控制點、讀取位置、在播放頭插點、逐次移動 10 毫秒或移除控制點。這些操作使用原有時間伸縮和撤銷機制。

## 回到修音位置與按時間修音

按 Command 加 Option 加 T，或從 File 選 Read current editing position，可讀出軌道、片段、音符、播放頭和草稿狀態。這個查詢會保留草稿和試聽。開啟無障礙模式後，在片段之間切換會記住原有音符。用 Command 加數字切回原軌時，如果工程已暫停，也會回到記住的時間。用片段搜尋或輸入時間明確跳轉時，仍跟從你指定的新位置。離開對話框會把焦點放回目前的編輯畫面。沒有音符時，程式會區分尚未開始分析、正在分析、分析失敗和分析後沒有偵測到音符。

按住 K／L 或拖觸控板時，程式不逐步讀出音分。想查當前數值可按 I。拖動或長按完成時會有簡短提示。草稿套用或放棄也會報讀。畫線時可用 F1 查快捷鍵。

在 File 的 Edit pitch by time 子選單，可按工程時間操作，不用先選中一粒音。音高可用 A4、C#4、Db4 或 MIDI 編號 69。範圍只可在目前片段內。

- Add missed note by time 補畫漏掉的音符。輸入開始、結束及音高。若與現有音符重疊，程式會提示你縮窄範圍。補畫可以加入音符資料，但沒有可辨識音高的錄音不會憑空變成有音高的人聲。
- Draw pitch line between two anchors 在兩個時間和音高之間連線。Set a single pitch anchor by time 可單獨改一個分析格的音高。兩者可在音符以外操作，並沿用目前模式可編輯的音高範圍。
- Restore pitch in a time range 會移除該範圍的音高校正，保留原唱分析、音符、全片段移調和範圍外的修正。音符的目標資料仍然存在，再次編輯該音符時可能重新套用校正。錨點及局部還原可用 Listen before applying 試聽，最多約四秒，以原始錄音速度聽音高改動。確認才套用。按 Command 加 Z 可撤銷整次編輯。

時間工具用 Extend selection to previous／next time handle 把鄰近控制點加入選取。同一個 Move time handle earlier／later 指令會把整組移動 10 毫秒，各點間距不變。若其中一點到達片段邊界或碰到未選取的控制點，整組保持原位。用一般上一點／下一點指令可回到單選。

## Verification

The user reported that playback and tuning focus following appeared to work, and that holding L audibly raised the pitch. Cloud checks passed for `StandaloneClipNavigationTests`, `AccessibleNoteControlTests` and `HeldVocalPreviewTests` during development, plus syntax checks for changed standalone UI files. The track mix update was checked for packaging and shortcut mapping. Actual macOS VoiceOver focus and speech for the track mix menu and panel still need a Mac check. Native macOS and Logic integration were not built or run in the Linux workspace.

The CMake test option is `OPENTUNE_BUILD_TESTS=ON`. After the first successful Mac build, the following can be run from the outer folder. The existing CMake cache supplies the dependency locations and architecture settings.

```sh
cmake -S OpenTune -B Build-cache/au -DOPENTUNE_BUILD_TESTS=ON
cmake --build Build-cache/au --target OpenTuneStandaloneClipNavigationTests OpenTuneAccessibleNoteControlTests OpenTuneHeldVocalPreviewTests OpenTuneAlignedTrackExportTests
ctest --test-dir Build-cache/au --output-on-failure -R 'StandaloneClipNavigationTests|AccessibleNoteControlTests|HeldVocalPreviewTests|AlignedTrackExportTests'
```

If the build script installed CMake and Ninja in a virtual environment, first run `source Build-cache/build-tools/bin/activate` in Terminal. On Mac, test with two tracks and at least two vocal clips. Verify selection, a seek across clips, held pitch audition, playback with the accompaniment, track mix feedback and undo.

The original/tuned comparison is built as one audio-thread audition from identical source ranges. The first half is dry. The second uses the settled canonical render and the note volume envelope. Cloud checks cover the order, pause, duration cap, source offset, playback cancellation, and cent edits in both schemes. Verify Command + Shift + P and File → Compare original and tuned note with macOS VoiceOver, including immediately after releasing L while a new render is pending. Also try switching notes or starting arrangement playback during the wait.

Linux regression checks cover Notes shortcut-to-command mapping, start and end edits in both schemes, shared and minimum boundaries, OpenDyne drift steps, relative pointer movement, keyboard increments, pitch limits and the audible preview pitch. The standalone editor/menu and the shared piano roll were syntax-checked for their respective build paths. Real macOS pointer delivery with VoiceOver Trackpad Commander and system speech, as well as acoustic evaluation with a singer, remain unverified.

The Linux `AlignedTrackExportTests` fixture prepares vocal and accompaniment inputs through the import preparation code, seeks on the vocal track, publishes deterministic corrected samples into the render cache, then writes and reads a real WAV. It checks every sample of a trimmed, attenuated vocal starting at two seconds, the silent lead-in, exclusion of the accompaniment, file length, stable selection after a track switch or removal, and rejection of missing audio. The fixture exercises cached output; singer audio, live neural rendering and the native macOS save dialog and VoiceOver focus are pending real-device checks.

Curve and tail editing reuse the manual pitch-correction transaction and its undo. ManualCorrectionEditTests exercises absolute-pitch horizontal and reverse strokes, interpolation, untouched frames, and a tail ramp over a varying baseline. AlignedTrackExportTests checks real WAV data at both rates, including duration and pitch after conversion. The 48 kHz file is produced by resampling the existing 44.1 kHz render. The project uses the same placement split planner for keyboard and visual edits.

The P key inside a curve or tail draft queues a temporary phase-vocoder audition of the audible note on its source time grid. It reads the drawn absolute F0 values and uses the local loop again on the next edit. No pitch transaction is submitted. HeldVocalPreviewTests measures three sections of the draft from stereo PCM at a different output rate, checks long and short notes and cancellation. A cloud worker check exercised replacement and stop during a one-shot audition.

Draft-local edits are stored as changed points per stroke. Undo restores the points removed by a reverse stroke and returns the editing cursor. Point visits and single-note or contextual auditions do not commit an edit. ManualCorrectionEditTests covers grouped strokes, deletion, redo invalidation, and tail history. AccessibleNoteControlTests checks the audible bounds of neighbouring notes, including a trimmed placement. HeldVocalPreviewTests measures the original pitch, the quarter-second silence and the draft samples in the comparison. Real macOS VoiceOver input and physical trackpad grouping still need a device check.

The standalone editor keeps one suspended curve or tail draft in memory, including its local history. Resume via Command + Shift + D reselects the placement and note and verifies the audio identity, revisions and trim before restoring the cursor. Space in an active draft auditions up to four seconds from that cursor through the arrangement mix. The audition worker substitutes the uncommitted vocal, applies placement fades and track mix, and time-stretches the draft when needed. The project transport stays separate from the audition position.

Linux checks exercised stale draft identity and revisions, restored stroke history, stereo backing at a nonzero cursor, solo, isolation of the draft from the committed vocal, and pitch-preserving timing on a warped vocal. A worker check covered device-rate conversion, stop before and during playback, and replay after completion. Native macOS VoiceOver focus after app or track switches remains to be verified.

The latest keyboard paths cover chronological clip selection, renaming, trimming and listening around either boundary. The finder uses an editable search field and a standard JUCE result combo box. The audio test checks the boundary with a preceding clip, corrected vocal, silence and an unrelated accompaniment track. The time-handle test covers inserting into a trimmed clip, moving by 10 ms, navigation and deletion. Trim and time-handle edits reuse the pointer planners.

The standalone File menu now provides keyboard workflows for missed notes, independent pitch anchors, non-destructive correction removal and group nudges. The group edit uses a uniform delta and rejects moves that would cross unselected neighbours or clip bounds. The new cases exercise keyboard pitch notation, trimmed/warped time conversion, half-open correction removal and group movement. Native VoiceOver traversal, modal focus restoration and the sound of the range preview still require a Mac check.

After merging official OpenTune `V1.8.3` (`979efb5`) and fixing 10 accessibility/workflow bugs (draft-aware `Edit -> Undo/Redo` when opening the menu, draft mode shortcut isolation, trimmed clip `B`-key phrase loop bounds, macOS native menu shortcut audition/trackpad-draft handling, `Cmd+P`/`Cmd+Shift+P` preservation of held/draft state, stale/trimmed time-handle multi-selection pruning, macOS menu bar refresh notifications, `selectClipForKeyboard` VoiceOver focus restoration, clip pitch-shift fallback in curve drafts, and uppercase flat pitch notation), Linux automated checks passed: `g++ -std=c++17 -fsyntax-only` against JUCE 8.0.12 passed for `PianoRollToolHandler.cpp`, `PianoRollComponent.cpp`, `MenuBarComponent.cpp`, `Standalone/PluginEditor.cpp`, `AccessibleNoteControlTests.cpp` and `StandaloneClipNavigationTests.cpp`; compiled and executed `Tests/ManualCorrectionEditTests.cpp` and a regression harness covering `parseKeyboardPitch`, `NoteCurveDraft`, `PianoRollTimeMap::audibleNoteRange`, `TimeGridEdit`, and `NoteResizeEdit` all passed. Full macOS standalone/AU builds (`Build-Standalone.command`), `ctest` on macOS, and real VoiceOver speech, focus and audio verification remain pending on a Mac.

Cloud macOS CI is configured in `.github/workflows/build-voiceover-macos.yml` (`Build macOS VoiceOver`), running on `voiceover-handoff` pushes and `workflow_dispatch`. By default (`build_mode=standalone`), it builds an ad-hoc signed macOS Universal2 Standalone `OpenTune.app` ZIP (`OpenTune-1.8.3-VoiceOver-macOS-Standalone-Universal2.zip`), runs the 6 VoiceOver C++ `ctest` targets (`StandaloneClipNavigationTests`, `AccessibleNoteControlTests`, `HeldVocalPreviewTests`, `AlignedTrackExportTests`, `ManualCorrectionEditTests`, and `NoteSpeechTests`), uploads the Actions artifact (`OpenTune-VoiceOver-macOS-standalone-Universal2`), and publishes/updates the `voiceover-latest` GitHub Release. Manual `workflow_dispatch` with `build_mode=all` remains available to build the full Universal2 `.pkg` (Standalone + VST3 + AU). Because unsigned CI builds are not notarized, macOS users may need to run `xattr -dr com.apple.quarantine` on the extracted `OpenTune.app` (or allow it in Privacy & Security) before first launch.

## Next task

On macOS when available, follow the checklist in order. Capture a repeatable starting point before adding features to the keyboard workflows.
