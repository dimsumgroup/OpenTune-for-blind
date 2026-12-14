#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace OpenTune {

enum class Language
{
    English = 0,
    Chinese,
    Japanese,
    Russian,
    Spanish,
    Count
};

inline juce::String getLanguageName(Language lang)
{
    switch (lang)
    {
        case Language::English:  return "English";
        case Language::Chinese:  return "中文";
        case Language::Japanese: return "日本語";
        case Language::Russian:  return "Русский";
        case Language::Spanish:  return "Español";
        default: return "English";
    }
}

inline juce::String getLanguageNativeName(Language lang)
{
    switch (lang)
    {
        case Language::English:  return juce::String::fromUTF8("English");
        case Language::Chinese:  return juce::String::fromUTF8("\xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87");  // 简体中文
        case Language::Japanese: return juce::String::fromUTF8("\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e");  // 日本語
        case Language::Russian:  return juce::String::fromUTF8("\xd0\xa0\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb8\xd0\xb9");  // Русский
        case Language::Spanish:  return juce::String::fromUTF8("Espa\xc3\xb1ol");  // Español
        default: return juce::String::fromUTF8("English");
    }
}

// LanguageChangeListener 接口 - 观察者模式
class LanguageChangeListener
{
public:
    virtual ~LanguageChangeListener() = default;
    virtual void languageChanged(Language newLanguage) = 0;
};

class LocalizationManager
{
public:
    struct LanguageState {
        Language language = Language::Chinese;
    };

    class ScopedLanguageBinding
    {
    public:
        explicit ScopedLanguageBinding(std::shared_ptr<LanguageState> state)
            : state_(std::move(state))
        {
            LocalizationManager::getInstance().bindLanguageState(state_);
        }

        ~ScopedLanguageBinding()
        {
            LocalizationManager::getInstance().unbindLanguageState(state_);
        }

        ScopedLanguageBinding(const ScopedLanguageBinding&) = delete;
        ScopedLanguageBinding& operator=(const ScopedLanguageBinding&) = delete;

    private:
        std::shared_ptr<LanguageState> state_;
    };

    static LocalizationManager& getInstance()
    {
        static LocalizationManager instance;
        return instance;
    }

    void bindLanguageState(const std::shared_ptr<LanguageState>& state)
    {
        if (state == nullptr) {
            return;
        }

        pruneExpiredBindings();
        const auto* rawState = state.get();
        languageBindings_.erase(std::remove_if(languageBindings_.begin(),
                                               languageBindings_.end(),
                                               [rawState](const std::weak_ptr<LanguageState>& binding) {
                                                   auto locked = binding.lock();
                                                   return locked != nullptr && locked.get() == rawState;
                                               }),
                                languageBindings_.end());
        languageBindings_.push_back(state);
    }

    void unbindLanguageState(const std::shared_ptr<LanguageState>& state)
    {
        if (state == nullptr) {
            return;
        }

        const auto* rawState = state.get();
        languageBindings_.erase(std::remove_if(languageBindings_.begin(),
                                               languageBindings_.end(),
                                               [rawState](const std::weak_ptr<LanguageState>& binding) {
                                                   auto locked = binding.lock();
                                                   return locked == nullptr || locked.get() == rawState;
                                               }),
                                languageBindings_.end());
    }

    Language resolveLanguage()
    {
        pruneExpiredBindings();

        for (auto it = languageBindings_.rbegin(); it != languageBindings_.rend(); ++it) {
            if (auto state = it->lock()) {
                return state->language;
            }
        }

        jassertfalse;
        return Language::Chinese;
    }

    void notifyLanguageChanged(Language lang)
    {
        listeners_.call(&LanguageChangeListener::languageChanged, lang);
    }

    void addListener(LanguageChangeListener* listener) { listeners_.add(listener); }
    void removeListener(LanguageChangeListener* listener) { listeners_.remove(listener); }

private:
    LocalizationManager() = default;

    void pruneExpiredBindings()
    {
        languageBindings_.erase(std::remove_if(languageBindings_.begin(),
                                               languageBindings_.end(),
                                               [](const std::weak_ptr<LanguageState>& binding) {
                                                   return binding.expired();
                                               }),
                                languageBindings_.end());
    }

    std::vector<std::weak_ptr<LanguageState>> languageBindings_;
    juce::ListenerList<LanguageChangeListener> listeners_;
};

namespace Loc {

template<typename... Args>
juce::String tr(const char* key, Args... args)
{
    return juce::String::fromUTF8(key);
}

namespace Keys {

constexpr const char* kFile = "File";
constexpr const char* kEdit = "Edit";
constexpr const char* kView = "View";

constexpr const char* kImportAudio = "Import Audio...";
constexpr const char* kExportAudio = "Export Audio";
constexpr const char* kExportSelectedClip = "Export Selected Clip";
constexpr const char* kExportTrack = "Export Track";
constexpr const char* kExportBus = "Export Bus (Master Mix)";
constexpr const char* kSaveProject = "Save Project";
constexpr const char* kSaveProjectAs = "Save Project As...";
constexpr const char* kOpenProject = "Open Project...";
constexpr const char* kRecentProjects = "Recent Projects";
constexpr const char* kClearRecentProjects = "Clear Recent Projects";
constexpr const char* kOptions = "Options";
constexpr const char* kExternalEdit = "External Edit";
constexpr const char* kSaveAndReturn = "Save and Return";
constexpr const char* kExternalEditNeedsAudio = "Read audio before opening the external editor.";
constexpr const char* kExternalEditUnavailable = "The OpenTune standalone editor was not found.";
constexpr const char* kExternalEditCurveCorrupt = "The returned curve file is corrupt. The external edit session stays open — fix or save the curve in the standalone editor and try again.";

constexpr const char* kUndo = "Undo";
constexpr const char* kRedo = "Redo";
constexpr const char* kRegenerateNotes = "Regenerate Notes";

constexpr const char* kShowWaveform = "Show Waveform";
constexpr const char* kPianoKeyboard = "Piano Keyboard";
constexpr const char* kScaleBrightness = "Scale Brightness";
constexpr const char* kNoteLabels = "Note Labels";
constexpr const char* kNoteLabelsShowAll = "Show All";
constexpr const char* kNoteLabelsCOnly = "C Only";
constexpr const char* kNoteLabelsHide = "Hide";
constexpr const char* kShowUnvoicedFrames = "Show Unvoiced Frames";
constexpr const char* kUiZoom = "UI Zoom";
constexpr const char* kBackgroundBrightness = "Background Brightness";
constexpr const char* kCorrectedF0Colour = "Corrected F0 Curve Color";
constexpr const char* kOriginalF0Colour = "Original F0 Curve Color";
constexpr const char* kTrackColors = "Track Colors";
constexpr const char* kTrackColorsRandom = "Random Colors";
constexpr const char* kTrackColorsCustom = "Custom Colors";
constexpr const char* kAddTrack = "Add Track";
constexpr const char* kDuplicateTrack = "Duplicate Track";
constexpr const char* kCustomColor = "Custom Color...";
constexpr const char* kRandomColor = "Random Color";
constexpr const char* kTrackColor = "Track Color";
constexpr const char* kDeleteTrack = "Delete Track";
constexpr const char* kTheme = "Theme";
constexpr const char* kThemeBlueBreeze = "Blue Breeze";
constexpr const char* kThemeDarkBlueGrey = "Dark Blue-Grey";
constexpr const char* kThemeAurora = "Aurora Glass";
constexpr const char* kThemeOverdose = "升天 / Overdose";
constexpr const char* kMouseTrail = "Mouse Trail";
constexpr const char* kOff = "Off";
constexpr const char* kClassic = "Classic";
constexpr const char* kNeon = "Neon";
constexpr const char* kFire = "Fire";
constexpr const char* kOcean = "Ocean";
constexpr const char* kGalaxy = "Galaxy";
constexpr const char* kCherryBlossom = "Cherry Blossom";
constexpr const char* kMatrix = "Matrix";

constexpr const char* kMouseCursorStyle = "Mouse Cursor Style";
constexpr const char* kCursorStyleSystem = "System";
constexpr const char* kCursorStyleAdwaita = "Adwaita";
constexpr const char* kCursorStyleCapitaine = "Capitaine";
constexpr const char* kCursorStyleBreeze = "Breeze";

constexpr const char* kAudio = "Audio";
constexpr const char* kAudioDeviceType = "Browse Device Type";
constexpr const char* kAudioOutput = "Output";
constexpr const char* kAudioSelectDevice = "Select a device";
constexpr const char* kAudioSampleRate = "Sample Rate";
constexpr const char* kAudioBufferSize = "Buffer Size";
constexpr const char* kAudioBufferFormat = "{0} samples ({1} ms)";
constexpr const char* kAudioTest = "Test";
constexpr const char* kAudioNoDevice = "No Device";
constexpr const char* kAudioActiveOutputChannels = "Active Output Channels";
constexpr const char* kAudioNoOutputChannels = "No output channels available";
constexpr const char* kAudioChannel = "Channel {0}";
constexpr const char* kAudioDeviceError = "Audio device error";
constexpr const char* kAudioDeviceSwitchFailed = "Failed to switch audio device";
constexpr const char* kAudioDeviceRestoreWarning = "ASIO sample rate restore failed; the switch continued.";
constexpr const char* kEditing = "Editing";
constexpr const char* kMouse = "Mouse";
constexpr const char* kShortcuts = "Shortcuts";
constexpr const char* kShortcutGeneral = "General";
constexpr const char* kShortcutOpenTuneMode = "OpenTune Mode Shortcuts";
constexpr const char* kShortcutOpenDyneMode = "OpenDyne Mode Shortcuts";
constexpr const char* kLanguage = "Language";
constexpr const char* kLanguageLabel = "Interface Language";
constexpr const char* kAudioEditingScheme = "Audio Editing Scheme";
constexpr const char* kSchemeOpenTune = "OpenTune";
constexpr const char* kSchemeOpenDyne = "OpenDyne";
constexpr const char* kGridStyle = "Grid Style";
constexpr const char* kGridStylePianoLanes = "Piano Lanes";
constexpr const char* kGridStyleEqualSpacing = "Equal Spacing";
constexpr const char* kWholeNoteMoveSnap = "Move Snap";
constexpr const char* kWholeNoteMoveSnapScale = "Follow Global Scale";
constexpr const char* kWholeNoteMoveSnapStandardPitch = "Snap to Semitones";
constexpr const char* kNoteTransposePreview = "Note Transpose Preview";
constexpr const char* kAccessibilityMode = "Accessibility mode";
constexpr const char* kAccessibilityModeHelp = "Enables screen reader announcements and keyboard note editing";

constexpr const char* kHorizontalZoomSensitivity = "Horizontal Zoom Sensitivity";
constexpr const char* kVerticalZoomSensitivity = "Vertical Zoom Sensitivity";
constexpr const char* kScrollSpeed = "Scroll Speed";
constexpr const char* kTuningHz = "Tuning Hz";
constexpr const char* kResetToDefaults = "Reset to Defaults";
constexpr const char* kRenderingPriority = "Rendering Priority";
constexpr const char* kRendering = "Rendering";
constexpr const char* kGpuFirst = "GPU First";
constexpr const char* kCpuFirst = "CPU First";
constexpr const char* kHybridMode = "Hybrid Mode";

constexpr const char* kSetShortcut = "Set Shortcut";
constexpr const char* kPressNewKeyCombination = "Press the new key combination";
constexpr const char* kCurrent = "Current";
constexpr const char* kCancel = "Cancel";
constexpr const char* kOK = "OK";
constexpr const char* kShortcutConflict = "Shortcut Conflict";
constexpr const char* kShortcutConflictMessage = "This shortcut is already assigned to \"{0}\".\n\nDo you want to reassign it?";
constexpr const char* kYes = "Yes";
constexpr const char* kNo = "No";
constexpr const char* kResetAllToDefaults = "Reset All to Defaults";

// Shortcut capture dialog
constexpr const char* kShortcutCaptureClickHint = "Click here, then press a key";
constexpr const char* kShortcutCapturePressKey = "Press a key...";
constexpr const char* kShortcutCaptureCancelHint = "Click Cancel to abort";
constexpr const char* kDiagnosticLogTail = "(Only the last 256 KiB are retained)";

constexpr const char* kPlayPause = "Play/Pause";
constexpr const char* kStop = "Stop";
constexpr const char* kPlayFromStart = "Play from Start";
constexpr const char* kCut = "Cut";
constexpr const char* kCopy = "Copy";
constexpr const char* kPaste = "Paste";
constexpr const char* kSelectAll = "Select All";
constexpr const char* kDelete = "Delete";
constexpr const char* kSplitClip = "Split Clip";
constexpr const char* kMergeClips = "Merge Clips";
constexpr const char* kDuplicateClip = "Duplicate Clip";
constexpr const char* kNudgeLeft = "Nudge Left";
constexpr const char* kNudgeRight = "Nudge Right";
constexpr const char* kToggleSnap = "Toggle Snap";
constexpr const char* kScrollHorizontalLeft = "Horizontal Scroll Left";
constexpr const char* kScrollHorizontalRight = "Horizontal Scroll Right";
constexpr const char* kZoomHorizontalIn = "Horizontal Zoom In";
constexpr const char* kZoomHorizontalOut = "Horizontal Zoom Out";
constexpr const char* kZoomVerticalIn = "Vertical Zoom In";
constexpr const char* kZoomVerticalOut = "Vertical Zoom Out";
constexpr const char* kHorizontalZoom = "Horizontal Zoom";
constexpr const char* kVerticalZoom = "Vertical Zoom";
constexpr const char* kFitSelectedNotes = "Fit Selected Notes";
constexpr const char* kFitAllNotes = "Fit All Notes";

constexpr const char* kToolDrawNote = "Tool: Draw Note";
constexpr const char* kToolSelect = "Tool: Select";
constexpr const char* kToolLineAnchor = "Tool: Line Anchor";
constexpr const char* kToolHandDraw = "Tool: Hand Draw";
constexpr const char* kToolAutoTune = "Tool: AutoTune";
constexpr const char* kToolTimeTool = "Tool: Time";
constexpr const char* kToolPitch = "Tool: Pitch";
constexpr const char* kToolModulation = "Tool: Modulation";
constexpr const char* kToolDrift = "Tool: Drift";
constexpr const char* kToolVolumeEnvelope = "Tool: Volume Envelope";
constexpr const char* kToolScissors = "Tool: Scissors";
constexpr const char* kCancelSelection = "Cancel Selection";
constexpr const char* kToolODSelect = "Select";
constexpr const char* kToolODPitch = "Pitch";
constexpr const char* kToolODPitchModulation = "Pitch Modulation";
constexpr const char* kToolODPitchDrift = "Pitch Drift";
constexpr const char* kToolODVolumeEnvelope = "Volume Envelope";
constexpr const char* kToolODScissors = "Scissors";
constexpr const char* kToolEq = "Tool: EQ";

constexpr const char* kPitchCorrection = "Pitch correction";
constexpr const char* kRetuneSpeed = "Retune Speed";
constexpr const char* kVibratoDepth = "Vib. Depth";
constexpr const char* kVibratoRate = "Vib. Rate";
constexpr const char* kNoteSplit = "Note Split";
constexpr const char* kTools = "Tools";
constexpr const char* kAuto = "Auto";
constexpr const char* kSelect = "Select";
constexpr const char* kDrawNotes = "Draw notes";
constexpr const char* kLineAnchor = "Line anchor";
constexpr const char* kHandDraw = "Hand draw pitch";

constexpr const char* kPlay = "Play";
constexpr const char* kPause = "Pause";
constexpr const char* kLoop = "Loop";
constexpr const char* kTapTempo = "Tap Tempo";
constexpr const char* kRecord = "Record";
constexpr const char* kTrackView = "Track View";
constexpr const char* kPianoRollView = "Piano Roll View";

constexpr const char* kTracks = "Tracks";
constexpr const char* kProps = "Props";
constexpr const char* kScale = "Scale";
constexpr const char* kRootNote = "Root";
constexpr const char* kScrollContinuous = "Cont";
constexpr const char* kScrollPage = "Page";
constexpr const char* kTime = "Time";
constexpr const char* kNoSnap = "No Snap";
constexpr const char* kChromatic = "Chromatic";
constexpr const char* kKeyScale = "Key Scale";
constexpr const char* kPitchShift = "Pitch Shift";
constexpr const char* kPreferences = "Preferences";
constexpr const char* kUntitled = "Untitled";
constexpr const char* kTrackPrefix = "Track ";
constexpr const char* kClip = "Clip";
constexpr const char* kImportAudioDialog = "Import Audio";
constexpr const char* kImportFailed = "Import Failed";
constexpr const char* kExportFailed = "Export Failed";
constexpr const char* kOpenProjectDialog = "Open Project";
constexpr const char* kAutoDialog = "AUTO";
constexpr const char* kAudioImportInProgress = "Audio import is already in progress. Please try again later.";
constexpr const char* kUnsupportedFileType = "Unsupported file type.\nSupported extensions: {0}";
constexpr const char* kMultipleFilesDetected = "Multiple files detected. Only the first file will be imported.";
constexpr const char* kNoAvailableTracksAfterCurrent = "There are no available tracks after the current track.";
constexpr const char* kImportCountTrimmed = "Only {0} tracks are available after the current track. Extra files were not queued.";
constexpr const char* kAudioImportPreprocessingFailed = "Audio import preprocessing failed. Please try again.";
constexpr const char* kAudioImportCommitFailed = "Audio import commit failed. Please try again.";
constexpr const char* kImportCountTrimmedTitle = "Import Count Trimmed";
constexpr const char* kSelectAudioFilesToImport = "Select audio files to import";
constexpr const char* kChooseImportMode = "Choose Import Mode";
constexpr const char* kSelectedAudioFilesImportMode = "You selected {0} audio files. Choose an import mode.";
constexpr const char* kImportSequentiallyToCurrentTrack = "Import Sequentially To Current Track";
constexpr const char* kImportToSeparateTracks = "Import To Separate Tracks";
constexpr const char* kMaximumTrackCountReached = "Maximum track count reached ({0}). Cannot create more tracks.";
constexpr const char* kExportAudioFile = "Export Audio File";
constexpr const char* kOverwriteExistingFile = "Overwrite Existing File?";
constexpr const char* kOverwriteExistingFileMessage = "The target file already exists. Overwrite it?";
constexpr const char* kOverwriteExistingProject = "Overwrite Existing Project?";
constexpr const char* kOverwriteExistingProjectMessage = "The target project file already exists. Overwrite it?";
constexpr const char* kExportInProgress = "An export task is already in progress. Please try again later.";
constexpr const char* kNoAudioClipSelected = "No audio clip is selected. Select a clip on the track first.";
constexpr const char* kSelectedPlacement = "Selected Placement (Track {0}, Clip {1})";
constexpr const char* kTrackTarget = "Track {0}";
constexpr const char* kBusMasterMix = "Bus (Master Mix)";
constexpr const char* kHelpFileNotFound = "Help file not found: {0}";
constexpr const char* kHostManagedActionPrefix = "In VST3 mode this action is managed by your DAW.\n\n";
constexpr const char* kVst3ImportAudio = "Please import audio from your DAW in VST3 mode.";
constexpr const char* kVst3ExportAudio = "Please render/export from your DAW in VST3 mode.";
constexpr const char* kProjectFileManagementStandalone = "Project file management is handled in the Standalone version.";
constexpr const char* kOpenRecentProject = "Open Recent Project";
constexpr const char* kHelpDialog = "Help";
constexpr const char* kVst3Help = "Open the host DAW plugin help/manual entry for VST3 usage guidance.";
constexpr const char* kVst3ReadAudioNotReady = "This VST3 instance is not ready for audio capture or ARA reading.";
constexpr const char* kVst3ReadAudioSelectionNotReady = "The selected item is not ready. Please re-select and try again.";
constexpr const char* kVst3ReadAudioRegionsFailed = "Audio regions could not be processed.";
constexpr const char* kAutoNeedsActiveAra = "AUTO needs an active ARA audio modification.";
constexpr const char* kOriginalF0 = "OriginalF0";
constexpr const char* kOriginalF0NotReady = "OriginalF0 is not ready.";
constexpr const char* kOriginalF0Extracting = "OriginalF0 is being extracted. Please retry in a moment.";
constexpr const char* kOriginalF0ExtractionFailed = "OriginalF0 extraction failed for this clip. Re-import the audio to regenerate OriginalF0.";
constexpr const char* kOriginalF0FailureTitle = "Original Pitch Analysis Failed";
constexpr const char* kOriginalF0FailureDetail = "Analysis failed for content {0} in domain {1}.\nReason: {2}";
constexpr const char* kOriginalF0FailureReasonUnavailable = "Failure reason is unavailable.";
constexpr const char* kOriginalF0NotReadyForClip = "OriginalF0 is not ready for this clip.";
constexpr const char* kAutoQueued = "AUTO has been queued.";
constexpr const char* kAutoNeedsPitchCurve = "AUTO needs an active pitch curve. Run audio analysis first.";
constexpr const char* kAutoNoContentCommands = "AUTO cannot run because content edit commands are not attached.";
constexpr const char* kAutoNeedsEditableClip = "AUTO needs an active editable clip.";
constexpr const char* kAutoCannotReadContentSnapshot = "AUTO cannot read the editable content snapshot.";
constexpr const char* kAutoOriginalF0NotReady = "AUTO needs OriginalF0 to be ready for this clip.";
constexpr const char* kAutoCannotReadCurveSnapshot = "AUTO cannot read the current pitch-curve snapshot.";
constexpr const char* kAutoNeedsOriginalF0 = "AUTO needs non-empty OriginalF0 data.";
constexpr const char* kAutoCannotMapF0Timeline = "AUTO cannot map this clip to an F0 timeline.";
constexpr const char* kAutoNeedsSelection = "AUTO needs a selected note, F0 range, or selection area.";
constexpr const char* kAutoTargetRangeEmpty = "AUTO target range is empty.";
constexpr const char* kAutoCouldNotApply = "AUTO could not be applied.";
constexpr const char* kRenderFailure = "Render Failure";
constexpr const char* kRenderFailed = "Render failed";
constexpr const char* kRenderFailureDetail = "Render failed; dry audio may be used. Reason: {0}";
constexpr const char* kProjectRootNodeInvalid = "Root node is not {0}";
constexpr const char* kUnsupportedProjectFormat = "Unsupported project format version: {0} (supported {1}-{2})";
constexpr const char* kProjectInvalidDynamicEq = "Project contains invalid dynamic EqSettings";
constexpr const char* kProjectMissingSettings = "Project is missing required ProjectSettings node";
constexpr const char* kProjectSettingsMissingTimeSignature = "ProjectSettings is missing required timeSignatureNumerator or timeSignatureDenominator";
constexpr const char* kProjectFileNotFound = "Project file not found: {0}";
constexpr const char* kProjectParseFailed = "Failed to parse project file: {0} — {1}";
constexpr const char* kProjectInvalidXml = "Invalid XML structure in: {0}";
constexpr const char* kProjectCoreStoresUnavailable = "Cannot commit project: core stores unavailable";
constexpr const char* kProjectWriteFailed = "Failed to write project file: {0}";
constexpr const char* kProjectNoMediaDirectory = "Cannot copy media: no media directory";
constexpr const char* kProjectMediaDirectoryCreateFailed = "Failed to create media directory: {0}";
constexpr const char* kProjectSourceFileNotFoundForCopy = "Source file not found for copy: {0}";
constexpr const char* kProjectMediaCopyFailed = "Failed to copy media file: {0} -> {1}";
constexpr const char* kPitchEditing = "Pitch editing";
constexpr const char* kSplitNotes = "Split notes";
constexpr const char* kEraser = "Eraser";

