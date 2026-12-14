#include "MenuBarComponent.h"
#include "../KeyboardTuningCommands.h"
#include "../PluginProcessor.h"
#include "UIColors.h"
#include "../../Utils/LocalizationManager.h"

namespace OpenTune {

MenuBarComponent::MenuBarComponent(OpenTuneAudioProcessor& processor, Profile profile)
    : processor_(processor)
    , profile_(profile)
{
    menuBar_.setModel(this);
    addAndMakeVisible(menuBar_);
}

MenuBarComponent::~MenuBarComponent()
{
    menuBar_.setModel(nullptr);
}

void MenuBarComponent::paint(juce::Graphics& g)
{
    juce::ignoreUnused(g);
}

void MenuBarComponent::resized()
{
    menuBar_.setBounds(getLocalBounds());
}

void MenuBarComponent::addListener(Listener* listener)
{
    listeners_.add(listener);
}

void MenuBarComponent::removeListener(Listener* listener)
{
    listeners_.remove(listener);
}

void MenuBarComponent::refreshLocalizedText()
{
    // JUCE 会自动重新调用 getMenuBarNames() 和 getMenuForIndex()
    menuItemsChanged();
}

void MenuBarComponent::setNoteNameMode(NoteNameMode noteNameMode)
{
    if (noteNameMode_ == noteNameMode) {
        return;
    }

    noteNameMode_ = noteNameMode;
    menuItemsChanged();
}

void MenuBarComponent::setShowUnvoicedFrames(bool shouldShow)
{
    if (showUnvoicedFrames_ == shouldShow) {
        return;
    }

    showUnvoicedFrames_ = shouldShow;
    menuItemsChanged();
}

void MenuBarComponent::setShowPianoKeyboard(bool shouldShow)
{
    if (showPianoKeyboard_ == shouldShow) return;
    showPianoKeyboard_ = shouldShow;
    menuItemsChanged();
}

void MenuBarComponent::setScaleAssistEnabled(bool enabled)
{
    if (scaleAssistEnabled_ == enabled) return;
    scaleAssistEnabled_ = enabled;
    menuItemsChanged();
}

void MenuBarComponent::setProfile(Profile profile)
{
    if (profile_ == profile)
        return;
    profile_ = profile;
    menuItemsChanged();
}

juce::StringArray MenuBarComponent::getMenuBarNames()
{
    return { LOC(kFile), LOC(kEdit), LOC(kView) };
}

juce::PopupMenu MenuBarComponent::getMenuForIndex(int topLevelMenuIndex, const juce::String&)
{
    juce::PopupMenu menu;

    switch (topLevelMenuIndex)
    {
        case 0:  // File
        {
            if (profile_ == Profile::Standalone) {
                menu.addItem(ImportAudio, LOC(kImportAudio));
                if (standaloneKeyboardCommands != nullptr) {
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::importVocal,
                                        LOC_RAW("Import vocal and open notes..."));
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::openNotes,
                                        LOC_RAW("Open notes for keyboard tuning"));
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::nextNote, LOC_RAW("Next note"));
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::previousNote, LOC_RAW("Previous note"));
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::compareNote,
                                        LOC_RAW("Compare original and tuned note"));
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::playPause, LOC(kPlayPause));
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::readEditingContext);
                    juce::PopupMenu noteEditing;
                    noteEditing.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::trackpadPitch);
                    noteEditing.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::drawCurve);
                    noteEditing.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::editTail);
                    noteEditing.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::returnToDraft);
                    noteEditing.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::draftMix);
                    for (size_t i = 0; i < KeyboardTuningCommands::noteAdjustments.size(); ++i) {
                        const auto& edit = KeyboardTuningCommands::noteAdjustments[i];
                        const juce::KeyPress key(edit.key, edit.shift ? juce::ModifierKeys::shiftModifier : 0, 0);
                        noteEditing.addCommandItem(standaloneKeyboardCommands,
                            KeyboardTuningCommands::firstNoteAdjustment + static_cast<int>(i),
                            LOC_RAW(edit.name) + " (" + key.getTextDescription() + ")");
                    }
                    for (int id = KeyboardTuningCommands::noteDetails; id <= KeyboardTuningCommands::noteEq; ++id)
                        noteEditing.addCommandItem(standaloneKeyboardCommands, id);
                    menu.addSubMenu(LOC_RAW("Adjust selected note"), noteEditing);
                    juce::PopupMenu rangeEditing;
                    for (int id = KeyboardTuningCommands::addNoteByTime; id <= KeyboardTuningCommands::addSingleAnchorByTime; ++id)
                        rangeEditing.addCommandItem(standaloneKeyboardCommands, id);
                    menu.addSubMenu(LOC_RAW("Edit pitch by time"), rangeEditing);
                    menu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::autoCorrect);
                    juce::PopupMenu timeEditing;
                    for (int id = KeyboardTuningCommands::previousTimeHandle; id <= KeyboardTuningCommands::extendNextTimeHandle; ++id)
                        timeEditing.addCommandItem(standaloneKeyboardCommands, id);
                    menu.addSubMenu(LOC(kToolTimeTool), timeEditing);
                    juce::PopupMenu clipEditing;
                    for (int id = KeyboardTuningCommands::previousClip; id <= KeyboardTuningCommands::auditionClipEnd; ++id)
                        clipEditing.addCommandItem(standaloneKeyboardCommands, id);
                    clipEditing.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::readClipRange);
                    clipEditing.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::splitSelectedClip);
                    menu.addSubMenu(LOC_RAW("Clip navigation and editing"), clipEditing);
                    juce::PopupMenu navigation;
                    for (int id = KeyboardTuningCommands::backFive; id <= KeyboardTuningCommands::readPosition; ++id)
                        navigation.addCommandItem(standaloneKeyboardCommands, id, LOC_RAW(KeyboardTuningCommands::navigationName(id)));
                    navigation.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::readClipRange);
                    navigation.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::splitSelectedClip);
                    menu.addSubMenu(LOC_RAW("Move playhead"), navigation);
                    juce::PopupMenu trackMix;
                    for (int id = KeyboardTuningCommands::readTrackMix; id <= KeyboardTuningCommands::resetTrackVolume; ++id)
                        trackMix.addCommandItem(standaloneKeyboardCommands, id, LOC_RAW(KeyboardTuningCommands::trackMixName(id)));
                    menu.addSubMenu(LOC_RAW("Track mix"), trackMix);
                }
                if (makeTrackMenu)
                    menu.addSubMenu(LOC_RAW("Select track"), makeTrackMenu());
                if (makeClipMenu)
                    menu.addSubMenu(LOC_RAW("Open clip in piano roll"), makeClipMenu());

                juce::PopupMenu exportMenu;
                exportMenu.addItem(ExportSelectedClip, LOC(kExportSelectedClip));
                if (standaloneKeyboardCommands)
                    exportMenu.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::exportAlignedTrack);
                else
                    exportMenu.addItem(ExportTrack, LOC(kExportTrack));
                exportMenu.addItem(ExportBus, LOC(kExportBus));
                if (standaloneKeyboardCommands) {
                    juce::PopupMenu higherRate;
                    higherRate.addItem(ExportClip48, LOC(kExportSelectedClip));
                    higherRate.addCommandItem(standaloneKeyboardCommands, KeyboardTuningCommands::exportTrack48);
                    higherRate.addItem(ExportBus48, LOC(kExportBus));
                    exportMenu.addSubMenu("48 kHz", higherRate);
                }
                menu.addSubMenu(LOC(kExportAudio), exportMenu);

                menu.addSeparator();
                menu.addItem(OpenProject, LOC(kOpenProject));
                if (!recentProjects_.empty()) {
                    juce::PopupMenu recentMenu;
                    int baseId = RecentProjectBase;
                    for (const auto& f : recentProjects_) {
                        recentMenu.addItem(baseId, f.getFileName());
                        ++baseId;
                    }
                    recentMenu.addSeparator();
                    recentMenu.addItem(ClearRecentProjects, LOC(kClearRecentProjects));
                    menu.addSubMenu(LOC(kRecentProjects), recentMenu);
                }
                menu.addSeparator();
                menu.addItem(SaveProject, LOC(kSaveProject));
                menu.addItem(SaveProjectAs, LOC(kSaveProjectAs));
                menu.addSeparator();
            }

            menu.addItem(ToggleAccessibilityMode, LOC(kAccessibilityMode), true,
                         processor_.getAppPreferences().getAccessibilityModeEnabled());
            menu.addItem(OpenPreferences, LOC(kOptions));
            menu.addSeparator();
            juce::PopupMenu helpMenu;
            helpMenu.addItem(OpenOnboarding, LOC(kOnboarding));
            helpMenu.addItem(OpenHelp, LOC(kUserGuide));
            menu.addSubMenu(LOC(kHelp), helpMenu);
            menu.addItem(OpenAbout, LOC(kAbout));
            break;
        }
        case 1:  // Edit
        {
            const bool canUndo = canUndoQuery ? canUndoQuery() : true;
            const bool canRedo = canRedoQuery ? canRedoQuery() : true;
            const auto shortcuts = processor_.getAppPreferences().getState().shared.shortcuts;
            const auto label = [&](const juce::String& name, KeyShortcutConfig::ShortcutId id) {
                const auto keys = KeyShortcutConfig::toCanonicalString(KeyShortcutConfig::getShortcutBinding(shortcuts, id))
                                      .replace("|", ", ");
                return keys.isEmpty() ? name : name + "  (" + keys + ")";
            };
            menu.addItem(EditUndo, label(LOC(kUndo), KeyShortcutConfig::ShortcutId::Undo), canUndo);
            menu.addItem(EditRedo, label(LOC(kRedo), KeyShortcutConfig::ShortcutId::Redo), canRedo);
            if (noteGenerationContext) {
                const auto snapshot = processor_.getContentSnapshot(noteGenerationContext().first);
                menu.addItem(EditRegenerateNotes, LOC(kRegenerateNotes),
                             snapshot != nullptr && ContentEditCommands::canGenerateNotesOnly(*snapshot));
            }
            break;
        }
        case 2:  // View
        {
            menu.addItem(ShowWaveform, LOC(kShowWaveform), true, processor_.getShowWaveform());
            menu.addItem(PianoKeyboard, LOC(kPianoKeyboard), true, showPianoKeyboard_);
            menu.addItem(ScaleBrightness, LOC(kScaleBrightness), true, scaleAssistEnabled_);

            juce::PopupMenu noteLabelMenu;
            noteLabelMenu.addItem(NoteNameModeShowAll, LOC(kNoteLabelsShowAll), true, noteNameMode_ == NoteNameMode::ShowAll);
            noteLabelMenu.addItem(NoteNameModeCOnly, LOC(kNoteLabelsCOnly), true, noteNameMode_ == NoteNameMode::COnly);
            noteLabelMenu.addItem(NoteNameModeHide, LOC(kNoteLabelsHide), true, noteNameMode_ == NoteNameMode::Hide);

            menu.addSeparator();
            menu.addSubMenu(LOC(kNoteLabels), noteLabelMenu);
            menu.addItem(ShowUnvoicedFrames, LOC(kShowUnvoicedFrames), true, showUnvoicedFrames_);

            juce::PopupMenu themeMenu;
            // themeMenu.addItem(ThemeBlueBreeze, LOC(kThemeBlueBreeze), true, UIColors::currentThemeId() == ThemeId::BlueBreeze);  // 临时隐藏
            // themeMenu.addItem(ThemeDarkBlueGrey, LOC(kThemeDarkBlueGrey), true, UIColors::currentThemeId() == ThemeId::DarkBlueGrey); // 临时隐藏
            themeMenu.addItem(ThemeAurora, LOC(kThemeAurora), true, UIColors::currentThemeId() == ThemeId::Aurora);
            // themeMenu.addItem(ThemeOverdose, LOC(kThemeOverdose), true, UIColors::currentThemeId() == ThemeId::Overdose);  // "升天" 暂时隐藏
            menu.addSeparator();
            menu.addSubMenu(LOC(kTheme), themeMenu);

            juce::PopupMenu uiZoomMenu;
            const int currentUiZoomPercent = processor_.getUiZoomPercent();
            uiZoomMenu.addItem(UiZoom75, "75%", true, currentUiZoomPercent == 75);
            uiZoomMenu.addItem(UiZoom90, "90%", true, currentUiZoomPercent == 90);
            uiZoomMenu.addItem(UiZoom100, "100%", true, currentUiZoomPercent == 100);
            uiZoomMenu.addItem(UiZoom110, "110%", true, currentUiZoomPercent == 110);
            uiZoomMenu.addItem(UiZoom125, "125%", true, currentUiZoomPercent == 125);
            uiZoomMenu.addItem(UiZoom150, "150%", true, currentUiZoomPercent == 150);
            menu.addSubMenu(LOC(kUiZoom), uiZoomMenu);

            if (profile_ == Profile::Standalone) {
                const auto currentTrailTheme = mouseTrailTheme_;
                juce::PopupMenu mouseTrailMenu;
                mouseTrailMenu.addItem(MouseTrailNone, LOC(kOff), true, currentTrailTheme == MouseTrailConfig::TrailTheme::None);
                mouseTrailMenu.addSeparator();
                mouseTrailMenu.addItem(MouseTrailClassic, LOC(kClassic), true, currentTrailTheme == MouseTrailConfig::TrailTheme::Classic);
                mouseTrailMenu.addItem(MouseTrailNeon, LOC(kNeon), true, currentTrailTheme == MouseTrailConfig::TrailTheme::Neon);
                mouseTrailMenu.addItem(MouseTrailFire, LOC(kFire), true, currentTrailTheme == MouseTrailConfig::TrailTheme::Fire);
                mouseTrailMenu.addItem(MouseTrailOcean, LOC(kOcean), true, currentTrailTheme == MouseTrailConfig::TrailTheme::Ocean);
                mouseTrailMenu.addItem(MouseTrailGalaxy, LOC(kGalaxy), true, currentTrailTheme == MouseTrailConfig::TrailTheme::Galaxy);
                mouseTrailMenu.addItem(MouseTrailCherryBlossom, LOC(kCherryBlossom), true, currentTrailTheme == MouseTrailConfig::TrailTheme::CherryBlossom);
                mouseTrailMenu.addItem(MouseTrailMatrix, LOC(kMatrix), true, currentTrailTheme == MouseTrailConfig::TrailTheme::Matrix);
                menu.addSubMenu(LOC(kMouseTrail), mouseTrailMenu);

                juce::PopupMenu cursorStyleMenu;
                cursorStyleMenu.addItem(CursorStyleSystem, LOC(kCursorStyleSystem), true, cursorStyle_ == CursorStyleId::System);
                cursorStyleMenu.addItem(CursorStyleAdwaita, LOC(kCursorStyleAdwaita), true, cursorStyle_ == CursorStyleId::Adwaita);
                cursorStyleMenu.addItem(CursorStyleCapitaine, LOC(kCursorStyleCapitaine), true, cursorStyle_ == CursorStyleId::Capitaine);
                cursorStyleMenu.addItem(CursorStyleBreeze, LOC(kCursorStyleBreeze), true, cursorStyle_ == CursorStyleId::Breeze);
                menu.addSubMenu(LOC(kMouseCursorStyle), cursorStyleMenu);

                juce::PopupMenu trackColorMenu;
                trackColorMenu.addItem(TrackColorsRandom, LOC(kTrackColorsRandom), true, trackColorMode_ == TrackColorMode::Random);
                trackColorMenu.addItem(TrackColorsCustom, LOC(kTrackColorsCustom), true, trackColorMode_ == TrackColorMode::Custom);
                menu.addSubMenu(LOC(kTrackColors), trackColorMenu);
            }
            break;
        }
        default:
            break;
    }

    return menu;
}