        constexpr const char* kClose = "Close";
        constexpr const char* kHelp = "Help...";
        constexpr const char* kOnboarding = "Onboarding...";
        constexpr const char* kReplayOnboarding = "Replay onboarding";
        constexpr const char* kUserGuide = "User Guide...";
        constexpr const char* kAbout = "About OpenTune";

constexpr const char* kMouseSelectTool = "Mouse Select Tool";
constexpr const char* kDrawNoteTool = "Draw Note Tool";
constexpr const char* kLineAnchorTool = "Line Anchor Tool";
constexpr const char* kHandDrawTool = "Hand Draw Tool";

// Tooltip descriptions (with shortcuts where applicable)
constexpr const char* kTooltipPlay = "Play";
constexpr const char* kTooltipPause = "Pause";
constexpr const char* kTooltipStop = "Stop";
constexpr const char* kTooltipLoop = "Loop";
constexpr const char* kTooltipRecord = "Read Audio";
constexpr const char* kTooltipTrackView = "Track View";
constexpr const char* kTooltipPianoRollView = "Piano Roll View";
constexpr const char* kTooltipTapTempo = "Tap Tempo";
constexpr const char* kTooltipFile = "File Menu";
constexpr const char* kTooltipEdit = "Edit Menu";
constexpr const char* kTooltipView = "View Menu";
constexpr const char* kTooltipAutoTune = "Auto Correction";
constexpr const char* kTooltipSelect = "Selection Tool";
constexpr const char* kTooltipDrawNote = "Draw Note";
constexpr const char* kTooltipLineAnchor = "Line Anchor";
constexpr const char* kTooltipHandDraw = "Hand Draw Pitch";
constexpr const char* kTooltipEraser = "Eraser - Remove notes and pitch";
constexpr const char* kTooltipTimeTool = "Time Tool";
constexpr const char* kTooltipTrackPanel = "Track Panel";
constexpr const char* kTooltipParameterPanel = "Parameter Panel";
constexpr const char* kTooltipBpm = "Tempo (BPM)";
constexpr const char* kTooltipTimeline = "Playback Time";
constexpr const char* kTooltipTimeUnit = "Toggle Time/Bars Display";
constexpr const char* kTooltipScrollMode = "Scroll Mode";
constexpr const char* kTooltipRetuneSpeed = "Retune Speed - Controls how fast pitch is corrected";
constexpr const char* kTooltipVibratoDepth = "Vibrato Depth - Controls vibrato amplitude";
constexpr const char* kTooltipVibratoRate = "Vibrato Rate - Controls vibrato speed";
constexpr const char* kTooltipNoteSplit = "Note Split - Threshold for splitting notes";
constexpr const char* kTooltipPitchModulation = "Modulation - Vibrato Depth";
constexpr const char* kTooltipPitchDrift = "Drift - Pitch Drift Correction";

constexpr const char* kTooltipEqMaximize = "Expand EQ Editor";
constexpr const char* kTooltipEqMinimize = "Collapse to Preview";
constexpr const char* kTooltipEqBypass = "Toggle EQ Bypass";
constexpr const char* kTooltipEqRemove = "Remove EQ from Note";
constexpr const char* kTooltipEqClose = "Close EQ Editor";

}

inline juce::String get(Language lang, const char* key)
{
    static const struct Entry {
        const char* key;
        const char* en;
        const char* zh;
        const char* ja;
        const char* ru;
        const char* es;
    } translations[] = {
        { Keys::kFile, "File", "文件", "ファイル", "Файл", "Archivo" },
        { Keys::kEdit, "Edit", "编辑", "編集", "Правка", "Editar" },
        { Keys::kView, "View", "视图", "表示", "Вид", "Ver" },
        
        { Keys::kImportAudio, "Import Audio...", "导入音频...", "オーディオをインポート...", "Импорт аудио...", "Importar audio..." },
        { Keys::kExportAudio, "Export Audio", "导出音频", "オーディオをエクスポート", "Экспорт аудио", "Exportar audio" },
        { Keys::kExportSelectedClip, "Export Selected Clip", "导出选中的片段", "選択したクリップをエクスポート", "Экспорт клипа", "Exportar clip seleccionado" },
        { Keys::kExportTrack, "Export Track", "导出轨道", "トラックをエクスポート", "Экспорт дорожки", "Exportar pista" },
        { Keys::kExportBus, "Export Bus (Master Mix)", "导出总线混音", "バス（マスターミックス）をエクスポート", "Экспорт шины", "Exportar bus (mezcla maestra)" },
        { Keys::kSaveProject, "Save Project", "保存工程", "プロジェクトを保存", "Сохранить проект", "Guardar proyecto" },
        { Keys::kSaveProjectAs, "Save Project As...", "另存为工程...", "プロジェクトを別名で保存...", "Сохранить как...", "Guardar proyecto como..." },
        { Keys::kOpenProject, "Open Project...", "打开工程...", "プロジェクトを開く...", "Открыть проект...", "Abrir proyecto..." },
        { Keys::kRecentProjects, "Recent Projects", "最近工程", "最近のプロジェクト", "Недавние проекты", "Proyectos recientes" },
        { Keys::kClearRecentProjects, "Clear Recent Projects", "清除最近工程", "最近のプロジェクトをクリア", "Очистить список", "Limpiar proyectos recientes" },
        { Keys::kOptions, "Options", "选项", "オプション", "Настройки", "Opciones" },
        { Keys::kExternalEdit, "External Edit", "外部编辑", "外部編集", "Внешний редактор", "Edición externa" },
        { Keys::kSaveAndReturn, "Save and Return", "保存并返回", "保存して戻る", "Сохранить и вернуться", "Guardar y volver" },
        { Keys::kExternalEditNeedsAudio, "Read audio before opening the external editor.", "请先读取音频，再打开外部编辑器。", "外部エディタを開く前にオーディオを読み込んでください。", "Сначала загрузите аудио.", "Lee el audio antes de abrir el editor externo." },
        { Keys::kExternalEditUnavailable, "The OpenTune standalone editor was not found.", "没有找到 OpenTune 独立编辑器。", "OpenTune スタンドアロンが見つかりません。", "Автономный редактор OpenTune не найден.", "No se encontró el editor independiente de OpenTune." },
        { Keys::kExternalEditCurveCorrupt, "The returned curve file is corrupt. The external edit session stays open — fix or save the curve in the standalone editor and try again.", "返回的曲线文件已损坏。外部编辑会话保持打开，请在独立编辑器中修复或重新保存曲线后重试。", "返されたカーブファイルが破損しています。外部編集セッションは開いたままです。スタンドアロンエディターで曲線を修復または保存し直して、再試行してください。", "Файл кривой повреждён. Сессия внешнего редактирования остаётся открытой — исправьте или сохраните кривую заново в автономном редакторе и повторите попытку.", "El archivo de curva devuelto está dañado. La sesión de edición externa permanece abierta: corrija o vuelva a guardar la curva en el editor independiente e inténtelo de nuevo." },
        { Keys::kUndo, "Undo", "撤销", "元に戻す", "Отменить", "Deshacer" },
        { Keys::kRedo, "Redo", "重做", "やり直す", "Повтор", "Rehacer" },
        { Keys::kRegenerateNotes, "Regenerate Notes", "重新生成音符", "ノートを再生成", "Создать ноты заново", "Regenerar notas" },
        
        { Keys::kShowWaveform, "Show Waveform", "显示波形", "波形を表示", "Волновая форма", "Ver forma de onda" },
        { Keys::kPianoKeyboard, "Piano Keyboard", "钢琴键盘", "ピアノキーボード", "Клавиатура пианино", "Teclado de piano" },
        { Keys::kScaleBrightness, "Scale Brightness", "音阶明暗", "明るさ", "Яркость лада", "Brillo de escala" },
        { Keys::kNoteLabels, "Note Labels", "音名标签", "音名ラベル", "Названия нот", "Etiquetas de notas" },
        { Keys::kNoteLabelsShowAll, "Show All", "全部显示", "全表示", "Показывать все", "Mostrar todo" },
        { Keys::kNoteLabelsCOnly, "C Only", "仅 C", "C のみ", "Только C", "Solo C" },
        { Keys::kNoteLabelsHide, "Hide", "隐藏", "非表示", "Скрыть", "Ocultar" },
        { Keys::kShowUnvoicedFrames, "Show Unvoiced Frames", "显示无声音帧", "無声音フレームを表示", "Показывать глухие кадры", "Mostrar cuadros sordos" },
        { Keys::kUiZoom, "UI Zoom", "界面缩放", "UIズーム", "Масштаб интерфейса", "Zoom de interfaz" },
        { Keys::kBackgroundBrightness, "Background Brightness", "背景亮度", "背景の明るさ", "Яркость фона", "Brillo de fondo" },
        { Keys::kCorrectedF0Colour, "Pitch Correction Curve Color", "音高修正曲线颜色", "ピッチ補正曲線の色", "Цвет кривой коррекции высоты тона", "Color de la curva de corrección de tono" },
        { Keys::kOriginalF0Colour, "Original Pitch Curve Color", "原始音高曲线颜色", "元のピッチ曲線の色", "Цвет исходной кривой высоты тона", "Color de la curva de tono original" },
        { Keys::kTrackColors, "Track Colors", "轨道颜色", "トラック色", "Цвет дорожки", "Color pista" },
        { Keys::kTrackColorsRandom, "Random Colors", "随机颜色", "ランダム色", "Случайный цвет", "Color aleatorio" },
        { Keys::kTrackColorsCustom, "Custom Colors", "自定义颜色", "カスタム色", "Пользовательский", "Color personalizado" },
        { Keys::kAddTrack, "Add Track", "新建轨道", "トラックを追加", "Добавить дорожку", "Añadir pista" },
        { Keys::kDuplicateTrack, "Duplicate Track", "复制轨道", "トラックを複製", "Дублировать дорожку", "Duplicar pista" },
        { Keys::kCustomColor, "Custom Color...", "自定义颜色...", "カスタム色...", "Свой цвет...", "Color personalizado..." },
        { Keys::kRandomColor, "Random Color", "随机颜色", "ランダム色", "Случайный цвет", "Color aleatorio" },
        { Keys::kTrackColor, "Track Color", "轨道颜色", "トラック色", "Цвет дорожки", "Color pista" },
        { Keys::kDeleteTrack, "Delete Track", "删除轨道", "トラックを削除", "Удалить дорожку", "Eliminar pista" },
        { Keys::kTheme, "Theme", "主题", "テーマ", "Тема", "Tema" },
        { Keys::kThemeBlueBreeze, "Blue Breeze", "蓝色清风", "ブルーブリーズ", "Голубой бриз", "Brisa azul" },
        { Keys::kThemeDarkBlueGrey, "Dark Blue-Grey", "深蓝灰", "ダークブルーグレー", "Тёмно-синий серый", "Azul-gris oscuro" },
        { Keys::kThemeAurora, "Aurora Glass", "极光玻璃", "オーロラグラス", "Аврора", "Aurora cristal" },
        { Keys::kThemeOverdose, "Overdose", "升天", "オーバードーズ", "Передозировка", "Sobredosis" },
        { Keys::kMouseTrail, "Mouse Trail", "鼠标轨迹", "マウストレイル", "След мыши", "Ratón" },
        { Keys::kOff, "Off", "关闭", "オフ", "Выкл", "Apagado" },
        { Keys::kClassic, "Classic", "经典", "クラシック", "Классика", "Clásico" },
        { Keys::kNeon, "Neon", "霓虹", "ネオン", "Неон", "Neón" },
        { Keys::kFire, "Fire", "火焰", "ファイア", "Огонь", "Fuego" },
        { Keys::kOcean, "Ocean", "海洋", "オーシャン", "Океан", "Océano" },
        { Keys::kGalaxy, "Galaxy", "星河", "ギャラクシー", "Галактика", "Galaxia" },
        { Keys::kCherryBlossom, "Cherry Blossom", "樱花", "桜", "Сакура", "Flor de cerezo" },
        { Keys::kMatrix, "Matrix", "矩阵", "マトリックス", "Матрица", "Matriz" },

        { Keys::kMouseCursorStyle, "Mouse Cursor Style", "鼠标指针样式", "マウスカーソルスタイル", "Стиль указателя мыши", "Estilo del cursor" },
        { Keys::kCursorStyleSystem, "System", "系统", "システム", "Система", "Sistema" },
        { Keys::kCursorStyleAdwaita, "Adwaita", "Adwaita", "Adwaita", "Adwaita", "Adwaita" },
        { Keys::kCursorStyleCapitaine, "Capitaine", "Capitaine", "Capitaine", "Capitaine", "Capitaine" },
        { Keys::kCursorStyleBreeze, "Breeze", "Breeze", "Breeze", "Breeze", "Breeze" },
        
        { Keys::kAudio, "Audio", "音频", "オーディオ", "Аудио", "Audio" },
        { Keys::kAudioDeviceType, "Browse Device Type", "浏览设备类型", "参照するデバイスの種類", "Тип просматриваемого устройства", "Tipo de dispositivo para explorar" },
        { Keys::kAudioOutput, "Output", "输出", "出力", "Выход", "Salida" },
        { Keys::kAudioSelectDevice, "Select a device", "请选择设备", "デバイスを選択", "Выберите устройство", "Seleccionar dispositivo" },
        { Keys::kAudioSampleRate, "Sample Rate", "采样率", "サンプルレート", "Частота дискретизации", "Frecuencia de muestreo" },
        { Keys::kAudioBufferSize, "Buffer Size", "缓冲区大小", "バッファサイズ", "Размер буфера", "Tamaño del búfer" },
        { Keys::kAudioBufferFormat, "{0} samples ({1} ms)", "{0} 采样（{1} 毫秒）", "{0} サンプル（{1} ミリ秒）", "{0} сэмплов ({1} мс)", "{0} muestras ({1} ms)" },
        { Keys::kAudioTest, "Test", "测试", "テスト", "Тест", "Probar" },
        { Keys::kAudioNoDevice, "No Device", "无设备", "デバイスなし", "Нет устройства", "Sin dispositivo" },
        { Keys::kAudioActiveOutputChannels, "Active Output Channels", "活动输出通道", "アクティブ出力チャンネル", "Активные выходные каналы", "Canales de salida activos" },
        { Keys::kAudioNoOutputChannels, "No output channels available", "无可用输出通道", "利用可能な出力チャンネルがありません", "Нет доступных выходных каналов", "No hay canales de salida disponibles" },
        { Keys::kAudioChannel, "Channel {0}", "通道 {0}", "チャンネル {0}", "Канал {0}", "Canal {0}" },
        { Keys::kAudioDeviceError, "Audio device error", "音频设备错误", "オーディオデバイスエラー", "Ошибка аудиоустройства", "Error del dispositivo de audio" },
        { Keys::kAudioDeviceSwitchFailed, "Failed to switch audio device", "音频设备切换失败", "オーディオデバイスの切り替えに失敗しました", "Не удалось переключить аудиоустройство", "Error al cambiar el dispositivo de audio" },
        { Keys::kAudioDeviceRestoreWarning, "ASIO sample rate restore failed; the switch continued.", "ASIO 采样率恢复失败，已继续切换。", "ASIO のサンプルレート復元に失敗しました。切り替えは続行しました。", "Не удалось восстановить частоту ASIO; переключение продолжено.", "No se pudo restaurar la frecuencia de ASIO; el cambio continuó." },
        { Keys::kEditing, "Editing", "编辑", "編集", "Редактирование", "Edicion" },
        { Keys::kMouse, "Mouse", "鼠标", "マウス", "Мышь", "Ratón" },
        { Keys::kShortcuts, "Shortcuts", "快捷键", "ショートカット", "Сочетания клавиш", "Atajos de teclado" },
        { Keys::kShortcutGeneral, "General", "通用", "一般", "Общие", "General" },
        { Keys::kShortcutOpenTuneMode, "OpenTune Mode Shortcuts", "OpenTune 模式快捷键", "OpenTune モードのショートカット", "Сочетания OpenTune", "Atajos del modo OpenTune" },
        { Keys::kShortcutOpenDyneMode, "OpenDyne Mode Shortcuts", "OpenDyne 模式快捷键", "OpenDyne モードのショートカット", "Сочетания OpenDyne", "Atajos del modo OpenDyne" },
        { Keys::kLanguage, "Language", "语言", "言語", "Язык", "Idioma" },
        { Keys::kLanguageLabel, "Interface Language", "界面语言", "インターフェース言語", "Язык", "Idioma" },
        { Keys::kAudioEditingScheme, "Audio Editing Scheme", "音频编辑方案", "音声編集方式", "Схема аудиоредактирования", "Esquema de edicion de audio" },
        { Keys::kSchemeOpenTune, "OpenTune", "OpenTune", "OpenTune", "OpenTune", "OpenTune" },
        { Keys::kSchemeOpenDyne, "OpenDyne", "OpenDyne", "OpenDyne", "OpenDyne", "OpenDyne" },
        { Keys::kGridStyle, "Grid Style", "网格样式", "グリッドスタイル", "Стиль сетки", "Estilo de cuadricula" },
        { Keys::kGridStylePianoLanes, "Piano Lanes", "钢琴键槽", "ピアノレーン", "Клавиши пианино", "Teclas de piano" },
        { Keys::kGridStyleEqualSpacing, "Equal Spacing", "等距", "等間隔", "Равный интервал", "Espaciado igual" },
        { Keys::kWholeNoteMoveSnap, "Move Snap", "移动吸附", "移動スナップ", "Привязка при сдвиге", "Ajuste al mover" },
        { Keys::kWholeNoteMoveSnapScale, "Follow Global Scale", "跟随全局调式", "グローバルスケールに従う", "Следовать глобальной гамме", "Seguir escala global" },
        { Keys::kWholeNoteMoveSnapStandardPitch, "Snap to Semitones", "半音吸附", "半音スナップ", "По полутонам", "Por semitonos" },
        { Keys::kNoteTransposePreview, "Preview transposition while dragging notes", "拖动音符时试听移调", "音符ドラッグ時に移調を試聴", "Прослушивание транспонирования при перетаскивании нот", "Escuchar transposición al arrastrar notas" },
        { Keys::kAccessibilityMode, "Accessibility mode", "无障碍模式", "アクセシビリティモード", "Режим доступности", "Modo de accesibilidad" },
        { Keys::kAccessibilityModeHelp, "Enables screen reader announcements and keyboard note editing", "启用读屏播报和键盘音符编辑", "スクリーンリーダーの読み上げとキーボードでの音符編集を有効にします", "Включает озвучивание интерфейса и редактирование нот с клавиатуры", "Activa los anuncios del lector de pantalla y la edición de notas con el teclado" },
        
        { Keys::kHorizontalZoomSensitivity, "Horizontal Zoom Sensitivity", "水平缩放灵敏度", "水平ズーム感度", "Чувств. гориз. zoom", "Sensibilidad zoom horizontal" },
        { Keys::kVerticalZoomSensitivity, "Vertical Zoom Sensitivity", "垂直缩放灵敏度", "垂直ズーム感度", "Чувств. верт. zoom", "Sensibilidad zoom vertical" },
        { Keys::kScrollSpeed, "Scroll Speed", "滚动速度", "スクロール速度", "Скорость прокрутки", "Velocidad" },
        { Keys::kTuningHz, "Tuning Hz", "基准音高", "基準ピッチ", "Частота настройки", "Frecuencia de afinación" },
        { Keys::kResetToDefaults, "Reset to Defaults", "恢复默认设置", "デフォルトに戻す", "Сбросить", "Restablecer" },
        { Keys::kRenderingPriority, "Rendering Priority", "渲染优先级", "レンダリング優先度", "Приоритет рендеринга", "Prioridad de renderizado" },
        { Keys::kRendering, "Rendering", "渲染中", "レンダリング中", "Рендеринг", "Renderizando" },
        { Keys::kGpuFirst, "GPU First", "GPU 优先", "GPU 優先", "GPU приоритет", "GPU primero" },
        { Keys::kCpuFirst, "CPU First", "CPU 优先", "CPU 優先", "CPU приоритет", "CPU primero" },
        { Keys::kHybridMode, "Hybrid Mode: Small corrections use DSP, large corrections use vocoder", "混合模式:小修用dsp，大修用声码器", "ハイブリッドモード：小さな修正はDSP、大きな修正はボコーダー", "Гибридный режим: небольшие коррекции через DSP, большие через вокодер", "Modo híbrido: correcciones pequeñas con DSP, grandes con vocoder" },

        { Keys::kSetShortcut, "Set Shortcut", "设置快捷键", "ショートカットを設定", "Назначить сочетание", "Atajo" },
        { Keys::kPressNewKeyCombination, "Press a key, wheel, middle or side button", "按下按键、滚动滚轮或点击鼠标中键/侧键", "キー、ホイール、中央またはサイドボタンを操作してください", "Нажмите клавишу, прокрутите колесо или нажмите среднюю/боковую кнопку", "Pulse una tecla, la rueda o un botón central/lateral" },
        { Keys::kCurrent, "Current", "当前", "現在", "Текущий", "Actual" },
        { Keys::kCancel, "Cancel", "取消", "キャンセル", "Отмена", "Cancelar" },
        { Keys::kOK, "OK", "确定", "OK", "ОК", "Aceptar" },
        { Keys::kShortcutConflict, "Shortcut Conflict", "快捷键冲突", "ショートカットの競合", "Конфликт сочетаний", "Conflicto de atajo" },
        { Keys::kShortcutConflictMessage, "This shortcut is already assigned to \"{0}\".\n\nDo you want to reassign it?", "此快捷键已分配给\"{0}\"。\n\n是否重新分配？", "このショートカットは既に「{0}」に割り当てられています。\n\n再割り当てしますか？", "Это сочетание уже назначено для \"{0}\".\n\nПереназначить?", "Este atajo ya está asignado a \"{0}\".\n\n¿Reasignar?" },
        { Keys::kYes, "Yes", "是", "はい", "Да", "Sí" },
        { Keys::kNo, "No", "否", "いいえ", "Нет", "No" },
        { Keys::kResetAllToDefaults, "Reset All to Defaults", "全部恢复默认", "すべてデフォルトに戻す", "Сбросить все", "Restablecer todo" },
        
        { Keys::kShortcutCaptureClickHint, "Click here, then use a key or mouse input", "点击此处后按下按键或使用鼠标输入", "ここをクリックしてキーまたはマウスを操作してください", "Нажмите здесь, затем используйте клавишу или мышь", "Haga clic aquí y use una tecla o el ratón" },
        { Keys::kShortcutCapturePressKey, "Press a key, wheel, middle or side button...", "请按下按键、滚动滚轮或点击鼠标中键/侧键...", "キー、ホイール、中央またはサイドボタンを操作してください...", "Нажмите клавишу, прокрутите колесо или нажмите среднюю/боковую кнопку...", "Pulse una tecla, la rueda o un botón central/lateral..." },
        { Keys::kShortcutCaptureCancelHint, "Click Cancel to abort", "点击取消按钮取消", "キャンセルをクリックして中止", "Нажмите Отмена для отмены", "Pulse Cancelar para abortar" },
        { Keys::kDiagnosticLogTail, "(Only the last 256 KiB are retained)", "(仅保留最后 256 KiB)", "(最後の 256 KiB のみ保持)", "(Сохранены только последние 256 КиБ)", "(Solo se conservan los últimos 256 KiB)" },

        { Keys::kPlayPause, "Play/Pause", "播放/暂停", "再生/一時停止", "Старт/Пауза", "Play/Pausa" },
        { Keys::kStop, "Stop", "停止", "停止", "Стоп", "Detener" },
        { Keys::kPlayFromStart, "Play from Start", "从上次起始位置播放", "最初から再生", "Играть сначала", "Reprod. inicio" },
        { Keys::kCut, "Cut", "剪切", "切り取り", "Вырезать", "Cortar" },
        { Keys::kCopy, "Copy", "复制", "コピー", "Копия", "Copiar" },
        { Keys::kPaste, "Paste", "粘贴", "貼り付け", "Вставить", "Pegar" },
        { Keys::kSelectAll, "Select All", "全选", "すべて選択", "Выбрать всё", "Selec. todo" },
        { Keys::kDelete, "Delete", "删除", "削除", "Удалить", "Eliminar" },
        { Keys::kSplitClip, "Split Clip", "拆分片段", "クリップを分割", "Разрезать клип", "Dividir clip" },
        { Keys::kMergeClips, "Merge Clips", "合并片段", "クリップを結合", "Объединить клипы", "Unir clips" },
        { Keys::kDuplicateClip, "Duplicate Clip", "原地复制", "クリップを複製", "Дублировать клип", "Duplicar clip" },
        { Keys::kNudgeLeft, "Nudge Left", "左移", "左に微調整", "Сдвинуть влево", "Desplazar izq." },
        { Keys::kNudgeRight, "Nudge Right", "右移", "右に微調整", "Сдвинуть вправо", "Desplazar der." },
        { Keys::kToggleSnap, "Toggle Snap", "切换吸附", "スナップ切替", "Перекл. привязку", "Activar ajuste" },
        { Keys::kScrollHorizontalLeft, "Horizontal Scroll Left", "水平左滚", "水平左スクロール", "Горизонтальная прокрутка влево", "Desplazamiento horizontal izquierda" },
        { Keys::kScrollHorizontalRight, "Horizontal Scroll Right", "水平右滚", "水平右スクロール", "Горизонтальная прокрутка вправо", "Desplazamiento horizontal derecha" },
        { Keys::kZoomHorizontalIn, "Horizontal Zoom In", "水平放大", "水平ズームイン", "Увеличить по горизонтали", "Ampliar horizontalmente" },
        { Keys::kZoomHorizontalOut, "Horizontal Zoom Out", "水平缩小", "水平ズームアウト", "Уменьшить по горизонтали", "Reducir horizontalmente" },
        { Keys::kZoomVerticalIn, "Vertical Zoom In", "垂直放大", "垂直ズームイン", "Увеличить по вертикали", "Ampliar verticalmente" },
        { Keys::kZoomVerticalOut, "Vertical Zoom Out", "垂直缩小", "垂直ズームアウト", "Уменьшить по вертикали", "Reducir verticalmente" },
        { Keys::kHorizontalZoom, "Horizontal Zoom", "水平缩放", "水平ズーム", "Масштаб по горизонтали", "Zoom horizontal" },
        { Keys::kVerticalZoom, "Vertical Zoom", "垂直缩放", "垂直ズーム", "Масштаб по вертикали", "Zoom vertical" },
        { Keys::kFitSelectedNotes, "Fit Selected Notes", "缩放至所选音符", "選択したノートに合わせる", "По выбранным нотам", "Ajustar a notas seleccionadas" },
        { Keys::kFitAllNotes, "Fit All Notes", "缩放至全部音符", "すべてのノートに合わせる", "По всем нотам", "Ajustar a todas las notas" },
        { Keys::kToolDrawNote, "Tool: Draw Note", "工具：绘制音符", "ツール：ノート描画", "Инструмент: рисование нот", "Herram: dibujar nota" },
        { Keys::kToolSelect, "Tool: Select", "工具：选择", "ツール：選択", "Инструмент: выбор", "Herram: seleccionar" },
        { Keys::kToolLineAnchor, "Tool: Line Anchor", "工具：锚点", "ツール：ラインアンカー", "Инструмент: якорь", "Herram: ancla línea" },
        { Keys::kToolHandDraw, "Tool: Hand Draw", "工具：手绘", "ツール：手描き", "Инструмент: рисование", "Herram: mano alzada" },
        { Keys::kToolAutoTune, "Tool: AutoTune", "工具：自动校正", "ツール：オートチューン", "Инструмент: автотюн", "Herram: autoajuste" },
        { Keys::kToolTimeTool, "Tool: Time", "工具：时间", "ツール：タイム", "Инструмент: время", "Herram: tiempo" },
        { Keys::kCancelSelection, "Cancel Selection", "取消选择", "選択解除", "Отменить выбор", "Cancelar selección" },
        { Keys::kToolODSelect, "Select", "选择", "選択", "выбор", "seleccionar" },
        { Keys::kToolODPitch, "Pitch", "音高", "ピッチ", "тон", "tono" },
        { Keys::kToolODPitchModulation, "Pitch Modulation", "音高调制", "ピッチ変調", "модуляция тона", "modulación tono" },
        { Keys::kToolODPitchDrift, "Pitch Drift", "音高漂移", "ピッチドリフト", "дрифт тона", "deriva tono" },
        { Keys::kToolODVolumeEnvelope, "Volume Envelope", "音量包络", "ボリュームエンベロープ", "огибающая громкости", "envol. volumen" },
        { Keys::kToolODScissors, "Scissors", "剪刀", "ハサミ", "ножницы", "tijeras" },
        { Keys::kToolEq, "Tool: EQ", "工具：均衡器", "ツール：イコライザー", "Инструмент: эквалайзер", "Herram: ecualizador" },
        
        { Keys::kPitchCorrection, "Pitch correction", "音高校正", "ピッチ補正", "Коррекция тона", "Corrección de tono" },
        { Keys::kRetuneSpeed, "Retune Speed", "校正速度", "チューン速度", "Скорость коррекции", "Vel. afinación" },
        { Keys::kVibratoDepth, "Vib. Depth", "颤音深度", "ビブラート深さ", "Глуб. вибрато", "Prof. vibrato" },
        { Keys::kVibratoRate, "Vib. Rate", "颤音速率", "ビブラート速度", "Скор. вибрато", "Tasa vibrato" },
        { Keys::kNoteSplit, "Note Split", "音符分割", "ノート分割", "Разд. нот", "Div. notas" },
        { Keys::kTools, "Tools", "工具", "ツール", "Инструменты", "Herram." },
        { Keys::kAuto, "Auto", "自动", "オート", "Авто", "Auto" },
        { Keys::kSelect, "Select", "选择", "選択", "Выбор", "Selec." },
        { Keys::kDrawNotes, "Draw notes", "绘制音符", "ノートを描画", "Рисовать ноты", "Dib. notas" },
        { Keys::kLineAnchor, "Line anchor", "锚点", "ラインアンカー", "Якорь", "Ancla línea" },
        { Keys::kHandDraw, "Hand draw pitch", "手绘音高", "手描きピッチ", "Рисование высоты", "Dib. tono" },
        
        { Keys::kPlay, "Play", "播放", "再生", "Старт", "Reprod." },
        { Keys::kPause, "Pause", "暂停", "一時停止", "Пауза", "Pausar" },
        { Keys::kLoop, "Loop", "循环", "ループ", "Цикл", "Bucle" },
        { Keys::kTapTempo, "Tap Tempo", "敲击节拍", "タップテンポ", "Тап темп", "Tap tempo" },
        { Keys::kRecord, "Record", "读取音频", "読み込み", "Загрузить", "Cargar" },
        { Keys::kTrackView, "Track View", "轨道视图", "トラックビュー", "Вид дорожки", "Vista pista" },
        { Keys::kPianoRollView, "Piano Roll View", "钢琴卷帘视图", "ピアノロールビュー", "Вид пиано-ролла", "Vista piano" },
        
        { Keys::kTracks, "Tracks", "轨道", "トラック", "Дорожки", "Pistas" },
        { Keys::kProps, "Props", "属性", "プロパティ", "Свойства", "Propiedades" },
        { Keys::kScale, "Scale", "调式", "スケール", "Гамма", "Escala" },
        { Keys::kRootNote, "Root", "根音", "ルート", "Тоника", "Raíz" },
        { Keys::kScrollContinuous, "Cont", "连续", "連続", "Непрерывно", "Continuo" },
        { Keys::kScrollPage, "Page", "分页", "ページ", "Страница", "Página" },
        { Keys::kTime, "Time", "时间", "時間", "Время", "Tiempo" },
        { Keys::kNoSnap, "No Snap", "不吸附", "スナップなし", "Без привязки", "Sin ajuste" },
        { Keys::kChromatic, "Chromatic", "半音阶", "クロマチック", "Хроматический", "Cromático" },
        { Keys::kKeyScale, "Key Scale", "调式音阶", "キースケール", "Гамма тональности", "Escala tonal" },
        { Keys::kUntitled, "Untitled", "未命名", "無題", "Без названия", "Sin título" },
        { Keys::kTrackPrefix, "Track ", "轨道 ", "トラック ", "Дорожка ", "Pista " },
        { Keys::kClip, "Clip", "片段", "クリップ", "Клип", "Clip" },
        { Keys::kImportAudioDialog, "Import Audio", "导入音频", "オーディオをインポート", "Импорт аудио", "Importar audio" },
        { Keys::kOpenProjectDialog, "Open Project", "打开工程", "プロジェクトを開く", "Открыть проект", "Abrir proyecto" },
        { Keys::kAutoDialog, "AUTO", "AUTO", "AUTO", "AUTO", "AUTO" },
        { Keys::kAudioImportInProgress, "Audio import is already in progress. Please try again later.", "音频导入正在进行中，请稍后再试。", "オーディオのインポートは既に進行中です。後でもう一度お試しください。", "Импорт аудио уже выполняется. Повторите попытку позже.", "La importación de audio ya está en curso. Inténtalo de nuevo más tarde." },
        { Keys::kUnsupportedFileType, "Unsupported file type.\nSupported extensions: {0}", "不支持的文件类型。\n支持的扩展名：{0}", "サポートされていないファイル形式です。\n対応する拡張子：{0}", "Неподдерживаемый тип файла.\nПоддерживаемые расширения: {0}", "Tipo de archivo no compatible.\nExtensiones compatibles: {0}" },
        { Keys::kMultipleFilesDetected, "Multiple files detected. Only the first file will be imported.", "检测到多个文件。只会导入第一个文件。", "複数のファイルが検出されました。最初のファイルのみインポートされます。", "Обнаружено несколько файлов. Будет импортирован только первый файл.", "Se detectaron varios archivos. Solo se importará el primero." },
        { Keys::kNoAvailableTracksAfterCurrent, "There are no available tracks after the current track.", "当前轨道之后没有可用轨道。", "現在のトラック以降に使用できるトラックがありません。", "После текущей дорожки нет доступных дорожек.", "No hay pistas disponibles después de la pista actual." },
        { Keys::kImportCountTrimmed, "Only {0} tracks are available after the current track. Extra files were not queued.", "当前轨道之后只有 {0} 条可用轨道，多余文件未加入队列。", "現在のトラック以降で使用できるトラックは {0} 個だけです。余分なファイルはキューに追加されませんでした。", "После текущей дорожки доступно только {0} дорожек. Лишние файлы не добавлены в очередь.", "Solo hay {0} pistas disponibles después de la pista actual. Los archivos adicionales no se añadieron a la cola." },
        { Keys::kAudioImportPreprocessingFailed, "Audio import preprocessing failed. Please try again.", "音频导入预处理失败，请重试。", "オーディオのインポート前処理に失敗しました。もう一度お試しください。", "Не удалось выполнить предварительную обработку импорта аудио. Повторите попытку.", "Falló el preprocesamiento de la importación de audio. Inténtalo de nuevo." },
        { Keys::kAudioImportCommitFailed, "Audio import commit failed. Please try again.", "音频导入提交失败，请重试。", "オーディオのインポートの確定に失敗しました。もう一度お試しください。", "Не удалось завершить импорт аудио. Повторите попытку.", "Falló la confirmación de la importación de audio. Inténtalo de nuevo." },
        { Keys::kImportCountTrimmedTitle, "Import Count Trimmed", "导入数量已截断", "インポート数を調整しました", "Количество импорта ограничено", "Cantidad de importación ajustada" },
        { Keys::kExportInProgress, "An export task is already in progress. Please try again later.", "导出任务正在进行中，请稍后再试。", "エクスポートタスクは既に進行中です。後でもう一度お試しください。", "Задача экспорта уже выполняется. Повторите попытку позже.", "Ya hay una tarea de exportación en curso. Inténtalo de nuevo más tarde." },
        { Keys::kNoAudioClipSelected, "No audio clip is selected. Select a clip on the track first.", "未选择音频片段。请先在轨道上选择一个片段。", "オーディオクリップが選択されていません。まずトラック上のクリップを選択してください。", "Аудиоклип не выбран. Сначала выберите клип на дорожке.", "No hay ningún clip de audio seleccionado. Primero selecciona un clip en la pista." },
        { Keys::kSelectedPlacement, "Selected Placement (Track {0}, Clip {1})", "已选片段（轨道 {0}，片段 {1}）", "選択中の配置（トラック {0}、クリップ {1}）", "Выбранное размещение (дорожка {0}, клип {1})", "Ubicación seleccionada (pista {0}, clip {1})" },
        { Keys::kTrackTarget, "Track {0}", "轨道 {0}", "トラック {0}", "Дорожка {0}", "Pista {0}" },
        { Keys::kBusMasterMix, "Bus (Master Mix)", "总线（主混音）", "バス（マスターミックス）", "Шина (мастер-микс)", "Bus (mezcla maestra)" },
        { Keys::kHelpFileNotFound, "Help file not found: {0}", "找不到帮助文件：{0}", "ヘルプファイルが見つかりません：{0}", "Файл справки не найден: {0}", "No se encontró el archivo de ayuda: {0}" },
        { Keys::kHostManagedActionPrefix, "In VST3 mode this action is managed by your DAW.\n\n", "在 VST3 模式下，此操作由您的 DAW 管理。\n\n", "VST3モードでは、この操作はDAWによって管理されます。\n\n", "В режиме VST3 это действие управляется вашей DAW.\n\n", "En modo VST3, esta acción la gestiona tu DAW.\n\n" },
        { Keys::kVst3ImportAudio, "Please import audio from your DAW in VST3 mode.", "在 VST3 模式下，请从 DAW 导入音频。", "VST3モードではDAWからオーディオをインポートしてください。", "В режиме VST3 импортируйте аудио из DAW.", "Importa audio desde tu DAW en modo VST3." },
        { Keys::kVst3ExportAudio, "Please render/export from your DAW in VST3 mode.", "在 VST3 模式下，请从 DAW 渲染/导出。", "VST3モードではDAWからレンダー/エクスポートしてください。", "В режиме VST3 выполняйте рендеринг/экспорт из DAW.", "Renderiza/exporta desde tu DAW en modo VST3." },
        { Keys::kProjectFileManagementStandalone, "Project file management is handled in the Standalone version.", "工程文件管理由 Standalone 版本处理。", "プロジェクトファイルの管理はスタンドアロン版で行います。", "Управление файлами проектов выполняется в версии Standalone.", "La gestión de archivos de proyecto se realiza en la versión Standalone." },
        { Keys::kOpenRecentProject, "Open Recent Project", "打开最近工程", "最近のプロジェクトを開く", "Открыть недавний проект", "Abrir proyecto reciente" },
        { Keys::kHelpDialog, "Help", "帮助", "ヘルプ", "Справка", "Ayuda" },
        { Keys::kVst3Help, "Open the host DAW plugin help/manual entry for VST3 usage guidance.", "请打开宿主 DAW 的插件帮助/手册条目，查看 VST3 使用指南。", "VST3の使用方法については、ホストDAWのプラグインヘルプ/マニュアルを開いてください。", "Откройте справку/руководство плагина в DAW, чтобы узнать об использовании VST3.", "Abre la ayuda o el manual del plugin en tu DAW para consultar las instrucciones de uso de VST3." },
        { Keys::kVst3ReadAudioNotReady, "This VST3 instance is not ready for audio capture or ARA reading.", "此 VST3 实例尚未准备好进行音频捕获或 ARA 读取。", "このVST3インスタンスはオーディオキャプチャまたはARA読み込みの準備ができていません。", "Этот экземпляр VST3 не готов к захвату аудио или чтению ARA.", "Esta instancia VST3 no está lista para capturar audio ni leer ARA." },
        { Keys::kVst3ReadAudioSelectionNotReady, "The selected item is not ready. Please re-select and try again.", "所选项目尚未准备好。请重新选择后再试。", "選択した項目の準備ができていません。もう一度選択してお試しください。", "Выбранный объект не готов. Выберите его снова и повторите попытку.", "El elemento seleccionado no está listo. Vuelve a seleccionarlo e inténtalo de nuevo." },
        { Keys::kVst3ReadAudioRegionsFailed, "Audio regions could not be processed.", "无法处理音频区域。", "オーディオリージョンを処理できませんでした。", "Не удалось обработать аудиорегионы.", "No se pudieron procesar las regiones de audio." },
        { Keys::kAutoNeedsActiveAra, "AUTO needs an active ARA audio modification.", "AUTO 需要活动的 ARA 音频修改。", "AUTOにはアクティブなARAオーディオモディフィケーションが必要です。", "Для AUTO требуется активная аудиомодификация ARA.", "AUTO necesita una modificación de audio ARA activa." },
        { Keys::kOriginalF0, "Original Pitch", "原始音高", "元のピッチ", "Исходная высота тона", "Tono original" },
        { Keys::kOriginalF0Extracting, "Original Pitch is being extracted. Please retry in a moment.", "正在提取原始音高，请稍后重试。", "元のピッチを抽出中です。しばらくしてからもう一度お試しください。", "Выполняется извлечение исходной высоты тона. Повторите попытку через некоторое время.", "Se está extrayendo el tono original. Inténtalo de nuevo en un momento." },
        { Keys::kOriginalF0ExtractionFailed, "Original Pitch extraction failed for this clip. Re-import the audio to regenerate the original pitch.", "此片段的原始音高提取失败。请重新导入音频以重新生成原始音高。", "このクリップの元のピッチの抽出に失敗しました。元のピッチを再生成するにはオーディオを再インポートしてください。", "Не удалось извлечь исходную высоту тона для этого клипа. Импортируйте аудио заново, чтобы восстановить исходную высоту тона.", "Falló la extracción del tono original para este clip. Vuelve a importar el audio para regenerar el tono original." },
        { Keys::kOriginalF0FailureTitle, "Original Pitch Analysis Failed", "原始音高分析失败", "元のピッチの解析に失敗しました", "Не удалось проанализировать исходную высоту тона", "Falló el análisis del tono original" },
        { Keys::kOriginalF0FailureDetail, "Analysis failed for content {0} in domain {1}.\nReason: {2}", "内容 {0}（域 {1}）的分析失败。\n原因：{2}", "ドメイン {1} のコンテンツ {0} の解析に失敗しました。\n理由：{2}", "Не удалось проанализировать объект {0} в домене {1}.\nПричина: {2}", "Falló el análisis del contenido {0} en el dominio {1}.\nMotivo: {2}" },
        { Keys::kOriginalF0FailureReasonUnavailable, "Failure reason is unavailable.", "失败原因不可用。", "失敗理由を取得できません。", "Причина ошибки недоступна.", "El motivo del fallo no está disponible." },
        { Keys::kOriginalF0NotReadyForClip, "Original Pitch is not ready for this clip.", "此片段的原始音高尚未就绪。", "このクリップの元のピッチはまだ準備できていません。", "Исходная высота тона для этого клипа не готова.", "El tono original no está listo para este clip." },
        { Keys::kAutoQueued, "AUTO has been queued.", "AUTO 已加入队列。", "AUTOをキューに追加しました。", "AUTO добавлен в очередь.", "AUTO se ha añadido a la cola." },
        { Keys::kAutoNeedsPitchCurve, "AUTO needs an active pitch curve. Run audio analysis first.", "AUTO 需要活动的音高曲线。请先运行音频分析。", "AUTOにはアクティブなピッチカーブが必要です。先にオーディオ解析を実行してください。", "Для AUTO нужна активная кривая высоты тона. Сначала выполните анализ аудио.", "AUTO necesita una curva de tono activa. Primero ejecuta el análisis de audio." },
        { Keys::kAutoNoContentCommands, "AUTO cannot run because content edit commands are not attached.", "AUTO 无法运行，因为尚未连接内容编辑命令。", "コンテンツ編集コマンドが接続されていないため、AUTOを実行できません。", "AUTO не может работать: команды редактирования содержимого не подключены.", "AUTO no puede ejecutarse porque los comandos de edición de contenido no están conectados." },
        { Keys::kAutoNeedsEditableClip, "AUTO needs an active editable clip.", "AUTO 需要活动的可编辑片段。", "AUTOにはアクティブな編集可能クリップが必要です。", "Для AUTO нужен активный редактируемый клип.", "AUTO necesita un clip editable activo." },
        { Keys::kAutoCannotReadContentSnapshot, "AUTO cannot read the editable content snapshot.", "AUTO 无法读取可编辑内容快照。", "AUTOは編集可能なコンテンツスナップショットを読み込めません。", "AUTO не может прочитать снимок редактируемого содержимого.", "AUTO no puede leer la instantánea del contenido editable." },
        { Keys::kAutoOriginalF0NotReady, "AUTO needs the original pitch to be ready for this clip.", "AUTO 需要此片段的原始音高就绪。", "AUTOにはこのクリップの元のピッチの準備完了が必要です。", "Для AUTO необходимо, чтобы исходная высота тона этого клипа была готова.", "AUTO necesita que el tono original esté listo para este clip." },
        { Keys::kAutoCannotReadCurveSnapshot, "AUTO cannot read the current pitch-curve snapshot.", "AUTO 无法读取当前音高曲线快照。", "AUTOは現在のピッチカーブスナップショットを読み込めません。", "AUTO не может прочитать текущий снимок кривой высоты тона.", "AUTO no puede leer la instantánea actual de la curva de tono." },
        { Keys::kAutoNeedsOriginalF0, "AUTO needs non-empty original pitch data.", "AUTO 需要非空的原始音高数据。", "AUTOには空でない元のピッチデータが必要です。", "Для AUTO нужны непустые данные исходной высоты тона.", "AUTO necesita datos de tono original no vacíos." },
        { Keys::kAutoCannotMapF0Timeline, "AUTO cannot map this clip to an F0 timeline.", "AUTO 无法将此片段映射到 F0 时间线。", "AUTOはこのクリップをF0タイムラインにマッピングできません。", "AUTO не может сопоставить этот клип с временной шкалой F0.", "AUTO no puede asignar este clip a una línea de tiempo F0." },
        { Keys::kAutoNeedsSelection, "AUTO needs a selected note, F0 range, or selection area.", "AUTO 需要选中的音符、F0 范围或选区。", "AUTOには選択したノート、F0範囲、または選択領域が必要です。", "Для AUTO нужна выбранная нота, диапазон F0 или область выделения.", "AUTO necesita una nota, un rango F0 o un área seleccionada." },
        { Keys::kAutoTargetRangeEmpty, "AUTO target range is empty.", "AUTO 目标范围为空。", "AUTOの対象範囲が空です。", "Целевой диапазон AUTO пуст.", "El rango objetivo de AUTO está vacío." },
        { Keys::kAutoCouldNotApply, "AUTO could not be applied.", "无法应用 AUTO。", "AUTOを適用できませんでした。", "Не удалось применить AUTO.", "No se pudo aplicar AUTO." },
        
        { Keys::kClose, "Close", "关闭", "閉じる", "Закрыть", "Cerrar" },
        { Keys::kHelp, "Help...", "帮助...", "ヘルプ...", "Справка...", "Ayuda..." },
        { Keys::kOnboarding, "Onboarding...", "上手引导...", "オンボーディング...", "Введение...", "Introducción..." },
        { Keys::kReplayOnboarding, "Replay onboarding", "重新进入上手引导", "オンボーディングを再表示", "Повторить обучение", "Repetir introducción" },
        { Keys::kAbout, "About OpenTune", "关于", "OpenTune について", "О программе", "Acerca de OpenTune" },
        { Keys::kUserGuide, "User Guide...", "用户手册...", "ユーザーガイド...", "Руководство пользователя...", "Manual de usuario..." },
        
        { Keys::kMouseSelectTool, "Mouse Select Tool", "鼠标选择工具", "マウス選択ツール", "Инструмент выбора", "Herram. selec." },
        { Keys::kDrawNoteTool, "Draw Note Tool", "绘制音符工具", "ノート描画ツール", "Рисование нот", "Herram. dibujo" },
        { Keys::kLineAnchorTool, "Line Anchor Tool", "锚点工具", "ラインアンカーツール", "Инструмент якоря", "Herram. ancla" },
        { Keys::kHandDrawTool, "Hand Draw Tool", "手绘工具", "手描きツール", "Рисование", "Herram. libre" },

        { Keys::kTooltipPlay, "Play", "播放", "再生", "Воспроизведение", "Reproducir" },
        { Keys::kTooltipPause, "Pause", "暂停", "一時停止", "Пауза", "Pausar" },
        { Keys::kTooltipStop, "Stop", "停止", "停止", "Стоп", "Detener" },
        { Keys::kTooltipLoop, "Loop", "循环", "ループ", "Цикл", "Bucle" },
        { Keys::kTooltipRecord, "Read Audio", "读取音频", "オーディオ読み込み", "Загрузить аудио", "Leer audio" },
        { Keys::kTooltipTrackView, "Track View", "轨道视图", "トラックビュー", "Вид дорожек", "Vista de pistas" },
        { Keys::kTooltipPianoRollView, "Piano Roll View", "钢琴卷帘视图", "ピアノロールビュー", "Пианоролл", "Vista piano roll" },
        { Keys::kTooltipTapTempo, "Tap Tempo", "敲击节拍", "タップテンポ", "Тап-темп", "Tap tempo" },
        { Keys::kTooltipFile, "File Menu", "文件菜单", "ファイルメニュー", "Меню Файл", "Menú Archivo" },
        { Keys::kTooltipEdit, "Edit Menu", "编辑菜单", "編集メニュー", "Меню Правка", "Menú Editar" },
        { Keys::kTooltipView, "View Menu", "视图菜单", "表示メニュー", "Меню Вид", "Menú Ver" },
        { Keys::kTooltipAutoTune, "Auto Correction", "自动校正", "オート補正", "Автокоррекция", "Corrección auto" },
        { Keys::kTooltipSelect, "Selection Tool", "选择工具", "選択ツール", "Инструмент выбора", "Herramienta de selección" },
        { Keys::kTooltipDrawNote, "Draw Note", "绘制音符", "ノート描画", "Рисование нот", "Dibujar nota" },
        { Keys::kTooltipLineAnchor, "Line Anchor", "锚点工具", "ラインアンカー", "Линейный якорь", "Ancla de línea" },
        { Keys::kTooltipHandDraw, "Hand Draw Pitch", "手绘音高", "手描きピッチ", "Рисование тона", "Dibujar tono" },
        { Keys::kTooltipEraser, "Eraser - Remove notes and pitch", "橡皮擦 - 擦除音符和音高", "消しゴム - ノートとピッチを消去", "Ластик - удалить ноты и тон", "Borrador - eliminar notas y tono" },
        { Keys::kTooltipTimeTool, "Time Tool - Drag handles to retime audio", "时间工具 - 拖动手柄重定时", "タイムツール - ハンドルで時間調整", "Инструмент времени - перетягивайте маркеры", "Herramienta de tiempo - Arrastra anclajes" },
        { Keys::kTooltipTrackPanel, "Track Panel", "轨道面板", "トラックパネル", "Панель дорожек", "Panel de pistas" },
        { Keys::kTooltipParameterPanel, "Parameter Panel", "参数面板", "パラメータパネル", "Панель параметров", "Panel de parámetros" },
        { Keys::kTooltipBpm, "Tempo (BPM)", "节拍速度 (BPM)", "テンポ (BPM)", "Темп (BPM)", "Tempo (BPM)" },
        { Keys::kTooltipTimeline, "Playback Time", "播放时间", "再生時間", "Время воспроизведения", "Tiempo de reproducción" },
        { Keys::kTooltipTimeUnit, "Toggle Time/Bars Display", "切换时间/小节显示", "時間/小節表示切替", "Переключить время/такты", "Alternar tiempo/compases" },
        { Keys::kTooltipScrollMode, "Scroll Mode - Toggle between Continuous and Page scroll", "滚动模式 - 切换连续/翻页滚动", "スクロールモード - 連続/ページ切替", "Режим прокрутки - непрерывная/постраничная", "Modo desplazamiento - Continuo/Página" },
        { Keys::kTooltipRetuneSpeed, "Retune Speed - Controls how fast pitch is corrected", "校正速度 - 控制音高校正的速度", "チューン速度 - ピッチ補正の速度を制御", "Скорость коррекции - насколько быстро корректируется тон", "Vel. afinación - Controla la rapidez de corrección" },
        { Keys::kTooltipVibratoDepth, "Vibrato Depth - Controls vibrato amplitude", "颤音深度 - 控制颤音幅度", "ビブラート深さ - ビブラートの振幅を制御", "Глубина вибрато - амплитуда вибрато", "Prof. vibrato - Controla la amplitud" },
        { Keys::kTooltipVibratoRate, "Vibrato Rate - Controls vibrato speed", "颤音速率 - 控制颤音频率", "ビブラート速度 - ビブラートの速さを制御", "Скорость вибрато - частота вибрато", "Tasa vibrato - Controla la velocidad" },
        { Keys::kTooltipNoteSplit, "Note Split - Threshold for splitting notes", "音符分割 - 控制音符分割阈值", "ノート分割 - ノート分割の閾値を制御", "Разделение нот - порог разделения", "Div. notas - Umbral de división" },
        { Keys::kTooltipPitchModulation, "Modulation - Vibrato Depth", "颤音深度调制", "モジュレーション - ビブラート深度", "Модуляция - глубина вибрато", "Modulación - profundidad de vibrato" },
        { Keys::kTooltipPitchDrift, "Drift - Pitch Drift Correction", "漂移修正", "ドリフト - ピッチドリフト補正", "Дрейф - коррекция дрейфа", "Deriva - corrección de deriva" },
        { Keys::kTooltipEqMaximize, "Expand EQ Editor", "展开EQ编辑器", "EQエディタを展開", "Развернуть редактор EQ", "Expandir editor EQ" },
        { Keys::kTooltipEqMinimize, "Collapse to Preview", "收起为预览", "プレビューに折りたたむ", "Свернуть в предпросмотр", "Colapsar a vista previa" },
        { Keys::kTooltipEqBypass, "Toggle EQ Bypass", "切换EQ旁通", "EQバイパス切替", "Переключить обход EQ", "Alternar bypass EQ" },
        { Keys::kTooltipEqRemove, "Remove EQ from Note", "删除音符的EQ处理", "ノートからEQを削除", "Удалить EQ из ноты", "Eliminar EQ de la nota" },
        { Keys::kTooltipEqClose, "Close EQ Editor", "关闭EQ编辑器", "EQエディタを閉じる", "Закрыть редактор EQ", "Cerrar editor EQ" },
        { Keys::kToolPitch, "Pitch", "音高", "ピッチ", "Высота тона", "Tono" },
        { Keys::kToolModulation, "Modulation", "调制", "モジュレーション", "Модуляция", "Modulación" },
        { Keys::kToolDrift, "Drift", "漂移", "ドリフト", "Дрейф", "Deriva" },
        { Keys::kToolVolumeEnvelope, "Volume Envelope", "音量包络", "ボリュームエンベロープ", "Огибающая громкости", "Sobre volumen" },
        { Keys::kToolScissors, "Scissors", "剪刀", "ハサミ", "Ножницы", "Tijeras" },
        { "Choose your editing workflow", "Choose your editing workflow", "选择编辑工作流", "編集ワークフローを選択", "Выберите рабочий процесс редактирования", "Elige tu flujo de edición" },
        { "OpenTune edits notes; OpenDyne edits waveform blobs. The choice really switches the editor, and you can change it later in Options > Editing.", "OpenTune edits notes; OpenDyne edits waveform blobs. The choice really switches the editor, and you can change it later in Options > Editing.", "OpenTune 编辑音符；OpenDyne 编辑波形块。此选择会切换编辑器，之后可在“选项 > 编辑”中更改。", "OpenTuneはノートを編集し、OpenDyneは波形ブロブを編集します。この選択でエディターが実際に切り替わり、後から「オプション > 編集」で変更できます。", "OpenTune редактирует ноты, а OpenDyne — волновые блоки. Выбор действительно переключает редактор, и позже его можно изменить в разделе «Настройки > Редактирование».", "OpenTune edita notas; OpenDyne edita bloques de forma de onda. La elección cambia realmente el editor y puedes cambiarla después en Opciones > Edición." },
        { "Not now", "Not now", "暂不选择", "今は選択しない", "Не сейчас", "Ahora no" },
        { "Previous", "Previous", "上一步", "前へ", "Назад", "Anterior" },
        { "Next", "Next", "下一步", "次へ", "Далее", "Siguiente" },
        { "Finish", "Finish", "完成", "完了", "Готово", "Finalizar" },
        { "Exit guide", "Exit guide", "退出指南", "ガイドを終了", "Выйти из руководства", "Salir de la guía" },
        { "File menu", "File menu", "文件菜单", "ファイルメニュー", "Меню «Файл»", "Menú Archivo" },
        { "Edit menu", "Edit menu", "编辑菜单", "編集メニュー", "Меню «Правка»", "Menú Editar" },
        { "View menu", "View menu", "视图菜单", "表示メニュー", "Меню «Вид»", "Menú Ver" },
        { "Audio entry", "Audio entry", "音频入口", "オーディオ入力", "Источник аудио", "Entrada de audio" },
        { "Track view", "Track view", "轨道视图", "トラックビュー", "Вид дорожки", "Vista de pista" },
        { "Piano roll", "Piano roll", "钢琴卷帘", "ピアノロール", "Пианоролл", "Piano roll" },
        { "Hand Draw", "Hand Draw", "手绘", "手描き", "Ручное рисование", "Dibujo a mano" },
        { "Vibrato Depth", "Vibrato Depth", "颤音深度", "ビブラートの深さ", "Глубина вибрато", "Profundidad del vibrato" },
        { "Vibrato Rate", "Vibrato Rate", "颤音速率", "ビブラートの速度", "Скорость вибрато", "Velocidad del vibrato" },
        { "AUTO / SNAP", "AUTO / SNAP", "自动 / 吸附", "AUTO / SNAP", "АВТО / ПРИВЯЗКА", "AUTO / AJUSTE" },
        { "Pitch Grid", "Pitch Grid", "音高网格", "ピッチグリッド", "Сетка высоты тона", "Cuadrícula de tono" },
        { "Overview", "Overview", "概览", "概要", "Обзор", "Vista general" },
        { "Audition", "Audition", "试听", "試聴", "Прослушивание", "Audición" },
        { "Help and options", "Help and options", "帮助和选项", "ヘルプとオプション", "Справка и настройки", "Ayuda y opciones" },
        { "Import audio, save projects and export from File.", "Import audio, save projects and export from File.", "从“文件”导入音频、保存工程并导出。", "「ファイル」からオーディオをインポートし、プロジェクトを保存・エクスポートします。", "Импортируйте аудио, сохраняйте проекты и экспортируйте их через меню «Файл».", "Importa audio, guarda proyectos y exporta desde Archivo." },
        { "In a plugin, do not import, save or export here; choose audio in the host.", "In a plugin, do not import, save or export here; choose audio in the host.", "在插件中不要在此导入、保存或导出；请在宿主中选择音频。", "プラグインではここからインポート、保存、エクスポートせず、ホストでオーディオを選択してください。", "В плагине не импортируйте, не сохраняйте и не экспортируйте здесь; выберите аудио в хосте.", "En un plugin, no importes, guardes ni exportes aquí; elige el audio en el host." },
        { "Edit contains the editing history and undo or redo actions.", "Edit contains the editing history and undo or redo actions.", "“编辑”包含编辑历史以及撤销和重做操作。", "「編集」には編集履歴と元に戻す・やり直す操作があります。", "В меню «Правка» находятся история редактирования, а также отмена и повтор действий.", "Editar contiene el historial de edición y las acciones de deshacer y rehacer." },
        { "View controls the visible editor and display settings.", "View controls the visible editor and display settings.", "“视图”控制可见的编辑器和显示设置。", "「表示」では表示するエディターと表示設定を操作します。", "Меню «Вид» управляет отображаемым редактором и настройками отображения.", "Ver controla el editor visible y los ajustes de visualización." },
        { "Import a file, or double-click a clip. The audio appears in the track view.", "Import a file, or double-click a clip. The audio appears in the track view.", "导入文件，或双击片段。音频会显示在轨道视图中。", "ファイルをインポートするか、クリップをダブルクリックします。オーディオがトラックビューに表示されます。", "Импортируйте файл или дважды щёлкните клип. Аудио появится в представлении дорожек.", "Importa un archivo o haz doble clic en un clip. El audio aparecerá en la vista de pista." },
        { "Track view shows imported audio clips. Double-click a clip to enter the piano roll editor.", "Track view shows imported audio clips. Double-click a clip to enter the piano roll editor.", "轨道视图显示导入的音频片段。双击片段进入钢琴卷帘编辑器。", "トラックビューにはインポートしたオーディオクリップが表示されます。クリップをダブルクリックするとピアノロールエディターに入ります。", "В представлении дорожек отображаются импортированные аудиоклипы. Дважды щёлкните клип, чтобы открыть редактор пиано-ролла.", "La vista de pista muestra los clips de audio importados. Haz doble clic en un clip para abrir el editor de piano roll." },
        { "Select a host region to read its audio. Playback remains controlled by the host.", "Select a host region to read its audio. Playback remains controlled by the host.", "选择宿主区域以读取其音频。播放仍由宿主控制。", "ホストのリージョンを選択してオーディオを読み込みます。再生は引き続きホストが制御します。", "Выберите область хоста, чтобы считать её аудио. Воспроизведение по-прежнему управляется хостом.", "Selecciona una región del host para leer su audio. La reproducción sigue controlada por el host." },
        { "Click Read Audio, start host playback, then click again to end capture.", "Click Read Audio, start host playback, then click again to end capture.", "点击“读取音频”，开始宿主播放，然后再次点击结束捕获。", "「オーディオを読み込み」をクリックし、ホストの再生を開始してから、もう一度クリックして取り込みを終了します。", "Нажмите «Загрузить аудио», запустите воспроизведение в хосте, затем нажмите ещё раз, чтобы завершить захват.", "Haz clic en Leer audio, inicia la reproducción del host y vuelve a hacer clic para terminar la captura." },
        { "Waveform blobs, pitch, curves and the time ruler are shown here. Empty content reads: Import or read audio first.", "After importing audio, enter the editor view; a pitch curve should be visible.", "在导入音频后进入编辑器视图，应有音高曲线可见。", "オーディオをインポートしてエディター表示にすると、ピッチカーブが見えるはずです。", "После импорта аудио в редакторе должна отображаться кривая высоты тона.", "Tras importar el audio, la curva de tono debería verse en el editor." },
        { "Keys, notes, pitch curves and the time ruler are shown here. Empty content reads: Import or read audio first.", "Keys, notes, pitch curves and the time ruler are shown here.", "此处显示琴键、音符、音高曲线和时间标尺。", "ここには鍵盤、ノート、ピッチカーブ、時間ルーラーが表示されます。", "Здесь отображаются клавиши, ноты, кривые высоты тона и шкала времени.", "Aquí se muestran las teclas, las notas, las curvas de tono y la regla de tiempo." },
        { "Select notes or waveform blobs before editing them.", "The Select tool supports single, multiple and marquee selection.", "选择工具，可以单选、多选和框选。", "選択ツールでは、単体選択、複数選択、範囲選択ができます。", "Инструмент выбора поддерживает одиночный, множественный и рамный выбор.", "La herramienta de selección admite selección única, múltiple y por recuadro." },
        { "Draw Note creates and edits note objects.", "Draw Note creates and edits note objects.", "“绘制音符”用于创建和编辑音符对象。", "「ノート描画」はノートオブジェクトを作成・編集します。", "«Рисование нот» создаёт и редактирует объекты нот.", "Dibujar nota crea y edita objetos de nota." },
        { "Line Anchor places points that shape the pitch curve.", "Line Anchor places points that shape the pitch curve.", "“锚点”用于放置塑造音高曲线的点。", "「ラインアンカー」はピッチカーブの形状を決める点を配置します。", "«Линейный якорь» размещает точки, формирующие кривую высоты тона.", "Ancla de línea coloca puntos que dan forma a la curva de tono." },
        { "Hand Draw directly edits the pitch curve.", "Hand Draw directly edits the pitch curve.", "“手绘”直接编辑音高曲线。", "「手描き」はピッチカーブを直接編集します。", "«Ручное рисование» напрямую редактирует кривую высоты тона.", "Dibujo a mano edita directamente la curva de tono." },
        { "Pitch edits the selected waveform blob's pitch.", "Pitch edits the selected waveform blob's pitch.", "“音高”编辑所选波形块的音高。", "「ピッチ」は選択した波形ブロブのピッチを編集します。", "«Высота тона» редактирует высоту выбранного волнового блока.", "Tono edita el tono del bloque de forma de onda seleccionado." },
        { "Modulation edits expressive pitch movement in a blob.", "Modulation edits expressive pitch movement in a blob.", "“调制”编辑波形块中的表现性音高变化。", "「モジュレーション」はブロブ内の表情豊かなピッチ変化を編集します。", "«Модуляция» редактирует выразительное движение высоты тона в блоке.", "Modulación edita el movimiento expresivo del tono en un bloque." },
        { "Drift corrects slower pitch movement in a blob.", "Drift corrects slower pitch movement in a blob.", "“漂移”修正波形块中较慢的音高变化。", "「ドリフト」はブロブ内のゆっくりしたピッチ変化を補正します。", "«Дрейф» корректирует медленное движение высоты тона в блоке.", "Deriva corrige el movimiento lento del tono en un bloque." },
        { "Volume Envelope changes level over time.", "Volume Envelope changes level over time.", "“音量包络”改变音量随时间的变化。", "「ボリュームエンベロープ」は時間経過に伴うレベルを変更します。", "«Огибающая громкости» изменяет уровень во времени.", "La envolvente de volumen cambia el nivel con el tiempo." },
        { "Scissors splits waveform blobs into editable parts.", "Scissors splits waveform blobs into editable parts.", "“剪刀”将波形块拆分为可编辑部分。", "「ハサミ」は波形ブロブを編集可能な部分に分割します。", "«Ножницы» разделяют волновые блоки на редактируемые части.", "Tijeras divide los bloques de forma de onda en partes editables." },
        { "Retune Speed controls how quickly note correction follows the target.", "Retune Speed controls how quickly note correction follows the target.", "“校正速度”控制音符校正跟随目标的速度。", "「チューン速度」はノート補正がターゲットに追従する速さを制御します。", "«Скорость коррекции» управляет скоростью следования коррекции нот за целью.", "La velocidad de afinación controla la rapidez con que la corrección de notas sigue al objetivo." },
        { "Vibrato Depth controls the amount of vibrato.", "Vibrato Depth controls the amount of vibrato.", "“颤音深度”控制颤音量。", "「ビブラートの深さ」はビブラートの量を制御します。", "«Глубина вибрато» управляет величиной вибрато.", "La profundidad del vibrato controla la cantidad de vibrato." },
        { "Vibrato Rate controls how quickly vibrato cycles.", "Vibrato Rate controls how quickly vibrato cycles.", "“颤音速率”控制颤音循环的速度。", "「ビブラートの速度」はビブラートの周期の速さを制御します。", "«Скорость вибрато» управляет скоростью циклов вибрато.", "La velocidad del vibrato controla la rapidez de sus ciclos." },
        { "AUTO applies the current note correction settings.", "AUTO applies the current note correction settings.", "“自动”应用当前音符校正设置。", "「AUTO」は現在のノート補正設定を適用します。", "«АВТО» применяет текущие настройки коррекции нот.", "AUTO aplica los ajustes actuales de corrección de notas." },
        { "SNAP constrains blob edits to the selected grid.", "SNAP constrains blob edits to the selected grid.", "“吸附”将波形块编辑限制到所选网格。", "「SNAP」はブロブの編集を選択したグリッドに制限します。", "«ПРИВЯЗКА» ограничивает редактирование блоков выбранной сеткой.", "AJUSTE limita la edición de bloques a la cuadrícula seleccionada." },
        { "Pitch Grid chooses how OpenDyne pitch edits snap.", "Pitch Grid chooses how OpenDyne pitch edits snap.", "“音高网格”选择 OpenDyne 音高编辑的吸附方式。", "「ピッチグリッド」はOpenDyneのピッチ編集のスナップ方法を選択します。", "«Сетка высоты тона» задаёт привязку при редактировании высоты тона в OpenDyne.", "Cuadrícula de tono elige cómo se ajustan las ediciones de tono de OpenDyne." },
        { "Transport shows the current root and scale; More contains additional scale choices.", "Scale shows the current root and scale; click the dropdown for more scale options.", "调式显示当前的根音和音阶，点击下拉查看更多调式选项。", "スケールには現在のルートとスケールが表示されます。ドロップダウンをクリックすると、さらに多くのスケール候補が表示されます。", "Гамма показывает текущую тонику и гамму; нажмите на раскрывающийся список, чтобы увидеть другие варианты гамм.", "La escala muestra la raíz y la escala actuales; haz clic en el desplegable para ver más opciones de escala." },
        { "Overview moves through the whole clip while keeping the current zoom.", "Overview moves through the whole clip while keeping the current zoom.", "“概览”在保持当前缩放的同时浏览整个片段。", "「概要」は現在のズームを保ったままクリップ全体を移動します。", "«Обзор» перемещается по всему клипу, сохраняя текущий масштаб.", "Vista general recorre todo el clip manteniendo el zoom actual." },
        { "Play, pause, stop and loop here.", "Play, pause, stop and loop here.", "在此播放、暂停、停止和循环。", "ここで再生、一時停止、停止、ループを操作します。", "Здесь можно воспроизводить, ставить на паузу, останавливать и зацикливать.", "Reproduce, pausa, detén y repite aquí." },
        { "Audition with the plugin host transport.", "Audition with the plugin host transport.", "使用插件宿主走带试听。", "プラグインホストのトランスポートで試聴します。", "Прослушивайте с помощью транспорта хоста плагина.", "Escucha con el transporte del host del plugin." },
        { "Options can change the editing mode and enable EQ. Help opens the user guide.", "Options can change the editing mode and enable EQ. Help opens the user guide.", "“选项”可更改编辑模式并启用 EQ。“帮助”可打开用户指南。", "「オプション」では編集モードを変更してEQを有効にできます。「ヘルプ」からユーザーガイドを開けます。", "«Настройки» меняют режим редактирования и включают EQ. «Справка» открывает руководство пользователя.", "Opciones puede cambiar el modo de edición y activar EQ. Ayuda abre la guía del usuario." },
        { "Pitch Detection Model", "Pitch Detection Model", "音高检测模型", "ピッチ検出モデル", "Модель определения высоты тона", "Modelo de detección de tono" },
        { "Enable Experimental Features (Time Stretch Tool)", "Enable Experimental Features (Time Stretch Tool)", "启用实验性功能（伸缩工具）", "実験的機能を有効にする（タイムストレッチツール）", "Включить экспериментальные функции (инструмент растяжения времени)", "Activar funciones experimentales (herramienta de estiramiento temporal)" },
        { "Hint: Time Stretch Tool is still under development and may contain bugs.", "Hint: Time Stretch Tool is still under development and may contain bugs.", "提示：伸缩工具目前仍不完善，属于实验性功能，可能存在 Bug。", "ヒント：タイムストレッチツールはまだ開発中の実験的機能であり、不具合がある場合があります。", "Примечание: инструмент растяжения времени всё ещё находится в разработке и может содержать ошибки.", "Aviso: La herramienta de estiramiento temporal sigue en desarrollo y puede contener errores." },
        { "Semitones", "Semitones", "半音", "半音", "Полутоны", "Semitonos" },
        { "Cents", "Cents", "音分", "セント", "Центы", "Cents" },
        { "Reset", "Reset", "重置", "リセット", "Сбросить", "Restablecer" },
        { "Confirm", "Confirm", "确认", "確定", "Подтвердить", "Confirmar" },
        { "Opening file...", "Opening file...", "正在打开文件...", "ファイルを開いています...", "Открытие файла...", "Abriendo archivo..." },
        { "Could not open this audio file.\n", "Could not open this audio file.\n", "无法打开该音频文件。\n", "このオーディオファイルを開けません。\n", "Не удалось открыть аудиофайл.\n", "No se pudo abrir este archivo de audio.\n" },
        { "File: ", "File: ", "文件：", "ファイル：", "Файл: ", "Archivo: " },
        { "Extension: ", "Extension: ", "扩展名：", "拡張子：", "Расширение: ", "Extensión: " },
        { "Exists: ", "Exists: ", "存在：", "存在：", "Существует: ", "Existe: " },
        { "File size: ", "File size: ", "文件大小：", "ファイルサイズ：", "Размер файла: ", "Tamaño del archivo: " },
        { "bytes", "bytes", "字节", "バイト", "байт", "bytes" },
        { "Stream accessible: ", "Stream accessible: ", "可开流：", "ストリームを開ける：", "Поток доступен: ", "Flujo accesible: " },
        { "Supported formats: ", "Supported formats: ", "当前支持：", "対応形式：", "Поддерживаемые форматы: ", "Formatos compatibles: " },
        { "No audio decoders are registered in this environment.", "No audio decoders are registered in this environment.", "当前环境未注册可用音频解码器。", "この環境には利用可能なオーディオデコーダーが登録されていません。", "В этой среде не зарегистрированы аудиодекодеры.", "No hay decodificadores de audio registrados en este entorno." },
        { "Registered decoders: ", "Registered decoders: ", "已注册解码器：", "登録済みデコーダー：", "Зарегистрированные декодеры: ", "Decodificadores registrados: " },
        { "Container diagnostics: ", "Container diagnostics: ", "容器诊断：", "コンテナ診断：", "Диагностика контейнера: ", "Diagnóstico del contenedor: " },
        { "Reading audio data...", "Reading audio data...", "正在读取音频数据...", "オーディオデータを読み込んでいます...", "Чтение аудиоданных...", "Leyendo datos de audio..." },
        { "Loading complete", "Loading complete", "加载完成", "読み込み完了", "Загрузка завершена", "Carga completada" },
        { "Failed to read audio data. The file may be corrupted or use an unsupported encoding.", "Failed to read audio data. The file may be corrupted or use an unsupported encoding.", "读取音频数据失败，文件可能损坏或编码不受支持。", "オーディオデータを読み込めませんでした。ファイルが破損しているか、未対応のエンコード形式の可能性があります。", "Не удалось прочитать аудиоданные. Файл может быть повреждён или иметь неподдерживаемую кодировку.", "No se pudieron leer los datos de audio. El archivo puede estar dañado o usar una codificación no compatible." },
        { "Create output file failed", "Could not create the output file", "无法创建输出文件", "出力ファイルを作成できませんでした", "Не удалось создать выходной файл", "No se pudo crear el archivo de salida" },
        { "Unable to create WAV writer", "Unable to create WAV writer", "无法创建 WAV 写入器", "WAVライターを作成できませんでした", "Не удалось создать средство записи WAV", "No se pudo crear el escritor de archivos WAV" },
        { "Placement audio is unavailable", "Placement audio is unavailable", "片段音频不可用", "クリップのオーディオを利用できません", "Аудио клипа недоступно", "El audio del clip no está disponible" },
        { "Invalid track ID: ", "Invalid track ID: ", "无效的轨道ID: ", "無効なトラックID：", "Недопустимый ID дорожки: ", "ID de pista no válido: " },
        { "Invalid clip index ", "Invalid clip index ", "无效的片段索引 ", "無効なクリップインデックス：", "Недопустимый индекс клипа: ", "Índice de clip no válido: " },
        { "Clip audio length is zero", "Clip audio length is zero", "片段音频长度为零", "クリップのオーディオ長がゼロです", "Длительность аудио клипа равна нулю", "La duración de audio del clip es cero" },
        { " has no audio clips", " has no audio clips", " 没有音频片段", "にオーディオクリップがありません", " не содержит аудиоклипов", " no tiene clips de audio" },
        { "Total audio length is zero or invalid", "Total audio length is zero or invalid", "音频总长度为零或无效", "オーディオの合計長がゼロまたは無効です", "Общая длительность аудио равна нулю или недопустима", "La duración total del audio es cero o no válida" },
        { Keys::kOriginalF0NotReady, "Original Pitch is not ready.", "原始音高尚未就绪。", "元のピッチの準備ができていません。", "Исходная высота тона не готова.", "El tono original no está listo." },
        { "Processing audio", "Processing audio", "正在处理音频", "オーディオを処理しています", "Обработка аудио", "Procesando audio" },
        { "Playback uses the original pitch until rendering finishes.", "Playback uses the original pitch until rendering finishes.", "音高将变为原始音高，渲染结束后恢复。", "レンダリング完了までは元のピッチで再生されます。", "До завершения рендеринга воспроизводится исходная высота тона.", "Hasta que termine el renderizado se reproduce el tono original." },
        { "Demo project", "Demo project", "演示工程", "デモプロジェクト", "Демо-проект", "Proyecto de demostración" },
        { "This demo song is now on the track. Double-tap the audio clip to open the piano roll and edit its pitch.", "This demo song is now on the track. Double-tap the audio clip to open the piano roll and edit its pitch.", "演示歌曲已加载到轨道上。双击音频片段，进入钢琴卷帘编辑音高。", "デモ曲がトラックに読み込まれました。オーディオクリップをダブルタップすると、ピアノロールでピッチを編集できます。", "Демо-песня загружена на дорожку. Дважды коснитесь аудиоклипа, чтобы открыть пианоролл и редактировать высоту тона.", "La canción de demostración está en la pista. Toca dos veces el clip de audio para abrir el piano roll y editar su tono." },
        { "Rendering audio", "Rendering audio", "音频渲染", "オーディオのレンダリング", "Рендеринг аудио", "Renderizado de audio" },
        { "The audio is being rendered. Rendering starts after loading a project, editing pitch or transposing; please wait until it finishes. If you play now, you will hear the original pitch.", "The audio is being rendered. Rendering starts after loading a project, editing pitch or transposing; please wait until it finishes. If you play now, you will hear the original pitch.", "音频正在渲染，当加载项目、修改音高或移调后会触发渲染，此时请稍后渲染完成。如果在此时播放，您将听到原始音高。", "オーディオをレンダリングしています。プロジェクトの読み込み、ピッチの編集、移調の後にレンダリングが行われます。完了までお待ちください。今再生すると元のピッチが聞こえます。", "Идёт рендеринг аудио. Он запускается после загрузки проекта, изменения высоты тона или транспонирования; дождитесь завершения. Если начать воспроизведение сейчас, вы услышите исходную высоту тона.", "Se está renderizando el audio. El renderizado se inicia al cargar un proyecto, editar el tono o transponer; espera a que termine. Si reproduces ahora, oirás el tono original." },
        { "Editing tools", "Editing tools", "编辑工具", "編集ツール", "Инструменты редактирования", "Herramientas de edición" },
        { "The tools on the right edit pitch and notes. Long-press any tool to see its name and how to use it.", "The tools on the right edit pitch and notes. Long-press any tool to see its name and how to use it.", "右侧是修音工具。长按任意工具，即可查看它的名称和用法。", "右側はピッチとノートを編集するツールです。ツールを長押しすると、名前と使い方が表示されます。", "Справа находятся инструменты для правки высоты тона и нот. Нажмите и удерживайте инструмент, чтобы увидеть его название и способ использования.", "A la derecha están las herramientas para editar tono y notas. Mantén pulsada cualquier herramienta para ver su nombre y cómo usarla." },
        { "Skip Tour", "Skip Tour", "跳过引导", "ガイドをスキップ", "Пропустить обучение", "Omitir guía" },
        { "Rendering (", "Rendering (", "渲染中 (", "レンダリング中 (", "Рендеринг (", "Renderizando (" },
        { "Failed to start OriginalF0 analysis.", "Failed to start Original Pitch analysis.", "未能启动原始音高分析。", "元のピッチの解析を開始できませんでした。", "Не удалось запустить анализ исходной высоты тона.", "No se pudo iniciar el análisis del tono original." },
        { Keys::kRenderFailure, "Render Failure", "渲染失败", "レンダリング失敗", "Ошибка рендеринга", "Error de renderizado" },
        { Keys::kRenderFailed, "Render failed", "渲染失败", "レンダリングに失敗しました", "Ошибка рендеринга", "Falló el renderizado" },
        { Keys::kRenderFailureDetail, "Render failed for content {0} in domain {1}; dry audio may be used. Reason: {2}", "内容 {0}（域 {1}）渲染失败，可能使用干声。原因：{2}", "ドメイン {1} のコンテンツ {0} のレンダリングに失敗しました。ドライ音声が使用される場合があります。理由：{2}", "Не удалось отрендерить объект {0} в домене {1}; может использоваться необработанный звук. Причина: {2}", "Falló el renderizado del contenido {0} en el dominio {1}; puede usarse audio sin procesar. Motivo: {2}" },
        { "AUTO corrects pitch by snapping to nearby scale notes.", "AUTO corrects pitch by snapping to nearby scale notes.", "自动修音（吸附到临近音阶）", "AUTOで近くの音階にスナップしてピッチを補正", "AUTO корректирует высоту тона, привязывая её к ближайшим ступеням гаммы.", "AUTO corrige el tono ajustándolo a las notas cercanas de la escala." },
        { Keys::kPitchShift, "Pitch Shift", "整体移调", "全体のピッチを移調", "Транспонирование", "Transposición" },
        { Keys::kPreferences, "Preferences", "偏好设置", "環境設定", "Настройки", "Preferencias" },
        { Keys::kPitchEditing, "Pitch editing", "音高编辑", "ピッチ編集", "Редактирование высоты тона", "Edición de tono" },
        { Keys::kSplitNotes, "Split notes", "切割音符", "ノートを分割", "Разделить ноты", "Dividir notas" },
        { "EQ frequency equalizer", "EQ frequency equalizer", "EQ 频率均衡", "EQ周波数イコライザー", "Частотный эквалайзер EQ", "Ecualizador de frecuencia EQ" },
        { "Collapse to preview", "Collapse to preview", "收起为预览", "プレビューに折りたたむ", "Свернуть в предпросмотр", "Contraer a vista previa" },
        { "Expand EQ editor", "Expand EQ editor", "展开EQ编辑器", "EQエディターを展開", "Развернуть редактор EQ", "Expandir editor EQ" },
        { "Bypass EQ", "Bypass EQ", "旁通EQ", "EQをバイパス", "Обойти EQ", "Desactivar EQ" },
        { "Enable EQ", "Enable EQ", "启用EQ", "EQを有効化", "Включить EQ", "Activar EQ" },
        { "Remove EQ processing", "Remove EQ processing", "删除EQ处理", "EQ処理を削除", "Удалить обработку EQ", "Eliminar procesamiento EQ" },
        { "Hide EQ preview", "Hide EQ preview", "隐藏EQ预览", "EQプレビューを非表示", "Скрыть предпросмотр EQ", "Ocultar vista previa de EQ" },
        { "Minimize to preview", "Minimize to preview", "最小化为预览", "プレビューに最小化", "Свернуть в предпросмотр", "Minimizar a vista previa" },
        { "Enable this filter", "Enable this filter", "启用此滤波器", "このフィルターを有効化", "Включить этот фильтр", "Activar este filtro" },
        { "Bypass this filter", "Bypass this filter", "旁通此滤波器", "このフィルターをバイパス", "Обойти этот фильтр", "Desactivar este filtro" },
        { "Delete this filter", "Delete this filter", "删除此滤波器", "このフィルターを削除", "Удалить этот фильтр", "Eliminar este filtro" },
        { "Remove EQ?", "Remove EQ?", "确认移除 EQ?", "EQを削除しますか？", "Удалить EQ?", "¿Eliminar EQ?" },
        { "Don't show again", "Don't show again", "不再提示", "今後表示しない", "Больше не показывать", "No volver a mostrar" },
        { "Edit time grid", "Edit time grid", "编辑时间网格", "タイムグリッドを編集", "Изменить временную сетку", "Editar cuadrícula de tiempo" },
        { "Edit EQ", "Edit EQ", "编辑 EQ", "EQを編集", "Изменить EQ", "Editar EQ" },
        { "Remove EQ", "Remove EQ", "移除 EQ", "EQを削除", "Удалить EQ", "Eliminar EQ" },
        { "Edit note", "Edit note", "编辑音符", "ノートを編集", "Изменить ноту", "Editar nota" },
        { "Delete note", "Delete note", "删除音符", "ノートを削除", "Удалить ноту", "Eliminar nota" },
        { Keys::kEraser, "Eraser", "橡皮擦", "消しゴム", "Ластик", "Borrador" },
        { "Resize note", "Resize note", "调整音符长度", "ノートの長さを調整", "Изменить длину ноты", "Cambiar duración de nota" },
        { "Move note", "Move note", "移动音符", "ノートを移動", "Переместить ноту", "Mover nota" },
        { "Import vocal and open notes...", "Import vocal and open notes...", "导入人声并打开音符…", "ボーカルを読み込んでノートを開く…", "Импортировать вокал и открыть ноты…", "Importar voz y abrir notas…" },
        { "Back 5 seconds", "Back 5 seconds", "后退 5 秒", "5秒戻る", "Назад на 5 секунд", "Retroceder 5 segundos" },
        { "Forward 5 seconds", "Forward 5 seconds", "前进 5 秒", "5秒進む", "Вперёд на 5 секунд", "Avanzar 5 segundos" },
        { "Back 30 seconds", "Back 30 seconds", "后退 30 秒", "30秒戻る", "Назад на 30 секунд", "Retroceder 30 segundos" },
        { "Forward 30 seconds", "Forward 30 seconds", "前进 30 秒", "30秒進む", "Вперёд на 30 секунд", "Avanzar 30 segundos" },
        { "Go to time...", "Go to time...", "跳到指定时间…", "指定時間に移動…", "Перейти ко времени…", "Ir al tiempo…" },
        { "Track mix", "Track mix", "轨道混音", "トラックミックス", "Микс дорожки", "Mezcla de pista" },
        { "Open the vocal clip and select one note", "Open the vocal clip and select one note", "请打开人声片段并选择一个音符", "ボーカルクリップを開きノートを1つ選んでください", "Откройте вокальный клип и выберите одну ноту", "Abra el clip de voz y seleccione una nota" },
        { "Adjust selected note", "Adjust selected note", "微调所选音符", "選択したノートを微調整", "Настроить выбранную ноту", "Ajustar la nota seleccionada" },
        { "Tune selected note with trackpad", "Tune selected note with trackpad", "用触控板调节所选音符的音高", "トラックパッドで選択ノートの音高を調整", "Настроить высоту выбранной ноты трекпадом", "Afinar la nota seleccionada con el trackpad" },
        { "Move note start earlier by 10 ms", "Move note start earlier by 10 ms", "音符起点提前 10 毫秒", "ノートの開始を10ミリ秒早める", "Сдвинуть начало ноты на 10 мс раньше", "Adelantar el inicio de la nota 10 ms" },
        { "Move note start later by 10 ms", "Move note start later by 10 ms", "音符起点延后 10 毫秒", "ノートの開始を10ミリ秒遅らせる", "Сдвинуть начало ноты на 10 мс позже", "Retrasar el inicio de la nota 10 ms" },
        { "Move note end earlier by 10 ms", "Move note end earlier by 10 ms", "音符终点提前 10 毫秒", "ノートの終了を10ミリ秒早める", "Сдвинуть конец ноты на 10 мс раньше", "Adelantar el final de la nota 10 ms" },
        { "Move note end later by 10 ms", "Move note end later by 10 ms", "音符终点延后 10 毫秒", "ノートの終了を10ミリ秒遅らせる", "Сдвинуть конец ноты на 10 мс позже", "Retrasar el final de la nota 10 ms" },
        { "Reduce pitch drift by 1%", "Reduce pitch drift by 1%", "音高漂移减少一个百分点", "ピッチドリフトを1ポイント下げる", "Уменьшить дрейф тона на 1 п. п.", "Reducir la deriva tonal un punto porcentual" },
        { "Increase pitch drift by 1%", "Increase pitch drift by 1%", "音高漂移增加一个百分点", "ピッチドリフトを1ポイント上げる", "Увеличить дрейф тона на 1 п. п.", "Aumentar la deriva tonal un punto porcentual" },
        { "Trackpad pitch preview. Return to apply, Escape to cancel.", "Trackpad pitch preview. Return to apply, Escape to cancel.", "触控板音高试听。按回车应用，按 Escape 取消。", "トラックパッドで音高を試聴中。Returnで適用、Escapeでキャンセル。", "Прослушивание с трекпадом. Return применяет, Escape отменяет.", "Preescucha con trackpad. Retorno aplica y Escape cancela." },
        { "start {0} s, end {1} s, length {2} s", "start {0} s, end {1} s, length {2} s", "开始 {0} 秒，结束 {1} 秒，长度 {2} 秒", "開始 {0} 秒、終了 {1} 秒、長さ {2} 秒", "начало {0} с, конец {1} с, длина {2} с", "inicio {0} s, final {1} s, duración {2} s" },
        { "Note boundary limit reached", "Note boundary limit reached", "已到音符边界限制", "ノート境界の限界です", "Достигнут предел границы ноты", "Se ha alcanzado el límite de la nota" },
        { "Compare original and tuned note", "Compare original and tuned note", "依次试听原唱与修音", "元の音と補正後の音を順に試聴", "Сравнить исходную и обработанную ноту", "Comparar la nota original y la afinada" },
        { "Note adjustment {0} cents", "Note adjustment {0} cents", "音符调整 {0} 音分", "ノートの調整量 {0} セント", "Сдвиг ноты на {0} центов", "Ajuste de la nota de {0} cents" },
        { "Read track mix", "Read track mix", "朗读轨道混音状态", "トラックミックスの状態を読み上げる", "Прочитать состояние микса", "Leer estado de mezcla" },
        { "Track mute", "Track mute", "轨道静音", "トラックのミュート", "Отключение звука дорожки", "Silenciar pista" },
        { "Track solo", "Track solo", "轨道独奏", "トラックのソロ", "Соло дорожки", "Solo de pista" },
        { "Track volume", "Track volume", "轨道音量", "トラックの音量", "Громкость дорожки", "Volumen de pista" },
        { "Raise track volume by 1 dB", "Raise track volume by 1 dB", "轨道音量提高 1 dB", "トラック音量を 1 dB 上げる", "Увеличить громкость на 1 дБ", "Subir volumen de pista 1 dB" },
        { "Lower track volume by 1 dB", "Lower track volume by 1 dB", "轨道音量降低 1 dB", "トラック音量を 1 dB 下げる", "Уменьшить громкость на 1 дБ", "Bajar volumen de pista 1 dB" },
        { "Reset track volume to 0 dB", "Reset track volume to 0 dB", "轨道音量重置为 0 dB", "トラック音量を 0 dB に戻す", "Сбросить громкость до 0 дБ", "Restablecer volumen de pista a 0 dB" },
        { "Track muted", "Track muted", "轨道已静音", "トラックはミュート中", "Звук дорожки отключён", "Pista silenciada" },
        { "Track unmuted", "Track unmuted", "轨道已取消静音", "トラックのミュートを解除", "Звук дорожки включён", "Pista con sonido" },
        { "Volume zero", "Volume zero", "音量为零", "音量ゼロ", "Нулевая громкость", "Volumen cero" },
        { "Read playhead position", "Read playhead position", "朗读播放头位置", "再生位置を読み上げる", "Озвучить позицию воспроизведения", "Leer la posición de reproducción" },
        { "Enter seconds or minutes:seconds, for example 1:20.", "Enter seconds or minutes:seconds, for example 1:20.", "请输入秒数或分:秒，例如 1:20。", "秒または分:秒で入力します。例 1:20。", "Введите секунды или минуты:секунды, например 1:20.", "Introduce segundos o minutos:segundos, por ejemplo 1:20." },
        { "Time in seconds or minutes:seconds", "Time in seconds or minutes:seconds", "输入秒数或分:秒", "秒または分:秒を入力", "Время в секундах или минутах:секундах", "Tiempo en segundos o minutos:segundos" },
        { "Move playhead", "Move playhead", "移动播放头", "再生位置を移動", "Переместить курсор", "Mover el cursor de reproducción" },
        { "Playhead {0}", "Playhead {0}", "播放头 {0}", "再生位置 {0}", "Позиция {0}", "Posición {0}" },
        { "Open notes for keyboard tuning", "Open notes for keyboard tuning", "打开音符以使用键盘修音", "キーボード調整用にノートを開く", "Открыть ноты для настройки с клавиатуры", "Abrir notas para afinar con el teclado" },
        { "Editing {0} on track {1}", "Editing {0} on track {1}", "正在编辑轨道 {1} 上的 {0}", "トラック {1} の {0} を編集中", "Редактируется {0} на дорожке {1}", "Editando {0} en la pista {1}" },
        { "Select track", "Select track", "选择轨道", "トラックを選択", "Выбрать дорожку", "Seleccionar pista" },
        { "Empty track", "Empty track", "空轨道", "空のトラック", "Пустая дорожка", "Pista vacía" },
        { "Clip count {0}", "Clip count {0}", "{0} 个片段", "クリップ数 {0}", "Клипов: {0}", "Clips: {0}" },
        { "Imported {0} on track {1}", "Imported {0} on track {1}", "已将 {0} 导入轨道 {1}", "{0} をトラック {1} に読み込みました", "{0} импортирован на дорожку {1}", "{0} importado en la pista {1}" },
        { "Importing audio...", "Importing audio...", "正在导入音频…", "オーディオを読み込み中…", "Импорт аудио…", "Importando audio…" },
        { "Open clip in piano roll", "Open clip in piano roll", "在钢琴卷帘中打开片段", "ピアノロールでクリップを開く", "Открыть клип в пианоролле", "Abrir clip en el editor de notas" },
        { "No clips. Import audio...", "No clips. Import audio...", "没有片段。导入音频…", "クリップがありません。音声を読み込む…", "Нет клипов. Импортировать аудио…", "No hay clips. Importar audio…" },
        { "Cannot open this clip. Reopen the clip list and try again.", "Cannot open this clip. Reopen the clip list and try again.", "无法打开此片段。请重新打开片段列表再试。", "クリップを開けません。クリップ一覧を開き直してください。", "Не удалось открыть клип. Откройте список клипов ещё раз.", "No se puede abrir este clip. Vuelve a abrir la lista de clips." },
        { "In File, turn on Accessibility mode for spoken notes and keyboard editing.", "In File, turn on Accessibility mode for spoken notes and keyboard editing.", "在文件菜单中开启无障碍模式，即可听取音符信息并用键盘修音。", "ファイルメニューのアクセシビリティモードで音符の読み上げとキーボード編集を有効にできます。", "В меню Файл включите режим доступности для озвучивания нот и редактирования с клавиатуры.", "En Archivo, activa el modo de accesibilidad para oír las notas y editarlas con el teclado." },
        { "Double-click a clip, or choose Open clip in piano roll from the File menu.", "Double-click a clip, or choose Open clip in piano roll from the File menu.", "双击片段，或从文件菜单选择“在钢琴卷帘中打开片段”。", "クリップをダブルクリックするか、ファイルメニューから「ピアノロールでクリップを開く」を選びます。", "Дважды нажмите на клип или выберите «Открыть клип в пианоролле» в меню «Файл».", "Haz doble clic en un clip o elige Abrir clip en el editor de notas en el menú Archivo." },

        { "Previous note", "Previous note", "上一个音符", "前のノート", "Предыдущая нота", "Nota anterior" },
        { "Next note", "Next note", "下一个音符", "次のノート", "Следующая нота", "Nota siguiente" },
        { "Drag to adjust note", "Drag to adjust note", "拖动微调音符", "ドラッグでノート調整", "Точная настройка ноты перетягиванием", "Arrastrar para ajustar la nota" },
        { "Drag up or down. Release to apply. Return to zero to cancel.", "Drag up or down. Release to apply. Return to zero to cancel.", "上下拖动，松开应用。回到零可取消。", "上下にドラッグして離すと適用。ゼロに戻すとキャンセル。", "Перетащите вверх или вниз, отпустите для применения. Ноль отменяет правку.", "Arrastre arriba o abajo y suelte para aplicar. Vuelva a cero para cancelar." },
        { "{0} steps", "{0} steps", "{0} 步", "{0} ステップ", "Шаги: {0}", "{0} pasos" },
        { "Selection changed. Drag cancelled.", "Selection changed. Drag cancelled.", "选择已更改。已取消拖动。", "選択が変わりました。ドラッグをキャンセルしました。", "Выбор изменился. Перетягивание отменено.", "La selección cambió. Arrastre cancelado." },
        { "Note start, 10 ms", "Note start, 10 ms", "音符开始，10 毫秒", "ノート開始、10 ミリ秒", "Начало ноты, 10 мс", "Inicio de nota, 10 ms" },
        { "Note end, 10 ms", "Note end, 10 ms", "音符结束，10 毫秒", "ノート終了、10 ミリ秒", "Конец ноты, 10 мс", "Fin de nota, 10 ms" },
        { "More note actions", "More note actions", "更多音符操作", "その他のノート操作", "Другие действия с нотой", "Más acciones de nota" },
        { "Merge with next note", "Merge with next note", "与下一个音符合并", "次のノートと結合", "Объединить со следующей нотой", "Unir con la nota siguiente" },
        { "Restore sung pitch", "Restore sung pitch", "还原演唱音高", "歌唱時の音高に戻す", "Восстановить исходную высоту", "Restaurar afinación cantada" },
        { "Audition note", "Audition note", "试听音符", "ノートを試聴", "Прослушать ноту", "Escuchar nota" },
        { "Note details", "Note details", "音符详情", "ノートの詳細", "Сведения о ноте", "Detalles de la nota" },
        { "Increase", "Increase", "增加", "増やす", "Увеличить", "Aumentar" },
        { "Decrease", "Decrease", "减少", "減らす", "Уменьшить", "Disminuir" },
        { "Note adjustment", "Note adjustment", "音符微调", "ノートの微調整", "Точная настройка ноты", "Ajuste fino de nota" },
        { "Pitch, 1 cent", "Pitch, 1 cent", "音高，1 音分", "音高、1 セント", "Высота, 1 цент", "Altura, 1 cent" },
        { "Pitch, 10 cents", "Pitch, 10 cents", "音高，10 音分", "音高、10 セント", "Высота, 10 центов", "Altura, 10 cents" },
        { "Pitch, 1 semitone", "Pitch, 1 semitone", "音高，1 半音", "音高、1 半音", "Высота, 1 полутон", "Altura, 1 semitono" },
        { "Modulation, 1%", "Modulation, 1%", "音高调制，1%", "ピッチモジュレーション、1%", "Модуляция, 1%", "Modulación, 1%" },
        { "Drift, 1%", "Drift, 1%", "音高漂移，1%", "ピッチドリフト、1%", "Дрейф, 1%", "Deriva, 1%" },
        { "Volume, 0.1 dB", "Volume, 0.1 dB", "音量，0.1 分贝", "音量、0.1 dB", "Громкость, 0,1 дБ", "Volumen, 0,1 dB" },
        { "Stop capturing audio", "Stop capturing audio", "停止采集音频", "音声の取り込みを停止", "Остановить захват звука", "Detener la captura de audio" },

        // Piano roll screen reader speech
        { "Notes", "Notes", "音符", "ノート", "Ноты", "Notas" },
        { "Captured phrases", "Captured phrases", "已采集的人声片段", "取り込み済みのフレーズ", "Записанные фразы", "Frases capturadas" },
        { "Capture {0}", "Capture {0}", "片段 {0}", "テイク {0}", "Фрагмент {0}", "Toma {0}" },
        { "Follow playhead", "Follow playhead", "跟随播放头", "再生ヘッドに追従", "Следовать за курсором", "Seguir el cursor de reproducción" },
        { "No captures ready", "No captures ready", "暂无可用片段", "使用可能なテイクはありません", "Нет готовых фрагментов", "No hay tomas listas" },
        { "No audio captured. Play the vocal and try again.", "No audio captured. Play the vocal and try again.", "没有采集到声音。请播放人声后再试。", "音声が取り込まれませんでした。ボーカルを再生してやり直してください。", "Звук не записан. Включите воспроизведение вокала и повторите попытку.", "No se ha capturado audio. Reproduce la voz y vuelve a intentarlo." },
        { "Quiet tuning on", "Quiet tuning on", "安静调音已开启", "静かな調音オン", "Тихая настройка включена", "Afinación silenciosa activada" },
        { "Quiet tuning off", "Quiet tuning off", "安静调音已关闭", "静かな調音オフ", "Тихая настройка выключена", "Afinación silenciosa desactivada" },
        { "Phrase loop on", "Phrase loop on", "乐句循环已开启", "フレーズのループを開始", "Повтор фразы включён", "Bucle de frase activado" },
        { "Phrase loop off", "Phrase loop off", "乐句循环已关闭", "フレーズのループを解除", "Повтор фразы выключен", "Bucle de frase desactivado" },
        { "Track solo on", "Track solo on", "音轨独奏已开启", "トラックのソロを開始", "Соло дорожки включено", "Solo de pista activado" },
        { "Track solo off", "Track solo off", "音轨独奏已关闭", "トラックのソロを解除", "Соло дорожки выключено", "Solo de pista desactivado" },
        { "No playable note", "No playable note", "没有可试听的音符", "試聴できるノートがありません", "Нет ноты для прослушивания", "No hay nota para escuchar" },
        { "Notes ready", "Notes ready", "音符已就绪", "ノートの準備ができました", "Ноты готовы", "Notas listas" },
        { "No audio segment selected", "No audio segment selected", "未选中音频片段", "オーディオ区間が選択されていません", "Аудиофрагмент не выбран", "No hay ningún segmento de audio seleccionado" },
        { "Could not generate notes", "Could not generate notes", "无法生成音符", "ノートを生成できませんでした", "Не удалось создать ноты", "No se pudieron generar las notas" },
        { "No notes", "No notes", "没有音符", "ノートがありません", "Нет нот", "No hay notas" },
        { "No note selected", "No note selected", "未选择音符", "ノートが選択されていません", "Нота не выбрана", "No hay ninguna nota seleccionada" },
        { "Note split: {0}", "Note split: {0}", "音符已分割：{0}", "ノートを分割しました：{0}", "Нота разрезана: {0}", "Nota dividida: {0}" },
        { "Notes merged", "Notes merged", "音符已合并", "ノートを結合しました", "Ноты склеены", "Notas unidas" },
        { "No clear pitch change, split in half: {0}", "No clear pitch change, split in half: {0}", "没有明显的音高变化，已从中间分割：{0}", "明確なピッチ変化がないため半分に分割しました：{0}", "Явного скачка высоты нет, нота разрезана пополам: {0}", "Sin cambio claro de tono, dividida por la mitad: {0}" },
        { "Note too short to split", "Note too short to split", "音符太短，无法分割", "ノートが短すぎて分割できません", "Нота слишком короткая для разреза", "La nota es demasiado corta para dividirla" },
        { "Audio read, notes: {0}", "Audio read, notes: {0}", "音频已读取，音符：{0}", "オーディオを読み込みました。ノート：{0}", "Аудио прочитано, нот: {0}", "Audio leído, notas: {0}" },
        { "Audio analysis failed", "Audio analysis failed", "音频分析失败", "オーディオ解析に失敗しました", "Не удалось проанализировать аудио", "Falló el análisis del audio" },
        { "Audio already read", "Audio already read", "音频已读取过", "オーディオは読み込み済みです", "Это аудио уже прочитано", "El audio ya se leyó" },
        { "modulation {0}", "modulation {0}", "调制 {0}", "変調 {0}", "модуляция {0}", "modulación {0}" },
        { "drift {0}", "drift {0}", "漂移 {0}", "ドリフト {0}", "дрейф {0}", "deriva {0}" },
        { "Undone: {0}", "Undone: {0}", "已撤销：{0}", "元に戻しました：{0}", "Отменено: {0}", "Deshecho: {0}" },
        { "Redone: {0}", "Redone: {0}", "已重做：{0}", "やり直しました：{0}", "Повторено: {0}", "Rehecho: {0}" },
        { "Nothing to undo", "Nothing to undo", "没有可撤销的操作", "元に戻す操作はありません", "Нечего отменять", "Nada que deshacer" },
        { "Nothing to redo", "Nothing to redo", "没有可重做的操作", "やり直す操作はありません", "Нечего повторять", "Nada que rehacer" },
        { "AUTO correction applied", "AUTO correction applied", "已应用自动调音", "AUTO補正を適用しました", "Автокоррекция применена", "Corrección automática aplicada" },
        { "Already corrected", "Already corrected", "已经修正过", "すでに補正済みです", "Уже исправлено", "Ya está corregido" },
        { "Notes copied: {0}", "Notes copied: {0}", "已复制音符：{0}", "コピーしたノート：{0}", "Скопировано нот: {0}", "Notas copiadas: {0}" },
        { "Nothing to paste", "Nothing to paste", "没有可粘贴的内容", "貼り付けるものがありません", "Нечего вставлять", "Nada que pegar" },
        { "Notes pasted: {0}, start {1} s", "Notes pasted: {0}, start {1} s", "已粘贴音符：{0}，开始 {1} 秒", "貼り付けたノート：{0}、開始 {1} 秒", "Вставлено нот: {0}, начало {1} с", "Notas pegadas: {0}, inicio {1} s" },
        { "Notes selected: {0}, {1}", "Notes selected: {0}, {1}", "已选择音符：{0}，{1}", "選択したノート：{0}、{1}", "Выбрано нот: {0}, {1}", "Notas seleccionadas: {0}, {1}" },
        { "Select a single note", "Select a single note", "请只选择一个音符", "ノートを1つだけ選択してください", "Выберите одну ноту", "Seleccione una sola nota" },
        { "volume {0}", "volume {0}", "音量 {0}", "音量 {0}", "громкость {0}", "volumen {0}" },
        { "{0} dB", "{0} dB", "{0} dB", "{0} dB", "{0} дБ", "{0} dB" },
        { "Notes removed: {0}", "Notes removed: {0}", "已删除音符：{0}", "削除したノート：{0}", "Удалено нот: {0}", "Notas eliminadas: {0}" },
        { "Notes: {0}, {1}", "Notes: {0}, {1}", "音符：{0}，{1}", "ノート：{0}、{1}", "Нот: {0}, {1}", "Notas: {0}, {1}" },
        { "Rendering done", "Rendering done", "渲染完成", "レンダリング完了", "Рендеринг завершён", "Renderizado terminado" },
        { "EQ closed", "EQ closed", "EQ 已关闭", "EQを閉じました", "Эквалайзер закрыт", "EQ cerrado" },
        { "{0} selected", "{0} selected", "已选择 {0} 个", "{0} 個選択", "выделено: {0}", "{0} seleccionadas" },
        { "Not rendered yet", "Not rendered yet", "尚未渲染完成", "まだレンダリングされていません", "Ещё не пересчитано", "Aún no renderizado" },
        { "Time {0}", "Time {0}", "时间 {0}", "時間 {0}", "Время {0}", "Tiempo {0}" },
        { "Bar {0}, beat {1}", "Bar {0}, beat {1}", "第 {0} 小节，第 {1} 拍", "{0} 小節、{1} 拍", "Такт {0}, доля {1}", "Compás {0}, tiempo {1}" },
        { "Tempo {0} BPM, {1}", "Tempo {0} BPM, {1}", "速度 {0} BPM，{1}", "テンポ {0} BPM、{1}", "Темп {0} BPM, {1}", "Tempo {0} BPM, {1}" },
        { "Bands: {0}", "Bands: {0}", "频段：{0}", "バンド：{0}", "Полос: {0}", "Bandas: {0}" },
        { "EQ bypassed", "EQ bypassed", "EQ 已旁通", "EQ バイパス中", "Эквалайзер в обходе", "EQ en bypass" },
        { "Enter opens it", "Enter opens it", "按 Enter 打开", "Enter で開きます", "Enter открывает", "Enter lo abre" },
        { "Applied to notes: {0}", "Applied to notes: {0}", "已应用到音符：{0}", "ノートに適用：{0}", "Применено к нотам: {0}", "Aplicado a notas: {0}" },
        { "Applied to the selection", "Applied to the selection", "已应用到选区", "選択範囲に適用しました", "Применено к выделению", "Aplicado a la selección" },
        { "Default for new notes", "Default for new notes", "新音符的默认值", "新しいノートの既定値", "По умолчанию для новых нот", "Predeterminado para notas nuevas" },
        { "No pitch data, read the audio first", "No pitch data, read the audio first", "没有音高数据，请先读取音频", "ピッチデータがありません。先にオーディオを読み込んでください", "Нет данных о высоте, сначала прочитайте аудио", "Sin datos de tono, lea primero el audio" },
        { "Notes now: {0}", "Notes now: {0}", "现在音符数：{0}", "現在のノート数：{0}", "Теперь нот: {0}", "Notas ahora: {0}" },
        { "Could not apply", "Could not apply", "无法应用", "適用できませんでした", "Не удалось применить", "No se pudo aplicar" },
        { "Could not apply, selection cleared", "Could not apply, selection cleared", "无法应用，已取消选择", "適用できませんでした。選択を解除しました", "Не удалось применить, выделение снято", "No se pudo aplicar, selección anulada" },
        { "Ctrl+Up/Down changes the pitch", "Ctrl+Up/Down changes the pitch", "Ctrl+上/下 改变音高", "Ctrl+上/下でピッチを変更", "Ctrl+Вверх/Вниз меняет высоту", "Ctrl+Arriba/Abajo cambia el tono" },
        { "Ctrl+Up/Down changes the modulation", "Ctrl+Up/Down changes the modulation", "Ctrl+上/下 改变调制", "Ctrl+上/下で変調を変更", "Ctrl+Вверх/Вниз меняет модуляцию", "Ctrl+Arriba/Abajo cambia la modulación" },
        { "Ctrl+Up/Down changes the drift", "Ctrl+Up/Down changes the drift", "Ctrl+上/下 改变漂移", "Ctrl+上/下でドリフトを変更", "Ctrl+Вверх/Вниз меняет дрейф", "Ctrl+Arriba/Abajo cambia la deriva" },
        { "Ctrl+Up/Down changes the volume", "Ctrl+Up/Down changes the volume", "Ctrl+上/下 改变音量", "Ctrl+上/下で音量を変更", "Ctrl+Вверх/Вниз меняет громкость", "Ctrl+Arriba/Abajo cambia el volumen" },
        { "Note split at the cursor: {0}", "Note split at the cursor: {0}", "已在光标处分割音符：{0}", "カーソル位置でノートを分割しました：{0}", "Нота разрезана по курсору: {0}", "Nota dividida en el cursor: {0}" },
        { "Edit cursor unknown: works in REAPER with playback stopped", "Edit cursor unknown: works in REAPER with playback stopped", "未知编辑光标：仅在 REAPER 停止播放时可用", "編集カーソルが不明です：REAPER で再生停止中のみ使えます", "Курсор неизвестен: работает в REAPER при остановленном воспроизведении", "Cursor de edición desconocido: funciona en REAPER con la reproducción detenida" },
        { "The edit cursor is not inside the note", "The edit cursor is not inside the note", "编辑光标不在音符内", "編集カーソルがノートの内側にありません", "Курсор не внутри ноты", "El cursor de edición no está dentro de la nota" },
        { "Position {0} s, paused", "Position {0} s, paused", "位置 {0} 秒，已暂停", "位置 {0} 秒、一時停止中", "Позиция {0} с, пауза", "Posición {0} s, en pausa" },
        { "Position {0} s, edit cursor", "Position {0} s, edit cursor", "位置 {0} 秒，编辑光标", "位置 {0} 秒、編集カーソル", "Позиция {0} с, курсор", "Posición {0} s, cursor de edición" },
        { "Position unknown: works in REAPER", "Position unknown: works in REAPER", "位置未知：仅在 REAPER 中可用", "位置不明：REAPER でのみ使えます", "Позиция неизвестна: работает в REAPER", "Posición desconocida: funciona en REAPER" },
        { "Playing: the position is known after a pause or stop", "Playing: the position is known after a pause or stop", "正在播放：暂停或停止后才能得知位置", "再生中：一時停止か停止の後に位置がわかります", "Идёт воспроизведение: позиция известна после паузы или остановки", "Reproduciendo: la posición se conoce tras pausar o detener" },
        { "External edit applied", "External edit applied", "外部编辑已应用", "外部編集を適用しました", "Внешняя правка применена", "Edición externa aplicada" },
        { "EQ removed", "EQ removed", "EQ 已移除", "EQを削除しました", "Эквалайзер удалён", "EQ eliminado" },
        { "Band {0} of {1}", "Band {0} of {1}", "频段 {0}，共 {1} 个", "バンド {0}/{1}", "Полоса {0} из {1}", "Banda {0} de {1}" },
        { "Band {0} added", "Band {0} added", "已添加频段 {0}", "バンド {0} を追加しました", "Полоса {0} добавлена", "Banda {0} añadida" },
        { "Band {0} removed", "Band {0} removed", "已删除频段 {0}", "バンド {0} を削除しました", "Полоса {0} удалена", "Banda {0} eliminada" },
        { "Maximum {0} bands", "Maximum {0} bands", "最多 {0} 个频段", "バンドは最大 {0} 個です", "Не больше {0} полос", "Máximo {0} bandas" },
        { "Type", "Type", "类型", "タイプ", "Тип", "Tipo" },
        { "Frequency", "Frequency", "频率", "周波数", "Частота", "Frecuencia" },
        { "Gain", "Gain", "增益", "ゲイン", "Усиление", "Ganancia" },
        { "Gain, not used by {0}", "Gain, not used by {0}", "增益，{0} 不使用", "ゲイン、{0} では使用しません", "Усиление, у {0} не используется", "Ganancia, no se usa en {0}" },
        { "Low cut", "Low cut", "低切", "ローカット", "Срез низов", "Corte de graves" },
        { "Low shelf", "Low shelf", "低架", "ローシェルフ", "Полка низов", "Estante de graves" },
        { "Peak", "Peak", "峰值", "ピーク", "Колокол", "Pico" },
        { "High shelf", "High shelf", "高架", "ハイシェルフ", "Полка верхов", "Estante de agudos" },
        { "High cut", "High cut", "高切", "ハイカット", "Срез верхов", "Corte de agudos" },
        { "Bypass band", "Bypass band", "旁通频段", "バンドをバイパス", "Обойти полосу", "Desactivar banda" },
        { "Remove band", "Remove band", "删除频段", "バンドを削除", "Удалить полосу", "Eliminar banda" },
        { "Add band", "Add band", "添加频段", "バンドを追加", "Добавить полосу", "Añadir banda" },
        { "bypassed", "bypassed", "已旁通", "バイパス中", "в обходе", "en bypass" },
        { "On", "On", "开启", "オン", "Вкл", "Encendido" },
        { "Play the note after a keyboard edit", "Play the note after a keyboard edit", "键盘编辑后播放音符", "キーボード編集後にノートを再生", "Проигрывать ноту после правки с клавиатуры", "Reproducir la nota tras editar con el teclado" },
        { "Copied to clipboard", "Copied to clipboard", "已复制到剪贴板", "クリップボードにコピーしました", "Скопировано в буфер обмена", "Copiado al portapapeles" },
        { "Time tool", "Time tool", "时间工具", "タイムツール", "Инструмент времени", "Herramienta de tiempo" },
        { "All notes selected: {0}", "All notes selected: {0}", "已选择全部音符：{0}", "すべてのノートを選択：{0}", "Выделены все ноты: {0}", "Todas las notas seleccionadas: {0}" },
        { "No adjacent next note","No adjacent next note", "没有紧邻的下一个音符", "隣接する次のノートがありません", "Нет следующей ноты вплотную", "No hay una nota siguiente contigua" },
        { "sharp", "sharp", "升", "シャープ", "диез", "sostenido" },
        { "target {0}", "target {0}", "目标 {0}", "ターゲット {0}", "цель {0}", "objetivo {0}" },
        { "sung {0}", "sung {0}", "演唱 {0}", "歌唱 {0}", "спето {0}", "cantado {0}" },
        { "Note {0} of {1}", "Note {0} of {1}", "第 {0} 个音符，共 {1} 个", "ノート {0}/{1}", "Нота {0} из {1}", "Nota {0} de {1}" },
        { "start {0} s, length {1} s", "start {0} s, length {1} s", "开始 {0} 秒，长度 {1} 秒", "開始 {0} 秒、長さ {1} 秒", "начало {0} с, длина {1} с", "inicio {0} s, duración {1} s" },
        { "Pitch snap", "Pitch snap", "音高吸附", "ピッチをスナップ", "Привязка высоты тона", "Ajuste magnético del tono" },
        { "Modulation depth", "Modulation depth", "调制深度", "モジュレーションの深さ", "Глубина модуляции", "Profundidad de modulación" },
        { "Drift correction", "Drift correction", "漂移修正", "ドリフト補正", "Коррекция дрейфа", "Corrección de deriva" },
        { "Split note", "Split note", "音符分割", "ノートを分割", "Разделить ноту", "Dividir nota" },
        { "Merge notes", "Merge notes", "音符合并", "ノートを結合", "Объединить ноты", "Unir notas" },
        { "Hand-drawn curve", "Hand-drawn curve", "手绘曲线", "手描きカーブ", "Кривая, нарисованная вручную", "Curva dibujada a mano" },
        { "Draw note", "Draw note", "绘制音符", "ノートを描画", "Нарисовать ноту", "Dibujar nota" },
        { "Anchor correction", "Anchor correction", "锚点修正", "アンカー補正", "Коррекция якоря", "Corrección de ancla" },
        { "AUTO correction", "AUTO correction", "自动调音", "AUTO補正", "Автокоррекция", "Corrección automática" },
        { "Drag time handle", "Drag time handle", "拖动时间手柄", "タイムハンドルをドラッグ", "Перетащить маркер времени", "Arrastrar el controlador de tiempo" },
        { "Insert time handle", "Insert time handle", "插入时间手柄", "タイムハンドルを挿入", "Вставить маркер времени", "Insertar el controlador de tiempo" },
        { "Delete time handle", "Delete time handle", "删除时间手柄", "タイムハンドルを削除", "Удалить маркер времени", "Eliminar el controlador de tiempo" },
        { "Delete Clip", "Delete Clip", "删除片段", "クリップを削除", "Удалить клип", "Eliminar clip" },
        { "Move Clip", "Move Clip", "移动片段", "クリップを移動", "Переместить клип", "Mover clip" },
        { "Adjust Gain", "Adjust Gain", "调整增益", "ゲインを調整", "Изменить усиление", "Ajustar ganancia" },
        { "Trim Clip", "Trim Clip", "裁剪片段", "クリップをトリミング", "Обрезать клип", "Recortar clip" },
        { "Adjust Fade", "Adjust Fade", "调整淡变", "フェードを調整", "Изменить затухание", "Ajustar fundido" },
        { "Project Operation", "Project Operation", "工程操作", "プロジェクト操作", "Операция с проектом", "Operación del proyecto" },
        { "Another project operation is already in progress.", "Another project operation is already in progress.", "另一个工程操作正在进行中。", "別のプロジェクト操作が進行中です。", "Другая операция с проектом уже выполняется.", "Ya hay otra operación del proyecto en curso." },
        { "Save Project Failed", "Save Project Failed", "保存工程失败", "プロジェクトを保存できませんでした", "Не удалось сохранить проект", "Error al guardar el proyecto" },
        { "Open Project Failed", "Open Project Failed", "打开工程失败", "プロジェクトを開けませんでした", "Не удалось открыть проект", "Error al abrir el proyecto" },
        { Keys::kSelectAudioFilesToImport, "Select audio files to import", "选择要导入的音频文件", "インポートするオーディオファイルを選択", "Выберите аудиофайлы для импорта", "Selecciona archivos de audio para importar" },
        { Keys::kChooseImportMode, "Choose Import Mode", "选择导入模式", "インポートモードを選択", "Выберите режим импорта", "Elegir modo de importación" },
        { Keys::kSelectedAudioFilesImportMode, "You selected {0} audio files. Choose an import mode.", "你选择了 {0} 个音频文件。请选择导入模式。", "{0}個のオーディオファイルを選択しました。インポートモードを選択してください。", "Вы выбрали аудиофайлов: {0}. Выберите режим импорта.", "Has seleccionado {0} archivos de audio. Elige un modo de importación." },
        { Keys::kImportSequentiallyToCurrentTrack, "Import Sequentially To Current Track", "按顺序导入到当前轨道", "現在のトラックに順番にインポート", "Импортировать последовательно в текущую дорожку", "Importar secuencialmente en la pista actual" },
        { Keys::kImportToSeparateTracks, "Import To Separate Tracks", "导入到独立轨道", "別々のトラックにインポート", "Импортировать в отдельные дорожки", "Importar en pistas separadas" },
        { Keys::kMaximumTrackCountReached, "Maximum track count reached ({0}). Cannot create more tracks.", "已达到最大轨道数（{0}），无法创建更多轨道。", "最大トラック数（{0}）に達したため、これ以上トラックを作成できません。", "Достигнуто максимальное число дорожек ({0}). Нельзя создать больше дорожек.", "Se alcanzó el máximo de pistas ({0}). No se pueden crear más pistas." },
        { Keys::kExportAudioFile, "Export Audio File", "导出音频文件", "オーディオファイルをエクスポート", "Экспорт аудиофайла", "Exportar archivo de audio" },
        { Keys::kOverwriteExistingFile, "Overwrite Existing File?", "覆盖现有文件？", "既存のファイルを上書きしますか？", "Перезаписать существующий файл?", "¿Sobrescribir el archivo existente?" },
        { Keys::kOverwriteExistingFileMessage, "The target file already exists. Overwrite it?", "目标文件已存在。要覆盖它吗？", "対象ファイルは既に存在します。上書きしますか？", "Целевой файл уже существует. Перезаписать его?", "El archivo de destino ya existe. ¿Sobrescribirlo?" },
        { Keys::kOverwriteExistingProject, "Overwrite Existing Project?", "覆盖现有工程？", "既存のプロジェクトを上書きしますか？", "Перезаписать существующий проект?", "¿Sobrescribir el proyecto existente?" },
        { Keys::kOverwriteExistingProjectMessage, "The target project file already exists. Overwrite it?", "目标工程文件已存在。要覆盖它吗？", "対象プロジェクトファイルは既に存在します。上書きしますか？", "Целевой файл проекта уже существует. Перезаписать его?", "El archivo de proyecto de destino ya existe. ¿Sobrescribirlo?" },
        { Keys::kProjectRootNodeInvalid, "Root node is not {0}", "根节点不是 {0}", "ルートノードが{0}ではありません", "Корневой узел не является {0}", "El nodo raíz no es {0}" },
        { Keys::kUnsupportedProjectFormat, "Unsupported project format version: {0} (supported {1}-{2})", "不支持的工程格式版本：{0}（支持 {1}-{2}）", "サポートされていないプロジェクト形式のバージョンです：{0}（サポート範囲 {1}-{2}）", "Неподдерживаемая версия формата проекта: {0} (поддерживается {1}-{2})", "Versión de formato de proyecto no compatible: {0} (compatible con {1}-{2})" },
        { Keys::kProjectInvalidDynamicEq, "Project contains invalid dynamic EqSettings", "工程包含无效的动态 EqSettings", "プロジェクトに無効な動的EqSettingsが含まれています", "Проект содержит недопустимые динамические EqSettings", "El proyecto contiene EqSettings dinámicos no válidos" },
        { Keys::kProjectMissingSettings, "Project is missing required ProjectSettings node", "工程缺少必需的 ProjectSettings 节点", "プロジェクトに必須のProjectSettingsノードがありません", "В проекте отсутствует обязательный узел ProjectSettings", "Falta el nodo ProjectSettings obligatorio del proyecto" },
        { Keys::kProjectSettingsMissingTimeSignature, "ProjectSettings is missing required timeSignatureNumerator or timeSignatureDenominator", "ProjectSettings 缺少必需的 timeSignatureNumerator 或 timeSignatureDenominator", "ProjectSettingsに必須のtimeSignatureNumeratorまたはtimeSignatureDenominatorがありません", "В ProjectSettings отсутствует обязательный timeSignatureNumerator или timeSignatureDenominator", "Falta timeSignatureNumerator o timeSignatureDenominator obligatorio en ProjectSettings" },
        { Keys::kProjectFileNotFound, "Project file not found: {0}", "找不到工程文件：{0}", "プロジェクトファイルが見つかりません：{0}", "Файл проекта не найден: {0}", "No se encontró el archivo de proyecto: {0}" },
        { Keys::kProjectParseFailed, "Failed to parse project file: {0} — {1}", "解析工程文件失败：{0} — {1}", "プロジェクトファイルの解析に失敗しました：{0} — {1}", "Не удалось разобрать файл проекта: {0} — {1}", "No se pudo analizar el archivo de proyecto: {0} — {1}" },
        { Keys::kProjectInvalidXml, "Invalid XML structure in: {0}", "文件中的 XML 结构无效：{0}", "次のファイルのXML構造が無効です：{0}", "Недопустимая структура XML в файле: {0}", "Estructura XML no válida en: {0}" },
        { Keys::kProjectCoreStoresUnavailable, "Cannot commit project: core stores unavailable", "无法提交工程：核心存储不可用", "プロジェクトを確定できません：コアストアを利用できません", "Нельзя применить проект: основные хранилища недоступны", "No se puede confirmar el proyecto: los almacenes principales no están disponibles" },
        { Keys::kProjectWriteFailed, "Failed to write project file: {0}", "写入工程文件失败：{0}", "プロジェクトファイルの書き込みに失敗しました：{0}", "Не удалось записать файл проекта: {0}", "No se pudo escribir el archivo de proyecto: {0}" },
        { Keys::kProjectNoMediaDirectory, "Cannot copy media: no media directory", "无法复制媒体：没有媒体目录", "メディアをコピーできません：メディアディレクトリがありません", "Нельзя скопировать медиа: каталог медиа отсутствует", "No se puede copiar el contenido multimedia: no hay directorio multimedia" },
        { Keys::kProjectMediaDirectoryCreateFailed, "Failed to create media directory: {0}", "创建媒体目录失败：{0}", "メディアディレクトリの作成に失敗しました：{0}", "Не удалось создать каталог медиа: {0}", "No se pudo crear el directorio multimedia: {0}" },
        { Keys::kProjectSourceFileNotFoundForCopy, "Source file not found for copy: {0}", "找不到要复制的源文件：{0}", "コピーするソースファイルが見つかりません：{0}", "Исходный файл для копирования не найден: {0}", "No se encontró el archivo de origen para copiar: {0}" },
        { Keys::kProjectMediaCopyFailed, "Failed to copy media file: {0} -> {1}", "复制媒体文件失败：{0} -> {1}", "メディアファイルのコピーに失敗しました：{0} -> {1}", "Не удалось скопировать медиафайл: {0} -> {1}", "No se pudo copiar el archivo multimedia: {0} -> {1}" },
        { Keys::kImportFailed, "Import Failed", "导入失败", "インポートに失敗しました", "Ошибка импорта", "Error de importación" },
        { "Draw note pitch curve", "Draw note pitch curve", "绘制音符音高曲线", "ノートのピッチ曲線を描く", "Нарисовать кривую высоты ноты", "Dibujar la curva de tono de la nota" },
        { "Adjust note tail", "Adjust note tail", "微调音符尾段", "ノートの語尾を調整", "Настроить окончание ноты", "Ajustar el final de la nota" },
        { "Read selected clip range", "Read selected clip range", "朗读所选片段的时间范围", "選択したクリップの範囲を読み上げる", "Прочитать границы выбранного клипа", "Leer el intervalo del clip seleccionado" },
        { "Split selected clip at playhead", "Split selected clip at playhead", "在播放头处分割所选片段", "再生ヘッドで選択したクリップを分割", "Разделить выбранный клип в позиции воспроизведения", "Dividir el clip seleccionado en el cursor" },
        { "Export selected track at 48 kHz", "Export selected track at 48 kHz", "以 48 kHz 导出所选轨道", "選択したトラックを48 kHzで書き出す", "Экспортировать выбранную дорожку в 48 кГц", "Exportar la pista seleccionada a 48 kHz" },
        { "Tail starts at {0}, end offset {1} cents", "Tail starts at {0}, end offset {1} cents", "尾段起点 {0}，结尾调整 {1} 音分", "語尾の開始 {0}、終点の調整 {1} セント", "Начало окончания {0}, смещение конца {1} центов", "Inicio del tramo final {0}, ajuste final de {1} cents" },
        { "Curve point at {0}, offset {1} cents", "Curve point at {0}, offset {1} cents", "曲线位置 {0}，音高调整 {1} 音分", "曲線の位置 {0}、調整 {1} セント", "Точка кривой {0}, смещение {1} центов", "Punto de curva en {0}, ajuste de {1} cents" },
        { "No next drawn point", "No next drawn point", "没有下一个已画的点", "次の描画点はありません", "Следующей точки нет", "No hay otro punto posterior" },
        { "No previous drawn point", "No previous drawn point", "没有上一个已画的点", "前の描画点はありません", "Предыдущей точки нет", "No hay un punto anterior" },
        { "Point deleted", "Point deleted", "已删除当前点", "点を削除しました", "Точка удалена", "Punto eliminado" },
        { "No drawn point here", "No drawn point here", "这里没有已画的点", "この位置に描画点はありません", "В этой позиции нет точки", "No hay un punto en esta posición" },
        { "No draft edit to undo", "No draft edit to undo", "草稿中没有可撤销的修改", "下書きに取り消せる編集はありません", "В черновике нечего отменять", "No hay cambios del borrador para deshacer" },
        { "No draft edit to redo", "No draft edit to redo", "草稿中没有可重做的修改", "下書きにやり直せる編集はありません", "В черновике нечего повторять", "No hay cambios del borrador para rehacer" },
        { "Return to vocal draft", "Return to vocal draft", "返回人声草稿", "ボーカルの下書きに戻る", "Вернуться к черновику вокала", "Volver al borrador vocal" },
        { "Play or stop draft with accompaniment", "Play or stop draft with accompaniment", "播放或停止草稿与伴奏", "伴奏付きの下書きを再生・停止", "Воспроизвести или остановить черновик с аккомпанементом", "Reproducir o detener el borrador con acompañamiento" },
        { "No vocal draft", "No vocal draft", "目前没有人声草稿", "ボーカルの下書きがありません", "Нет черновика вокала", "No hay borrador vocal" },
        { "The vocal clip has changed. Start a new draft.", "The vocal clip has changed. Start a new draft.", "人声片段已更改，请重新开始草稿。", "ボーカルクリップが変更されました。下書きを新しく作成してください。", "Вокальный клип изменён. Начните новый черновик.", "El clip vocal ha cambiado. Inicia un nuevo borrador." },
        { "Draft resumed", "Draft resumed", "已返回草稿", "下書きを再開しました", "Работа с черновиком продолжена", "Borrador reanudado" },
        { "Return to your draft with Command Shift D. Return applies it. Escape discards it.", "Return to your draft with Command Shift D. Return applies it. Escape discards it.", "按 Command Shift D 返回草稿，回车应用，Escape 放弃。", "Command Shift D で下書きに戻ります。Return で適用、Escape で破棄します。", "Command Shift D возвращает к черновику. Return применяет, Escape отменяет.", "Command Shift D vuelve al borrador. Return lo aplica y Escape lo descarta." },
        { "Space starts or stops the draft with accompaniment. Command Shift D returns to the draft.", "Space starts or stops the draft with accompaniment. Command Shift D returns to the draft.", "空格播放或停止草稿与伴奏。Command Shift D 返回草稿。", "スペースで伴奏付きの下書きを再生・停止。Command Shift D で下書きに戻ります。", "Пробел запускает или останавливает черновик с аккомпанементом. Command Shift D возвращает к черновику.", "Espacio reproduce o detiene el borrador con acompañamiento. Command Shift D vuelve al borrador." },
        { "Draft mix unavailable", "Draft mix unavailable", "无法试听草稿与伴奏", "伴奏付きの試聴は利用できません", "Прослушивание черновика с аккомпанементом недоступно", "La mezcla de prueba no está disponible" },
        { "Draft edit undone", "Draft edit undone", "已撤销草稿修改", "下書きの編集を取り消しました", "Правка черновика отменена", "Cambio del borrador deshecho" },
        { "Draft edit redone", "Draft edit redone", "已重做草稿修改", "下書きの編集をやり直しました", "Правка черновика повторена", "Cambio del borrador rehecho" },
        { "F1 reads draft shortcuts.", "F1 reads draft shortcuts.", "按 F1 朗读草稿快捷键。", "F1で下書きの操作キーを読み上げます。", "F1 читает клавиши черновика.", "F1 lee los atajos del borrador." },
        { "Use the left and right brackets to visit drawn points. Delete removes the point at the cursor.", "Use the left and right brackets to visit drawn points. Delete removes the point at the cursor.", "左右方括号跳到上一个或下一个已画的点。Delete 删除当前位置的点。", "左右の角括弧で前後の描画点へ移動し、Deleteで現在の点を削除します。", "Квадратные скобки переходят по точкам. Delete удаляет текущую точку.", "Los corchetes recorren los puntos dibujados. Suprimir borra el punto del cursor." },
        { "P plays the draft. H includes the previous and next notes. Add Shift to hear the original first.", "P plays the draft. H includes the previous and next notes. Add Shift to hear the original first.", "按 P 听草稿，按 H 连前后音符一起听。加 Shift 会先播放原唱。", "Pで下書き、Hで前後のノートを含めて試聴します。Shiftを加えると最初に原音を再生します。", "P воспроизводит черновик, H добавляет соседние ноты. С Shift сначала звучит оригинал.", "P reproduce el borrador. H incluye las notas vecinas. Con Mayús se oye primero el original." },
        { "Undo and redo apply to this draft. I reads the time and cents.", "Undo and redo apply to this draft. I reads the time and cents.", "撤销和重做作用于当前草稿。按 I 朗读时间和音分。", "取り消しとやり直しはこの下書きに適用されます。Iで時間とセントを読み上げます。", "Отмена и повтор действуют в черновике. I читает время и центы.", "Deshacer y rehacer se aplican al borrador. I lee el tiempo y los cents." },
        { "Press P to hear the whole draft.", "Press P to hear the whole draft.", "按 P 试听整粒音的草稿。", "Pでノート全体の下書きを試聴します。", "Нажмите P, чтобы прослушать весь черновик ноты.", "Pulsa P para escuchar el borrador de la nota completa." },
        { "No pitch change", "No pitch change", "音高没有改变", "音高の変更はありません", "Высота не изменилась", "Sin cambios de tono" },
        { "Pitch edit failed", "Pitch edit failed", "音高修改失败", "音高を変更できませんでした", "Не удалось изменить высоту", "No se pudo modificar el tono" },
        { "Start {0}, end {1}, duration {2}", "Start {0}, end {1}, duration {2}", "起点 {0}，终点 {1}，时长 {2}", "開始 {0}、終了 {1}、長さ {2}", "Начало {0}, конец {1}, длительность {2}", "Inicio {0}, fin {1}, duración {2}" },
        { "Clip navigation and editing", "Clip navigation and editing", "片段导航与编辑", "クリップの移動と編集", "Навигация и правка клипов", "Navegación y edición de clips" },
        { "Previous clip on selected track", "Previous clip on selected track", "所选轨道的上一个片段", "選択トラックの前のクリップ", "Предыдущий клип на выбранной дорожке", "Clip anterior de la pista seleccionada" },
        { "Next clip on selected track", "Next clip on selected track", "所选轨道的下一个片段", "選択トラックの次のクリップ", "Следующий клип на выбранной дорожке", "Clip siguiente de la pista seleccionada" },
        { "Find clip by name or time...", "Find clip by name or time...", "按名称或时间查找片段…", "名前や時間でクリップを探す…", "Найти клип по имени или времени…", "Buscar clip por nombre o tiempo…" },
        { "Rename selected clip...", "Rename selected clip...", "重命名所选片段…", "選択したクリップの名前を変更…", "Переименовать выбранный клип…", "Cambiar nombre del clip seleccionado…" },
        { "Move clip start earlier by 10 ms", "Move clip start earlier by 10 ms", "把片段起点提前 10 毫秒", "開始を10 ms早める", "Сдвинуть начало клипа на 10 мс раньше", "Adelantar el inicio del clip 10 ms" },
        { "Move clip start later by 10 ms", "Move clip start later by 10 ms", "把片段起点推后 10 毫秒", "開始を10 ms遅らせる", "Сдвинуть начало клипа на 10 мс позже", "Retrasar el inicio del clip 10 ms" },
        { "Move clip end earlier by 10 ms", "Move clip end earlier by 10 ms", "把片段终点提前 10 毫秒", "終了を10 ms早める", "Сдвинуть конец клипа на 10 мс раньше", "Adelantar el final del clip 10 ms" },
        { "Move clip end later by 10 ms", "Move clip end later by 10 ms", "把片段终点推后 10 毫秒", "終了を10 ms遅らせる", "Сдвинуть конец клипа на 10 мс позже", "Retrasar el final del clip 10 ms" },
        { "Audition around clip start", "Audition around clip start", "试听片段起点前后", "開始位置の前後を試聴", "Прослушать перед началом и после него", "Escuchar alrededor del inicio del clip" },
        { "Audition around clip end", "Audition around clip end", "试听片段终点前后", "終了位置の前後を試聴", "Прослушать перед концом и после него", "Escuchar alrededor del final del clip" },
        { "Clip name or project time", "Clip name or project time", "片段名称或工程时间", "クリップ名またはプロジェクトの時間", "Имя клипа или время проекта", "Nombre del clip o tiempo del proyecto" },
        { "Filter the clips, then press Tab to choose a result.", "Filter the clips, then press Tab to choose a result.", "筛选片段后，按 Tab 选择结果。", "絞り込んだら Tab で結果に移動します。", "Отфильтруйте клипы и нажмите Tab, чтобы выбрать результат.", "Filtra los clips y pulsa Tab para elegir un resultado." },
        { "Matching clips", "Matching clips", "匹配的片段", "一致するクリップ", "Подходящие клипы", "Clips coincidentes" },
        { "No matching clips", "No matching clips", "没有匹配的片段", "一致するクリップがありません", "Совпадающие клипы не найдены", "No hay clips coincidentes" },
        { "Clip name", "Clip name", "片段名称", "クリップ名", "Имя клипа", "Nombre del clip" },
        { "Clip renamed to {0}", "Clip renamed to {0}", "片段已重命名为 {0}", "クリップ名を {0} に変更しました", "Новое имя клипа: {0}", "El clip ahora se llama {0}" },
        { "Rename clip", "Rename clip", "重命名片段", "クリップ名を変更", "Переименовать клип", "Cambiar nombre del clip" },
        { "Start {0}, duration {1}", "Start {0}, duration {1}", "起点 {0}，时长 {1}", "開始 {0}、長さ {1}", "Начало {0}, длительность {1}", "Inicio {0}, duración {1}" },
        { "First clip on track", "First clip on track", "已到轨道的第一个片段", "トラックの最初のクリップです", "Первый клип на дорожке", "Primer clip de la pista" },
        { "Last clip on track", "Last clip on track", "已到轨道的最后一个片段", "トラックの最後のクリップです", "Последний клип на дорожке", "Último clip de la pista" },
        { "Clip boundary limit reached", "Clip boundary limit reached", "已到片段边界调整极限", "クリップ境界が調整限界に達しました", "Достигнут предел смещения границы клипа", "Se alcanzó el límite del borde del clip" },
        { "Read selected note details", "Read selected note details", "朗读所选音符详细资料", "選択したノートの詳細を読み上げる", "Прочитать сведения о выбранной ноте", "Leer detalles de la nota seleccionada" },
        { "Audition selected note", "Audition selected note", "试听所选音符", "選択したノートを試聴", "Прослушать выбранную ноту", "Escuchar la nota seleccionada" },
        { "Restore selected note pitch", "Restore selected note pitch", "恢复所选音符的原唱音高", "選択したノートの元の音高に戻す", "Вернуть исходную высоту выбранной ноты", "Restaurar el tono original de la nota" },
        { "Split selected note", "Split selected note", "分割所选音符", "選択したノートを分割", "Разделить выбранную ноту", "Dividir la nota seleccionada" },
        { "Merge selected note with next", "Merge selected note with next", "将所选音符与下一个合并", "選択したノートを次のノートと結合", "Объединить выбранную ноту со следующей", "Unir la nota seleccionada con la siguiente" },
        { "Reduce note modulation by 1%", "Reduce note modulation by 1%", "降低音符调变 1%", "ノートのモジュレーションを1%下げる", "Уменьшить модуляцию ноты на 1%", "Reducir la modulación de la nota un 1 %" },
        { "Increase note modulation by 1%", "Increase note modulation by 1%", "提高音符调变 1%", "ノートのモジュレーションを1%上げる", "Увеличить модуляцию ноты на 1%", "Aumentar la modulación de la nota un 1 %" },
        { "Lower note volume by 0.1 dB", "Lower note volume by 0.1 dB", "降低音符音量 0.1 dB", "ノートの音量を0.1 dB下げる", "Уменьшить громкость ноты на 0,1 дБ", "Bajar el volumen de la nota 0,1 dB" },
        { "Raise note volume by 0.1 dB", "Raise note volume by 0.1 dB", "提高音符音量 0.1 dB", "ノートの音量を0.1 dB上げる", "Увеличить громкость ноты на 0,1 дБ", "Subir el volumen de la nota 0,1 dB" },
        { "Open selected note EQ", "Open selected note EQ", "打开所选音符的均衡器", "選択したノートのEQを開く", "Открыть эквалайзер выбранной ноты", "Abrir el ecualizador de la nota seleccionada" },
        { "Previous time handle", "Previous time handle", "上一个时间控制点", "前のタイムハンドル", "Предыдущий временной маркер", "Marcador temporal anterior" },
        { "Next time handle", "Next time handle", "下一个时间控制点", "次のタイムハンドル", "Следующий временной маркер", "Marcador temporal siguiente" },
        { "Read selected time handle", "Read selected time handle", "朗读所选时间控制点", "選択したタイムハンドルを読み上げる", "Прочитать выбранный временной маркер", "Leer el marcador temporal seleccionado" },
        { "Insert time handle at playhead", "Insert time handle at playhead", "在播放头插入时间控制点", "再生ヘッドにタイムハンドルを挿入", "Добавить временной маркер в позиции курсора", "Insertar marcador temporal en el cursor" },
        { "Move time handle earlier by 10 ms", "Move time handle earlier by 10 ms", "把时间控制点提前 10 毫秒", "タイムハンドルを10 ms早める", "Сдвинуть временной маркер на 10 мс раньше", "Adelantar el marcador temporal 10 ms" },
        { "Move time handle later by 10 ms", "Move time handle later by 10 ms", "把时间控制点推后 10 毫秒", "タイムハンドルを10 ms遅らせる", "Сдвинуть временной маркер на 10 мс позже", "Retrasar el marcador temporal 10 ms" },
        { "Remove selected time handle", "Remove selected time handle", "删除所选时间控制点", "選択したタイムハンドルを削除", "Удалить выбранный временной маркер", "Eliminar el marcador temporal seleccionado" },
        { "No editable time grid", "No editable time grid", "没有可编辑的时间网格", "編集可能なタイムグリッドがありません", "Нет редактируемой временной сетки", "No hay una rejilla temporal editable" },
        { "Time handle at {0} seconds", "Time handle at {0} seconds", "时间控制点位于 {0} 秒", "タイムハンドルは{0}秒", "Временной маркер: {0} с", "Marcador temporal en {0} segundos" },
        { "Place the playhead inside the clip", "Place the playhead inside the clip", "请把播放头放在片段以内", "再生ヘッドをクリップ内に移動してください", "Поместите курсор внутрь клипа", "Coloca el cursor dentro del clip" },
        { "Cannot insert a time handle here", "Cannot insert a time handle here", "此处无法插入时间控制点", "ここにはタイムハンドルを挿入できません", "Здесь нельзя добавить временной маркер", "No se puede insertar un marcador temporal aquí" },
        { "Time handle inserted at {0} seconds", "Time handle inserted at {0} seconds", "已在 {0} 秒插入时间控制点", "{0}秒にタイムハンドルを挿入しました", "Временной маркер добавлен на {0} с", "Marcador temporal insertado en {0} segundos" },
        { "No time handle in that direction", "No time handle in that direction", "该方向没有时间控制点", "その方向にタイムハンドルはありません", "В этом направлении нет временных маркеров", "No hay marcadores temporales en esa dirección" },
        { "No time handle selected", "No time handle selected", "没有选中时间控制点", "タイムハンドルが選択されていません", "Временной маркер не выбран", "Ningún marcador temporal seleccionado" },
        { "Time handle removed", "Time handle removed", "已删除时间控制点", "タイムハンドルを削除しました", "Временной маркер удалён", "Marcador temporal eliminado" },
        { "Cannot remove time handle", "Cannot remove time handle", "无法删除时间控制点", "タイムハンドルを削除できません", "Не удалось удалить временной маркер", "No se puede eliminar el marcador temporal" },
        { "Time handle boundary reached", "Time handle boundary reached", "已到时间控制点调整极限", "タイムハンドルが調整限界に達しました", "Достигнут предел смещения временного маркера", "Se alcanzó el límite del marcador temporal" },
        { "Read current editing position", "Read current editing position", "朗读当前编辑位置", "Read current editing position", "Read current editing position", "Read current editing position" },
        { "Edit pitch by time", "Edit pitch by time", "按时间编辑音高", "Edit pitch by time", "Edit pitch by time", "Edit pitch by time" },
        { "Add missed note by time...", "Add missed note by time...", "按时间补画漏掉的音符…", "Add missed note by time...", "Add missed note by time...", "Add missed note by time..." },
        { "Draw pitch line between two anchors...", "Draw pitch line between two anchors...", "在两个锚点之间画音高线…", "Draw pitch line between two anchors...", "Draw pitch line between two anchors...", "Draw pitch line between two anchors..." },
        { "Set a single pitch anchor by time...", "Set a single pitch anchor by time...", "按时间设置单个音高锚点…", "時間を指定してピッチアンカーを設定…", "Установить точку высоты по времени…", "Fijar un anclaje de tono por tiempo…" },
        { "Anchor time", "Anchor time", "锚点时间", "アンカーの時間", "Время точки", "Tiempo del anclaje" },
        { "Restore pitch in a time range...", "Restore pitch in a time range...", "还原选定时间范围的音高…", "Restore pitch in a time range...", "Restore pitch in a time range...", "Restore pitch in a time range..." },
        { "Use project time in seconds or minutes:seconds.", "Use project time in seconds or minutes:seconds.", "请输入工程时间，可用秒数或分钟与秒。", "Use project time in seconds or minutes:seconds.", "Use project time in seconds or minutes:seconds.", "Use project time in seconds or minutes:seconds." },
        { "Range start", "Range start", "范围起点", "Range start", "Range start", "Range start" },
        { "Range end", "Range end", "范围终点", "Range end", "Range end", "Range end" },
        { "Pitch or first anchor pitch, for example A4", "Pitch or first anchor pitch, for example A4", "音符或起点锚点的音高，例如 A4", "Pitch or first anchor pitch, for example A4", "Pitch or first anchor pitch, for example A4", "Pitch or first anchor pitch, for example A4" },
        { "Last anchor pitch", "Last anchor pitch", "终点锚点的音高", "Last anchor pitch", "Last anchor pitch", "Last anchor pitch" },
        { "Listen before applying", "Listen before applying", "套用前试听", "Listen before applying", "Listen before applying", "Listen before applying" },
        { "Enter valid start and end times", "Enter valid start and end times", "请输入有效的起点和终点", "Enter valid start and end times", "Enter valid start and end times", "Enter valid start and end times" },
        { "Enter a pitch such as A4 or MIDI number 69", "Enter a pitch such as A4 or MIDI number 69", "请输入音高，例如 A4 或 MIDI 编号 69", "Enter a pitch such as A4 or MIDI number 69", "Enter a pitch such as A4 or MIDI number 69", "Enter a pitch such as A4 or MIDI number 69" },
        { "The vocal clip has changed. Reopen this dialog.", "The vocal clip has changed. Reopen this dialog.", "人声片段已更改，请重新打开对话框。", "The vocal clip has changed. Reopen this dialog.", "The vocal clip has changed. Reopen this dialog.", "The vocal clip has changed. Reopen this dialog." },
        { "Enter an increasing time range inside the selected clip", "Enter an increasing time range inside the selected clip", "请在所选片段内输入有效范围，终点必须晚于起点", "Enter an increasing time range inside the selected clip", "Enter an increasing time range inside the selected clip", "Enter an increasing time range inside the selected clip" },
        { "A note must cover at least 20 milliseconds of source audio", "A note must cover at least 20 milliseconds of source audio", "音符必须涵盖至少 20 毫秒的原始音频", "A note must cover at least 20 milliseconds of source audio", "A note must cover at least 20 milliseconds of source audio", "A note must cover at least 20 milliseconds of source audio" },
        { "That range overlaps an existing note", "That range overlaps an existing note", "该范围与现有音符重叠", "That range overlaps an existing note", "That range overlaps an existing note", "That range overlaps an existing note" },
        { "Note added", "Note added", "音符已加入", "Note added", "Note added", "Note added" },
        { "The range is too short to edit", "The range is too short to edit", "范围太短，无法编辑", "The range is too short to edit", "The range is too short to edit", "The range is too short to edit" },
        { "There is no pitch correction in that range", "There is no pitch correction in that range", "该范围内没有音高校正", "There is no pitch correction in that range", "There is no pitch correction in that range", "There is no pitch correction in that range" },
        { "There is no editable pitch in that range", "There is no editable pitch in that range", "该范围内没有可编辑的音高", "There is no editable pitch in that range", "There is no editable pitch in that range", "There is no editable pitch in that range" },
        { "Pitch correction removed from the selected range", "Pitch correction removed from the selected range", "已移除所选范围内的音高校正", "Pitch correction removed from the selected range", "Pitch correction removed from the selected range", "Pitch correction removed from the selected range" },
        { "Pitch anchors applied", "Pitch anchors applied", "已套用音高锚点", "Pitch anchors applied", "Pitch anchors applied", "Pitch anchors applied" },
        { "Pitch analysis is running", "Pitch analysis is running", "正在分析音高", "Pitch analysis is running", "Pitch analysis is running", "Pitch analysis is running" },
        { "Pitch analysis failed", "Pitch analysis failed", "音高分析失败", "Pitch analysis failed", "Pitch analysis failed", "Pitch analysis failed" },
        { "Pitch analysis has not started", "Pitch analysis has not started", "尚未开始分析音高", "Pitch analysis has not started", "Pitch analysis has not started", "Pitch analysis has not started" },
        { "No notes detected in this clip", "No notes detected in this clip", "此片段没有检测到音符", "No notes detected in this clip", "No notes detected in this clip", "No notes detected in this clip" },
        { "Notes selected: {0}", "Notes selected: {0}", "选中了 {0} 个音符", "Notes selected: {0}", "Notes selected: {0}", "Notes selected: {0}" },
        { "Editing a vocal draft", "Editing a vocal draft", "正在编辑人声草稿", "Editing a vocal draft", "Editing a vocal draft", "Editing a vocal draft" },
        { "Vocal draft paused. Command Shift D to resume", "Vocal draft paused. Command Shift D to resume", "人声草稿已暂停。按 Command Shift D 继续", "Vocal draft paused. Command Shift D to resume", "Vocal draft paused. Command Shift D to resume", "Vocal draft paused. Command Shift D to resume" },
        { "Vocal draft applied", "Vocal draft applied", "已套用人声草稿", "Vocal draft applied", "Vocal draft applied", "Vocal draft applied" },
        { "Vocal draft discarded", "Vocal draft discarded", "已放弃人声草稿", "Vocal draft discarded", "Vocal draft discarded", "Vocal draft discarded" },
        { "Pitch adjustment cancelled", "Pitch adjustment cancelled", "已取消音高调整", "Pitch adjustment cancelled", "Pitch adjustment cancelled", "Pitch adjustment cancelled" },
        { "Pitch adjustment applied", "Pitch adjustment applied", "已套用音高调整", "Pitch adjustment applied", "Pitch adjustment applied", "Pitch adjustment applied" },
        { "Selection changed. Pitch adjustment was not applied", "Selection changed. Pitch adjustment was not applied", "选取已更改，未能套用音高调整", "Selection changed. Pitch adjustment was not applied", "Selection changed. Pitch adjustment was not applied", "Selection changed. Pitch adjustment was not applied" },
        { "Extend selection to previous time handle", "Extend selection to previous time handle", "把上一个时间控制点加入选区", "Extend selection to previous time handle", "Extend selection to previous time handle", "Extend selection to previous time handle" },
        { "Extend selection to next time handle", "Extend selection to next time handle", "把下一个时间控制点加入选区", "Extend selection to next time handle", "Extend selection to next time handle", "Extend selection to next time handle" },
        { "{0} time handles selected", "{0} time handles selected", "选中了 {0} 个时间控制点", "{0} time handles selected", "{0} time handles selected", "{0} time handles selected" },
        { "Select one time handle to remove it", "Select one time handle to remove it", "请先选中一个时间控制点再删除", "Select one time handle to remove it", "Select one time handle to remove it", "Select one time handle to remove it" },
        { "Move selected time handles", "Move selected time handles", "移动所选时间控制点", "Move selected time handles", "Move selected time handles", "Move selected time handles" },
        { "Clip split at {0}", "Clip split at {0}", "已在 {0} 分割片段", "{0}でクリップを分割しました", "Клип разделён в {0}", "Clip dividido en {0}" },
        { "Cannot split a time-stretched clip", "Cannot split a time-stretched clip", "已调整时间伸缩的片段无法分割", "タイムストレッチしたクリップは分割できません", "Нельзя разделить растянутый по времени клип", "No se puede dividir un clip con estiramiento temporal" },
        { "Pitch analysis is required before splitting", "Pitch analysis is required before splitting", "请先完成音高分析，再分割片段", "分割する前にピッチ解析が必要です", "Перед разделением нужен анализ высоты", "Analiza el tono antes de dividir el clip" },
        { "Leave more than 0.1 seconds on each side of the split", "Leave more than 0.1 seconds on each side of the split", "请在分割点两侧各保留超过 0.1 秒", "分割点の前後に0.1秒を超える長さが必要です", "Оставьте более 0,1 секунды с каждой стороны", "Deja más de 0,1 segundos a cada lado" },
        { "Left and right move in time. Up and down adjust pitch. I reads the point. Return applies. Escape cancels.", "Left and right move in time. Up and down adjust pitch. I reads the point. Return applies. Escape cancels.", "左右键移动时间，上下键调整音高。按 I 朗读当前点，回车应用，Escape 取消。", "左右キーで時間を移動、上下キーで音高を調整。Iで読み上げ、Returnで適用、Escapeで取消。", "Влево и вправо — время. Вверх и вниз — высота. I — прочитать точку. Enter — применить. Escape — отменить.", "Izquierda y derecha mueven el tiempo. Arriba y abajo ajustan el tono. I lee el punto. Retorno aplica. Escape cancela." },
        { "Export Complete", "Export Complete", "导出完成", "エクスポート完了", "Экспорт завершён", "Exportación completada" },
        { "Export selected track from project start...", "Export selected track from project start...", "从工程起点导出所选轨道…", "選択したトラックをプロジェクトの先頭から書き出す…", "Экспортировать выбранную дорожку с начала проекта…", "Exportar la pista seleccionada desde el inicio del proyecto…" },
        { "Export {0} from project start", "Export {0} from project start", "从工程起点导出{0}", "プロジェクトの先頭から{0}を書き出す", "Экспорт с начала проекта — {0}", "Exportar {0} desde el inicio del proyecto" },
        { "The selected track is no longer available", "The selected track is no longer available", "所选轨道已不存在", "選択したトラックはもうありません", "Выбранная дорожка больше недоступна", "La pista seleccionada ya no está disponible" },
        { "{0} exported from project start. Duration {1} seconds. Saved to {2}", "{0} exported from project start. Duration {1} seconds. Saved to {2}", "已从工程起点导出{0}。时长 {1} 秒。已保存到 {2}", "{0}をプロジェクトの先頭から書き出しました。長さは{1}秒です。保存先は{2}です。", "{0}. Экспорт с начала проекта завершён. Длительность — {1} с. Файл сохранён в {2}", "Se ha exportado {0} desde el inicio del proyecto. Duración de {1} segundos. Archivo guardado en {2}" },
        { " has been exported to: ", " has been exported to: ", " 已导出到: ", " のエクスポート先：", " экспортирован в: ", " se ha exportado a: " },
        { "Could not export audio to ", "Could not export audio to ", "无法导出音频到 ", "オーディオを次の場所にエクスポートできませんでした：", "Не удалось экспортировать аудио в ", "No se pudo exportar el audio a " },
        { "\nReason: ", "\nReason: ", "\n原因: ", "\n原因：", "\nПричина: ", "\nMotivo: " },
        { Keys::kExportFailed, "Export Failed", "导出失败", "エクスポートに失敗しました", "Ошибка экспорта", "Error de exportación" },
        { "Overwrite", "Overwrite", "覆盖", "上書き", "Перезаписать", "Sobrescribir" },
        { "Current project has unsaved changes", "Current project has unsaved changes", "当前工程尚未保存", "現在のプロジェクトに未保存の変更があります", "В текущем проекте есть несохранённые изменения", "El proyecto actual tiene cambios sin guardar" },
        { "Save changes to the current project before opening another?", "Save changes to the current project before opening another?", "打开其他工程前，是否保存当前工程的更改？", "別のプロジェクトを開く前に、現在の変更を保存しますか？", "Сохранить изменения текущего проекта перед открытием другого?", "¿Guardar los cambios del proyecto actual antes de abrir otro?" },
        { "Save", "Save", "保存", "保存", "Сохранить", "Guardar" },
        { "Do Not Save", "Do Not Save", "不保存", "保存しない", "Не сохранять", "No guardar" },
        { "File name", "File name", "文件名", "ファイル名", "Имя файла", "Nombre de archivo" },
        { "These files could not be copied into OpenTune:", "These files could not be copied into OpenTune:", "以下文件无法复制到 OpenTune：", "次のファイルを OpenTune にコピーできませんでした：", "Не удалось скопировать эти файлы в OpenTune:", "No se pudieron copiar estos archivos a OpenTune:" },
    };
    
    for (const auto& t : translations)
    {
        if (strcmp(t.key, key) == 0)
        {
            switch (lang)
            {
                case Language::English:  return juce::String::fromUTF8(t.en);
                case Language::Chinese:  return juce::String::fromUTF8(t.zh);
                case Language::Japanese: return juce::String::fromUTF8(t.ja);
                case Language::Russian:  return juce::String::fromUTF8(t.ru);
                case Language::Spanish:  return juce::String::fromUTF8(t.es);
                default: return juce::String::fromUTF8(t.en);
            }
        }
    }
    
    return juce::String::fromUTF8(key);
}

inline juce::String get(const char* key)
{
    return get(LocalizationManager::getInstance().resolveLanguage(), key);
}

inline juce::String format(const juce::String& pattern, const juce::String& arg0)
{
    return pattern.replace("{0}", arg0);
}

inline juce::String format(const juce::String& pattern, const juce::String& arg0, const juce::String& arg1)
{
    return pattern.replace("{0}", arg0).replace("{1}", arg1);
}

inline juce::String format(const juce::String& pattern,
                           const juce::String& arg0,
                           const juce::String& arg1,
                           const juce::String& arg2)
{
    return pattern.replace("{0}", arg0).replace("{1}", arg1).replace("{2}", arg2);
}

}

#define LOC(key) OpenTune::Loc::get(OpenTune::Loc::Keys::key)
#define LOC_KEY(key) OpenTune::Loc::get(key)
#define LOC_RAW(key) OpenTune::Loc::get(OpenTune::LocalizationManager::getInstance().resolveLanguage(), key)

}