void MenuBarComponent::menuItemSelected(int menuItemID, int topLevelMenuIndex)
{
    juce::ignoreUnused(topLevelMenuIndex);
    switch (menuItemID)
    {
        case ImportAudio:
            // 触发导入音频，由PluginEditor处理文件选择、多选支持和导入模式询问
            listeners_.call([](Listener& l) { l.importAudioRequested(); });
            break;

        // 导出选项 - 使用ExportType枚举
        case ExportClip48:
            listeners_.call([](Listener& l) { l.exportAudioRequested(ExportType::SelectedClip48); });
            break;
        case ExportBus48:
            listeners_.call([](Listener& l) { l.exportAudioRequested(ExportType::Bus48); });
            break;
        case ExportSelectedClip:
            listeners_.call([](Listener& l) { l.exportAudioRequested(ExportType::SelectedClip); });
            break;
        case ExportTrack:
            listeners_.call([](Listener& l) { l.exportAudioRequested(ExportType::Track); });
            break;
        case ExportBus:
            listeners_.call([](Listener& l) { l.exportAudioRequested(ExportType::Bus); });
            break;

        case SaveProject:
            listeners_.call([](Listener& l) { l.saveProjectRequested(); });
            break;
        case SaveProjectAs:
            listeners_.call([](Listener& l) { l.saveProjectAsRequested(); });
            break;
        case OpenProject:
            listeners_.call([](Listener& l) { l.openProjectRequested(); });
            break;

        case ClearRecentProjects:
            listeners_.call([](Listener& l) { l.clearRecentProjectsRequested(); });
            break;

        case ToggleAccessibilityMode:
        {
            auto& preferences = processor_.getAppPreferences();
            ProcessingPreferencePatch patch;
            patch.accessibilityModeEnabled = !preferences.getAccessibilityModeEnabled();
            applyProcessingPreferencePatch(preferences, patch, {}, onSharedPreferencesChanged);
            menuItemsChanged();
            break;
        }

        case OpenPreferences:
            listeners_.call([](Listener& l) { l.preferencesRequested(); });
            break;

        case OpenHelp:
            listeners_.call([](Listener& l) { l.helpRequested(); });
            break;

        case OpenOnboarding:
            listeners_.call([](Listener& l) { l.onboardingRequested(); });
            break;

        case OpenAbout:
            listeners_.call([](Listener& l) { l.aboutRequested(); });
            break;

        case ShowWaveform:
        {
            bool newState = !processor_.getShowWaveform();
            processor_.setShowWaveform(newState);
            listeners_.call([newState](Listener& l) { l.showWaveformToggled(newState); });
            menuItemsChanged();
            break;
        }
        case PianoKeyboard:
        {
            const bool newState = !showPianoKeyboard_;
            listeners_.call([newState](Listener& l) { l.showPianoKeyboardToggled(newState); });
            break;
        }
        case ScaleBrightness:
        {
            const bool newState = !scaleAssistEnabled_;
            listeners_.call([newState](Listener& l) { l.scaleAssistToggled(newState); });
            break;
        }
        case NoteNameModeShowAll:
            listeners_.call([](Listener& l) { l.noteNameModeChanged(NoteNameMode::ShowAll); });
            menuItemsChanged();
            break;
        case NoteNameModeCOnly:
            listeners_.call([](Listener& l) { l.noteNameModeChanged(NoteNameMode::COnly); });
            menuItemsChanged();
            break;
        case NoteNameModeHide:
            listeners_.call([](Listener& l) { l.noteNameModeChanged(NoteNameMode::Hide); });
            menuItemsChanged();
            break;
        case ShowUnvoicedFrames:
        {
            const bool newState = !showUnvoicedFrames_;
            listeners_.call([newState](Listener& l) { l.showUnvoicedFramesToggled(newState); });
            menuItemsChanged();
            break;
        }
        case ThemeBlueBreeze:
            listeners_.call([](Listener& l) { l.themeChanged(ThemeId::BlueBreeze); });
            menuItemsChanged();
            break;
        case ThemeDarkBlueGrey:
            listeners_.call([](Listener& l) { l.themeChanged(ThemeId::DarkBlueGrey); });
            menuItemsChanged();
            break;
        case ThemeAurora:
            listeners_.call([](Listener& l) { l.themeChanged(ThemeId::Aurora); });
            menuItemsChanged();
            break;
        // case ThemeOverdose:  // "升天" 暂时隐藏
        //     listeners_.call([](Listener& l) { l.themeChanged(ThemeId::Overdose); });
        //     menuItemsChanged();
        //     break;
            
        case MouseTrailNone:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::None); });
            menuItemsChanged();
            break;
        case MouseTrailClassic:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::Classic); });
            menuItemsChanged();
            break;
        case MouseTrailNeon:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::Neon); });
            menuItemsChanged();
            break;
        case MouseTrailFire:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::Fire); });
            menuItemsChanged();
            break;
        case MouseTrailOcean:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::Ocean); });
            menuItemsChanged();
            break;
        case MouseTrailGalaxy:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::Galaxy); });
            menuItemsChanged();
            break;
        case MouseTrailCherryBlossom:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::CherryBlossom); });
            menuItemsChanged();
            break;
        case MouseTrailMatrix:
            listeners_.call([](Listener& l) { l.mouseTrailThemeChanged(MouseTrailConfig::TrailTheme::Matrix); });
            menuItemsChanged();
            break;

        case CursorStyleSystem:
            listeners_.call([](Listener& l) { l.cursorStyleChanged(CursorStyleId::System); });
            menuItemsChanged();
            break;
        case CursorStyleAdwaita:
            listeners_.call([](Listener& l) { l.cursorStyleChanged(CursorStyleId::Adwaita); });
            menuItemsChanged();
            break;
        case CursorStyleCapitaine:
            listeners_.call([](Listener& l) { l.cursorStyleChanged(CursorStyleId::Capitaine); });
            menuItemsChanged();
            break;
        case CursorStyleBreeze:
            listeners_.call([](Listener& l) { l.cursorStyleChanged(CursorStyleId::Breeze); });
            menuItemsChanged();
            break;

        case TrackColorsRandom:
            listeners_.call([](Listener& l) { l.trackColorModeChanged(TrackColorMode::Random); });
            menuItemsChanged();
            break;
        case TrackColorsCustom:
            listeners_.call([](Listener& l) { l.trackColorModeChanged(TrackColorMode::Custom); });
            menuItemsChanged();
            break;

        case UiZoom75:
            processor_.setUiZoomPercent(75);
            menuItemsChanged();
            break;
        case UiZoom90:
            processor_.setUiZoomPercent(90);
            menuItemsChanged();
            break;
        case UiZoom100:
            processor_.setUiZoomPercent(100);
            menuItemsChanged();
            break;
        case UiZoom110:
            processor_.setUiZoomPercent(110);
            menuItemsChanged();
            break;
        case UiZoom125:
            processor_.setUiZoomPercent(125);
            menuItemsChanged();
            break;
        case UiZoom150:
            processor_.setUiZoomPercent(150);
            menuItemsChanged();
            break;

        case EditUndo:
            listeners_.call([](Listener& l) { l.undoRequested(); });
            break;

        case EditRedo:
            listeners_.call([](Listener& l) { l.redoRequested(); });
            break;

        case EditRegenerateNotes: {
            const auto [key, params] = noteGenerationContext();
            processor_.getContentCommands()->generateNotesOnly(key, params);
            break;
        }

        default:
        {
            // Handle recent project items
            if (menuItemID >= RecentProjectBase && menuItemID < RecentProjectBase + static_cast<int>(recentProjects_.size())) {
                const auto index = static_cast<size_t>(menuItemID - RecentProjectBase);
                if (index < recentProjects_.size()) {
                    listeners_.call([&recentProjects = recentProjects_, index](Listener& l) {
                        l.openRecentProjectRequested(recentProjects[index]);
                    });
                }
            }
            break;
        }
    }
}

void MenuBarComponent::setTrackColorMode(TrackColorMode mode)
{
    if (trackColorMode_ == mode) return;
    trackColorMode_ = mode;
    menuItemsChanged();
}

void MenuBarComponent::setRecentProjects(const std::vector<juce::File>& recentFiles)
{
    recentProjects_ = recentFiles;
}

} // namespace OpenTune
