#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX
#endif

#include "PluginEditor.h"

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "UI/UIColors.h"
#include "UI/UiAssets.h"
#include "Editor/Preferences/SharedPreferencePages.h"
#include "Editor/Preferences/StandalonePreferencePages.h"
#include "Editor/Preferences/TabbedPreferencesDialog.h"
#include "Audio/AudioFormatRegistry.h"
#include "Audio/AsyncAudioLoader.h"
#include "StandaloneArrangementHelpers.h"
#include "Utils/ProjectSession.h"
#include "Utils/PlatformFileDialogs.h"
#include "Utils/DemoProject.h"
#include "Utils/DemoTourGate.h"
#include "Utils/TouchInput.h"
#include "Utils/PitchCurve.h"
#include "Utils/LegacyNoteGenerator.h"
#include "Utils/PitchControlConfig.h"
#include "Utils/AppLogger.h"
#include "Utils/LocalizationManager.h"
#include "Utils/EditorUiSync.h"
#include "Utils/ParameterPanelSync.h"
#include "Utils/PianoRollEditAction.h"
#include "Utils/PitchShiftSettings.h"
#include "Utils/PitchShiftEditAction.h"
#include "Editor/PitchShiftDialogContent.h"
#include "Editor/ConfirmDialogContent.h"
#include "Editor/AboutDialogContent.h"
#include "Editor/ComponentListenerSubscription.h"
#include "StandaloneAudioDeviceSync.h"
#include "StandaloneApp.h"
#include "KeyboardTuningCommands.h"
#include "KeyboardPitchRange.h"
#include "TimelineNavigation.h"
#include "Utils/TimeCoordinate.h"
#include "Content/StandaloneClipContent.h"
#include "Content/StandaloneContentRepository.h"
#include "StandaloneMediaOperations.h"
#include "Utils/KeyShortcutConfig.h"
#include "Utils/ScreenReaderAnnouncer.h"
#include "Utils/PlacementActions.h"
#if JucePlugin_Build_Standalone && defined(OPENTUNE_ENABLE_CONTROL_API)
#include "ControlEditorBridge.h"
#include "Control/ControlService.h"
#endif
#include <cmath>
#include <atomic>
#include <cstdlib>
#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <future>
#include <chrono>

namespace OpenTune {

struct OpenTuneAudioProcessorEditor::PendingExport {
    std::unique_ptr<StandaloneMediaOperations::ExportOperation> operation;
    juce::String targetName;
};

namespace {

constexpr int kHeartbeatHzIdle = 30;

// 100% 基线窗口尺寸（§4.4）：min 900×500，max 8192×4096（覆盖 4K/5K 显示器工作区，
// 最大化不再被旧上限 3000×2000 卡住），preferred 1200×900。
// 实际外层窗口尺寸在挂入默认 StandaloneFilterWindow 后按 settings 恢复/约束（§5.1）。
constexpr int kBaseMinWidth = 900;
constexpr int kBaseMinHeight = 500;
constexpr int kMaxWindowWidth = 8192;
constexpr int kMaxWindowHeight = 4096;
constexpr int kPreferredWidth = 1200;
constexpr int kPreferredHeight = 900;

juce::String projectErrorMessage(const Error& error)
{
    return error.context.empty()
        ? juce::String::fromUTF8(error.message.c_str())
        : juce::String::fromUTF8(error.context.c_str());
}

} // namespace

// 首次运行 Onboarding 的事件驱动触发器（替代 30Hz 轮询）。
class OnboardingVisibilityWatcher : public juce::ComponentMovementWatcher
{
public:
    using Callback = std::function<void()>;

    OnboardingVisibilityWatcher(juce::Component& watched, Callback callback)
        : juce::ComponentMovementWatcher(&watched), callback_(std::move(callback)) {}

    void componentMovedOrResized(bool, bool) override
    {
        if (callback_)
            callback_();
    }

    void componentPeerChanged() override
    {
        if (callback_)
            callback_();
    }

    void componentVisibilityChanged() override
    {
        if (callback_)
            callback_();
    }

private:
    Callback callback_;
};

// 监听当前最前面的模态组件关闭/销毁，延迟通知避免在模态状态切换或析构中重入。
class OnboardingModalWatcher : public juce::ComponentListener
{
public:
    using Callback = std::function<void()>;

    explicit OnboardingModalWatcher(Callback callback)
        : callback_(std::move(callback)) {}

    ~OnboardingModalWatcher() override
    {
        detach();
    }

    void watchCurrentModal()
    {
        auto* modal = juce::Component::getCurrentlyModalComponent(0);
        if (modal == watched_.getComponent())
            return;
        detach();
        if (modal != nullptr)
        {
            watched_ = juce::Component::SafePointer<juce::Component>(modal);
            modal->addComponentListener(this);
        }
    }

    void detach()
    {
        if (auto* watched = watched_.getComponent())
            watched->removeComponentListener(this);
        watched_ = nullptr;
    }

    void componentVisibilityChanged(juce::Component& component) override
    {
        if (&component == watched_.getComponent() && !component.isShowing())
            notify();
    }

    void componentBeingDeleted(juce::Component& component) override
    {
        if (&component == watched_.getComponent())
        {
            watched_ = nullptr;
            notify();
        }
    }

private:
    void notify()
    {
        if (callback_)
            juce::MessageManager::callAsync(callback_);
    }

    Callback callback_;
    juce::Component::SafePointer<juce::Component> watched_;
};

namespace {

// 主题截图验证钩子：仅当设置 OPENTUNE_THEME 环境变量时覆盖配置主题（截图工具用），
// 未设置时返回配置值，行为与之前完全一致。
ThemeId resolveEffectiveTheme(ThemeId configured)
{
    const juce::String env = juce::SystemStats::getEnvironmentVariable("OPENTUNE_THEME", {});
    if (env == "overdose")     return ThemeId::Overdose;
    if (env == "aurora")       return ThemeId::Aurora;
    if (env == "bluebreeze")   return ThemeId::BlueBreeze;
    if (env == "darkbluegrey") return ThemeId::DarkBlueGrey;
    return configured;
}

ContentTimelineProjection makePianoRollProjection(const StandaloneArrangement::Placement& placement,
                                                          OpenTuneAudioProcessor& processor)
{
    ContentTimelineProjection projection;
    projection.timelineStartSeconds = placement.timelineStartSeconds;
    projection.timelineDurationSeconds = placement.durationSeconds;
    auto snap = processor.getContentSnapshot(placement.contentKey);
    const double sourceStartSeconds = placement.clipInSeconds;
    if (snap != nullptr) {
        projection.contentStartSeconds = snap->timeGrid->tauForward(sourceStartSeconds);
        projection.contentDurationSeconds = placement.durationSeconds;
    } else {
        projection.contentStartSeconds = sourceStartSeconds;
        projection.contentDurationSeconds = placement.durationSeconds;
    }
    return projection;
}



static juce::String getImportWildcardFilter()
{
    return AudioFormatRegistry::getImportWildcardFilter();
}

static juce::String getImportExtensionSpec()
{
    const auto wildcard = getImportWildcardFilter();
    juce::StringArray tokens;
    tokens.addTokens(wildcard, ";", "\"");

    juce::StringArray extensions;
    for (auto token : tokens)
    {
        token = token.trim();
        if (token.startsWith("*."))
            token = token.fromFirstOccurrenceOf("*.", false, false);
        token = token.toLowerCase();
        if (token.isNotEmpty())
            extensions.addIfNotAlreadyThere(token);
    }

    return extensions.joinIntoString(";");
}


juce::String renderStatusToString(RenderStatus status)
{
    switch (status) {
        case RenderStatus::Idle: return "idle";
        case RenderStatus::Rendering: return "rendering";
        case RenderStatus::Ready: return "ready";
    }

    return "unknown";
}

// 轨道随机颜色策略：四组权重 Vivid 40% / Muted 30% / 色盲安全 20% / 受约束任意色相 10%
// 深色 DAW 完整不透明色，每组内随机取色，与当前色相同时取同组下一色（无重抽循环）
static juce::Colour pickTrackRandomColor(juce::Colour current)
{
    auto& rng = juce::Random::getSystemRandom();

    // Vivid 组 (40%)：高饱和鲜明色，DAW 深色背景上对比强烈
    static const juce::Colour vivid[] = {
        juce::Colour(0xFFE8543B), juce::Colour(0xFFE89A2D),
        juce::Colour(0xFFA8C93C), juce::Colour(0xFF3DC46B),
        juce::Colour(0xFF35C4C9), juce::Colour(0xFF4E8FE8),
        juce::Colour(0xFFB06CE8), juce::Colour(0xFFE868A8),
    };

    // Muted 组 (30%)：降饱和柔色，不抢视觉焦点
    static const juce::Colour muted[] = {
        juce::Colour(0xFFD97A70), juce::Colour(0xFFD3AD71),
        juce::Colour(0xFF9BC48D), juce::Colour(0xFF85A5C2),
        juce::Colour(0xFFA595B5),
    };

    // 色盲安全组 (20%)：deuteranopia/protanopia 可区分色
    static const juce::Colour cbsafe[] = {
        juce::Colour(0xFFE8A33D), juce::Colour(0xFF66C4F0),
        juce::Colour(0xFF00C68F), juce::Colour(0xFF3D8FD6),
        juce::Colour(0xFFE06A3D), juce::Colour(0xFFD080B0),
    };

    // 从固定数组中取色：随机索引，与当前色完全相同时取下一色
    const auto pickFrom = [&](const juce::Colour* arr, int n) -> juce::Colour {
        int i = rng.nextInt(n);
        if (arr[i] == current)
            i = (i + 1) % n;
        return arr[i];
    };

    // 权重滚轮：[0,40) Vivid / [40,70) Muted / [70,90) CBSafe / [90,100) Arbitrary
    const int roll = rng.nextInt(100);

    if (roll < 40)
        return pickFrom(vivid, 8);
    if (roll < 70)
        return pickFrom(muted, 5);
    if (roll < 90)
        return pickFrom(cbsafe, 6);

    // 受约束任意色相 (10%)：连续均匀 hue [0,1)，S/V 独立随机
    // S [0.55,0.85) 保对比，V [0.50,0.70) 保深色 DAW 可读
    // 黄色段 hue≈0.153-0.208（55°-75°）压低 value 避免刺眼
    constexpr float kYellowLo = 55.0f / 360.0f;  // ≈0.153
    constexpr float kYellowHi = 75.0f / 360.0f;  // ≈0.208
    float h = rng.nextFloat();
    float s = 0.55f + rng.nextFloat() * 0.30f;
    float v = (h >= kYellowLo && h < kYellowHi)
              ? 0.45f + rng.nextFloat() * 0.10f   // 黄色段 V [0.45,0.55)
              : 0.50f + rng.nextFloat() * 0.20f;  // 其余   V [0.50,0.70)
    auto c = juce::Colour::fromHSV(h, s, v, 1.0f);
    if (c == current) {
        h = std::fmod(h + 0.5f, 1.0f);
        s = 0.55f + rng.nextFloat() * 0.30f;
        v = (h >= kYellowLo && h < kYellowHi)
            ? 0.45f + rng.nextFloat() * 0.10f
            : 0.50f + rng.nextFloat() * 0.20f;
        c = juce::Colour::fromHSV(h, s, v, 1.0f);
    }
    return c;
}

} // namespace

#if JUCE_DEBUG
static bool runDebugSelfTests(OpenTuneAudioProcessor& processor, juce::AudioProcessorEditor& editor) {
    {
        PitchCurve curve;
        curve.setHopSize(160);
        curve.setSampleRate(16000);
        std::vector<float> f0(200, 440.0f);
        std::vector<float> energy(200, 1.0f);
        curve.setOriginalF0(f0);
        curve.setOriginalEnergy(energy);
        constexpr int kHopSize = 160;
        constexpr double kF0SampleRate = 16000.0;
        NoteGeneratorParams params;
        params.policy.transitionThresholdCents = 512.0f;
        params.policy.minDurationMs = 100.0f;
        auto notes = LegacyNoteGenerator::generate(
            f0.data(), static_cast<int>(f0.size()),
            energy.size() == f0.size() ? energy.data() : nullptr,
            0, static_cast<int>(f0.size()),
            kHopSize, kF0SampleRate, params);
        if (notes.empty()) {
            return false;
        }
        // LegacyNoteGenerator extends the tail by whole-frame steps derived from tailExtendMs.
        const double hopSecs = 160.0 / 16000.0;
        const double baseEndSeconds = static_cast<double>(f0.size()) * hopSecs;
        const double tailExtendSeconds = (std::ceil(params.policy.tailExtendMs / 1000.0 / hopSecs)) * hopSecs;
        const double expectedEndSeconds = baseEndSeconds + tailExtendSeconds;
        if (std::abs(notes[0].endTime - expectedEndSeconds) > 480.0 / TimeCoordinate::kRenderSampleRate) {
            return false;
        }
    }

    {
        const float zoom = 1.5f;  // 变换坐标自检：非 1.0 倍率覆盖缩放路径
        juce::Component root;
        juce::Component child;
        root.setBounds(0, 0, 1600, 1000);
        root.setTransform(juce::AffineTransform::scale(zoom));
        root.addAndMakeVisible(child);
        child.setBounds(200, 120, 240, 160);

        const auto childPoint = juce::Point<float>(24.0f, 36.0f);
        const auto rootPoint = root.getLocalPoint(&child, childPoint);
        if (root.getComponentAt(rootPoint.roundToInt()) != &child)
            return false;

        const auto globalPoint = child.localPointToGlobal(childPoint);
        const auto roundTripPoint = child.getLocalPoint(nullptr, globalPoint);
        if (!juce::approximatelyEqual(roundTripPoint.x, childPoint.x)
            || !juce::approximatelyEqual(roundTripPoint.y, childPoint.y))
            return false;

        const auto globalArea = child.localAreaToGlobal(
            juce::Rectangle<float>(0.0f, 0.0f, 80.0f, 40.0f));
        const auto roundTripArea = child.getLocalArea(nullptr, globalArea);
        if (!juce::approximatelyEqual(roundTripArea.getWidth(), 80.0f)
            || !juce::approximatelyEqual(roundTripArea.getHeight(), 40.0f))
            return false;
    }

    {
        ParameterPanel panel;
        panel.setSize(240, 320);
        auto* viewport = dynamic_cast<juce::Viewport*>(panel.getChildComponent(0));
        if (viewport == nullptr || viewport->getViewedComponent() == nullptr)
            return false;

        auto* content = viewport->getViewedComponent();
        if (content->getHeight() <= viewport->getMaximumVisibleHeight()
            || !viewport->getVerticalScrollBar().isVisible())
            return false;

        viewport->setViewPositionProportionately(0.0, 1.0);
        if (viewport->getViewPositionY()
            != content->getHeight() - viewport->getMaximumVisibleHeight())
            return false;

        panel.setSize(240, 1200);
        if (content->getHeight() > viewport->getMaximumVisibleHeight()
            || viewport->getVerticalScrollBar().isVisible())
            return false;
    }

    // --- TransportBar 生产阈值：两个 LayoutProfile 的 Full/Compact/Overflow 边界与槽位不越界 ---
    {
        using TransportBar = TransportBarComponent;
        const auto sameTierLayout = [](const TransportBar::TierLayout& a,
                                       const TransportBar::TierLayout& b) {
            return a.tier == b.tier
                && a.requiredWidth == b.requiredWidth
                && a.fileButton == b.fileButton
                && a.editButton == b.editButton
                && a.viewButton == b.viewButton
                && a.moreButton == b.moreButton
                && a.playButton == b.playButton
                && a.pauseButton == b.pauseButton
                && a.stopButton == b.stopButton
                && a.loopButton == b.loopButton
                && a.recordButton == b.recordButton
                && a.trackViewButton == b.trackViewButton
                && a.pianoViewButton == b.pianoViewButton
                && a.timeDisplay == b.timeDisplay
                && a.bpmField == b.bpmField
                && a.tapButton == b.tapButton
                && a.scaleRootSelector == b.scaleRootSelector
                && a.scaleTypeSelector == b.scaleTypeSelector;
        };
        const auto slotsWithinBounds = [](const TransportBar::TierLayout& layout,
                                          juce::Rectangle<int> bounds) {
            const juce::Rectangle<int> slots[] = {
                layout.fileButton, layout.editButton, layout.viewButton, layout.moreButton,
                layout.playButton, layout.pauseButton, layout.stopButton, layout.loopButton,
                layout.recordButton, layout.trackViewButton, layout.pianoViewButton,
                layout.timeDisplay, layout.bpmField, layout.tapButton,
                layout.scaleRootSelector, layout.scaleTypeSelector
            };
            for (const auto& slot : slots)
                if (!slot.isEmpty() && !bounds.contains(slot))
                    return false;
            return true;
        };

        const juce::Rectangle<int> fullBounds(0, 0, 4096, 64);
        for (const auto profile : { TransportBar::LayoutProfile::StandaloneFull,
                                    TransportBar::LayoutProfile::VST3AraSingleClip }) {
            const auto full = TransportBar::computeTierLayout(profile, fullBounds);
            if (full.tier != TransportBar::LayoutTier::Full
                || !sameTierLayout(full, TransportBar::computeTierLayout(profile, fullBounds))
                || !slotsWithinBounds(full, fullBounds))
                return false;

            const juce::Rectangle<int> compactBounds(0, 0, full.requiredWidth - 1, 64);
            const auto compact = TransportBar::computeTierLayout(profile, compactBounds);
            if (compact.tier != TransportBar::LayoutTier::Compact
                || !sameTierLayout(compact, TransportBar::computeTierLayout(profile, compactBounds))
                || !slotsWithinBounds(compact, compactBounds))
                return false;

            const juce::Rectangle<int> overflowBounds(0, 0, compact.requiredWidth - 1, 64);
            const auto overflow = TransportBar::computeTierLayout(profile, overflowBounds);
            if (overflow.tier != TransportBar::LayoutTier::Overflow
                || !sameTierLayout(overflow, TransportBar::computeTierLayout(profile, overflowBounds))
                || !slotsWithinBounds(overflow, overflowBounds))
                return false;
        }
    }

    // --- OTSS v3 roundtrip + v2 migration（走生产 get/setStateInformation） ---
    {
        juce::MemoryBlock originalOtss;
        processor.getStateInformation(originalOtss);

        processor.setStateInformation(originalOtss.getData(), static_cast<int>(originalOtss.getSize()));
        juce::MemoryBlock otssRoundTrip;
        processor.getStateInformation(otssRoundTrip);
        if (otssRoundTrip != originalOtss)
            return false;

        const double recordedBpm = processor.getBpm();
        const int recordedNumerator = processor.getTimeSigNumerator();
        const int recordedDenominator = processor.getTimeSigDenominator();
        const int recordedTrackHeight = processor.getTrackHeight();

        processor.setUiZoomPercent(150);

        // v2 完整 36 字节：magic 从原 v3 载荷读取（不复制 version）；
        // bpm/num/den/trackHeight 直接复制原字节；v3 的 int zoom 槽换成任意 legacy double。
        juce::MemoryBlock v2Payload;
        {
            const auto* originalBytes = static_cast<const char*>(originalOtss.getData());
            juce::MemoryOutputStream output(v2Payload, false);
            output.write(originalBytes, 4);       // magic
            output.writeInt(2);                   // legacy v2
            output.write(originalBytes + 8, 16);  // bpm(double) + num(int) + den(int)
            output.writeDouble(123.75);           // legacy timeline zoom, discarded on load
            output.write(originalBytes + 28, 4);  // trackHeight
        }

        processor.setStateInformation(v2Payload.getData(), static_cast<int>(v2Payload.getSize()));
        const bool v2MigrationOk = processor.getUiZoomPercent() == 100
            && processor.getBpm() == recordedBpm
            && processor.getTimeSigNumerator() == recordedNumerator
            && processor.getTimeSigDenominator() == recordedDenominator
            && processor.getTrackHeight() == recordedTrackHeight;

        // 无论迁移断言结果如何：立即恢复原 v3 载荷并确认输出与原字节相等，之后才返回失败。
        processor.setStateInformation(originalOtss.getData(), static_cast<int>(originalOtss.getSize()));
        juce::MemoryBlock otssRestored;
        processor.getStateInformation(otssRestored);
        if (otssRestored != originalOtss || !v2MigrationOk)
            return false;
    }

    // --- 六档 ui zoom 的 min/max limits（与生产相同的 float scale + ceil） ---
    {
        const juce::Rectangle<int> originalEditorBounds = editor.getBounds();
        auto* constrainer = editor.getConstrainer();
        bool zoomLimitsOk = true;
        constexpr int kZoomPercents[] = { 75, 90, 100, 110, 125, 150 };
        for (const int zoomPercent : kZoomPercents) {
            const float uiZoomScale = static_cast<float>(zoomPercent) / 100.0f;
            const int expectedMinWidth = static_cast<int>(std::ceil(kBaseMinWidth * uiZoomScale));
            const int expectedMinHeight = static_cast<int>(std::ceil(kBaseMinHeight * uiZoomScale));
            editor.setResizeLimits(expectedMinWidth, expectedMinHeight, kMaxWindowWidth, kMaxWindowHeight);
            zoomLimitsOk = zoomLimitsOk
                && constrainer->getMinimumWidth() == expectedMinWidth
                && constrainer->getMinimumHeight() == expectedMinHeight
                && constrainer->getMaximumWidth() == kMaxWindowWidth
                && constrainer->getMaximumHeight() == kMaxWindowHeight;
        }

        // 恢复 processor 当前档 limits 与测试前的 editor bounds。
        const float currentScale = static_cast<float>(processor.getUiZoomPercent()) / 100.0f;
        editor.setResizeLimits(static_cast<int>(std::ceil(kBaseMinWidth * currentScale)),
                               static_cast<int>(std::ceil(kBaseMinHeight * currentScale)),
                               kMaxWindowWidth, kMaxWindowHeight);
        editor.setBounds(originalEditorBounds);
        if (!zoomLimitsOk)
            return false;
    }

    return true;
}
#endif

DetectedKey OpenTuneAudioProcessorEditor::resolveScaleForPlacementContent(int trackId,
                                                                                  int placementIndex,
                                                                                  juce::String* sourceOut) const
{
    const auto defaultKey = []() {
        DetectedKey k;  // C Major, 0.0 confidence, origin=Unset —— 无检测信息的兜底显示值
        return k;
    };

    const bool hasPlacement = (trackId >= 0
                            && trackId < OpenTuneAudioProcessor::MAX_TRACKS
                            && placementIndex >= 0
                            && placementIndex < getStandalonePlacementCount(processorRef_, trackId));

    const ContentKey contentKey = hasPlacement ? getStandaloneContentKey(processorRef_, trackId, placementIndex) : ContentKey{};
    if (contentKey.isValid()) {
        auto snap = processorRef_.getContentSnapshot(contentKey);
        const DetectedKey detectedKey = snap ? snap->detectedKey : DetectedKey{};
        if (detectedKey.origin != Origin::Unset) {
            if (sourceOut) *sourceOut = "content";
            return detectedKey;
        }
    }

    if (sourceOut) *sourceOut = "default";
    return defaultKey();
}

void OpenTuneAudioProcessorEditor::applyScaleToUi(int rootNote, int scaleType)
{
    const int clampedRoot = juce::jlimit(0, 11, rootNote);
    const int clampedType = juce::jlimit(1, 8, scaleType);

    suppressScaleChangedCallback_ = true;
    transportBar_.setScale(clampedRoot, clampedType);
    suppressScaleChangedCallback_ = false;

    pianoRoll_.setScale(clampedRoot, clampedType);
}

void OpenTuneAudioProcessorEditor::applyResolvedScaleToUi(const DetectedKey& key)
{
    const int rootNote = static_cast<int>(key.root);
    const int scaleType = OpenTune::scaleToUiScaleType(key.scale);
    applyScaleToUi(rootNote, scaleType);
    lastResolvedScaleRootNote_ = rootNote;
    lastResolvedScaleType_ = scaleType;
}

void OpenTuneAudioProcessorEditor::applyResolvedScaleForPlacementContent(int trackId, int placementIndex)
{
    juce::String source;
    const DetectedKey key = resolveScaleForPlacementContent(trackId, placementIndex, &source);
    applyResolvedScaleToUi(key);

    const ContentKey contentKey = (trackId >= 0 && placementIndex >= 0)
        ? getStandaloneContentKey(processorRef_, trackId, placementIndex)
        : ContentKey{};
    juce::ignoreUnused(contentKey);
    DBG("ScaleSyncTrace: source=" + source
        + " trackId=" + juce::String(trackId)
        + " placementIndex=" + juce::String(placementIndex)
        + " contentKey=" + juce::String(static_cast<juce::int64>(contentKey.objectId))
        + " root=" + juce::String(lastResolvedScaleRootNote_)
        + " scale=" + juce::String(lastResolvedScaleType_));
}

OpenTuneAudioProcessorEditor::OpenTuneAudioProcessorEditor(OpenTuneAudioProcessor& p)
    : AudioProcessorEditor(&p)
    , processorRef_(p)
    , appPreferences_(p.getAppPreferences())
    , languageState_(std::make_shared<LocalizationManager::LanguageState>(
          LocalizationManager::LanguageState{ appPreferences_.getState().shared.language }))
    , languageBinding_(languageState_)
    , menuBar_(p, MenuBarComponent::Profile::Standalone)
    , topBar_(menuBar_, transportBar_)
    , arrangementView_(p)
    , pianoRoll_(p.getPlayHeadState(), p.getUndoManager(),
                 [this](SpectrumArray& spectrum, SpectrumArray& peaks) {
                     processorRef_.copyOutputSpectrum(spectrum, peaks);
                 })
    , overviewStrip_(pianoRoll_.getWaveformMipmapCache())
    , projectSession_(p, appPreferences_)
{
    if (auto* arrangement = processorRef_.getStandaloneArrangement())
        arrangement->setLanguage(appPreferences_.getState().shared.language);

    // EQ popup「以后不再提示」偏好直接注入（无中转层）
    pianoRoll_.setAppPreferences(&appPreferences_);

    // Initialize track volumes array
    lastTrackVolumes_.fill(1.0f);
    
    // Hide original menu bar as we moved it to TransportBar
    menuBar_.setVisible(false);

    // 构造顺序固定：limits → resizable → preferred size（§4.4）。
    // uiZoom 唯一真相在 Processor：构造读取一次，之后由心跳同步（§7.3）。
    appliedUiZoomPercent_ = processorRef_.getUiZoomPercent();
    const float uiZoomScale = static_cast<float>(appliedUiZoomPercent_) / 100.0f;
    const int minimumWidth = static_cast<int>(std::ceil(kBaseMinWidth * uiZoomScale));
    const int minimumHeight = static_cast<int>(std::ceil(kBaseMinHeight * uiZoomScale));
    setResizeLimits(minimumWidth,
                    minimumHeight,
                    kMaxWindowWidth, kMaxWindowHeight);
    setResizable(true, true);
    setSize(juce::jmax(kPreferredWidth, minimumWidth),
            juce::jmax(kPreferredHeight, minimumHeight));

    UIColors::applyTheme(resolveEffectiveTheme(appPreferences_.getState().shared.theme));

    // Create Tech Cursor
    juce::Image cursorImg(juce::Image::ARGB, 32, 32, true);
    juce::Graphics g(cursorImg);
    g.setColour(UIColors::accent);
    g.drawLine(16.0f, 4.0f, 16.0f, 28.0f, 2.0f);
    g.drawLine(4.0f, 16.0f, 28.0f, 16.0f, 2.0f);
    g.drawEllipse(10.0f, 10.0f, 12.0f, 12.0f, 2.0f);
    g.fillEllipse(14.0f, 14.0f, 4.0f, 4.0f);
    techCursor_ = juce::MouseCursor(cursorImg, 16, 16);
    
    // Setup Menu Bar
    menuBar_.addListener(this);
    menuBar_.onSharedPreferencesChanged = [this] { syncSharedAppPreferences(); };

    pianoRoll_.toggleEditedTrackSolo = [this] {
        const int track = getStandaloneActiveTrack(processorRef_);
        const bool solo = !getStandaloneTrackSolo(processorRef_, track);
        trackSoloToggled(track, solo);
        a11y::announce(pianoRoll_, solo ? LOC_RAW("Track solo on") : LOC_RAW("Track solo off"));
    };
    pianoRoll_.onMenuStateChanged = [this] { menuBar_.menuItemsChanged(); };
    keyboardCommands_.setFirstCommandTarget(this);
    keyboardCommands_.registerAllCommandsForTarget(this);
    addKeyListener(keyboardCommands_.getKeyMappings());
    menuBar_.standaloneKeyboardCommands = &keyboardCommands_;
    menuBar_.makeTrackMenu = [this] { return makeTrackMenu(); };
    menuBar_.makeClipMenu = [this] { return makeClipMenu(); };

    // Undo/Redo 菜单项实时反映撤销栈状态
    menuBar_.canUndoQuery = [this]() {
        if (const auto* draft = pianoRoll_.draftForHistory()) return draft->canUndo();
        return processorRef_.getUndoManager().canUndo();
    };
    menuBar_.canRedoQuery = [this]() {
        if (const auto* draft = pianoRoll_.draftForHistory()) return draft->canRedo();
        return processorRef_.getUndoManager().canRedo();
    };
    menuBar_.noteGenerationContext = [this] {
        return std::make_pair(pianoRoll_.editedContentKey(), pianoRoll_.getCurrentAutoTuneParams());
    };

#if JUCE_MAC
    // Populate the macOS system menu bar with File/Edit/View menus.
    // JUCE automatically adds "About OpenTune" and "Quit OpenTune" to the app menu.
    juce::MenuBarModel::setMacMainMenu(&menuBar_);
#endif

    // Register language change listener
    LocalizationManager::getInstance().addListener(this);

    // Setup Transport Bar Menu Callbacks
// menuName obtained at runtime (auto-reflects after language switch), matched by getMenuForIndex index
    transportBar_.onFileMenuRequested = [this]() {
        const auto safeEditor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
        auto menuNames = menuBar_.getMenuBarNames();
        juce::PopupMenu menu = menuBar_.getMenuForIndex(0, menuNames.isEmpty() ? juce::String() : menuNames[0]);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&transportBar_.getFileButton())
                                                      .withParentComponent(&contentRoot_),
                           [safeEditor](int result) {
                               if (result != 0 && safeEditor != nullptr)
                                   safeEditor->menuBar_.menuItemSelected(result, 0);
                           });
    };
    transportBar_.onEditMenuRequested = [this]() {
        const auto safeEditor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
        auto menuNames = menuBar_.getMenuBarNames();
        juce::PopupMenu menu = menuBar_.getMenuForIndex(1, menuNames.size() > 1 ? menuNames[1] : juce::String());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&transportBar_.getEditButton())
                                                      .withParentComponent(&contentRoot_),
                           [safeEditor](int result) {
                               if (result != 0 && safeEditor != nullptr)
                                   safeEditor->menuBar_.menuItemSelected(result, 1);
                           });
    };
    transportBar_.onViewMenuRequested = [this]() {
        const auto safeEditor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
        auto menuNames = menuBar_.getMenuBarNames();
        juce::PopupMenu menu = menuBar_.getMenuForIndex(2, menuNames.size() > 2 ? menuNames[2] : juce::String());
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&transportBar_.getViewButton())
                                                      .withParentComponent(&contentRoot_),
                           [safeEditor](int result) {
                               if (result != 0 && safeEditor != nullptr)
                                   safeEditor->menuBar_.menuItemSelected(result, 2);
                           });
    };

#if JUCE_DEBUG
    static std::atomic<bool> ran{ false };
    if (!ran.exchange(true)) {
        const bool ok = runDebugSelfTests(processorRef_, *this);
        if (!ok) {
            AppLogger::log("Debug self-tests failed");
            jassertfalse;
        }
        const auto selfTestEnv = juce::SystemStats::getEnvironmentVariable("OPENTUNE_SELFTEST", {});
        if (selfTestEnv == "1") {
            std::exit(ok ? 0 : 1);
        }
    }
#endif

    // Setup Transport Bar (includes Scale controls)
    transportBar_.addListener(this);
    transportBar_.setPlaying(processorRef_.isPlaying());
    transportBar_.setLoopEnabled(processorRef_.isLoopEnabled());
    transportBar_.setBpm(processorRef_.getBpm());

    // Initialize Scale (content > recent > default)
    {
        const int initTrack = getStandaloneActiveTrack(processorRef_);
        const int initPlacementIndex = getStandaloneSelectedPlacementIndex(processorRef_, initTrack);
        applyResolvedScaleForPlacementContent(initTrack, initPlacementIndex);
    }

    // content root 是 editor 的唯一直接子组件，承载全部主 UI（§7.3）。
    addAndMakeVisible(contentRoot_);
    contentRoot_.addAndMakeVisible(topBar_);

// Top bar: side panel collapse toggle
    topBar_.onToggleTrackPanel = [this]() {
        isTrackPanelVisible_ = !isTrackPanelVisible_;
        trackPanel_.setVisible(isTrackPanelVisible_);
        topBar_.setSidePanelsVisible(isTrackPanelVisible_, isParameterPanelVisible_);
        resized();
        repaint();
    };

    topBar_.onToggleParameterPanel = [this]() {
        isParameterPanelVisible_ = !isParameterPanelVisible_;
        parameterPanel_.setVisible(isParameterPanelVisible_);
        topBar_.setSidePanelsVisible(isTrackPanelVisible_, isParameterPanelVisible_);
        resized();
        repaint();
    };

    topBar_.setSidePanelsVisible(isTrackPanelVisible_, isParameterPanelVisible_);

    trackPanel_.addListener(this);
    trackPanel_.setActiveTrack(getStandaloneActiveTrack(processorRef_));
// Initialize track heights (synced with ArrangementView)
    trackPanel_.setTrackHeight(processorRef_.getTrackHeight());
// Initialize state for all 32 tracks
    for (int i = 0; i < MAX_TRACKS; ++i)
    {
        trackPanel_.setTrackMuted(i, getStandaloneTrackMuted(processorRef_, i));
        trackPanel_.setTrackSolo(i, getStandaloneTrackSolo(processorRef_, i));
        trackPanel_.setTrackVolume(i, getStandaloneTrackVolume(processorRef_, i));
    }
    // Initialize track colors
    syncTrackColorsToPanel();
    trackPanel_.setTrackColorMode(appPreferences_.getTrackColorMode());
    menuBar_.setTrackColorMode(appPreferences_.getTrackColorMode());
    contentRoot_.addAndMakeVisible(trackPanel_);

    // Setup Parameter Panel
    parameterPanel_.addListener(this);
    // Pitch Grid 全局开关 → PianoRollToolHandler 吸附模式
    parameterPanel_.onBeginNoteAdjustment = [this](NoteParameter parameter) {
        return pianoRoll_.beginNoteAdjustment(parameter);
    };
    parameterPanel_.onNoteControl = [this](NoteControl action, NoteParameter parameter) {
        pianoRoll_.useAccessibleNoteControl(action, parameter);
    };
    parameterPanel_.onPitchGridModeChanged = [this](PitchGridMode mode) {
        if (auto* handler = pianoRoll_.getToolHandler())
            handler->setPitchGridMode(mode);
    };
    // parameterPanel_.setRetuneSpeed(processorRef_.getRetuneSpeed());
    parameterPanel_.setRetuneSpeed(PitchControlConfig::kDefaultRetuneSpeedPercent);
    pianoRoll_.setRetuneSpeed(PitchControlConfig::kDefaultRetuneSpeedNormalized);

    contentRoot_.addAndMakeVisible(parameterPanel_);

    arrangementView_.addListener(this);
    contentRoot_.addAndMakeVisible(arrangementView_);
    overviewStrip_.addListener(this);
    // Initial sync: track panel visible track count 鈫?arrangement view
    arrangementView_.setVisibleTrackCount(trackPanel_.getVisibleTrackCount());

    // Setup Piano Roll (main editor area)
    pianoRoll_.addListener(this);
    pianoRoll_.setReadContentSnapshot([this](ContentKey key) {
        return processorRef_.getContentSnapshot(key);
    });
    pianoRoll_.setProcessor(&processorRef_);
    pianoRoll_.setContentCommands(processorRef_.getContentCommands());
    pianoRoll_.setPianoKeyAudition(&processorRef_.getPianoKeyAudition());
    pianoRoll_.setNoteAudition(&processorRef_.getNoteAudition());
    pianoRoll_.setRenderCacheProvider([this](ContentKey key) { return processorRef_.getReadableRenderCache(key); });
    processorRef_.setContentChangedCallback([this](ContentKey key) {
        if (key == pianoRoll_.editedContentKey()) {
            pendingContentChangedKey_ = key;
            triggerAsyncUpdate();
        }
    });
    processorRef_.setContentEditCompletedCallback([this](ContentKey) {
        projectSession_.markDirty();
        menuBar_.menuItemsChanged();
    });
    processorRef_.setPlacementChangedCallback([this] {
        projectSession_.markDirty();
        arrangementView_.requestContentRedraw();
        menuBar_.menuItemsChanged();
        triggerAsyncUpdate();
    });
    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);
    processorRef_.setExportReadinessChangedCallback([safeThis] {
        juce::MessageManager::callAsync([safeThis] {
            if (safeThis != nullptr)
                safeThis->triggerAsyncUpdate();
        });
    });
    {
        const int activeTrack = getStandaloneActiveTrack(processorRef_);
        const int placementIndex = getStandaloneSelectedPlacementIndex(processorRef_, activeTrack);
        const uint64_t placementId = (placementIndex >= 0) ? processorRef_.getPlacementId(activeTrack, placementIndex) : 0;
        applyPlacementSelectionContext(activeTrack, placementId);
    }
    syncParameterPanelFromSelection(true);
    pianoRoll_.setBpm(processorRef_.getBpm());
    pianoRoll_.setTimeSignature(processorRef_.getTimeSigNumerator(), processorRef_.getTimeSigDenominator());
    pianoRoll_.setShowWaveform(processorRef_.getShowWaveform());
    pianoRoll_.setShowPianoKeyboard(appPreferences_.getState().shared.pianoRollVisualPreferences.showPianoKeyboard);
    pianoRoll_.setScaleAssistEnabled(appPreferences_.getState().shared.pianoRollVisualPreferences.scaleAssistEnabled);
    pianoRoll_.setGridStyle(appPreferences_.getState().shared.gridStyle);
    
    // PianoRoll and ArrangementView read presented position from processor-owned
    // PlayHeadState via getPresentedPositionSeconds(); no second forwarding path needed.
    
    contentRoot_.addAndMakeVisible(pianoRoll_);
    contentRoot_.addAndMakeVisible(overviewStrip_);
    pianoRoll_.setVisible(!isWorkspaceView_);
    arrangementView_.setVisible(isWorkspaceView_);
    overviewStrip_.setVisible(!isWorkspaceView_);
    
    // Each view drives its own camera from presented position; no shared camera echo.
    
    // Add AutoRenderOverlay (initially hidden, covers PianoRoll during AUTO)
    contentRoot_.addAndMakeVisible(autoRenderOverlay_);
    autoRenderOverlay_.setVisible(false);

    contentRoot_.addAndMakeVisible(renderBadge_);
    renderBadge_.setVisible(false);

    DemoProject::repairIfInstalled();
    demoTourCallout_.onPrimary = [this] {
        if (demoTourStep_ == DemoTourStep::Rendering)
            showDemoTourStep(DemoTourStep::Tools);
        else
            endDemoTour();
    };
    demoTourCallout_.onSkip = [this] { endDemoTour(); };
    contentRoot_.addChildComponent(demoTourCallout_);

    // Ensure initial focus
    if (isWorkspaceView_)
        arrangementView_.grabKeyboardFocus();
    else
        pianoRoll_.grabKeyboardFocus();

    // Add Ripple Overlay (Topmost)
    contentRoot_.addAndMakeVisible(rippleOverlay_);
    TouchInput::startObserving();
    // No need for setAlwaysOnTop on component level, we handle z-order in resized

    applyThemeToEditor(resolveEffectiveTheme(appPreferences_.getState().shared.theme));

    onboardingOverlay_ = std::make_unique<OnboardingOverlayComponent>(
        appPreferences_, contentRoot_, topBar_, transportBar_, parameterPanel_, pianoRoll_,
        overviewStrip_, OnboardingOverlayComponent::Environment::Standalone,
        [this](AudioEditingScheme::Scheme scheme) {
            ProcessingPreferencePatch patch;
            patch.audioEditingScheme = scheme;
            applyProcessingPreferencePatch(appPreferences_, patch,
                processorRef_.getProcessingPreferenceRuntimeOperations(),
                [this] { syncSharedAppPreferences(); });
        },
        [this](bool workspaceView) {
            if (isWorkspaceView_ != workspaceView)
                viewToggled(workspaceView);
            if (!workspaceView)
            {
                isParameterPanelVisible_ = true;
                parameterPanel_.setVisible(true);
                topBar_.setSidePanelsVisible(isTrackPanelVisible_, isParameterPanelVisible_);
            }
            resized();
        },
        [this] {
            if (isWorkspaceView_ != onboardingPreviousWorkspaceView_)
                viewToggled(onboardingPreviousWorkspaceView_);
            isParameterPanelVisible_ = onboardingPreviousParameterPanelVisible_;
            parameterPanel_.setVisible(isParameterPanelVisible_);
            topBar_.setSidePanelsVisible(isTrackPanelVisible_, isParameterPanelVisible_);
            resized();
            if (isWorkspaceView_)
                arrangementView_.grabKeyboardFocus();
            else
                pianoRoll_.grabKeyboardFocus();
            const juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);
            juce::MessageManager::callAsync([safeThis] {
                if (safeThis != nullptr)
                    safeThis->startDemoTourIfFirstRun();
            });
        });
    contentRoot_.addChildComponent(*onboardingOverlay_);

    onboardingVisibilityWatcher_ = std::make_unique<OnboardingVisibilityWatcher>(
        *this,
        [safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this)] {
            if (safeThis != nullptr)
                safeThis->maybeStartOnboarding();
        });
    onboardingModalWatcher_ = std::make_unique<OnboardingModalWatcher>(
        [safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this)] {
            if (safeThis != nullptr)
                safeThis->maybeStartOnboarding();
        });
    juce::MessageManager::callAsync(
        [safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this)] {
            if (safeThis != nullptr)
            {
                safeThis->maybeStartOnboarding();
                // 引导未结束/未展示时 startDemoTourIfFirstRun 的守卫会直接返回
                safeThis->startDemoTourIfFirstRun();
            }
        });

    // Apply the purple theme to the window
    getLookAndFeel().setColour(juce::ResizableWindow::backgroundColourId, UIColors::backgroundDark);

// Playhead render via VBlank overlay; main editor heartbeat reduced to 30Hz to ease message thread pressure
    startTimerHz(kHeartbeatHzIdle);

// Playhead position read from local PlayHeadState projection — each component calls getPresentedPositionSeconds()

    // Hide the standalone "Options" button and Mute Warning if running in standalone mode
    juce::Timer::callAfterDelay(50, [safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this)]() {
        if (safeThis == nullptr) return;
        if (auto* topLevel = safeThis->getTopLevelComponent())
        {
            // 2. Hide Options Button & Notification
            for (auto* child : topLevel->getChildren())
            {
                if (auto* button = dynamic_cast<juce::Button*>(child))
                {
                    if (button->getButtonText().trim().equalsIgnoreCase("Options"))
                    {
                        button->setVisible(false);
                    }
                }
                
                // Try to find the Notification Component
                if (auto* label = dynamic_cast<juce::Label*>(child))
                {
                     if (label->getText().containsIgnoreCase("Audio input is muted"))
                         label->getParentComponent()->setVisible(false);
                }
            }
            
            topLevel->repaint();
        }
    });

    syncSharedAppPreferences();

    // Select the F0 model on the message thread before the backend reset can
    // resume rendering with the newly selected backend.
    const auto sharedPreferences = appPreferences_.getState().shared;
    const auto f0Type = sharedPreferences.f0ModelType;
    {
        juce::String reason;
        if (!processorRef_.setF0ModelType(f0Type, &reason)) {
            appPreferences_.setF0ModelType(F0ModelType::FCPE);
            ConfirmDialogContent::showDiagnostic(
                &contentRoot_, LOC_RAW("OriginalF0 model initialization failed"), reason,
                AppLogger::makeDiagnosticText("OriginalF0 model initialization", reason));
        }
    }

    if (sharedPreferences.renderingPriority == RenderingPriority::CpuFirst)
        processorRef_.resetInferenceBackend(true);

    beginExternalEditSession();
#if JucePlugin_Build_Standalone && defined(OPENTUNE_ENABLE_CONTROL_API)
    // Publish the bridge after editor construction completes.
    controlEditorBridge_ = std::make_unique<ControlEditorBridge>(*this);
#endif
}

OpenTuneAudioProcessorEditor::~OpenTuneAudioProcessorEditor()
{
    removeKeyListener(keyboardCommands_.getKeyMappings());
    parameterPanel_.commitPendingEdits();
    processorRef_.setPlacementChangedCallback({});
    processorRef_.setContentChangedCallback({});
    processorRef_.setContentEditCompletedCallback({});
    processorRef_.setExportReadinessChangedCallback({});
    cancelPendingUpdate();
    pendingContentChangedKey_ = {};

#if JucePlugin_Build_Standalone && defined(OPENTUNE_ENABLE_CONTROL_API)
    // Withdraw the bridge before releasing editor state.
    controlEditorBridge_.reset();
#endif
    onboardingVisibilityWatcher_.reset();
    onboardingModalWatcher_.reset();
    preferencesDialog_.reset();
    onboardingOverlay_.reset();
    // 退出保存外层窗口实际 width/height（§5.1）：此刻默认 StandaloneFilterWindow 仍存活，
    // windowX/windowY 由该窗口析构函数继续写入同一 OpenTune.settings。
    if (auto* holder = juce::StandalonePluginHolder::getInstance())
    {
        if (auto* window = dynamic_cast<juce::StandaloneFilterWindow*>(getTopLevelComponent()))
            if (auto* props = holder->settings.get())
            {
                props->setValue("windowWidth", window->getWidth());
                props->setValue("windowHeight", window->getHeight());
            }

        AppLogger::log("ShutdownDiag: restoreAsioSampleRateToSystem begin");
        const auto restoreStart = juce::Time::getMillisecondCounter();
        restoreAsioSampleRateToSystem(holder->deviceManager, "editor exit");
        AppLogger::log("ShutdownDiag: restoreAsioSampleRateToSystem elapsedMs="
            + juce::String(juce::Time::getMillisecondCounter() - restoreStart));
    }

    // Stop timer
#if JUCE_MAC
    // Clear the macOS system menu bar before menuBar_ is destroyed.
    juce::MenuBarModel::setMacMainMenu(nullptr);
#endif

    stopTimer();

    // Ensure import/deferred background tasks are fully completed
    // before tearing down UI/listeners to avoid lifetime races.
    const auto backgroundTaskCount = backgroundTasks_.size();
    AppLogger::log("ShutdownDiag: waitForBackgroundUiTasks begin futureCount="
        + juce::String(static_cast<int>(backgroundTaskCount)));
    const auto backgroundTasksStart = juce::Time::getMillisecondCounter();
    waitForBackgroundUiTasks();
    AppLogger::log("ShutdownDiag: waitForBackgroundUiTasks futureCount="
        + juce::String(static_cast<int>(backgroundTaskCount))
        + " elapsedMs=" + juce::String(juce::Time::getMillisecondCounter() - backgroundTasksStart));

#if JucePlugin_Build_Standalone && defined(OPENTUNE_ENABLE_CONTROL_API)
    const bool hadPendingExport = pendingExport_ != nullptr;
#endif
    pendingExport_.reset();
#if JucePlugin_Build_Standalone && defined(OPENTUNE_ENABLE_CONTROL_API)
    if (hadPendingExport)
        processorRef_.getControlService().wakeJobs();
#endif

    const auto projectJobCount = projectWorkerPool_.getNumJobs();
    AppLogger::log("ShutdownDiag: projectWorkerPool.removeAllJobs begin jobCount="
        + juce::String(projectJobCount));
    const auto projectJobsStart = juce::Time::getMillisecondCounter();
    projectWorkerPool_.removeAllJobs(false, -1);
    AppLogger::log("ShutdownDiag: projectWorkerPool.removeAllJobs jobCount="
        + juce::String(projectJobCount)
        + " elapsedMs=" + juce::String(juce::Time::getMillisecondCounter() - projectJobsStart));

    // Remove custom LookAndFeel
    setLookAndFeel(nullptr);

    // Remove language change listener
    LocalizationManager::getInstance().removeListener(this);
    menuBar_.removeListener(this);

    transportBar_.removeListener(this);
    trackPanel_.removeListener(this);
    arrangementView_.removeListener(this);
    overviewStrip_.removeListener(this);
    parameterPanel_.removeListener(this);
    pianoRoll_.removeListener(this);
}

void OpenTuneAudioProcessorEditor::launchBackgroundUiTask(std::function<void()> task)
{
    if (!task)
        return;

    for (auto it = backgroundTasks_.begin(); it != backgroundTasks_.end();)
    {
        if (it->valid() && it->wait_for(std::chrono::seconds(0)) == std::future_status::ready)
        {
            try { it->get(); } catch (...) { AppLogger::error("[PluginEditor] Background task unknown exception"); }
            it = backgroundTasks_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    backgroundTasks_.emplace_back(
        std::async(std::launch::async, [task = std::move(task)]() mutable { task(); }));
}

void OpenTuneAudioProcessorEditor::waitForBackgroundUiTasks()
{
    std::vector<std::future<void>> pending;
    pending.swap(backgroundTasks_);

    for (auto& future : pending)
    {
        if (!future.valid())
            continue;

        try { future.get(); } catch (...) { AppLogger::error("[PluginEditor] Wait for background task unknown exception"); }
    }
}

// ============================================================
// Project save/open: message-thread state, single-worker I/O
// ============================================================

bool OpenTuneAudioProcessorEditor::rejectProjectOperationIfBusy()
{
    if (!projectOperationBusy_)
        return false;

    ConfirmDialogContent::showMessage(
        &contentRoot_,
        LOC_RAW("Project Operation"),
        LOC_RAW("Another project operation is already in progress."));
    return true;
}

ProjectSession::SaveTask OpenTuneAudioProcessorEditor::prepareProjectSave(
    const juce::File& file, ProjectSession::SaveTask::Mode mode)
{
    parameterPanel_.commitPendingEdits();
    return projectSession_.prepareSave(file, mode);
}

void OpenTuneAudioProcessorEditor::commitProjectSave(
    const juce::File& file, ProjectSession::SaveTask::Mode mode, uint64_t snapshotGeneration)
{
    projectSession_.commitSave(file, mode, snapshotGeneration);
    if (mode == ProjectSession::SaveTask::Mode::Save)
        finishProjectSave();
}

ProjectSession::OpenCommitPolicy OpenTuneAudioProcessorEditor::prepareProjectOpen(bool discardUnsaved)
{
    parameterPanel_.commitPendingEdits();
    return projectSession_.captureOpenCommitPolicy(discardUnsaved);
}

void OpenTuneAudioProcessorEditor::finishProjectSave()
{
    syncRecentProjectsToMenu();
    updateTitleWithProjectPath();
}

void OpenTuneAudioProcessorEditor::finishProjectOpen()
{
    pianoRoll_.finishPitchPreview(false);
    pianoRoll_.suspendedDraft_.reset();
    rememberedNotes_.clear();
    editingPlacementId_ = 0;
    syncRecentProjectsToMenu();
    updateTitleWithProjectPath();
    refreshAllUIFromProject();
}

void OpenTuneAudioProcessorEditor::saveProject(juce::File targetFile,
                                               bool openChooserAfterSave,
                                               juce::File openAfterSave,
                                               std::function<void()> onSaved)
{
    if (rejectProjectOperationIfBusy())
        return;

    const auto path = targetFile != juce::File{}
        ? targetFile
        : projectSession_.getCurrentProjectFile();
    auto task = prepareProjectSave(path, ProjectSession::SaveTask::Mode::Save);
    projectOperationBusy_ = true;
    const uint64_t generation = task.dirtyGeneration;

    projectWorkerPool_.addJob(
        [safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this),
         task = std::move(task), generation, path,
         openChooserAfterSave,
         openAfterSave = std::move(openAfterSave),
         onSaved = std::move(onSaved)]() mutable {
        auto result = ProjectSession::executeSaveToFile(task);
        juce::MessageManager::callAsync(
            [safeThis, result, generation, path,
             openChooserAfterSave,
             openAfterSave = std::move(openAfterSave),
             onSaved = std::move(onSaved)]() mutable {
            if (safeThis == nullptr)
                return;

            if (!result.ok()) {
                ConfirmDialogContent::launch(
                    new ConfirmDialogContent(
                        LOC_RAW("Save Project Failed"),
                        projectErrorMessage(result.error()),
                        { { LOC(kOK), nullptr, true } }),
                    &safeThis->contentRoot_);
                safeThis->projectOperationBusy_ = false;
                return;
            }

            safeThis->commitProjectSave(path, ProjectSession::SaveTask::Mode::Save, generation);

            if (openAfterSave != juce::File{}) {
                safeThis->startOpenProject(openAfterSave);
                return;
            }

            if (openChooserAfterSave)
                safeThis->launchOpenProjectChooser();
            safeThis->projectOperationBusy_ = false;
            if (onSaved)
                onSaved();
        });
    });
}

void OpenTuneAudioProcessorEditor::openProjectFile(const juce::File& file, bool discardUnsaved)
{
    if (rejectProjectOperationIfBusy())
        return;

    projectOperationBusy_ = true;
    startOpenProject(file, discardUnsaved);
}

namespace {

juce::File demoTourMarkerFile()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("OpenTune")
        .getChildFile("DemoTourShown");
}

bool findFirstPlacement(OpenTuneAudioProcessor& processor, int& trackId, int& placementIndex)
{
    if (processor.getStandaloneArrangement() == nullptr)
        return false;

    for (int track = 0; track < OpenTuneAudioProcessor::MAX_TRACKS; ++track)
    {
        if (getStandalonePlacementCount(processor, track) > 0)
        {
            trackId = track;
            placementIndex = 0;
            return true;
        }
    }
    return false;
}

} // namespace

bool OpenTuneAudioProcessorEditor::isDemoTourConsumed() const
{
    return appPreferences_.getState().shared.demoTourConsumed
        || demoTourMarkerFile().existsAsFile();
}

void OpenTuneAudioProcessorEditor::markDemoTourDone()
{
    const auto marker = demoTourMarkerFile();
    marker.getParentDirectory().createDirectory();
    marker.replaceWithText({});
    appPreferences_.setDemoTourConsumed(true);
}

void OpenTuneAudioProcessorEditor::startDemoTourIfFirstRun()
{
    if (onboardingOverlay_ != nullptr && onboardingOverlay_->isActive())
        return;
    if (!appPreferences_.getState().shared.onboardingShown)
        return;

    if (demoTourSettled_ || demoTourStep_ != DemoTourStep::None)
        return;

    if (isDemoTourConsumed())
    {
        // 旧版本只写了标记文件。补进偏好，下次不必再依赖那个文件。
        if (!appPreferences_.getState().shared.demoTourConsumed)
            markDemoTourDone();
        demoTourSettled_ = true;
        return;
    }

    int trackId = -1;
    int placementIndex = -1;
    if (projectOperationBusy_ || findFirstPlacement(processorRef_, trackId, placementIndex))
    {
        // 工程里已经有音频，不再覆盖。安装失败不走这里，下次启动还会再试。
        markDemoTourDone();
        demoTourSettled_ = true;
        return;
    }

    const auto demo = DemoProject::install();
    if (demo == juce::File())
    {
        demoTourSettled_ = true;
        return;
    }

    // 先发出打开，再进入 LoadingProject。若在 projectOperationBusy_ 置上之前
    // 就判断“还没有片段”，会把尚未开始的打开误当成失败：导览被取消、首次运行
    // 不记消费，但工程仍然打开，于是每次启动都重复，第二段引导永远不出现。
    demoTourOpenStarted_ = true;
    openProjectFile(demo);
    showDemoTourStep(DemoTourStep::LoadingProject);
}

void OpenTuneAudioProcessorEditor::showDemoTourStep(DemoTourStep step)
{
    demoTourStep_ = step;
    const auto skip = LOC_RAW("Skip Tour");
    switch (step)
    {
        case DemoTourStep::None:
        case DemoTourStep::LoadingProject:
            demoTourCallout_.setVisible(false);
            break;
        case DemoTourStep::OpenPianoRoll:
            demoTourCallout_.show(LOC_RAW("Demo project"),
                LOC_RAW("Double-click a clip, or choose Open clip in piano roll from the File menu."),
                {}, skip);
            break;
        case DemoTourStep::Rendering:
            demoTourCallout_.show(LOC_RAW("Rendering audio"),
                LOC_RAW("The audio is being rendered. Rendering starts after loading a project, editing pitch or transposing; please wait until it finishes. If you play now, you will hear the original pitch."),
                LOC_RAW("Next"), skip);
            break;
        case DemoTourStep::Tools:
            demoTourCallout_.show(LOC_RAW("Editing tools"),
                LOC_RAW("The tools on the right edit pitch and notes. Long-press any tool to see its name and how to use it."),
                LOC_RAW("Done"), skip);
            break;
    }
    updateDemoTour();
}

void OpenTuneAudioProcessorEditor::updateDemoTour()
{
    juce::Rectangle<int> target;
    switch (demoTourStep_)
    {
        case DemoTourStep::None:
            return;

        case DemoTourStep::LoadingProject:
        {
            int trackId = -1;
            int placementIndex = -1;
            const bool hasPlacement = findFirstPlacement(processorRef_, trackId, placementIndex);
            const auto phase = resolveDemoTourLoad({
                demoTourOpenStarted_, projectOperationBusy_, hasPlacement });
            if (phase == DemoTourLoadPhase::WaitingForOpen)
                return;
            if (phase == DemoTourLoadPhase::OpenFailed)
            {
                // 打开已经结束，工程里仍然没有音频。不记消费，下次启动再试。
                demoTourOpenStarted_ = false;
                demoTourStep_ = DemoTourStep::None;
                demoTourSettled_ = true;
                return;
            }
            // 片段已经在轨道上：此刻就记首次运行已消费，导览中途退出也不会再自动打开。
            markDemoTourDone();
            demoTourOpenStarted_ = false;
            if (!isWorkspaceView_)
            {
                viewToggled(true);
            }
            showDemoTourStep(DemoTourStep::OpenPianoRoll);
            return;
        }

        case DemoTourStep::OpenPianoRoll:
        {
            if (!isWorkspaceView_)
            {
                showDemoTourStep(DemoTourStep::Rendering);
                return;
            }
            int trackId = -1;
            int placementIndex = -1;
            if (findFirstPlacement(processorRef_, trackId, placementIndex))
            {
                const auto visible = arrangementView_.getLocalBounds()
                    .withTrimmedTop(arrangementView_.getRulerHeight());
                target = contentRoot_.getLocalArea(&arrangementView_,
                    arrangementView_.getClipBounds(trackId, placementIndex).getIntersection(visible));
            }
            break;
        }

        case DemoTourStep::Rendering:
            target = renderBadge_.isVisible() ? renderBadge_.getBounds() : juce::Rectangle<int>();
            break;

        case DemoTourStep::Tools:
            if (!isParameterPanelVisible_)
            {
                isParameterPanelVisible_ = true;
                parameterPanel_.setVisible(true);
                topBar_.setSidePanelsVisible(isTrackPanelVisible_, isParameterPanelVisible_);
                resized();
            }
            target = contentRoot_.getLocalArea(&parameterPanel_, parameterPanel_.getLocalBounds());
            break;
    }
    demoTourCallout_.setTarget(target);
}

void OpenTuneAudioProcessorEditor::endDemoTour()
{
    markDemoTourDone();
    demoTourSettled_ = true;
    demoTourStep_ = DemoTourStep::None;
    demoTourCallout_.setVisible(false);
}

void OpenTuneAudioProcessorEditor::startOpenProject(const juce::File& file, bool discardUnsaved)
{
    const auto safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
    const auto openLanguage = LocalizationManager::getInstance().resolveLanguage();
    const auto openPolicy = prepareProjectOpen(discardUnsaved);
    projectWorkerPool_.addJob(
        [safeThis, file, openLanguage, openPolicy]() {
        auto preparedResult = std::make_shared<Result<ProjectSession::PreparedOpen>>(
            ProjectSession::prepareOpen(file, openLanguage));
        juce::MessageManager::callAsync([safeThis, preparedResult, openPolicy]() mutable {
            if (safeThis == nullptr)
                return;

            if (!preparedResult->ok()) {
                ConfirmDialogContent::launch(
                    new ConfirmDialogContent(
                        LOC_RAW("Open Project Failed"),
                        projectErrorMessage(preparedResult->error()),
                        { { LOC(kOK), nullptr, true } }),
                    &safeThis->contentRoot_);
                safeThis->projectOperationBusy_ = false;
                safeThis->maybeStartOnboarding();
                safeThis->updateDemoTour();
                return;
            }

            auto commitResult = safeThis->projectSession_.commitPreparedOpen(
                std::move(*preparedResult).value(), openPolicy);
            if (!commitResult.ok()) {
                ConfirmDialogContent::launch(
                    new ConfirmDialogContent(
                        LOC_RAW("Open Project Failed"),
                        projectErrorMessage(commitResult.error()),
                        { { LOC(kOK), nullptr, true } }),
                    &safeThis->contentRoot_);
                safeThis->projectOperationBusy_ = false;
                safeThis->maybeStartOnboarding();
                safeThis->updateDemoTour();
                return;
            }

            safeThis->finishProjectOpen();
            safeThis->projectOperationBusy_ = false;
            safeThis->maybeStartOnboarding();
            safeThis->updateDemoTour();
        });
    });
}

bool OpenTuneAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (onboardingOverlay_ != nullptr && onboardingOverlay_->isActive())
        return true;

    const int keyCode = key.getKeyCode();
    const bool unmodifiedArrow = !key.getModifiers().isAnyModifierKeyDown()
        && (keyCode == juce::KeyPress::upKey || keyCode == juce::KeyPress::downKey
            || keyCode == juce::KeyPress::leftKey || keyCode == juce::KeyPress::rightKey);
    if (unmodifiedArrow) {
        if (isWorkspaceView_ && arrangementView_.hasKeyboardFocus(true))
            return arrangementView_.keyPressed(key);
        if (!isWorkspaceView_ && pianoRoll_.hasKeyboardFocus(true))
            return pianoRoll_.keyPressed(key);
    }

    if (isWorkspaceView_ ? arrangementView_.handleViewportShortcut(key)
                         : pianoRoll_.handleViewportShortcut(key))
        return true;

    if (KeyShortcutConfig::matchesShortcut(shortcutSettings_, KeyShortcutConfig::ShortcutId::Undo, key))
    {
        if (!shouldAcceptUndoRedoShortcut()) {
            return true;
        }
        undoRequested();
        return true;
    }

    if (KeyShortcutConfig::matchesShortcut(shortcutSettings_, KeyShortcutConfig::ShortcutId::Redo, key))
    {
        if (!shouldAcceptUndoRedoShortcut()) {
            return true;
        }
        redoRequested();
        return true;
    }

    if (KeyShortcutConfig::matchesShortcut(shortcutSettings_, KeyShortcutConfig::ShortcutId::PlayPause, key))
    {
        playPauseToggleRequested();
        return true;
    }
    
    if (KeyShortcutConfig::matchesShortcut(shortcutSettings_, KeyShortcutConfig::ShortcutId::PlayFromStart, key))
    {
        playFromStartToggleRequested();
        return true;
    }

    if (KeyShortcutConfig::matchesShortcut(shortcutSettings_, KeyShortcutConfig::ShortcutId::Stop, key))
    {
        stopPlaybackRequested();
        return true;
    }

    return false;
}

bool OpenTuneAudioProcessorEditor::shouldAcceptUndoRedoShortcut()
{
    const uint32_t nowMs = juce::Time::getMillisecondCounter();
    constexpr uint32_t debounceMs = 120;

    if (lastUndoRedoShortcutMs_ != 0 && (nowMs - lastUndoRedoShortcutMs_) < debounceMs) {
        return false;
    }

    lastUndoRedoShortcutMs_ = nowMs;
    return true;
}

bool OpenTuneAudioProcessorEditor::isInterestedInFileDrag(const juce::StringArray& files)
{
    if (externalEditActive_)
        return false;
    if (onboardingOverlay_ != nullptr && onboardingOverlay_->isActive())
        return false;

    static const juce::String kImportExtensionSpec = getImportExtensionSpec();
    for (const auto& path : files)
    {
        const juce::File f(path);
        if (f.hasFileExtension(kImportExtensionSpec))
            return true;
    }
    return false;
}

void OpenTuneAudioProcessorEditor::filesDropped(const juce::StringArray& files, int x, int y)
{
    if (externalEditActive_)
        return;
    if (onboardingOverlay_ != nullptr && onboardingOverlay_->isActive())
        return;

    if (isImportInProgress_)
    {
        ConfirmDialogContent::showMessage(
            &contentRoot_,
            LOC(kImportAudioDialog),
            LOC(kAudioImportInProgress)
        );
        return;
    }

    clearImportDropPreview();

    if (files.isEmpty())
        return;

    const juce::File file(files[0]);
    if (!file.existsAsFile())
        return;

    static const juce::String kImportExtensionSpec = getImportExtensionSpec();
    if (!file.hasFileExtension(kImportExtensionSpec))
    {
        const auto wildcard = getImportWildcardFilter().replaceCharacters("*", "");
        ConfirmDialogContent::showMessage(
            &contentRoot_,
            LOC(kImportAudioDialog),
            Loc::format(LOC(kUnsupportedFileType), wildcard)
        );
        return;
    }

    if (files.size() > 1)
    {
        ConfirmDialogContent::showMessage(
            &contentRoot_,
            LOC(kImportAudioDialog),
            LOC(kMultipleFilesDetected)
        );
    }

    // Resolve import target from drop position (x,y)
    const ImportDropTarget target = resolveImportDropTarget(x, y);
    applyImportDropTarget(target, file);
}

// ============================================================================
// File Drag Hover Preview (fileDragEnter / fileDragMove / fileDragExit)
// ============================================================================

void OpenTuneAudioProcessorEditor::fileDragEnter(const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused(files);
    updateImportDropPreview(resolveImportDropTarget(x, y));
}

void OpenTuneAudioProcessorEditor::fileDragMove(const juce::StringArray& files, int x, int y)
{
    juce::ignoreUnused(files);
    updateImportDropPreview(resolveImportDropTarget(x, y));
}

void OpenTuneAudioProcessorEditor::fileDragExit(const juce::StringArray& files)
{
    juce::ignoreUnused(files);
    clearImportDropPreview();
}

void OpenTuneAudioProcessorEditor::updateImportDropPreview(ImportDropTarget target)
{
    ImportDropPreview preview;
    preview.active = true;
    preview.visibleTrackCount = trackPanel_.getVisibleTrackCount();
    preview.trackHeight = processorRef_.getTrackHeight();

    switch (target.kind)
    {
    case ImportDropTarget::Kind::ExistingTrack:
        preview.targetTrackId = target.trackId;
        break;

    case ImportDropTarget::Kind::NewTrack:
        preview.isNewTrack = true;
        break;

    case ImportDropTarget::Kind::FallbackActiveTrack:
    case ImportDropTarget::Kind::Reject:
        preview.active = false;
        break;
    }

    arrangementView_.setImportDropPreview(preview);
}

void OpenTuneAudioProcessorEditor::clearImportDropPreview()
{
    arrangementView_.clearImportDropPreview();
}

// ============================================================================
// Import Drop Target Resolver
// ============================================================================

ImportDropTarget OpenTuneAudioProcessorEditor::resolveImportDropTarget(int globalX, int globalY) const
{
    ImportDropTarget result;

    // Convert global (PluginEditor) coordinates to ArrangementViewComponent local coordinates
    const juce::Point<int> localPt = arrangementView_.getLocalPoint(this, juce::Point<int>(globalX, globalY));

    // Check if the drop point falls within the ArrangementView bounds
    const bool isInsideArrangement = arrangementView_.getLocalBounds().contains(localPt);

    if (!isInsideArrangement)
    {
        // Non-Arrangement drop 鈫?fallback to active track
        result.kind = ImportDropTarget::Kind::FallbackActiveTrack;
        result.trackId = getStandaloneActiveTrack(processorRef_);
        return result;
    }

    if (localPt.y < arrangementView_.getRulerHeight())
    {
        result.kind = ImportDropTarget::Kind::FallbackActiveTrack;
        result.trackId = getStandaloneActiveTrack(processorRef_);
        return result;
    }

    // Resolve the track from Y coordinate
    const int resolvedTrackId = arrangementView_.trackIdForViewportY(localPt.y);
    const int visibleTracks = trackPanel_.getVisibleTrackCount();

    if (resolvedTrackId < visibleTracks)
    {
        // Drop landed on a visible track lane
        result.kind = ImportDropTarget::Kind::ExistingTrack;
        result.trackId = resolvedTrackId;
        const double timelineStartSeconds = arrangementView_.viewportXToAbsoluteTime(localPt.x);
        result.timelineStartSeconds = timelineStartSeconds;
        if (*result.timelineStartSeconds < 0.0)
            result.timelineStartSeconds = 0.0;
        return result;
    }

    // Drop landed below the last visible track 鈫?blank area
    if (visibleTracks >= OpenTuneAudioProcessor::MAX_TRACKS)
    {
        // Already at MAX_TRACKS 鈥?reject with a direct message
        result.kind = ImportDropTarget::Kind::Reject;
        result.rejectReason = Loc::format(
            LOC(kMaximumTrackCountReached),
            juce::String(OpenTuneAudioProcessor::MAX_TRACKS));
        return result;
    }

    // Blank area 鈫?create a new visible track
    result.kind = ImportDropTarget::Kind::NewTrack;
    result.trackId = visibleTracks;  // new track will be at this index (0-based)
    result.timelineStartSeconds = juce::jmax(0.0, arrangementView_.viewportXToAbsoluteTime(localPt.x));
    return result;
}

// ============================================================================
// Apply Import Drop Target
// ============================================================================

void OpenTuneAudioProcessorEditor::applyImportDropTarget(ImportDropTarget target, const juce::File& file)
{
    switch (target.kind)
    {
    case ImportDropTarget::Kind::ExistingTrack:
        importAudioFileToTrack(target.trackId, file, target.timelineStartSeconds);
        break;

    case ImportDropTarget::Kind::NewTrack:
    {
        importAudioFileToTrack(target.trackId, file, target.timelineStartSeconds);
        break;
    }

    case ImportDropTarget::Kind::FallbackActiveTrack:
        importAudioFileToTrack(target.trackId, file, target.timelineStartSeconds);
        break;

    case ImportDropTarget::Kind::Reject:
        ConfirmDialogContent::showMessage(
            &contentRoot_,
            LOC_RAW("Import Failed"),
            target.rejectReason
        );
        break;
    }
}

void OpenTuneAudioProcessorEditor::paint(juce::Graphics& g)
{
    if (UIColors::currentThemeId() == ThemeId::Overdose)
    {
        UIColors::fillOverdoseEditorBackground(g, getLocalBounds().toFloat(), 0.0f);
        return;
    }

    g.fillAll(UIColors::backgroundDark);
}

void OpenTuneAudioProcessorEditor::resized()
{
    // 外层 editor 绝不 transform；content root 按外窗尺寸/uiZoom 得到逻辑尺寸并整体缩放（§7.3）。
    const float uiZoomScale = static_cast<float>(appliedUiZoomPercent_) / 100.0f;
    contentRoot_.setBounds(0, 0,
                           static_cast<int>(std::ceil(getWidth() / uiZoomScale)),
                           static_cast<int>(std::ceil(getHeight() / uiZoomScale)));
    contentRoot_.setTransform(juce::AffineTransform::scale(uiZoomScale));

    auto bounds = contentRoot_.getLocalBounds();
    rippleOverlay_.setBounds(bounds);
    if (onboardingOverlay_ == nullptr || !onboardingOverlay_->isActive())
        rippleOverlay_.toFront(false);

// Shadow margin: reserve space for panel shadow rendering
// Each component paint() uses reduced(shadowMargin) for background; shadow renders in margin
    const int shadowMargin = 12;
    const int gap = 6;  // Gap between panels (视觉间距，不含阴影)

    bounds.reduce(gap, gap); // Global padding

// TopBar: height + shadow margin (12px top and bottom)
    const int topBarHeight = menuBar_.isVisible() ? (MENU_BAR_HEIGHT + TRANSPORT_BAR_HEIGHT) : TRANSPORT_BAR_HEIGHT;
    const int topBarHeightWithShadow = topBarHeight + shadowMargin * 2;
    topBar_.setBounds(bounds.removeFromTop(topBarHeightWithShadow));
// Visual gap: subtract bottom shadow margin already consumed
    bounds.removeFromTop(juce::jmax(0, gap - shadowMargin));

// Visual gap: subtract bottom shadow margin already consumed
// Width + shadow margin (12px left and right)
    if (isTrackPanelVisible_)
    {
        trackPanel_.setVisible(true);
        const int trackPanelWidthWithShadow = TRACK_PANEL_WIDTH + shadowMargin * 2;
        trackPanel_.setBounds(bounds.removeFromLeft(trackPanelWidthWithShadow));
        bounds.removeFromLeft(juce::jmax(0, gap - shadowMargin));
    }
    else
    {
        trackPanel_.setVisible(false);
        trackPanel_.setBounds({});
    }

// Right Properties Panel (collapsible)
// Width + shadow margin (12px left and right)
    if (isParameterPanelVisible_)
    {
        parameterPanel_.setVisible(true);
        const int paramPanelWidthWithShadow = PARAMETER_PANEL_WIDTH + shadowMargin * 2;
        parameterPanel_.setBounds(bounds.removeFromRight(paramPanelWidthWithShadow));
        bounds.removeFromRight(juce::jmax(0, gap - shadowMargin));
    }
    else
    {
        parameterPanel_.setVisible(false);
        parameterPanel_.setBounds({});
    }

// Center area (PianoRoll / ArrangementView)
// PianoRoll reserves its scrollbars inside its own bounds; the overview strip
// aligns its right/bottom edges with the piano roll timeline viewport.
    pianoRoll_.setBounds(bounds);

    if (!isWorkspaceView_)
    {
        const auto timelineViewport = pianoRoll_.getTimelineViewportBounds();
        const int overviewX = bounds.getX() + 12;
        const int overviewRight = bounds.getX() + timelineViewport.getRight();
        const int overviewBottom = bounds.getY() + timelineViewport.getBottom();
        // Extend the overview strip to fill the former scrollbar space (20px).
        const int overviewHeight = OVERVIEW_STRIP_HEIGHT + UIColors::scrollBarThickness;
        overviewStrip_.setBounds(overviewX,
                                 overviewBottom - overviewHeight,
                                 overviewRight - overviewX,
                                 overviewHeight);
        pianoRoll_.setZoomControlsArea({ 0, 0, bounds.getWidth(),
                                         overviewBottom - overviewHeight - bounds.getY() });
    }
    else
    {
        overviewStrip_.setBounds({});
        pianoRoll_.setZoomControlsArea({});
    }

    arrangementView_.setBounds(bounds);
    
// AutoRenderOverlay covers entire PianoRoll area
    autoRenderOverlay_.setBounds(bounds);
    if (onboardingOverlay_ == nullptr || !onboardingOverlay_->isActive())
        autoRenderOverlay_.toFront(false);

    renderBadge_.setBounds(bounds.getRight() - 148, bounds.getY() + 8, 140, 28);
    if (onboardingOverlay_ == nullptr || !onboardingOverlay_->isActive())
        renderBadge_.toFront(false);

    demoTourCallout_.setBounds(contentRoot_.getLocalBounds());
    if (demoTourCallout_.isVisible())
        demoTourCallout_.toFront(false);

    if (onboardingOverlay_ != nullptr)
    {
        onboardingOverlay_->updateLayout();
        if (onboardingOverlay_->isActive())
            onboardingOverlay_->toFront(false);
    }

    if (demoTourStep_ != DemoTourStep::None)
        updateDemoTour();
}

void OpenTuneAudioProcessorEditor::syncParameterPanelFromSelection(bool forceClipParameterProjection)
{
    ParameterPanelSyncContext context;
    context.clipRetuneSpeedPercent = pianoRoll_.getCurrentRetuneSpeed() * 100.0f;
    context.clipVibratoDepth = pianoRoll_.getCurrentVibratoDepth();
    context.clipVibratoRate = pianoRoll_.getCurrentVibratoRate();
    context.wasShowingSelectionParameters = showingSingleNoteParams_;
    context.forceClipParameterProjection = forceClipParameterProjection;

    context.hasSelectedNoteParameters = pianoRoll_.getSingleSelectedNoteParameters(
        context.selectedNoteRetuneSpeedPercent,
        context.selectedNoteVibratoDepth,
        context.selectedNoteVibratoRate);

    const auto decision = resolveParameterPanelSyncDecision(context);
    if (decision.shouldSetRetuneSpeed) {
        parameterPanel_.setRetuneSpeed(decision.retuneSpeedPercent);
    }
    if (decision.shouldSetVibratoDepth) {
        parameterPanel_.setVibratoDepth(decision.vibratoDepth);
    }
    if (decision.shouldSetVibratoRate) {
        parameterPanel_.setVibratoRate(decision.vibratoRate);
    }

    showingSingleNoteParams_ = decision.nextShowingSelectionParameters;
}

void OpenTuneAudioProcessorEditor::restoreStandaloneWindowGeometryOnce()
{
    if (standaloneWindowGeometryRestored_)
        return;

#if JUCE_IOS
    // iPadOS 的 StandaloneFilterWindow 始终全屏，保存的桌面窗口几何没有意义。
    standaloneWindowGeometryRestored_ = true;
#else
    auto* window = dynamic_cast<juce::StandaloneFilterWindow*>(getTopLevelComponent());
    if (window == nullptr || window->getPeer() == nullptr)
        return;  // 尚未挂入默认 StandaloneFilterWindow

    auto* holder = juce::StandalonePluginHolder::getInstance();
    if (holder == nullptr)
        return;

    auto* props = holder->settings.get();
    if (props == nullptr)
        return;

    standaloneWindowGeometryRestored_ = true;

    // 候选外层 bounds = 当前首选结果（editor 1200×900 + 既有窗口边框）；有保存值时覆盖 x/y/w/h（§5.1）。
    auto candidate = window->getBounds();
    if (props->containsKey("windowX") && props->containsKey("windowY"))
        candidate.setPosition(props->getIntValue("windowX"), props->getIntValue("windowY"));
    if (props->containsKey("windowWidth") && props->containsKey("windowHeight"))
        candidate.setSize(props->getIntValue("windowWidth"), props->getIntValue("windowHeight"));

    // 按保存位置所在 display 的 userArea 约束：默认 100% 放得下时不得超工作区；
    // 所需尺寸低于 min 时由 setBoundsConstrained 经 DecoratorConstrainer 抬回 min（min 优先，允许超工作区）。
    const auto userArea = juce::Desktop::getInstance().getDisplays().getDisplayForRect(candidate)->userArea;
    candidate.setSize(juce::jmin(candidate.getWidth(), userArea.getWidth()),
                      juce::jmin(candidate.getHeight(), userArea.getHeight()));
    candidate.setPosition(juce::jlimit(userArea.getX(),
                                       juce::jmax(userArea.getX(), userArea.getRight() - candidate.getWidth()),
                                       candidate.getX()),
                          juce::jlimit(userArea.getY(),
                                       juce::jmax(userArea.getY(), userArea.getBottom() - candidate.getHeight()),
                                       candidate.getY()));

    // 由 StandaloneFilterWindow 现有 constrainer 同步外层窗口与 editor，不手算窗口边框。
    window->setBoundsConstrained(candidate);
#endif
}

void OpenTuneAudioProcessorEditor::applyUiZoomIfNeeded()
{
    const auto zoomDecision = resolveEditorUiZoomDecision(processorRef_.getUiZoomPercent(),
                                                          appliedUiZoomPercent_,
                                                          kBaseMinWidth,
                                                          kBaseMinHeight);
    if (!zoomDecision.changed)
        return;

    appliedUiZoomPercent_ = zoomDecision.appliedPercent;

    // 保持当前外层窗口尺寸；仅当新 min 不满足时由 constrainer 扩大（§7.1/§7.3）。
    setResizeLimits(zoomDecision.minWidth,
                    zoomDecision.minHeight,
                    kMaxWindowWidth, kMaxWindowHeight);

    resized();
    repaint();
}

void OpenTuneAudioProcessorEditor::timerCallback()
{
    processorRef_.collectPlaybackSnapshots();
    applyUiZoomIfNeeded();

    restoreStandaloneWindowGeometryOnce();

    const bool vocoderReady = processorRef_.isVocoderReady();

    if (arrangementView_.isShowing()) {
        arrangementView_.onHeartbeatTick();
    }

    pianoRoll_.onHeartbeatTick();

    if (pianoRoll_.isShowing()) {
        overviewStrip_.onHeartbeatTick(pianoRoll_.editedContentKey(),
                                       pianoRoll_.activeContentProjection(),
                                       pianoRoll_.timelineCamera(),
                                       pianoRoll_.timelinePolicyViewportWidth(),
                                       pianoRoll_.audioSampleRate());
    }

// Update playhead position from processor (presented position via local PlayHeadState projection)
    double currentPositionSeconds = processorRef_.getPosition();

    const double bpm = processorRef_.getBpm();
    const int timeSigNum = processorRef_.getTimeSigNumerator();
    const int timeSigDenom = processorRef_.getTimeSigDenominator();

    // Sync BPM from processor to UI (processor is canonical)
    if (bpm > 0.0 && std::abs(bpm - lastSyncedBpm_) > 0.001) {
        transportBar_.setBpm(bpm);
        pianoRoll_.setBpm(bpm);
        lastSyncedBpm_ = bpm;
    }

    // Sync time signature from processor to UI (processor is canonical)
    if (timeSigNum > 0 && timeSigDenom > 0
        && (timeSigNum != lastSyncedTimeSigNum_ || timeSigDenom != lastSyncedTimeSigDenom_)) {
        transportBar_.setTimeSignature(timeSigNum, timeSigDenom);
        pianoRoll_.setTimeSignature(timeSigNum, timeSigDenom);
        lastSyncedTimeSigNum_ = timeSigNum;
        lastSyncedTimeSigDenom_ = timeSigDenom;
    }

    // Sync timeline display mode from AppPreferences
    const auto prefMode = appPreferences_.getTimelineDisplayMode();
    if (prefMode != timelineDisplayMode_) {
        timelineDisplayMode_ = prefMode;
        transportBar_.setTimelineDisplayMode(timelineDisplayMode_);
        pianoRoll_.setTimelineDisplayMode(timelineDisplayMode_);
        arrangementView_.setTimelineDisplayMode(timelineDisplayMode_);
    }
    
// Playhead position: each component reads presented position from PlayHeadState projection
    transportBar_.setPositionSeconds(currentPositionSeconds);

    for (const auto& f0FailureEvent : processorRef_.takeOriginalF0FailureEvents()) {
        const auto reason = f0FailureEvent.reason.isNotEmpty()
            ? f0FailureEvent.reason
            : LOC(kOriginalF0FailureReasonUnavailable);
        const auto summary = Loc::format(
            LOC(kOriginalF0FailureDetail),
            juce::String(static_cast<juce::int64>(f0FailureEvent.contentKey.objectId)),
            getDomainKindName(f0FailureEvent.contentKey.domainKind), reason);
        ConfirmDialogContent::showDiagnostic(
            &contentRoot_, LOC(kOriginalF0FailureTitle), summary,
            AppLogger::makeDiagnosticText(
                "OriginalF0/FCPE domain="
                    + juce::String(getDomainKindName(f0FailureEvent.contentKey.domainKind))
                    + " contentKey="
                    + juce::String(static_cast<juce::int64>(f0FailureEvent.contentKey.objectId)),
                reason));
    }

    if (originalF0OverlayLatched_ && !isWorkspaceView_) {
        const ContentKey targetContentKey = originalF0OverlayTargetContentKey_;

        bool shouldUnlatch = false;
        if (!targetContentKey.isValid()) {
            shouldUnlatch = true;
        } else {
            auto snap = processorRef_.getContentSnapshot(targetContentKey);
            const auto f0State = snap ? snap->originalF0State : OriginalF0State::NotRequested;
            // AUTO 在 F0 Ready 发布前由 F0 完成链同步提交（唯一核心），
            // overlay 只需等待 F0 状态即可覆盖整个导入管线。
            shouldUnlatch = (f0State == OriginalF0State::Ready
                             || f0State == OriginalF0State::Failed);
        }

        if (shouldUnlatch) {
            originalF0OverlayLatched_ = false;
            originalF0OverlayTargetContentKey_ = ContentKey{};
        }
    }

    bool shouldShowOverlay = false;

    if (originalF0OverlayLatched_ && !isWorkspaceView_) {
        autoRenderOverlay_.setMessageText(LOC_RAW("Processing audio"));
        shouldShowOverlay = true;
    }

    // Time-stretch anchor analysis 与 Original F0 提取共用同一 overlay 系统。
    if (!shouldShowOverlay && !isWorkspaceView_) {
        const int activeTrack = getStandaloneActiveTrack(processorRef_);
        const int activePlacementIndex = getStandaloneSelectedPlacementIndex(processorRef_, activeTrack);
        const ContentKey activeContentKey = (activeTrack >= 0 && activePlacementIndex >= 0)
            ? getStandaloneContentKey(processorRef_, activeTrack, activePlacementIndex)
            : ContentKey{};
        if (activeContentKey.isValid()) {
            const auto activeSnap = processorRef_.getContentSnapshot(activeContentKey);
            if (activeSnap
                && activeSnap->referenceFeatures.status == ReferenceFeatureStatus::Extracting) {
                autoRenderOverlay_.setMessageText(LOC_RAW("Analyzing audio"));
                shouldShowOverlay = true;
            }
        }
    }

    // ============================================================================
    // Render badge logic — Stage 2 (time-stretch) is now synchronous inside CRS,
    // so there is no async "in-flight" state to display. Badge reflects Stage 1 only.
    // ============================================================================
    const bool isAutoProcessing = false;

    // Stage 1 — meaningful only when vocoder loaded
    bool stage1HasWork = false;
    int  stage1Done = 0;
    int  stage1Total = 0;
    if (vocoderReady) {
        const int activeTrack = getStandaloneActiveTrack(processorRef_);
        const int activePlacementIndex = getStandaloneSelectedPlacementIndex(processorRef_, activeTrack);

        const ContentKey activeContentKey = (activeTrack >= 0 && activePlacementIndex >= 0)
            ? getStandaloneContentKey(processorRef_, activeTrack, activePlacementIndex)
            : ContentKey{};
        const auto chunkStats = processorRef_.getReadableContentChunkStats(activeContentKey);
        stage1HasWork = chunkStats.hasActiveWork();
        stage1Done    = chunkStats.idle + chunkStats.blank;
        stage1Total   = chunkStats.total();

        if (isAutoProcessing) {
            const float olProgress = (stage1Total > 0)
                ? static_cast<float>(stage1Done) / static_cast<float>(stage1Total) : 0.0f;
            autoRenderOverlay_.setMessageText(buildRenderingOverlayTitle(stage1Done, stage1Total, olProgress));
            shouldShowOverlay = true;
        }
    }

    // Combined badge visibility — Stage 1 only (Stage 2 is synchronous in CRS).
    bool shouldShowBadge = stage1HasWork && !isAutoProcessing;
    if (shouldShowBadge) {
        renderBadge_.setMessageText(LOC_RAW("Rendering (")
            + juce::String(stage1Done) + "/" + juce::String(stage1Total) + ")");
    }
    // 引导讲解渲染时徽标保持可见；渲染已结束则显示 0/0。
    if (demoTourStep_ == DemoTourStep::Rendering && !shouldShowBadge) {
        renderBadge_.setMessageText(LOC_RAW("Rendering (") + "0/0)");
        shouldShowBadge = true;
    }
    if (renderBadge_.isVisible() != shouldShowBadge) {
        renderBadge_.setVisible(shouldShowBadge);
        if (demoTourStep_ != DemoTourStep::None)
            updateDemoTour();
    }

    if (autoRenderOverlay_.isVisible() != shouldShowOverlay) {
        autoRenderOverlay_.setVisible(shouldShowOverlay);
    }

#if JUCE_DEBUG
    const RenderStatusSnapshot statusSnapshot = getRenderStatusSnapshot();
    if (++diagnosticHeartbeatCounter_ >= 300) {
        diagnosticHeartbeatCounter_ = 0;
        const auto diagnosticInfo = processorRef_.getDiagnosticInfo(getStandaloneActiveTrack(processorRef_), statusSnapshot.placementId);
        AppLogger::log("StandaloneEditor: render status=" + renderStatusToString(statusSnapshot.status)
            + " contentKey=" + juce::String(static_cast<juce::int64>(diagnosticInfo.contentKey.objectId))
            + " placementId=" + juce::String(static_cast<juce::int64>(diagnosticInfo.placementId))
            + " desiredRev=" + juce::String(static_cast<juce::int64>(diagnosticInfo.desiredRevision))
            + " publishedRev=" + juce::String(static_cast<juce::int64>(diagnosticInfo.publishedRevision))
            + " pending=" + juce::String(diagnosticInfo.chunkStats.pending)
            + " running=" + juce::String(diagnosticInfo.chunkStats.running)
            + " lastControl=" + diagnosticInfo.lastControlCall);
    }
#endif

    // Sync playing state (Fix for inconsistent UI state)
    if (transportBar_.isPlaying() != processorRef_.isPlaying())
    {
        transportBar_.setPlaying(processorRef_.isPlaying());
    }

    for (int i = 0; i < OpenTuneAudioProcessor::MAX_TRACKS; ++i) {
        const float rmsDb = getStandaloneTrackRms(processorRef_, i);
        trackPanel_.setTrackLevel(i, rmsDb);
    }
}

void OpenTuneAudioProcessorEditor::handleAsyncUpdate()
{
    advancePendingExport();

    const ContentKey changedKey = pendingContentChangedKey_;
    pendingContentChangedKey_ = {};

    const int activeTrack = getStandaloneActiveTrack(processorRef_);
    const int placementIndex = getStandaloneSelectedPlacementIndex(processorRef_, activeTrack);
    if (placementIndex < 0)
        return;

    const ContentKey activeKey = getStandaloneContentKey(processorRef_, activeTrack, placementIndex);
    if (changedKey != activeKey)
        return;

    syncActiveContentFromProcessor(activeTrack, placementIndex, false);
}

void OpenTuneAudioProcessorEditor::syncSharedAppPreferences()
{
    const auto preferencesState = appPreferences_.getState();
    const auto& sharedPreferences = preferencesState.shared;
    const auto& visualPreferences = sharedPreferences.pianoRollVisualPreferences;
    const bool experimentalFeaturesEnabled = sharedPreferences.experimentalFeaturesEnabled;

    // EQ popup「以后不再提示」偏好直接注入（无中转层）
    pianoRoll_.setAppPreferences(&appPreferences_);
    pianoRoll_.applyAccessibilityMode();
    parameterPanel_.showNoteControls(sharedPreferences.accessibilityModeEnabled && !isWorkspaceView_);

    if (!appPreferences_.getNoteTransposePreviewEnabled())
        processorRef_.stopNotePitchAudition();

    if (appliedExperimentalFeaturesEnabled_ != experimentalFeaturesEnabled) {
        appliedExperimentalFeaturesEnabled_ = experimentalFeaturesEnabled;
    }

    if (languageState_ != nullptr) {
        languageState_->language = sharedPreferences.language;
    }

    if (auto* arrangement = processorRef_.getStandaloneArrangement())
        arrangement->setLanguage(sharedPreferences.language);

    if (appliedLanguage_ != sharedPreferences.language) {
        appliedLanguage_ = sharedPreferences.language;
        LocalizationManager::getInstance().notifyLanguageChanged(sharedPreferences.language);
    }

    const auto effectiveTheme = resolveEffectiveTheme(sharedPreferences.theme);
    if (appliedThemeId_ != effectiveTheme)
        applyThemeToEditor(effectiveTheme);

    pianoRoll_.setAudioEditingScheme(sharedPreferences.audioEditingScheme);
    pianoRoll_.setExperimentalFeaturesEnabled(experimentalFeaturesEnabled);
    pianoRoll_.setZoomSensitivity(sharedPreferences.zoomSensitivity);
    pianoRoll_.setNoteNameMode(visualPreferences.noteNameMode);
    pianoRoll_.setShowUnvoicedFrames(visualPreferences.showUnvoicedFrames);
    pianoRoll_.setBackgroundBrightness(visualPreferences.backgroundBrightness);
    pianoRoll_.setCorrectedF0Colour(juce::Colour(visualPreferences.correctedF0Colour));
    pianoRoll_.setOriginalF0Colour(juce::Colour(visualPreferences.originalF0Colour));
    pianoRoll_.setGridStyle(sharedPreferences.gridStyle);
    pianoRoll_.setShowPianoKeyboard(visualPreferences.showPianoKeyboard);
    pianoRoll_.setScaleAssistEnabled(visualPreferences.scaleAssistEnabled);
    menuBar_.setShowPianoKeyboard(visualPreferences.showPianoKeyboard);
    menuBar_.setScaleAssistEnabled(visualPreferences.scaleAssistEnabled);
    parameterPanel_.setExperimentalFeaturesEnabled(experimentalFeaturesEnabled);
    parameterPanel_.setOpenDyneMode(AudioEditingScheme::usesNotesPrimaryScheme(sharedPreferences.audioEditingScheme));
    parameterPanel_.setActiveTool(static_cast<int>(pianoRoll_.getCurrentTool()));
    arrangementView_.setZoomSensitivity(sharedPreferences.zoomSensitivity);
    menuBar_.setNoteNameMode(visualPreferences.noteNameMode);
    menuBar_.setShowUnvoicedFrames(visualPreferences.showUnvoicedFrames);

    // When the editing scheme changes, relayout to show/hide the horizontal scrollbar
    // and resize the overview strip for Melodyne-style integration.
    if (appliedAudioEditingScheme_ != sharedPreferences.audioEditingScheme) {
        appliedAudioEditingScheme_ = sharedPreferences.audioEditingScheme;
        if (pianoRoll_.isOpenDyne() && pianoRoll_.editedContentKey().isValid())
            processorRef_.initializeLocalNoteTopology(pianoRoll_.editedContentKey(), pianoRoll_.getCurrentAutoTuneParams());
        resized();
    }

    shortcutSettings_ = preferencesState.shared.shortcuts;
    pianoRoll_.setShortcutSettings(shortcutSettings_);
    arrangementView_.setShortcutSettings(shortcutSettings_);
    trackPanel_.setShortcutSettings(shortcutSettings_);
    menuBar_.setMouseTrailTheme(preferencesState.standalone.mouseTrailTheme);
    rippleOverlay_.setTrailTheme(preferencesState.standalone.mouseTrailTheme);
    menuBar_.setCursorStyle(preferencesState.standalone.cursorStyle);
    CursorThemeManager::getInstance().setStyle(preferencesState.standalone.cursorStyle);
    menuBar_.setTrackColorMode(sharedPreferences.trackColorMode);
    trackPanel_.setTrackColorMode(sharedPreferences.trackColorMode);
    keyboardCommands_.commandStatusChanged();
    menuBar_.menuItemsChanged();
}

void OpenTuneAudioProcessorEditor::syncTrackColorsToPanel()
{
    for (int i = 0; i < MAX_TRACKS; ++i)
        trackPanel_.setTrackColour(i, getStandaloneTrackColour(processorRef_, i));
}

RenderStatusSnapshot OpenTuneAudioProcessorEditor::getRenderStatusSnapshot() const
{
    const int trackId = getStandaloneActiveTrack(processorRef_);
    const int placementIndex = getStandaloneSelectedPlacementIndex(processorRef_, trackId);
    const uint64_t placementId = (placementIndex >= 0) ? processorRef_.getPlacementId(trackId, placementIndex) : 0;
    const ContentKey contentKey = getStandaloneContentKey(processorRef_, trackId, placementIndex);

    RenderStatusSnapshot snapshot;
    snapshot.contentKey = contentKey;
    snapshot.placementId = placementId;
    if (!contentKey.isValid()) {
        return snapshot;
    }

    auto renderCache = processorRef_.getContentRenderService()->getRenderCache(contentKey);
    if (renderCache == nullptr) {
        snapshot.contentKey = ContentKey{};
        snapshot.placementId = 0;
        return snapshot;
    }

    return makeRenderStatusSnapshot(contentKey, placementId, renderCache->getStateSnapshot());
}

void OpenTuneAudioProcessorEditor::syncPianoRollFromPlacementSelection(int trackId, int placementIndex)
{
    syncActiveContentFromProcessor(trackId, placementIndex, true);
}

void OpenTuneAudioProcessorEditor::syncActiveContentFromProcessor(int trackId,
                                                                  int placementIndex,
                                                                  bool initializeSelection)
{
    StandaloneArrangement::Placement placement;
    const bool hasPlacement = (placementIndex >= 0)
        && getStandalonePlacementByIndex(processorRef_, trackId, placementIndex, placement);
    const ContentKey contentKey = hasPlacement ? placement.contentKey : ContentKey{};

    if (pianoRoll_.isOpenDyne() && contentKey.isValid())
        processorRef_.initializeLocalNoteTopology(contentKey, pianoRoll_.getCurrentAutoTuneParams());
    auto snap = processorRef_.getContentSnapshot(contentKey);
    const double sr = snap ? snap->audioSampleRate : 0.0;
    std::shared_ptr<const juce::AudioBuffer<float>> contentBuffer =
        snap ? snap->audioBuffer : nullptr;
    auto curve = snap ? snap->pitchCurve : nullptr;
    const bool contentChanged = contentKey != pianoRoll_.editedContentKey();
    const auto placementId = hasPlacement ? placement.placementId : 0;
    const bool placementChanged = editingPlacementId_ != placementId;
    if (placementChanged && appPreferences_.getAccessibilityModeEnabled())
        rememberNotePosition();
    const bool projectionChanged = pianoRoll_.setEditedContentAndProjection(
        contentKey, curve, contentBuffer, sr,
        hasPlacement ? makePianoRollProjection(placement, processorRef_)
                     : ContentTimelineProjection{}, placementChanged);
    editingPlacementId_ = placementId;

    if (trackId >= 0 && trackId < OpenTuneAudioProcessor::MAX_TRACKS)
        pianoRoll_.setTrackDisplayColour(getStandaloneTrackColour(processorRef_, trackId));

    pianoRoll_.onNotesRevisionChanged();
    pianoRoll_.onTimeGridRevisionChanged();
    pianoRoll_.onPitchRevisionChanged();
    if (placementChanged && appPreferences_.getAccessibilityModeEnabled())
        restoreNotePosition();

    if (hasPlacement
        && (contentChanged || projectionChanged || pianoRoll_.hasPendingInitialF0View()))
        pianoRoll_.requestInitialF0View(contentKey);

    if (hasPlacement) {
        const DetectedKey resolvedKey = snap && snap->detectedKey.origin != Origin::Unset
            ? snap->detectedKey
            : DetectedKey{};
        const int resolvedRootNote = static_cast<int>(resolvedKey.root);
        const int resolvedScaleType = OpenTune::scaleToUiScaleType(resolvedKey.scale);
        if (initializeSelection || resolvedRootNote != lastResolvedScaleRootNote_
            || resolvedScaleType != lastResolvedScaleType_)
            applyResolvedScaleToUi(resolvedKey);
    }

    const PitchShiftSettings pitchShift = snap
        ? snap->pitchShiftSettings
        : PitchShiftSettings::identity();
    if (pitchShift != lastPitchShiftIndicatorSettings_) {
        parameterPanel_.setPitchShiftIndicator(pitchShift.semitone, pitchShift.cents);
        lastPitchShiftIndicatorSettings_ = pitchShift;
    }
}

void OpenTuneAudioProcessorEditor::rememberNotePosition()
{
    if (editingPlacementId_ == 0) return;
    if (auto saved = pianoRoll_.rememberNotePosition())
        rememberedNotes_.insert_or_assign(editingPlacementId_, std::move(*saved));
    else
        rememberedNotes_.erase(editingPlacementId_);
}

std::optional<double> OpenTuneAudioProcessorEditor::restoreNotePosition()
{
    const auto found = rememberedNotes_.find(editingPlacementId_);
    return found == rememberedNotes_.end() ? std::nullopt : pianoRoll_.restoreNotePosition(found->second);
}

void OpenTuneAudioProcessorEditor::syncActiveSelectionFromProcessor()
{
    const int activeTrack = getStandaloneActiveTrack(processorRef_);
    const int placementIndex = getStandaloneSelectedPlacementIndex(processorRef_, activeTrack);
    trackPanel_.setActiveTrack(activeTrack);
    syncActiveContentFromProcessor(activeTrack, placementIndex, false);
    arrangementView_.requestContentRedraw();
}

std::optional<ControlUiBridge::SelectionPlan> OpenTuneAudioProcessorEditor::planPlacementSelectionContext(
    int trackId, uint64_t placementId, bool openEditor) const
{
    if (trackId < 0 || trackId >= OpenTuneAudioProcessor::MAX_TRACKS)
        return std::nullopt;

    StandaloneArrangement::Placement placement;
    int placementIndex = -1;
    if (placementId != 0) {
        placementIndex = processorRef_.findPlacementIndexById(trackId, placementId);
        if (placementIndex < 0 || !getStandalonePlacementByIndex(processorRef_, trackId, placementIndex, placement))
            return std::nullopt;
    }

    ControlUiBridge::SelectionPlan plan;
    plan.trackId = trackId;
    plan.placementId = placementId;
    plan.openEditor = openEditor;
    plan.activeTrackAfter = trackId;
    if (placementId != 0)
        plan.selectedPlacementIdsAfter.push_back(placementId);
    plan.scaleAfter = ControlUiBridge::UiScale{lastResolvedScaleRootNote_, lastResolvedScaleType_};
    if (placementId != 0) {
        const auto key = resolveScaleForPlacementContent(trackId, placementIndex);
        plan.scaleAfter = ControlUiBridge::UiScale{
            static_cast<int>(key.root), scaleToUiScaleType(key.scale)};

        const auto snapshot = processorRef_.getContentSnapshot(placement.contentKey);
        if (pianoRoll_.isOpenDyne() && snapshot != nullptr) {
            plan.generatedNotes = ContentEditCommands::planInitialNotesOnly(
                *snapshot, pianoRoll_.getCurrentAutoTuneParams());
            if (plan.generatedNotes)
                plan.generatedNotesKey = placement.contentKey;
        }
    }

    plan.workspaceAfter = openEditor && isWorkspaceView_ ? "pianoRoll"
                                                          : (isWorkspaceView_ ? "arrangement" : "pianoRoll");
    plan.bpmAfter = processorRef_.getBpm();
    if (openEditor && isWorkspaceView_)
        if (const auto pendingBpm = transportBar_.bpmCommittedOnFocusLoss()) {
            plan.commitPendingBpm = true;
            plan.bpmAfter = *pendingBpm;
        }
    return plan;
}

bool OpenTuneAudioProcessorEditor::applyPlacementSelectionPlan(
    ControlUiBridge::SelectionPlan plan,
    bool commitArrangementSelection,
    bool synchronizeSelectionContext)
{
    if (plan.commitPendingBpm)
        transportBar_.commitBpmOnFocusLoss();

    if (plan.generatedNotes && plan.generatedNotesKey) {
        auto commands = processorRef_.getContentCommands();
        if (!commands || !commands->commitGeneratedNotesOnly(
                *plan.generatedNotesKey, std::move(*plan.generatedNotes)))
            return false;
    }

    if (commitArrangementSelection)
        arrangementView_.selectSinglePlacement(plan.trackId, plan.placementId);
    else if (synchronizeSelectionContext)
        applyPlacementSelectionContext(plan.trackId, plan.placementId);

    if (plan.openEditor && isWorkspaceView_) {
        const int placementIndex = processorRef_.findPlacementIndexById(plan.trackId, plan.placementId);
        if (placementIndex < 0)
            return false;
        openSelectedPlacementInPianoRoll();
    }
    return true;
}

void OpenTuneAudioProcessorEditor::applyPlacementSelectionContext(int trackId, uint64_t placementId)
{
    parameterPanel_.commitPendingEdits();

    if (trackId < 0 || trackId >= OpenTuneAudioProcessor::MAX_TRACKS)
    {
        syncActiveContentFromProcessor(trackId, -1, false);
        syncParameterPanelFromSelection(true);
        return;
    }

    setStandaloneActiveTrack(processorRef_, trackId);
    trackPanel_.setActiveTrack(trackId);

    if (placementId == 0)
    {
        setStandaloneSelectedPlacementIndex(processorRef_, trackId, -1);
        syncActiveContentFromProcessor(trackId, -1, false);
        syncParameterPanelFromSelection(true);
        return;
    }

    const int placementIndex = processorRef_.findPlacementIndexById(trackId, placementId);
    if (placementIndex < 0)
    {
        setStandaloneSelectedPlacementIndex(processorRef_, trackId, -1);
        syncActiveContentFromProcessor(trackId, -1, false);
        syncParameterPanelFromSelection(true);
        return;
    }

    setStandaloneSelectedPlacementIndex(processorRef_, trackId, placementIndex);
    syncPianoRollFromPlacementSelection(trackId, placementIndex);
    syncParameterPanelFromSelection(true);
}

void OpenTuneAudioProcessorEditor::toolSelected(int toolId)
{
    if (toolId < 0 || toolId > static_cast<int>(ToolId::Eraser)) {
        return;
    }

    auto tool = static_cast<ToolId>(toolId);
    pianoRoll_.setCurrentTool(tool);
}

// ============================================================================
// ParameterPanel::Listener Implementation
// ============================================================================

void OpenTuneAudioProcessorEditor::retuneSpeedChanged(float speed)
{
    float normalizedSpeed = speed / 100.0f;
    auto result = pianoRoll_.editParameter(AudioEditingScheme::ParameterId::RetuneSpeed, normalizedSpeed);
    if (result.status == AudioEditingScheme::ParameterEditStatus::NoTarget) {
        pianoRoll_.setCreationDefault(AudioEditingScheme::ParameterId::RetuneSpeed, normalizedSpeed);
    }
    if (result.changed)
        projectSession_.markDirty();
    syncParameterPanelFromSelection(result.status == AudioEditingScheme::ParameterEditStatus::Failed);
}

void OpenTuneAudioProcessorEditor::vibratoDepthChanged(float value)
{
    auto result = pianoRoll_.editParameter(AudioEditingScheme::ParameterId::VibratoDepth, value);
    if (result.status == AudioEditingScheme::ParameterEditStatus::NoTarget) {
        pianoRoll_.setCreationDefault(AudioEditingScheme::ParameterId::VibratoDepth, value);
    }
    if (result.changed)
        projectSession_.markDirty();
    syncParameterPanelFromSelection(result.status == AudioEditingScheme::ParameterEditStatus::Failed);
}

void OpenTuneAudioProcessorEditor::vibratoRateChanged(float value)
{
    auto result = pianoRoll_.editParameter(AudioEditingScheme::ParameterId::VibratoRate, value);
    if (result.status == AudioEditingScheme::ParameterEditStatus::NoTarget) {
        pianoRoll_.setCreationDefault(AudioEditingScheme::ParameterId::VibratoRate, value);
    }
    if (result.changed)
        projectSession_.markDirty();
    syncParameterPanelFromSelection(result.status == AudioEditingScheme::ParameterEditStatus::Failed);
}

void OpenTuneAudioProcessorEditor::noteSplitChanged(float value)
{
    // NoTarget 时 editParameter 内部已回落更新创建默认值
    auto result = pianoRoll_.editParameter(AudioEditingScheme::ParameterId::NoteSplit, value);
    if (result.changed)
        projectSession_.markDirty();
    syncParameterPanelFromSelection(result.status == AudioEditingScheme::ParameterEditStatus::Failed);
}

// ============================================================================
// MenuBarComponent::Listener Implementation
// ============================================================================

// Import mode enumeration
enum class ImportMode
{
    SameTrack,      // 按顺序导入到同一个轨道
    SeparateTracks  // 分别导入到多个轨道（齐头）
};

void OpenTuneAudioProcessorEditor::beginExternalEditSession()
{
    externalEditSessionDir_ = ExternalEditSession::sessionDirectoryFromCommandLine();
    if (!externalEditSessionDir_.isDirectory())
        return;

    auto document = ExternalEditSession::readDocument(externalEditSessionDir_);
    if (!document.has_value() || !ExternalEditSession::audioFile(externalEditSessionDir_).existsAsFile())
        return;

    externalEditActive_ = true;
    externalEditDocument_ = std::move(document);
    menuBar_.setProfile(MenuBarComponent::Profile::Plugin);
    transportBar_.setLayoutProfile(TransportBarComponent::LayoutProfile::ExternalEdit);
    isTrackPanelVisible_ = false;
    topBar_.setTrackPanelToggleVisible(false);
    isWorkspaceView_ = false;
    transportBar_.setWorkspaceView(false);
    arrangementView_.setVisible(false);
    pianoRoll_.setVisible(true);
    overviewStrip_.setVisible(true);
    importAudioFileToTrack(0, ExternalEditSession::audioFile(externalEditSessionDir_), 0.0);
    resized();
}

void OpenTuneAudioProcessorEditor::saveAndReturnRequested()
{
    if (!externalEditActive_ || !externalEditSessionDir_.isDirectory())
        return;

    parameterPanel_.commitPendingEdits();
    ContentKey key;
    if (auto* arrangement = processorRef_.getStandaloneArrangement()) {
        StandaloneArrangement::Placement placement;
        if (arrangement->getPlacementByIndex(0, 0, placement))
            key = placement.contentKey;
    }
    const auto snapshot = processorRef_.getContentSnapshot(key);
    if (snapshot == nullptr || !ExternalEditSession::writeReturn(externalEditSessionDir_, *snapshot)) {
        ConfirmDialogContent::showMessage(&contentRoot_,
                                          LOC(kSaveAndReturn),
                                          LOC(kExternalEditNeedsAudio));
        return;
    }

    // The one Standalone exit coordinator saves the plug-in state once, destroys the window, holder and processor
    // on the message thread, and ends the application after the process runtime's final close. It defers its work
    // to the next message, so this editor stays alive until this handler returns.
    requestExit();
}

bool OpenTuneAudioProcessorEditor::requestExit(bool discardUnsaved)
{
    if (discardUnsaved || !projectSession_.isDirty())
    {
        StandaloneApp::requestQuit();
        return true;
    }

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);
    ConfirmDialogContent::launch(
        new ConfirmDialogContent(
            LOC_RAW("Current project has unsaved changes"),
            LOC_RAW("Save changes to the current project before exiting?"),
            { { LOC_RAW("Save"), [safeThis] {
                    if (safeThis == nullptr)
                        return;

                    auto quitAfterSave = [safeThis] {
                        if (safeThis != nullptr && !safeThis->projectSession_.isDirty())
                            StandaloneApp::requestQuit();
                    };

                    if (safeThis->projectSession_.hasProjectPath())
                    {
                        safeThis->saveProject(juce::File(), false, {}, std::move(quitAfterSave));
                        return;
                    }

                    PlatformFileDialogs::chooseSaveTarget(
                        LOC(kSaveProject), juce::File(), ".otproj", "Projects",
                        [safeThis, quitAfterSave = std::move(quitAfterSave)](const juce::File& file) mutable {
                            if (safeThis == nullptr)
                                return;

                            auto saveToFile = [safeThis, file, quitAfterSave = std::move(quitAfterSave)]() mutable {
                                if (safeThis != nullptr)
                                    safeThis->saveProject(file, false, {}, std::move(quitAfterSave));
                            };

                            if (file.existsAsFile())
                            {
                                ConfirmDialogContent::launch(
                                    new ConfirmDialogContent(
                                        LOC(kOverwriteExistingProject),
                                        LOC(kOverwriteExistingProjectMessage),
                                        { { LOC_RAW("Overwrite"), std::move(saveToFile), true },
                                          { LOC(kCancel), nullptr, false } }),
                                    &safeThis->contentRoot_);
                                return;
                            }

                            saveToFile();
                        });
                }, true },
              { LOC_RAW("Do Not Save"), [] { StandaloneApp::requestQuit(); }, false },
              { LOC(kCancel), nullptr, false } }),
        &contentRoot_);
    return false;
}

void OpenTuneAudioProcessorEditor::importAudioRequested()
{
    chooseAudioForImport(false);
}

void OpenTuneAudioProcessorEditor::chooseAudioForImport(bool openNotes)
{
    if (externalEditActive_)
        return;
// Direct file chooser dialog with multi-select support
// Import destination track determined by currently selected track
    DBG("OpenTuneAudioProcessorEditor::importAudioRequested called");

    if (isImportInProgress_)
    {
        ConfirmDialogContent::showMessage(
            &contentRoot_,
            LOC(kImportAudioDialog),
            LOC(kAudioImportInProgress)
        );
        return;
    }

    const auto wildcardFilter = getImportWildcardFilter();

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);

    PlatformFileDialogs::chooseFilesToOpen(
        LOC(kSelectAudioFilesToImport),
        juce::File::getSpecialLocation(juce::File::userHomeDirectory),
        wildcardFilter,
        !openNotes,
        true,
        &contentRoot_,
        [safeThis, openNotes](const juce::Array<juce::File>& selectedFiles)
    {
        if (safeThis == nullptr)
            return;

        if (selectedFiles.isEmpty())
        {
            DBG("No files selected");
            return;
        }

// Get currently selected track
        int currentTrack = getStandaloneActiveTrack(safeThis->processorRef_);

        if (selectedFiles.size() == 1)
        {
// Single file: import directly to currently selected track
            safeThis->importAudioFileToTrack(currentTrack, selectedFiles[0], std::nullopt, openNotes);
        }
        else
        {
// Multiple files: prompt for import mode
            auto filesPtr = std::make_shared<juce::Array<juce::File>>(selectedFiles);

            ConfirmDialogContent::launch(
                new ConfirmDialogContent(
                    LOC(kChooseImportMode),
                    Loc::format(LOC(kSelectedAudioFilesImportMode), juce::String(selectedFiles.size())),
                    {
                        { LOC(kImportSequentiallyToCurrentTrack), [=]() {
                            if (safeThis == nullptr)
                                return;

// Sequential import into same track (currently selected)
                            const int batchId = safeThis->nextImportBatchId_++;
                            safeThis->importBatchRemainingItems_[batchId] = filesPtr->size();

                            for (int i = 0; i < filesPtr->size(); ++i)
                            {
                                OpenTuneAudioProcessorEditor::PendingImport pending;
                                pending.placementRequest.layout = StandaloneMediaOperations::ImportLayout::Sequential;
                                pending.placementRequest.firstTrackId = currentTrack;
                                pending.placementRequest.itemIndex = static_cast<std::size_t>(i);
                                pending.file = (*filesPtr)[i];
                                pending.batchId = batchId;
                                safeThis->queuePendingImport(std::move(pending));
                            }
                        }, true },
                        { LOC(kImportToSeparateTracks), [=]() {
                            if (safeThis == nullptr)
                                return;

// Aligned import across multiple tracks
                            const int remainingTrackCapacity = juce::jmax(0, OpenTuneAudioProcessor::MAX_TRACKS - currentTrack);
                            const int acceptedFileCount = juce::jmin(filesPtr->size(), remainingTrackCapacity);
                            if (acceptedFileCount <= 0)
                            {
                                ConfirmDialogContent::showMessage(
                                    &safeThis->contentRoot_,
                                    LOC(kImportFailed),
                                    LOC(kNoAvailableTracksAfterCurrent)
                                );
                                return;
                            }

// Starting from current track, import into subsequent tracks in order
                            for (int i = 0; i < acceptedFileCount; ++i)
                            {
                                OpenTuneAudioProcessorEditor::PendingImport pending;
                                pending.placementRequest.layout = StandaloneMediaOperations::ImportLayout::SeparateTracks;
                                pending.placementRequest.firstTrackId = currentTrack;
                                pending.placementRequest.itemIndex = static_cast<std::size_t>(i);
                                pending.file = (*filesPtr)[i];
                                safeThis->queuePendingImport(std::move(pending));
                            }

                            if (acceptedFileCount < filesPtr->size())
                            {
                                ConfirmDialogContent::showMessage(
                                    &safeThis->contentRoot_,
                                    LOC(kImportCountTrimmedTitle),
                                    Loc::format(LOC(kImportCountTrimmed), juce::String(acceptedFileCount))
                                );
                            }
                        } },
                        { LOC(kCancel), nullptr }
                    }
                ),
                &safeThis->contentRoot_
            );
        }
    });
}

void OpenTuneAudioProcessorEditor::importAudioFileToTrack(int trackId, const juce::File& file,
                                                            std::optional<double> timelineStartSeconds, bool openNotes)
{
    PendingImport pendingImport;
    pendingImport.openNotesAfterImport = openNotes;
    pendingImport.placementRequest.layout = StandaloneMediaOperations::ImportLayout::Single;
    pendingImport.placementRequest.firstTrackId = trackId;
    pendingImport.placementRequest.startTimelineSec = timelineStartSeconds;
    pendingImport.file = file;
    queuePendingImport(std::move(pendingImport));
}

StandaloneMediaOperations::ImportCommitResult OpenTuneAudioProcessorEditor::commitImportedAudio(
    OpenTuneAudioProcessor::PreparedImport&& prepared,
    const StandaloneMediaOperations::ImportPlacementRequest& request,
    bool focus,
    bool generateNotes,
    std::function<void()> onNotesGenerated)
{
    const auto placement = StandaloneMediaOperations::planImportPlacement(processorRef_, request);
    auto* arrangement = processorRef_.getStandaloneArrangement();
    if (arrangement == nullptr || !placement.isValid())
        return {};

    const int previousActiveTrack = arrangement->getActiveTrackId();
    const auto previousSelection = arrangement->getSelectedPlacementId(placement.trackId);
    const auto committed = processorRef_.commitPreparedImportAsPlacement(std::move(prepared), placement, focus);
    if (!committed.isValid())
        return {};

    if (!focus) {
        if (previousSelection == 0 || !arrangement->selectPlacement(placement.trackId, previousSelection))
            arrangement->setSelectedPlacementIndex(placement.trackId, -1);
        arrangement->setActiveTrack(previousActiveTrack);
    }

    StandaloneMediaOperations::ImportCommitResult result;
    result.committed = committed;
    result.placement = placement;
    StandaloneArrangement::Placement committedPlacement;
    if (arrangement->getPlacementById(placement.trackId, committed.placementId, committedPlacement))
        result.durationSeconds = committedPlacement.durationSeconds;

    const int visibleBefore = trackPanel_.getVisibleTrackCount();
    if (placement.trackId >= visibleBefore) {
        trackPanel_.setVisibleTrackCount(placement.trackId + 1);
        for (int trackId = visibleBefore; trackId <= placement.trackId; ++trackId)
            result.revealedTracks.push_back(trackId);
    }
    if (placement.trackId < visibleBefore || applyingLoadedProjectUi_)
        projectSession_.markDirty();

    arrangementView_.requestContentRedraw();
    const bool externalEditImport = externalEditActive_ && externalEditDocument_.has_value();
    if (focus) {
        applyPlacementSelectionContext(placement.trackId, committed.placementId);
        if (!externalEditImport)
            arrangementView_.grabKeyboardFocus();
    }
    if (externalEditImport)
        return result;

    arrangementView_.resetUserZoomFlag();
    pianoRoll_.resetUserZoomFlag();

    const bool schemeGeneratesNotes = !generateNotes
        && appPreferences_.getState().shared.audioEditingScheme == AudioEditingScheme::Scheme::NotesPrimary;
    const bool shouldGenerateNotes = generateNotes || schemeGeneratesNotes;
    if (generateNotes)
        result.notesGenerationSource = StandaloneMediaOperations::NotesGenerationSource::ExplicitRequest;
    else if (schemeGeneratesNotes)
        result.notesGenerationSource = StandaloneMediaOperations::NotesGenerationSource::EditingScheme;

    OpenTuneAudioProcessor::ContentRefreshRequest refresh;
    refresh.contentKey = committed.contentKey;
    if (shouldGenerateNotes) {
        refresh.generateNotesWholeContentOnReady = true;
        if (!generateNotes)
            refresh.noteGenerationParams = pianoRoll_.getCurrentAutoTuneParams();
        refresh.onNotesGenerated = std::move(onNotesGenerated);
    }
    result.analysisRequested = processorRef_.requestContentRefresh(refresh);
    if (!result.analysisRequested) {
        AppLogger::log("ClipDerivedRefresh: standalone request rejected contentKey.objectId="
            + juce::String(static_cast<juce::int64>(committed.contentKey.objectId)));
    } else if (focus) {
        originalF0OverlayLatched_ = true;
        originalF0OverlayTargetContentKey_ = committed.contentKey;
    }
    return result;
}

void OpenTuneAudioProcessorEditor::queuePendingImport(PendingImport pendingImport)
{
    if (isImportInProgress_)
    {
        importQueue_.push_back(std::move(pendingImport));
        return;
    }

    startPendingImport(std::move(pendingImport));
}

void OpenTuneAudioProcessorEditor::startPendingImport(PendingImport pendingImport)
{
    isImportInProgress_ = true;
    notifyControlBusyStateChanged();

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);
    const auto sourceFile = pendingImport.file;
    const auto fileName = sourceFile.getFileName();
    const auto sourceFilePath = sourceFile.getFullPathName();

    asyncAudioLoader_.loadAudioFile(
        sourceFile,
        {},
        [safeThis, pendingImport = std::move(pendingImport), fileName, sourceFilePath](AsyncAudioLoader::LoadResult result) mutable
        {
            if (safeThis == nullptr)
                return;

            if (!result.success)
            {
                safeThis->isImportInProgress_ = false;
                safeThis->notifyControlBusyStateChanged();
                safeThis->releaseImportBatchSlot(pendingImport.batchId);
                safeThis->processNextImportInQueue();
                ConfirmDialogContent::showMessage(
                    &safeThis->contentRoot_,
                    LOC_RAW("Import Failed"),
                    result.errorMessage
                );
                return;
            }

            safeThis->launchBackgroundUiTask([safeThis,
                                              pendingImport,
                                              fileName,
                                              sourceFilePath,
                                              sampleRate = result.sampleRate,
                                              audioBuffer = std::move(result.audioBuffer)]() mutable
            {
                if (safeThis == nullptr)
                    return;

                OpenTuneAudioProcessor::PreparedImport preparedImport;
                if (!OpenTuneAudioProcessor::prepareImport(std::move(audioBuffer), sampleRate,
                                                           fileName, sourceFilePath, preparedImport)) {
                    juce::MessageManager::callAsync([safeThis, batchId = pendingImport.batchId]() {
                        if (safeThis == nullptr)
                            return;
                        safeThis->isImportInProgress_ = false;
                        safeThis->notifyControlBusyStateChanged();
                        safeThis->releaseImportBatchSlot(batchId);
                        safeThis->processNextImportInQueue();
                        ConfirmDialogContent::showMessage(
                            &safeThis->contentRoot_, LOC(kImportFailed), LOC(kAudioImportPreprocessingFailed));
                    });
                    return;
                }

                juce::MessageManager::callAsync([safeThis,
                                                pendingImport,
                                                preparedImport = std::move(preparedImport)]() mutable
                {
                    if (safeThis == nullptr)
                        return;

                    auto placementRequest = pendingImport.placementRequest;
                    if (placementRequest.layout == StandaloneMediaOperations::ImportLayout::Sequential) {
                        const auto cursor = safeThis->importBatchNextStartSeconds_.find(pendingImport.batchId);
                        if (cursor != safeThis->importBatchNextStartSeconds_.end())
                            placementRequest.sequentialCursorSec = cursor->second;
                    }
                    const auto result = safeThis->commitImportedAudio(
                        std::move(preparedImport), placementRequest, true, pendingImport.openNotesAfterImport);
                    if (!result.isValid())
                    {
                        safeThis->isImportInProgress_ = false;
                        safeThis->notifyControlBusyStateChanged();
                        safeThis->releaseImportBatchSlot(pendingImport.batchId);
                        safeThis->processNextImportInQueue();
                        ConfirmDialogContent::showMessage(
                            &safeThis->contentRoot_,
                            LOC(kImportFailed),
                            LOC(kAudioImportCommitFailed)
                        );
                        return;
                    }
                    const auto& committedPlacement = result.committed;

                    if (placementRequest.layout == StandaloneMediaOperations::ImportLayout::Sequential)
                    {
                        safeThis->importBatchNextStartSeconds_[pendingImport.batchId] =
                            result.placement.timelineStartSeconds + result.durationSeconds;
                    }

                    safeThis->isImportInProgress_ = false;
                    safeThis->notifyControlBusyStateChanged();
                    safeThis->releaseImportBatchSlot(pendingImport.batchId);

                    if (safeThis->externalEditActive_ && safeThis->externalEditDocument_.has_value()) {
                        const auto& handedOff = *safeThis->externalEditDocument_;
                        safeThis->processorRef_.applyReturnedExternalEdit(
                            committedPlacement.contentKey, handedOff);
                        const bool hasPlayableCurve = handedOff.pitchCurve != nullptr
                            && handedOff.pitchCurve->hasUsableOriginalF0();
                        if (!hasPlayableCurve) {
                            OpenTuneAudioProcessor::ContentRefreshRequest refresh;
                            refresh.contentKey = committedPlacement.contentKey;
                            safeThis->processorRef_.requestContentRefresh(refresh);
                        }
                        safeThis->viewToggled(false);
                        safeThis->pianoRoll_.grabKeyboardFocus();
                        safeThis->processNextImportInQueue();
                        return;
                    }

                    if (pendingImport.openNotesAfterImport) {
                        safeThis->enableKeyboardTuning();
                        const int track = result.placement.trackId;
                        const auto identity = safeThis->processorRef_.getStandaloneArrangement()->getTrackIdentity(track);
                        safeThis->openClipFromMenu({track, committedPlacement.placementId, identity});
                    }
                    if (safeThis->appPreferences_.getAccessibilityModeEnabled()) {
                        const auto message = Loc::format(LOC_RAW("Imported {0} on track {1}"),
                            pendingImport.file.getFileName(), juce::String(result.placement.trackId + 1));
                        a11y::announce(*safeThis, message, a11y::SpeechQueue::keepAll);
                    }
                    safeThis->processNextImportInQueue();
                });
            });
        }
    );
}

// Process next file in the import queue
void OpenTuneAudioProcessorEditor::processNextImportInQueue()
{
    if (importQueue_.empty())
        return;
    
// Dequeue the first pending import item
    auto next = importQueue_.front();
    importQueue_.erase(importQueue_.begin());

    startPendingImport(std::move(next));
}

void OpenTuneAudioProcessorEditor::notifyControlBusyStateChanged()
{
    menuBar_.menuItemsChanged();
#if JucePlugin_Build_Standalone && defined(OPENTUNE_ENABLE_CONTROL_API)
    if (controlEditorBridge_ != nullptr)
        controlEditorBridge_->busyStateChanged();
#endif
}

void OpenTuneAudioProcessorEditor::releaseImportBatchSlot(int batchId)
{
    if (batchId == 0) {
        return;
    }

    const auto remainingIt = importBatchRemainingItems_.find(batchId);
    if (remainingIt == importBatchRemainingItems_.end()) {
        importBatchNextStartSeconds_.erase(batchId);
        return;
    }

    remainingIt->second -= 1;
    if (remainingIt->second > 0) {
        return;
    }

    importBatchRemainingItems_.erase(remainingIt);
    importBatchNextStartSeconds_.erase(batchId);
}

void OpenTuneAudioProcessorEditor::exportAudioRequested(MenuBarComponent::ExportType exportType)
{
    using ExportType = MenuBarComponent::ExportType;

    if (processorRef_.isExportBusy())
    {
        ConfirmDialogContent::showMessage(
            &contentRoot_,
            LOC(kExportAudio),
            LOC(kExportInProgress));
        return;
    }

    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int track = getStandaloneActiveTrack(processorRef_);
    StandaloneMediaOperations::ExportTarget target;
    juce::String targetName, defaultFileName;
    auto dialogTitle = LOC(kExportAudioFile);
    switch (exportType) {
        case ExportType::SelectedClip48:
            target.sampleRate = 48000;
            [[fallthrough]];
        case ExportType::SelectedClip: {
            const int index = getStandaloneSelectedPlacementIndex(processorRef_, track);
            target.kind = StandaloneMediaOperations::ExportKind::Clip;
            target.trackId = track;
            target.placementId = processorRef_.getPlacementId(track, index);
            if (!target.placementId) {
                ConfirmDialogContent::showMessage(&contentRoot_, LOC(kExportFailed), LOC(kNoAudioClipSelected));
                return;
            }
            targetName = Loc::format(LOC(kSelectedPlacement), juce::String(track + 1), juce::String(index + 1));
            defaultFileName = "selected_clip.wav";
            break;
        }
        case ExportType::Track48:
            target.sampleRate = 48000;
            [[fallthrough]];
        case ExportType::Track:
            if (!arrangement || arrangement->getNumPlacements(track) == 0) {
                ConfirmDialogContent::showMessage(&contentRoot_, LOC(kExportFailed), LOC_RAW("No audio clips to export"));
                return;
            }
            target.kind = StandaloneMediaOperations::ExportKind::Track;
            target.trackId = track;
            target.trackIdentity = arrangement->getTrackIdentity(track);
            targetName = Loc::format(LOC(kTrackTarget), juce::String(track + 1));
            dialogTitle = Loc::format(LOC_RAW("Export {0} from project start"), describeTrack(track));
            defaultFileName = "track_" + juce::String(track + 1) + ".wav";
            break;
        case ExportType::Bus48:
            target.sampleRate = 48000;
            [[fallthrough]];
        case ExportType::Bus:
            target.kind = StandaloneMediaOperations::ExportKind::Master;
            targetName = LOC(kBusMasterMix);
            defaultFileName = "master_mix.wav";
            break;
    }

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);

    PlatformFileDialogs::chooseSaveTarget(
        dialogTitle,
        juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile(defaultFileName),
        ".wav",
        "Exports",
        [safeThis, target, targetName](const juce::File& file)
        {
            if (safeThis == nullptr)
                return;

            const bool overwrite = file.existsAsFile();
            auto startExport = [safeThis, target, targetName, file, overwrite]
            {
                if (safeThis == nullptr)
                    return;

                safeThis->parameterPanel_.commitPendingEdits();
                auto pending = std::make_unique<PendingExport>();
                pending->targetName = targetName;
                pending->operation = std::make_unique<StandaloneMediaOperations::ExportOperation>(
                    safeThis->processorRef_, target, file,
                    overwrite
                        ? StandaloneMediaOperations::ExportDestinationPolicy::Overwrite
                        : StandaloneMediaOperations::ExportDestinationPolicy::FailIfExists,
                    false, LocalizationManager::getInstance().resolveLanguage(),
                    [safeThis] {
                        if (safeThis != nullptr)
                            safeThis->notifyControlBusyStateChanged();
                    });
                pending->operation->setWakeCallback([safeThis] {
                    juce::MessageManager::callAsync([safeThis] {
                        if (safeThis != nullptr)
                            safeThis->triggerAsyncUpdate();
                    });
                });
                if (pending->operation->start() == StandaloneMediaOperations::ExportFailure::Busy) {
                    ConfirmDialogContent::showMessage(
                        &safeThis->contentRoot_, LOC(kExportAudio), LOC(kExportInProgress));
                    return;
                }
                safeThis->pendingExport_ = std::move(pending);
                safeThis->advancePendingExport();
            };

            if (overwrite) {
                ConfirmDialogContent::launch(
                    new ConfirmDialogContent(
                        LOC(kOverwriteExistingFile),
                        LOC(kOverwriteExistingFileMessage),
                        {{LOC_RAW("Overwrite"), startExport, true}, {LOC(kCancel), nullptr, false}}),
                    &safeThis->contentRoot_);
            } else {
                startExport();
            }
        });
}

void OpenTuneAudioProcessorEditor::advancePendingExport()
{
    if (pendingExport_ == nullptr)
        return;

    const auto progress = pendingExport_->operation->advance(false);
    switch (progress.state)
    {
        case StandaloneMediaOperations::ExportOperationState::NotStarted:
        case StandaloneMediaOperations::ExportOperationState::Waiting:
        case StandaloneMediaOperations::ExportOperationState::Writing:
            return;
        case StandaloneMediaOperations::ExportOperationState::Succeeded:
            finishPendingExport(true, {});
            return;
        case StandaloneMediaOperations::ExportOperationState::Failed:
        {
            auto message = pendingExport_->operation->error();
            if (message.isEmpty())
            {
                switch (progress.failure)
                {
                    case StandaloneMediaOperations::ExportFailure::Busy:
                        message = LOC(kExportInProgress);
                        break;
                    case StandaloneMediaOperations::ExportFailure::AnalysisFailed:
                        message = LOC_RAW("Pitch analysis failed");
                        break;
                    case StandaloneMediaOperations::ExportFailure::RenderChunkFailed:
                    case StandaloneMediaOperations::ExportFailure::RenderUnavailable:
                        message = LOC_RAW("Audio rendering failed");
                        break;
                    case StandaloneMediaOperations::ExportFailure::DryStretched:
                        message = LOC_RAW("Stretched audio is not available");
                        break;
                    case StandaloneMediaOperations::ExportFailure::StretchFailed:
                        message = LOC_RAW("Time stretch failed");
                        break;
                    case StandaloneMediaOperations::ExportFailure::TargetGone:
                        message = pendingExport_->operation->plan().target.kind == StandaloneMediaOperations::ExportKind::Track
                            ? LOC_RAW("The selected track is no longer available") : LOC(kNoAudioClipSelected);
                        break;
                    case StandaloneMediaOperations::ExportFailure::NothingToExport:
                        message = LOC_RAW("No audio clips to export");
                        break;
                    case StandaloneMediaOperations::ExportFailure::Changed:
                        message = LOC_RAW("Content changed during export");
                        break;
                    case StandaloneMediaOperations::ExportFailure::LoadedMedia:
                        message = LOC_RAW("The destination is used by project media");
                        break;
                    case StandaloneMediaOperations::ExportFailure::FileIdentity:
                        message = LOC_RAW("Could not check the destination file");
                        break;
                    case StandaloneMediaOperations::ExportFailure::DestinationUnavailable:
                        message = LOC_RAW("The export destination is unavailable");
                        break;
                    case StandaloneMediaOperations::ExportFailure::TargetExists:
                        message = LOC(kOverwriteExistingFile);
                        break;
                    case StandaloneMediaOperations::ExportFailure::WriteFailed:
                        message = LOC_RAW("Audio export failed");
                        break;
                    case StandaloneMediaOperations::ExportFailure::ContentUnavailable:
                        message = LOC_RAW("Audio content is unavailable");
                        break;
                    case StandaloneMediaOperations::ExportFailure::None:
                        message = LOC_RAW("Audio export failed");
                        break;
                }
            }
            finishPendingExport(false, message);
            return;
        }
        case StandaloneMediaOperations::ExportOperationState::Cancelled:
            finishPendingExport(false, LOC_RAW("Audio export cancelled"));
            return;
    }
}

void OpenTuneAudioProcessorEditor::finishPendingExport(bool succeeded, const juce::String& error)
{
    if (!pendingExport_)
        return;
    const auto& operation = *pendingExport_->operation;
    const auto file = operation.destination();
    const auto& target = operation.plan().target;
    const bool trackExport = target.kind == StandaloneMediaOperations::ExportKind::Track;
    juce::String message;
    if (succeeded) {
        if (trackExport) {
            const auto& wav = operation.wavInfo();
            const auto track = Loc::format(LOC(kTrackTarget), juce::String(target.trackId + 1));
            message = Loc::format(LOC_RAW("{0} exported from project start. Duration {1} seconds. Saved to {2}"),
                                  track, juce::String(wav.frameCount / wav.sampleRateHz, 3), file.getFullPathName());
        } else {
            message = pendingExport_->targetName + LOC_RAW(" has been exported to: ") + file.getFullPathName();
        }
    } else {
        message = file == juce::File()
            ? error
            : LOC_RAW("Could not export audio to ") + file.getFullPathName() + LOC_RAW("\nReason: ") + error;
    }
    pendingExport_.reset();

    const auto title = succeeded ? LOC_RAW("Export Complete") : LOC(kExportFailed);
    if (!trackExport) {
        ConfirmDialogContent::showMessage(&contentRoot_, title, message);
        return;
    }
    juce::Component* focused = juce::Component::getCurrentlyFocusedComponent();
    if (!focused || !isParentOf(focused))
        focused = isWorkspaceView_ ? static_cast<juce::Component*>(&arrangementView_) : &pianoRoll_;
    const juce::Component::SafePointer<juce::Component> returnTo(focused);
    const auto restoreFocus = [returnTo] {
        juce::MessageManager::callAsync([returnTo] {
            if (returnTo && returnTo->isShowing() && returnTo->isEnabled()
                && !returnTo->isCurrentlyBlockedByAnotherModalComponent())
                returnTo->grabKeyboardFocus();
        });
    };
    ConfirmDialogContent::launch(new ConfirmDialogContent(title, message,
        {{LOC(kOK), restoreFocus, true}}, restoreFocus), &contentRoot_);
}

void OpenTuneAudioProcessorEditor::saveProjectRequested()
{
    if (!projectSession_.hasProjectPath()) {
        saveProjectAsRequested();
        return;
    }
    saveProject(juce::File());
}

void OpenTuneAudioProcessorEditor::openProjectRequested()
{
    if (externalEditActive_)
        return;
    if (rejectProjectOperationIfBusy())
        return;

    parameterPanel_.commitPendingEdits();

    if (!projectSession_.isDirty()) {
        launchOpenProjectChooser();
        return;
    }

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);
    ConfirmDialogContent::launch(
        new ConfirmDialogContent(
            LOC_RAW("Current project has unsaved changes"),
            LOC_RAW("Save changes to the current project before opening another?"),
            {               { LOC_RAW("Save"), [safeThis] {
                    if (safeThis == nullptr) return;
                    if (!safeThis->projectSession_.hasProjectPath()) {
                        safeThis->saveProjectAsThenOpenProject();
                        return;
                    }
                    safeThis->saveProject(juce::File(), true);
                }, true },
              { LOC_RAW("Do Not Save"), [safeThis] {
                    if (safeThis == nullptr) return;
                    safeThis->launchOpenProjectChooser(true);
                }, false },
              { LOC(kCancel), nullptr, false } }),
        &contentRoot_);
}

void OpenTuneAudioProcessorEditor::launchOpenProjectChooser(bool discardUnsaved)
{
    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);

    // 工程依赖同级 *_Media 目录，单独复制 .otproj 没有意义，因此不复制外部工程文件。
    PlatformFileDialogs::chooseFilesToOpen(
        LOC(kOpenProject), juce::File(), "*.otproj", false, false, &contentRoot_,
        [safeThis, discardUnsaved](const juce::Array<juce::File>& files) {
            if (safeThis == nullptr) return;
            safeThis->openProjectFile(files.getFirst(), discardUnsaved);
        });
}

void OpenTuneAudioProcessorEditor::saveProjectAsThenOpenProject()
{
    if (rejectProjectOperationIfBusy())
        return;

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);

    PlatformFileDialogs::chooseSaveTarget(
        LOC(kSaveProject), juce::File(), ".otproj", "Projects",
        [safeThis](const juce::File& file) {
        if (safeThis == nullptr) return;

        if (file.existsAsFile()) {
            ConfirmDialogContent::launch(
                new ConfirmDialogContent(
                    LOC(kOverwriteExistingProject),
                    LOC(kOverwriteExistingProjectMessage),
                    { { LOC_RAW("Overwrite"), [safeThis, file] {
                            if (safeThis == nullptr) return;
                            safeThis->saveProject(file, true);
                        }, true },
                      { LOC(kCancel), nullptr, false } }),
                &safeThis->contentRoot_);
            return;
        }

        safeThis->saveProject(file, true);
    });
}

void OpenTuneAudioProcessorEditor::preferencesRequested()
{
    showPreferencesDialog();
}

void OpenTuneAudioProcessorEditor::showPreferencesDialog()
{
    if (preferencesDialog_ != nullptr)
        return;

    auto* holder = juce::StandalonePluginHolder::getInstance();
    auto onF0ModelChangeFailed = [this](const juce::String& reason) {
        ConfirmDialogContent::showDiagnostic(
            &contentRoot_, LOC_RAW("OriginalF0 model initialization failed"), reason,
            AppLogger::makeDiagnosticText("OriginalF0 model initialization", reason));
    };
    auto pages = StandalonePreferencePages::createAudioPages(
        holder != nullptr ? &holder->deviceManager : nullptr,
        appPreferences_,
        processorRef_.getProcessingPreferenceRuntimeOperations(),
        [this] { syncSharedAppPreferences(); },
        std::move(onF0ModelChangeFailed),
        [safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this)] {
            if (safeThis != nullptr)
                safeThis->onboardingRequested();
        });

    auto sharedPages = SharedPreferencePages::create(
        appPreferences_, [this] { syncSharedAppPreferences(); }, false);
    pages.insert(pages.end(),
                 std::make_move_iterator(sharedPages.begin()),
                 std::make_move_iterator(sharedPages.end()));

    auto standalonePages = StandalonePreferencePages::createStandaloneOnlyPages(appPreferences_, [this] {
        syncSharedAppPreferences();
    });
    pages.insert(pages.end(),
                 std::make_move_iterator(standalonePages.begin()),
                 std::make_move_iterator(standalonePages.end()));

    auto* dialogContent = new TabbedPreferencesDialog(std::move(pages));

    // 根据当前屏幕可用区域计算对话框尺寸，适配不同显示器和分辨率
    const auto usable = getParentMonitorArea();
    const int maxW = juce::jmin(640, usable.getWidth() - 48);
    const int maxH = juce::jmin(560, usable.getHeight() - 48);
    dialogContent->setSize(juce::jmax(480, maxW), juce::jmax(480, maxH));

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(dialogContent);
    options.dialogTitle = LOC(kPreferences);
    options.dialogBackgroundColour = UIColors::backgroundDark;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = false;
    options.resizable = true;
    options.useBottomRightCornerResizer = true;
    // 独立弹窗以 transformed content root 为锚点（与 VST3 版一致，§7.4）。
    options.componentToCentreAround = &contentRoot_;
    preferencesDialog_.reset(options.create());

    const auto safeEditor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
    const auto safeDialog = juce::Component::SafePointer<juce::DialogWindow>(preferencesDialog_.get());
    preferencesDialog_->enterModalState(
        true,
        juce::ModalCallbackFunction::create([safeEditor, safeDialog](int) {
            if (safeEditor != nullptr
                && safeDialog != nullptr
                && safeEditor->preferencesDialog_.get() == safeDialog.getComponent())
                safeEditor->preferencesDialog_.reset();
        }),
        false);
}

namespace {

// 帮助菜单按界面语言打开随包发布的对应手册；缺少对应文件时回退到中文版。
juce::String userGuideFileNameFor(Language language)
{
    switch (language)
    {
        case Language::English:  return "UserGuide_en.html";
        case Language::Japanese: return "UserGuide_ja.html";
        case Language::Russian:  return "UserGuide_ru.html";
        case Language::Spanish:  return "UserGuide_es.html";
        default:                 return "UserGuide.html";
    }
}

} // namespace

void OpenTuneAudioProcessorEditor::helpRequested()
{
    auto exeFile = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    auto exeDir = exeFile.getParentDirectory();
#if JUCE_MAC
    // macOS: docs are in Contents/Resources/docs/ (executable is in Contents/MacOS/)
    const auto docsDir = exeDir.getParentDirectory().getChildFile("Resources").getChildFile("docs");
#else
    // Windows: docs are alongside the executable
    const auto docsDir = exeDir.getChildFile("docs");
#endif

    auto helpFile = docsDir.getChildFile(
        userGuideFileNameFor(LocalizationManager::getInstance().resolveLanguage()));
    if (!helpFile.exists())
        helpFile = docsDir.getChildFile("UserGuide.html");

    if (helpFile.exists())
    {
        helpFile.startAsProcess();
    }
    else
    {
        ConfirmDialogContent::showMessage(
            &contentRoot_,
            LOC(kClose),
            Loc::format(LOC(kHelpFileNotFound), helpFile.getFullPathName())
        );
    }
}

void OpenTuneAudioProcessorEditor::aboutRequested()
{
    AboutDialogContent::show(&contentRoot_);
}

void OpenTuneAudioProcessorEditor::showWaveformToggled(bool shouldShow)
{
    pianoRoll_.setShowWaveform(shouldShow);
}

void OpenTuneAudioProcessorEditor::showPianoKeyboardToggled(bool shouldShow)
{
    appPreferences_.setShowPianoKeyboard(shouldShow);
    syncSharedAppPreferences();
}

void OpenTuneAudioProcessorEditor::scaleAssistToggled(bool enabled)
{
    appPreferences_.setScaleAssistEnabled(enabled);
    syncSharedAppPreferences();
}

void OpenTuneAudioProcessorEditor::noteNameModeChanged(NoteNameMode noteNameMode)
{
    if (appPreferences_.getState().shared.pianoRollVisualPreferences.noteNameMode != noteNameMode) {
        appPreferences_.setNoteNameMode(noteNameMode);
    }

    syncSharedAppPreferences();
    menuBar_.repaint();
}

void OpenTuneAudioProcessorEditor::showUnvoicedFramesToggled(bool shouldShow)
{
    if (appPreferences_.getState().shared.pianoRollVisualPreferences.showUnvoicedFrames != shouldShow) {
        appPreferences_.setShowUnvoicedFrames(shouldShow);
    }

    syncSharedAppPreferences();
    menuBar_.repaint();
}

void OpenTuneAudioProcessorEditor::themeChanged(ThemeId themeId)
{
    if (appPreferences_.getState().shared.theme != themeId) {
        appPreferences_.setTheme(themeId);
    }

    applyThemeToEditor(themeId);
}

void OpenTuneAudioProcessorEditor::applyThemeToEditor(ThemeId themeId)
{
    
    appliedThemeId_ = themeId;
    UIColors::applyTheme(themeId);

    if (themeId == ThemeId::Aurora)
    {
        setLookAndFeel(&auroraLookAndFeel_);
    }
    else
    {
        setLookAndFeel(&openTuneLookAndFeel_);
        openTuneLookAndFeel_.setColour(juce::TextButton::buttonColourId, UIColors::buttonNormal);
        openTuneLookAndFeel_.setColour(juce::TextButton::buttonOnColourId, UIColors::accent);
        openTuneLookAndFeel_.setColour(juce::TextButton::textColourOffId, UIColors::textPrimary);
        openTuneLookAndFeel_.setColour(juce::TextButton::textColourOnId, UIColors::textPrimary);
    }

    // Install process-wide default so independent DialogWindow title bars and
    // ordinary JUCE controls use the project theme.
    AuroraLookAndFeel::installAsDefault();

    getLookAndFeel().setColour(juce::ResizableWindow::backgroundColourId, UIColors::backgroundDark);

    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
    {
        window->setColour(juce::DocumentWindow::backgroundColourId, UIColors::backgroundMedium);
        window->repaint();
    }

    topBar_.applyTheme();
    topBar_.setSidePanelsVisible(isTrackPanelVisible_, isParameterPanelVisible_);
    trackPanel_.applyTheme();
    parameterPanel_.applyTheme();

// Sync playhead color to high-performance playhead overlay
    pianoRoll_.setPlayheadColour(UIColors::playhead);
    arrangementView_.setPlayheadColour(UIColors::playhead);

    sendLookAndFeelChange();
    pianoRoll_.requestThemeRedraw();
    arrangementView_.requestThemeRedraw();
    overviewStrip_.repaint();
    repaint();
}

void OpenTuneAudioProcessorEditor::mouseTrailThemeChanged(MouseTrailConfig::TrailTheme theme)
{
    if (appPreferences_.getState().standalone.mouseTrailTheme != theme) {
        appPreferences_.setMouseTrailTheme(theme);
    }

    syncSharedAppPreferences();
    menuBar_.repaint();
    rippleOverlay_.repaint();
}

void OpenTuneAudioProcessorEditor::cursorStyleChanged(CursorStyleId style)
{
    if (appPreferences_.getState().standalone.cursorStyle != style)
        appPreferences_.setCursorStyle(style);

    syncSharedAppPreferences();
    menuBar_.repaint();
    juce::Desktop::getInstance().getMainMouseSource().forceMouseCursorUpdate();
}

void OpenTuneAudioProcessorEditor::trackColorModeChanged(TrackColorMode mode)
{
    appPreferences_.setTrackColorMode(mode);
    trackPanel_.setTrackColorMode(mode);
    menuBar_.setTrackColorMode(mode);
}

UndoAction* OpenTuneAudioProcessorEditor::performUndoRedoAction(
    bool isUndo, const std::function<bool(UndoAction*)>& validateTop)
{
    parameterPanel_.commitPendingEdits();
    auto& undoManager = processorRef_.getUndoManager();
    auto* top = isUndo ? undoManager.peekUndo() : undoManager.peekRedo();
    if (validateTop && !validateTop(top))
        return nullptr;
    if (top == nullptr)
        return nullptr;
    auto* action = isUndo
        ? undoManager.undo()
        : undoManager.redo();
    if (action == nullptr)
        return nullptr;

    afterUndoRedo();
    return action;
}

void OpenTuneAudioProcessorEditor::afterUndoRedo()
{
    menuBar_.menuItemsChanged();
    projectSession_.markDirty();
    syncActiveSelectionFromProcessor();
}

void OpenTuneAudioProcessorEditor::undoRequested()
{
    if (!pianoRoll_.handleDraftHistory(true)) performUndoRedoAction(true);
}

void OpenTuneAudioProcessorEditor::redoRequested()
{
    if (!pianoRoll_.handleDraftHistory(false)) performUndoRedoAction(false);
}

void OpenTuneAudioProcessorEditor::languageChanged(Language newLanguage)
{
    juce::ignoreUnused(newLanguage);
    
// Refresh menu bar - JUCE requires menuItemsChanged() to rebuild menu
    menuBar_.menuItemsChanged();
    menuBar_.repaint();
    
// Refresh top toolbar
    transportBar_.refreshLocalizedText();
    topBar_.refreshLocalizedText();
    arrangementView_.refreshLocalizedText();
    trackPanel_.refreshAccessibilityLabels();
    pianoRoll_.refreshLocalizedText();
    if (auto* arrangement = processorRef_.getStandaloneArrangement())
        arrangement->setLanguage(newLanguage);
    
// Refresh parameter panel
    parameterPanel_.refreshLocalizedText();
    
// Refresh entire UI
    repaint();
    if (onboardingOverlay_ != nullptr)
        onboardingOverlay_->refreshLanguage();
}

void OpenTuneAudioProcessorEditor::onboardingRequested()
{
    if (onboardingOverlay_ == nullptr || onboardingOverlay_->isActive())
        return;

    onboardingPreviousWorkspaceView_ = isWorkspaceView_;
    onboardingPreviousParameterPanelVisible_ = isParameterPanelVisible_;
    onboardingOverlay_->start();
}

bool OpenTuneAudioProcessorEditor::dismissOnboarding()
{
    if (onboardingOverlay_ != nullptr && onboardingOverlay_->isActive())
        onboardingOverlay_->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    if (onboardingOverlay_ != nullptr && onboardingOverlay_->isActive())
        return false;
    if (!appPreferences_.getState().shared.onboardingShown)
        appPreferences_.setOnboardingShown(true);
    return true;
}

void OpenTuneAudioProcessorEditor::maybeStartOnboarding()
{
    if (onboardingOverlay_ == nullptr || onboardingOverlay_->isActive())
        return;

    if (appPreferences_.getState().shared.onboardingShown)
        return;

    if (!isShowing() || getPeer() == nullptr || getWidth() <= 0 || getHeight() <= 0)
        return;

    if (juce::Component::getNumCurrentlyModalComponents() > 0)
    {
        // 有模态组件时挂监听，等它关闭后再尝试触发引导
        if (onboardingModalWatcher_ != nullptr)
            onboardingModalWatcher_->watchCurrentModal();
        return;
    }

    if (onboardingModalWatcher_ != nullptr)
        onboardingModalWatcher_->detach();

    if (projectOperationBusy_ || isImportInProgress_ || processorRef_.isExportBusy()
        || originalF0OverlayLatched_ || externalEditActive_)
        return;

    onboardingRequested();
}

// ============================================================================
// TransportBarComponent::Listener Implementation
// ============================================================================

void OpenTuneAudioProcessorEditor::applyTransportPlay(std::optional<double> startPosition)
{
    processorRef_.getNoteAudition().stop();
    if (!processorRef_.isPlaying())
        processorRef_.play(startPosition);
    processorRef_.recordControlCall(OpenTuneAudioProcessor::DiagnosticControlCall::Play);
    transportBar_.setPlaying(processorRef_.isPlaying());
}

void OpenTuneAudioProcessorEditor::applyTransportPause()
{
    processorRef_.pause();
    processorRef_.recordControlCall(OpenTuneAudioProcessor::DiagnosticControlCall::Pause);
    transportBar_.setPlaying(processorRef_.isPlaying());
}

void OpenTuneAudioProcessorEditor::applyTransportStop()
{
    processorRef_.getNoteAudition().stop();
    processorRef_.stopNotePitchAudition();
    processorRef_.stop();
    processorRef_.recordControlCall(OpenTuneAudioProcessor::DiagnosticControlCall::Stop);
    transportBar_.setPlaying(processorRef_.isPlaying());
}

void OpenTuneAudioProcessorEditor::applyTransportSeek(double timeSeconds, bool keyboardJump)
{
    processorRef_.setPosition(timeSeconds);
    processorRef_.recordControlCall(OpenTuneAudioProcessor::DiagnosticControlCall::Seek);
    if (!appPreferences_.getAccessibilityModeEnabled() || externalEditActive_ || projectOperationBusy_)
        return;

    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int track = arrangement->getActiveTrackId();
    const auto placement = arrangement->nearestPlacementForSeek(track, timeSeconds);
    if (placement == 0) {
        if (keyboardJump)
            a11y::announce(*this, Loc::format(LOC_RAW("Playhead {0}"), TimelineNavigation::formatTime(timeSeconds))
                                   + ", " + describeTrack(track));
        return;
    }
    if (keyboardJump && isWorkspaceView_) {
        if (!openClipFromMenu({track, placement, arrangement->getTrackIdentity(track)}))
            return;
    } else if (arrangement->getSelectedPlacementId(track) != placement || !pianoRoll_.editedContentKey().isValid()) {
        arrangementView_.selectSinglePlacement(track, placement);
    }
    if (keyboardJump && !pianoRoll_.hasKeyboardFocus(true))
        pianoRoll_.grabKeyboardFocus();
    pianoRoll_.focusNoteAtPlayhead(timeSeconds, keyboardJump);
}

void OpenTuneAudioProcessorEditor::jumpForKeyboard(double seconds)
{
    enableKeyboardTuning();
    const double end = processorRef_.getStandaloneArrangement()->getProjectEndSeconds();
    applyTransportSeek(juce::jlimit(0.0, end, seconds), true);
}

void OpenTuneAudioProcessorEditor::showGoToTimeDialog()
{
    const auto title = LOC_RAW("Go to time...");
    const auto label = LOC_RAW("Time in seconds or minutes:seconds");
    auto* dialog = new juce::AlertWindow(title, {}, juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("time", TimelineNavigation::formatTime(processorRef_.getPosition()), label);
    dialog->addButton(LOC(kOK), 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(LOC(kCancel), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto* field = dialog->getTextEditor("time");
    field->setTitle(label);
    field->onTextChange = [dialog, field] {
        dialog->getButton(0)->setEnabled(TimelineNavigation::parseTime(field->getText()).has_value());
    };
    field->onReturnKey = [dialog] {
        if (dialog->getButton(0)->isEnabled())
            dialog->exitModalState(1);
        else
            a11y::announce(*dialog, LOC_RAW("Enter seconds or minutes:seconds, for example 1:20."));
    };
    field->onEscapeKey = [dialog] { dialog->exitModalState(0); };
    const auto safeEditor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([dialog, safeEditor](int result) {
        if (safeEditor != nullptr && !safeEditor->projectOperationBusy_) {
            safeEditor->restoreKeyboardEditingFocus();
            if (result != 1) return;
            if (const auto time = TimelineNavigation::parseTime(dialog->getTextEditorContents("time")))
                safeEditor->jumpForKeyboard(*time);
        }
    }), true);
    field->grabKeyboardFocus();
    field->selectAll();
}

void OpenTuneAudioProcessorEditor::restoreKeyboardEditingFocus()
{
    auto& target = isWorkspaceView_ ? static_cast<juce::Component&>(arrangementView_)
                                    : static_cast<juce::Component&>(pianoRoll_);
    if (!target.isShowing()) return;
    target.grabKeyboardFocus();
    if (appPreferences_.getAccessibilityModeEnabled())
        if (auto* handler = target.getAccessibilityHandler())
            handler->grabFocus();
}

void OpenTuneAudioProcessorEditor::showKeyboardPitchEdit(KeyboardPitchEdit edit)
{
    if ((isWorkspaceView_ || !pianoRoll_.editedContentKey().isValid()) && !openNotesForKeyboard(false))
        return;
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int track = arrangement->getActiveTrackId();
    const auto trackIdentity = arrangement->getTrackIdentity(track);
    StandaloneArrangement::Placement clip;
    if (!arrangement->getPlacementById(track, arrangement->getSelectedPlacementId(track), clip))
        return;
    const auto snapshot = processorRef_.getContentSnapshot(clip.contentKey);
    if (!snapshot || !snapshot->hasUsableOriginalF0()) {
        a11y::announce(*this, pianoRoll_.describeEditingNote());
        return;
    }
    const bool dyne = pianoRoll_.isOpenDyne();
    const bool anchors = edit == KeyboardPitchEdit::AnchorLine;
    const bool single = edit == KeyboardPitchEdit::SingleAnchor;
    const bool hasPitch = edit != KeyboardPitchEdit::ClearCorrection;
    const double clipEnd = clip.timelineEndSeconds();
    double start = processorRef_.getPosition();
    if (start < clip.timelineStartSeconds || start >= clipEnd)
        start = clip.timelineStartSeconds;
    auto* dialog = new juce::AlertWindow(LOC_RAW(KeyboardTuningCommands::keyboardPitchEditName(edit)),
        LOC_RAW("Use project time in seconds or minutes:seconds."),
        juce::MessageBoxIconType::NoIcon, this);
    const auto addField = [dialog](const juce::String& id, const juce::String& value, const juce::String& label) {
        dialog->addTextEditor(id, value, label);
        auto* field = dialog->getTextEditor(id);
        field->setTitle(label);
        field->onEscapeKey = [dialog] { dialog->exitModalState(0); };
    };
    addField("start", juce::String(start, 6), single ? LOC_RAW("Anchor time") : LOC_RAW("Range start"));
    if (!single)
        addField("end", juce::String(std::min(clipEnd, start + 0.25), 6), LOC_RAW("Range end"));
    if (hasPitch)
        addField("pitch", "A4", LOC_RAW("Pitch or first anchor pitch, for example A4"));
    if (anchors)
        addField("lastPitch", "A4", LOC_RAW("Last anchor pitch"));
    dialog->addButton(LOC(kOK), 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(LOC(kCancel), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    if (edit != KeyboardPitchEdit::AddNote)
        dialog->addButton(LOC_RAW("Listen before applying"), 2);

    const auto editor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
    const auto run = [editor, dialog, edit, hasPitch, anchors, single, trackIdentity, clip, snapshot, dyne](bool preview) {
        if (editor == nullptr || editor->projectOperationBusy_)
            return false;
        const auto fail = [&](const juce::String& message) {
            a11y::announce(*dialog, message);
            return false;
        };
        const auto first = TimelineNavigation::parseTime(dialog->getTextEditorContents("start"));
        const auto last = single ? first : TimelineNavigation::parseTime(dialog->getTextEditorContents("end"));
        if (!first || !last)
            return fail(LOC_RAW("Enter valid start and end times"));
        const auto pitch = hasPitch ? parseKeyboardPitch(dialog->getTextEditorContents("pitch")) : std::optional<float>{0.0f};
        const auto lastPitch = anchors ? parseKeyboardPitch(dialog->getTextEditorContents("lastPitch")) : pitch;
        if (!pitch || !lastPitch)
            return fail(LOC_RAW("Enter a pitch such as A4 or MIDI number 69"));
        const auto* arrangement = editor->processorRef_.getStandaloneArrangement();
        const int currentTrack = arrangement->getActiveTrackId();
        StandaloneArrangement::Placement current;
        const auto snap = editor->processorRef_.getContentSnapshot(clip.contentKey);
        if (arrangement->getTrackIdentity(currentTrack) != trackIdentity
            || arrangement->getSelectedPlacementId(currentTrack) != clip.placementId
            || !arrangement->getPlacementById(currentTrack, clip.placementId, current)
            || current.contentKey != clip.contentKey || current.clipInSeconds != clip.clipInSeconds
            || current.timelineStartSeconds != clip.timelineStartSeconds || current.durationSeconds != clip.durationSeconds
            || !snap || snap->audioBuffer != snapshot->audioBuffer || snap->notesRevision != snapshot->notesRevision
            || snap->pitchRevision != snapshot->pitchRevision || snap->timeGridRevision != snapshot->timeGridRevision
            || editor->pianoRoll_.isOpenDyne() != dyne)
            return fail(LOC_RAW("The vocal clip has changed. Reopen this dialog."));
        const auto feedback = editor->pianoRoll_.editPitchByTime(edit, *first, *last, *pitch, *lastPitch, preview);
        return feedback.isEmpty() || fail(feedback);
    };
    const auto apply = [dialog, run] {
        if (run(false)) dialog->exitModalState(1);
    };
    dialog->getButton(0)->onClick = apply;
    for (const char* fieldName : {"start", "end", "pitch", "lastPitch"})
        if (auto* field = dialog->getTextEditor(fieldName))
            field->onReturnKey = apply;
    if (edit != KeyboardPitchEdit::AddNote)
        dialog->getButton(2)->onClick = [run] { run(true); };
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([editor, edit](int result) {
        if (editor == nullptr) return;
        editor->processorRef_.stopNotePitchAudition();
        editor->restoreKeyboardEditingFocus();
        if (result != 1) return;
        const char* message = edit == KeyboardPitchEdit::AddNote ? "Note added"
            : edit != KeyboardPitchEdit::ClearCorrection ? "Pitch anchors applied"
                                                   : "Pitch correction removed from the selected range";
        a11y::announce(*editor, LOC_RAW(message));
    }), true);
    auto* field = dialog->getTextEditor("start");
    field->grabKeyboardFocus();
    field->selectAll();
}

void OpenTuneAudioProcessorEditor::applyTransportPlayFromLastStart()
{
    processorRef_.setPosition(processorRef_.getPlayStartPosition());
    if (!processorRef_.isPlaying())
        processorRef_.play();
    processorRef_.recordControlCall(OpenTuneAudioProcessor::DiagnosticControlCall::Play);
    transportBar_.setPlaying(processorRef_.isPlaying());
}

void OpenTuneAudioProcessorEditor::applyTransportPauseAtLastStart()
{
    if (processorRef_.isPlaying())
        processorRef_.pauseAtPosition(processorRef_.getPlayStartPosition());
    processorRef_.recordControlCall(OpenTuneAudioProcessor::DiagnosticControlCall::Pause);
    transportBar_.setPlaying(processorRef_.isPlaying());
}

void OpenTuneAudioProcessorEditor::applyLoopEnabled(bool enabled)
{
    if (processorRef_.isLoopEnabled() != enabled)
        processorRef_.setLoopEnabled(enabled);
    transportBar_.setLoopEnabled(processorRef_.isLoopEnabled());
}

void OpenTuneAudioProcessorEditor::applyBpm(double bpm)
{
    const double before = processorRef_.getBpm();
    processorRef_.setBpm(bpm);
    const double canonical = processorRef_.getBpm();
    lastSyncedBpm_ = canonical;
    transportBar_.setBpm(canonical);
    pianoRoll_.setBpm(canonical);
    if (canonical != before)
        projectSession_.markDirty();
}

void OpenTuneAudioProcessorEditor::applyTimeSignature(int numerator, int denominator)
{
    const int numeratorBefore = processorRef_.getTimeSigNumerator();
    const int denominatorBefore = processorRef_.getTimeSigDenominator();
    processorRef_.setTimeSignature(numerator, denominator);
    const int canonicalNumerator = processorRef_.getTimeSigNumerator();
    const int canonicalDenominator = processorRef_.getTimeSigDenominator();
    lastSyncedTimeSigNum_ = canonicalNumerator;
    lastSyncedTimeSigDenom_ = canonicalDenominator;
    transportBar_.setTimeSignature(canonicalNumerator, canonicalDenominator);
    pianoRoll_.setTimeSignature(canonicalNumerator, canonicalDenominator);
    if (canonicalNumerator != numeratorBefore || canonicalDenominator != denominatorBefore)
        projectSession_.markDirty();
}

void OpenTuneAudioProcessorEditor::playRequested()
{
    if (pianoRoll_.currentDraft()) { pianoRoll_.toggleDraftMix(); return; }
    if (!isWorkspaceView_ && !processorRef_.isPlaying() && appPreferences_.getAccessibilityModeEnabled())
        applyTransportPlay(pianoRoll_.prepareKeyboardPlayback());
    else
        applyTransportPlay();
}

void OpenTuneAudioProcessorEditor::pauseRequested()
{
    applyTransportPause();
}

void OpenTuneAudioProcessorEditor::stopRequested()
{
    applyTransportStop();
}

void OpenTuneAudioProcessorEditor::loopToggled(bool enabled)
{
    applyLoopEnabled(enabled);
}

void OpenTuneAudioProcessorEditor::bpmChanged(double newBpm)
{
    applyBpm(newBpm);
}

void OpenTuneAudioProcessorEditor::timeSignatureChanged(int numerator, int denominator)
{
    applyTimeSignature(numerator, denominator);
}

void OpenTuneAudioProcessorEditor::scaleChanged(int rootNote, int scaleType)
{
    if (suppressScaleChangedCallback_) {
        return;
    }

    const int activeTrack = getStandaloneActiveTrack(processorRef_);
    const int activePlacementIndex = getStandaloneSelectedPlacementIndex(processorRef_, activeTrack);
    const ContentKey activeContentKey = getStandaloneContentKey(processorRef_, activeTrack, activePlacementIndex);

    const int newRoot = juce::jlimit(0, 11, rootNote);
    const int newScaleType = juce::jlimit(1, 8, scaleType);

    const DetectedKey oldResolved = resolveScaleForPlacementContent(activeTrack, activePlacementIndex, nullptr);
    const int oldRootNote = static_cast<int>(oldResolved.root);
    const int oldScaleType = OpenTune::scaleToUiScaleType(oldResolved.scale);

    // 已落写的 Manual 且 root/scale 未变：仅回显 UI，不重复写入。
    // 当前为 Automatic/Unset 时用户再次选择相同值 = 显式手动确认，必须走落写路径。
    if (oldRootNote == newRoot && oldScaleType == newScaleType && oldResolved.origin == Origin::Manual) {
        applyScaleToUi(newRoot, newScaleType);
        return;
    }

    const DetectedKey newKey = OpenTune::makeDetectedKeyFromUi(newRoot, newScaleType);

    if (activeContentKey.isValid()) {
        processorRef_.getContentCommands()->setDetectedKey(activeContentKey, newKey);
    }
    applyScaleToUi(newRoot, newScaleType);

    DBG("ScaleSyncTrace: source=manual trackId=" + juce::String(activeTrack)
        + " placementIndex=" + juce::String(activePlacementIndex)
        + " contentKey.objectId=" + juce::String(static_cast<juce::int64>(activeContentKey.objectId))
        + " root=" + juce::String(newRoot)
        + " scale=" + juce::String(newScaleType));

}

void OpenTuneAudioProcessorEditor::timelineDisplayModeChanged(TimelineDisplayMode mode)
{
    timelineDisplayMode_ = mode;
    appPreferences_.setTimelineDisplayMode(mode);
    transportBar_.setTimelineDisplayMode(mode);
    pianoRoll_.setTimelineDisplayMode(mode);
    arrangementView_.setTimelineDisplayMode(mode);
}

void OpenTuneAudioProcessorEditor::viewToggled(bool workspaceView)
{
    if (externalEditActive_)
        workspaceView = false;
    transportBar_.setWorkspaceView(workspaceView);
    // Capture the timeline camera from the outgoing view before toggling visibility.
    const TimelineViewportCamera camera = isWorkspaceView_
        ? arrangementView_.timelineCamera()
        : pianoRoll_.timelineCamera();

    // 进入 PianoRoll 前先结算一次 heartbeat：隐藏状态下也能在 preserve 判定前
    // 收束 Failed/Ready-无目标 的 pending F0 初始视图请求。
    if (!workspaceView)
        pianoRoll_.onHeartbeatTick();

    // F0 Ready 初始视图定位优先于编排相机转移：pending 请求在 setVisible →
    // visibilityChanged → tryConsumeInitialF0View 中消费并定位到 F0 首帧（经当前投影
    // 映射到位移后的时间轴位置）。若此时存在未消费请求，跳过编排相机覆盖，保留
    // F0 定位结果；否则维持"切换保持时间轴位置"行为。
    const bool preserveInitialF0View = !workspaceView && pianoRoll_.hasPendingInitialF0View();

    isWorkspaceView_ = workspaceView;
    parameterPanel_.showNoteControls(!workspaceView && appPreferences_.getAccessibilityModeEnabled());
    arrangementView_.setVisible(isWorkspaceView_);
    pianoRoll_.setVisible(!isWorkspaceView_);
    overviewStrip_.setVisible(!isWorkspaceView_);

    // Explicitly grab focus for the active view to ensure keyboard shortcuts work immediately
    if (isWorkspaceView_) {
        arrangementView_.grabKeyboardFocus();
    } else {
        pianoRoll_.grabKeyboardFocus();
    }

    // Push the captured camera into the incoming view so the timeline viewport survives the switch.
    // activateTimelineCamera rebuilds coverage, repositions the tile canvas, and repaints.
    // The now-hidden view is left untouched, so playback never replays camera into it.
    if (isWorkspaceView_)
        arrangementView_.activateTimelineCamera(camera);
    else if (!preserveInitialF0View)
        pianoRoll_.activateTimelineCamera(camera);

    resized();
    repaint();

    if (demoTourStep_ != DemoTourStep::None)
        updateDemoTour();
}

bool OpenTuneAudioProcessorEditor::setWorkspaceFromCommand(bool arrangement)
{
    if (isWorkspaceView_ == arrangement)
        return true;
    viewToggled(arrangement);
    return isWorkspaceView_ == arrangement;
}

void OpenTuneAudioProcessorEditor::overviewNavigateRequested(double visibleStartSeconds,
                                                             double pixelsPerSecond)
{
    pianoRoll_.navigateFromOverview({
        TimelineViewportRequest::Kind::Manual,
        TimelineViewportRequest::ViewKind::PianoRoll,
        visibleStartSeconds,
        0.0,  // Manual 分支不使用 currentVisibleStartSeconds
        0.0,
        pianoRoll_.timelinePolicyViewportWidth(),
        pixelsPerSecond
    });
}

// ============================================================================
// TrackPanelComponent::Listener Implementation
// ============================================================================

void OpenTuneAudioProcessorEditor::trackSelected(int trackId)
{
    const int placementIndex = getStandaloneSelectedPlacementIndex(processorRef_, trackId);
    const uint64_t placementId = (placementIndex >= 0) ? processorRef_.getPlacementId(trackId, placementIndex) : 0;
    applyPlacementSelectionContext(trackId, placementId);
}

void OpenTuneAudioProcessorEditor::trackMuteToggled(int trackId, bool muted)
{
    setTrackMix(trackId, muted, std::nullopt, std::nullopt, std::nullopt);
}

void OpenTuneAudioProcessorEditor::trackSoloToggled(int trackId, bool solo)
{
    setTrackMix(trackId, std::nullopt, solo, std::nullopt, std::nullopt);
}

void OpenTuneAudioProcessorEditor::trackVolumeChanged(int trackId, float volume)
{
    setTrackMix(trackId, std::nullopt, std::nullopt, volume, std::nullopt);
}

bool OpenTuneAudioProcessorEditor::setTrackMix(int trackId, std::optional<bool> muted, std::optional<bool> solo,
                                                std::optional<double> volumeLinear,
                                                std::optional<std::uint32_t> colourRgb)
{
    auto* arrangement = processorRef_.getStandaloneArrangement();
    if (arrangement == nullptr || trackId < 0 || trackId >= arrangement->getNumTracks())
        return false;

    const bool mutedBefore = arrangement->isTrackMuted(trackId);
    const bool soloBefore = arrangement->isTrackSolo(trackId);
    const float volumeBefore = arrangement->getTrackVolume(trackId);
    const auto colourBefore = arrangement->getTrackColour(trackId);
    if (muted)
        arrangement->setTrackMuted(trackId, *muted);
    if (solo)
        arrangement->setTrackSolo(trackId, *solo);
    if (volumeLinear)
        arrangement->setTrackVolume(trackId, *volumeLinear);
    if (colourRgb)
        arrangement->setTrackColour(trackId, juce::Colour(static_cast<juce::uint8>(*colourRgb >> 16),
                                                            static_cast<juce::uint8>(*colourRgb >> 8),
                                                            static_cast<juce::uint8>(*colourRgb)));

    const bool changed = mutedBefore != arrangement->isTrackMuted(trackId)
                         || soloBefore != arrangement->isTrackSolo(trackId)
                         || volumeBefore != arrangement->getTrackVolume(trackId)
                         || colourBefore != arrangement->getTrackColour(trackId);
    lastTrackVolumes_[static_cast<size_t>(trackId)] = arrangement->getTrackVolume(trackId);
    if (changed) {
        projectSession_.markDirty();
        syncTrackMixToPanel();
    }
    return true;
}

void OpenTuneAudioProcessorEditor::syncTrackMixToPanel()
{
    auto* arrangement = processorRef_.getStandaloneArrangement();
    if (arrangement == nullptr)
        return;
    for (int trackId = 0; trackId < arrangement->getNumTracks(); ++trackId) {
        trackPanel_.setTrackMuted(trackId, arrangement->isTrackMuted(trackId));
        trackPanel_.setTrackSolo(trackId, arrangement->isTrackSolo(trackId));
        trackPanel_.setTrackVolume(trackId, arrangement->getTrackVolume(trackId));
        trackPanel_.setTrackColour(trackId, arrangement->getTrackColour(trackId));
        lastTrackVolumes_[static_cast<size_t>(trackId)] = arrangement->getTrackVolume(trackId);
    }
    const int activeTrack = arrangement->getActiveTrackId();
    if (activeTrack >= 0 && activeTrack < arrangement->getNumTracks())
        pianoRoll_.setTrackDisplayColour(arrangement->getTrackColour(activeTrack));
    arrangementView_.requestContentRedraw();
}

// Y-axis zoom sync: when TrackPanel or ArrangementView zooms via Ctrl+scrollwheel, sync the other component
void OpenTuneAudioProcessorEditor::trackHeightChanged(int newHeight)
{
// Update track height in processor
    const bool needsArrangementRebuild = processorRef_.getTrackHeight() != newHeight;
    processorRef_.setTrackHeight(newHeight);
    
// Sync TrackPanel if not triggered by it
    if (trackPanel_.getTrackHeight() != newHeight)
    {
        trackPanel_.setTrackHeight(newHeight);
    }
    
    // 鍒锋柊ArrangementView
    if (needsArrangementRebuild)
        arrangementView_.requestContentRedraw();

    if (demoTourStep_ != DemoTourStep::None)
        updateDemoTour();
}

void OpenTuneAudioProcessorEditor::visibleTrackCountChanged(int newCount)
{
    arrangementView_.setVisibleTrackCount(newCount);
    if (auto* arrangement = processorRef_.getStandaloneArrangement()) {
        const int previousCount = arrangement->getVisibleTrackCount();
        arrangement->setVisibleTrackCount(newCount);
        if (!applyingLoadedProjectUi_ && previousCount != arrangement->getVisibleTrackCount())
            projectSession_.markDirty();
    }
    syncTrackMixToPanel();
}

void OpenTuneAudioProcessorEditor::trackColorChangeRequested(int trackId)
{
    // The editor submits the selector's colour when the call-out modal finishes.
    struct ColourPickerContent : public juce::Component,
                                 private juce::ComponentListener
    {
        ColourPickerContent(OpenTuneAudioProcessorEditor& editor, juce::Colour current)
            : subscription_(*this)
        {
            subscription_.watch(editor);

            selector_ = std::make_unique<juce::ColourSelector>(
                juce::ColourSelector::showColourAtTop |
                juce::ColourSelector::showSliders |
                juce::ColourSelector::showColourspace);
            selector_->setCurrentColour(current);
            selector_->setSize(380, 300);
            addAndMakeVisible(selector_.get());
        }

        ~ColourPickerContent() override
        {
            subscription_.reset();
        }

        juce::ColourSelector* colourSelector() const { return selector_.get(); }

        void resized() override
        {
            if (selector_)
                selector_->setBounds(getLocalBounds());
        }

    private:
        void componentBeingDeleted(juce::Component& comp) override
        {
            if (!subscription_.resetIfWatching(comp))
                return;

            if (auto* callOutBox = findParentComponentOfClass<juce::CallOutBox>())
                callOutBox->dismiss();
        }

        std::unique_ptr<juce::ColourSelector> selector_;
        ComponentListenerSubscription subscription_;
    };

    juce::Colour current = getStandaloneTrackColour(processorRef_, trackId);
    auto* content = new ColourPickerContent(*this, current);
    content->setSize(380, 300);
    auto* selector = content->colourSelector();

    auto& picker = juce::CallOutBox::launchAsynchronously(
        std::unique_ptr<juce::Component>(content),
        contentRoot_.getScreenBounds(),
        nullptr);
    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeEditor(this);
    juce::Component::SafePointer<juce::CallOutBox> safePicker(&picker);
    juce::Component::SafePointer<juce::ColourSelector> safeSelector(selector);
    juce::ModalComponentManager::getInstance()->attachCallback(
        &picker,
        juce::ModalCallbackFunction::create([safeEditor, safePicker, safeSelector, trackId](int) {
            if (safeEditor != nullptr && safePicker != nullptr && safeSelector != nullptr)
                safeEditor->closeTrackColourPicker(safePicker.getComponent(), trackId,
                                                   safeSelector->getCurrentColour(), true);
        }));
}

void OpenTuneAudioProcessorEditor::closeTrackColourPicker(juce::CallOutBox* picker, int trackId,
                                                           juce::Colour selected, bool modalFinished)
{
    const auto existing = std::find(committedTrackColourPickers_.begin(), committedTrackColourPickers_.end(), picker);
    if (modalFinished && existing != committedTrackColourPickers_.end()) {
        committedTrackColourPickers_.erase(existing);
        return;
    }
    if (!modalFinished) {
        if (existing != committedTrackColourPickers_.end())
            return;
        committedTrackColourPickers_.push_back(picker);
    }

    setTrackMix(trackId, std::nullopt, std::nullopt, std::nullopt, selected.getARGB() & 0xffffffu);
    if (!modalFinished) {
        picker->exitModalState(0);
        picker->setVisible(false);
    }
}

ControlTrackCommandResult OpenTuneAudioProcessorEditor::addTrackSlots(int count)
{
    const int current = trackPanel_.getVisibleTrackCount();
    if (count < 1 || current + count > OpenTuneAudioProcessor::MAX_TRACKS)
        return ControlTrackCommandResult::TrackLimit;
    if (processorRef_.getStandaloneArrangement() == nullptr)
        return ControlTrackCommandResult::Failed;

    trackPanel_.setVisibleTrackCount(current + count);
    return ControlTrackCommandResult::Applied;
}

ControlTrackCommandResult OpenTuneAudioProcessorEditor::duplicateTrack(int trackId, bool shareContent)
{
    auto* arrangement = processorRef_.getStandaloneArrangement();
    if (arrangement == nullptr)
        return ControlTrackCommandResult::Failed;

    const int visibleCount = trackPanel_.getVisibleTrackCount();
    if (trackId < 0 || trackId >= arrangement->getNumTracks())
        return ControlTrackCommandResult::InvalidTrack;
    if (trackId >= visibleCount)
        return ControlTrackCommandResult::HiddenTrack;
    if (visibleCount >= OpenTuneAudioProcessor::MAX_TRACKS)
        return ControlTrackCommandResult::TrackLimit;

    const int targetSlot = visibleCount;
    if (arrangement->getNumPlacements(targetSlot) != 0)
        return ControlTrackCommandResult::TargetOccupied;

    std::vector<StandaloneArrangement::Placement> sourcePlacements;
    const int sourceCount = arrangement->getNumPlacements(trackId);
    sourcePlacements.reserve(static_cast<std::size_t>(sourceCount));
    for (int index = 0; index < sourceCount; ++index) {
        StandaloneArrangement::Placement placement;
        if (!arrangement->getPlacementByIndex(trackId, index, placement))
            return ControlTrackCommandResult::Failed;
        sourcePlacements.push_back(placement);
    }

    auto* repository = processorRef_.getStandaloneContentRepository();
    if (!shareContent && repository == nullptr)
        return ControlTrackCommandResult::Failed;
    std::vector<ContentKey> copiedContents;
    copiedContents.reserve(sourcePlacements.size());
    if (shareContent) {
        for (const auto& placement : sourcePlacements)
            copiedContents.push_back(placement.contentKey);
    } else {
        for (const auto& placement : sourcePlacements) {
            const auto clone = processorRef_.cloneContent(placement.contentKey);
            if (!clone.isValid()) {
                for (const auto& made : copiedContents)
                    repository->retireClip(made);
                return ControlTrackCommandResult::Failed;
            }
            copiedContents.push_back(clone);
        }
    }

    arrangement->setTrackMuted(targetSlot, arrangement->isTrackMuted(trackId));
    arrangement->setTrackSolo(targetSlot, arrangement->isTrackSolo(trackId));
    arrangement->setTrackVolume(targetSlot, arrangement->getTrackVolume(trackId));
    arrangement->setTrackColour(targetSlot, arrangement->getTrackColour(trackId));

    for (std::size_t index = 0; index < sourcePlacements.size(); ++index) {
        auto placement = sourcePlacements[index];
        placement.placementId = 0;
        placement.contentKey = copiedContents[index];
        if (!arrangement->insertPlacement(targetSlot, placement)) {
            if (!shareContent)
                for (std::size_t uninserted = index; uninserted < copiedContents.size(); ++uninserted)
                    repository->retireClip(copiedContents[uninserted]);
            trackPanel_.setVisibleTrackCount(visibleCount + 1);
            return ControlTrackCommandResult::Failed;
        }
    }

    trackPanel_.setVisibleTrackCount(visibleCount + 1);
    menuBar_.menuItemsChanged();
    return ControlTrackCommandResult::Applied;
}

ControlTrackCommandResult OpenTuneAudioProcessorEditor::deleteTrack(int trackId)
{
    auto* arrangement = processorRef_.getStandaloneArrangement();
    if (arrangement == nullptr)
        return ControlTrackCommandResult::Failed;

    const int visibleCount = trackPanel_.getVisibleTrackCount();
    if (trackId < 0 || trackId >= arrangement->getNumTracks())
        return ControlTrackCommandResult::InvalidTrack;
    if (trackId >= visibleCount)
        return ControlTrackCommandResult::HiddenTrack;
    if (visibleCount <= 1)
        return ControlTrackCommandResult::LastTrack;
    if (!processorRef_.deleteTrack(trackId, visibleCount))
        return ControlTrackCommandResult::Failed;

    trackPanel_.setVisibleTrackCount(visibleCount - 1);
    syncActiveSelectionFromProcessor();
    menuBar_.menuItemsChanged();
    return ControlTrackCommandResult::Applied;
}

void OpenTuneAudioProcessorEditor::trackAddRequested()
{
    addTrackSlots(1);
}

void OpenTuneAudioProcessorEditor::trackDuplicateRequested(int trackId)
{
    duplicateTrack(trackId, true);
}

void OpenTuneAudioProcessorEditor::trackDeleteRequested(int trackId)
{
    deleteTrack(trackId);
}

void OpenTuneAudioProcessorEditor::trackColorRandomizeRequested(int trackId)
{
    auto* arrangement = processorRef_.getStandaloneArrangement();
    if (arrangement == nullptr)
        return;

    // 四组随机颜色策略，与当前色相同时取同组下一色
    const auto currentColour = arrangement->getTrackColour(trackId);
    const auto newColour = pickTrackRandomColor(currentColour);

    setTrackMix(trackId, std::nullopt, std::nullopt, std::nullopt, newColour.getARGB() & 0xffffffu);
}

void OpenTuneAudioProcessorEditor::placementSelectionChanged(int trackId, uint64_t placementId)
{
    if (auto plan = planPlacementSelectionContext(trackId, placementId, false))
        applyPlacementSelectionPlan(std::move(*plan), false, true);
    else
        applyPlacementSelectionContext(trackId, placementId);

    // 更新 reference context
    if (demoTourStep_ != DemoTourStep::None)
        updateDemoTour();
}

void OpenTuneAudioProcessorEditor::placementTimingChanged(int trackId, int placementIndex)
{
    if (getStandaloneActiveTrack(processorRef_) == trackId
        && getStandaloneSelectedPlacementIndex(processorRef_, trackId) == placementIndex)
    {
        syncPianoRollFromPlacementSelection(trackId, placementIndex);
    }

    projectSession_.markDirty();

    if (demoTourStep_ != DemoTourStep::None)
        updateDemoTour();
}

// Y-axis scroll sync: notify other component when ArrangementView or TrackPanel scrolls
void OpenTuneAudioProcessorEditor::verticalScrollChanged(int newOffset)
{
    // 同步TrackPanel
    trackPanel_.setVerticalScrollOffset(newOffset);
    // 同步ArrangementView
    arrangementView_.setVerticalScrollOffset(newOffset);

    if (demoTourStep_ != DemoTourStep::None)
        updateDemoTour();
}

void OpenTuneAudioProcessorEditor::arrangementViewportChanged()
{
    if (demoTourStep_ != DemoTourStep::None)
        updateDemoTour();
}

void OpenTuneAudioProcessorEditor::scrollModeChanged(bool isContinuous)
{
    pianoRoll_.setScrollMode(isContinuous
        ? PianoRollComponent::ScrollMode::Continuous
        : PianoRollComponent::ScrollMode::Page);
}



void OpenTuneAudioProcessorEditor::placementDoubleClicked(int trackId, int placementIndex)
{
    if (getStandaloneActiveTrack(processorRef_) != trackId
        || getStandaloneSelectedPlacementIndex(processorRef_, trackId) != placementIndex)
        placementSelectionChanged(trackId, processorRef_.getPlacementId(trackId, placementIndex));

    const auto placementId = processorRef_.getPlacementId(trackId, placementIndex);
    auto plan = planPlacementSelectionContext(trackId, placementId, true);
    if (!plan)
        return;

    applyPlacementSelectionPlan(std::move(*plan), false, false);
}

void OpenTuneAudioProcessorEditor::getAllCommands(juce::Array<juce::CommandID>& ids)
{
    using namespace KeyboardTuningCommands;
    ids.add(openNotes, importVocal, playPause, nextNote, previousNote, compareNote);
    ids.add(exportTrack48, returnToDraft, draftMix);
    ids.add(trackpadPitch, exportAlignedTrack, drawCurve, editTail, readClipRange, splitSelectedClip);
    for (int id = previousClip; id <= addSingleAnchorByTime; ++id)
        ids.add(id);
    for (size_t i = 0; i < noteAdjustments.size(); ++i)
        ids.add(firstNoteAdjustment + static_cast<int>(i));
    for (int id = backFive; id <= resetTrackVolume; ++id)
        ids.add(id);
    for (int track = 0; track < MaxTracks; ++track)
        ids.add(firstTrack + track);
}

void OpenTuneAudioProcessorEditor::getCommandInfo(juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using namespace KeyboardTuningCommands;
    const auto* adjustment = adjustmentForCommand(id);
    const auto* note = noteCommand(id);
    const bool timeHandle = id >= previousTimeHandle && id <= extendNextTimeHandle;
    if (adjustment)
        info.shortName = LOC_RAW(adjustment->name);
    else if (note)
        info.shortName = LOC_RAW(note->name);
    else if (id == noteEq)
        info.shortName = LOC_RAW("Open selected note EQ");
    else if (id == autoCorrect)
        info.shortName = pianoRoll_.isOpenDyne() ? LOC_RAW("Pitch snap") : LOC(kTooltipAutoTune);
    else if (id == readEditingContext)
        info.shortName = LOC_RAW("Read current editing position");
    else if (id >= addNoteByTime && id <= addSingleAnchorByTime)
        info.shortName = LOC_RAW(keyboardPitchEditName(static_cast<KeyboardPitchEdit>(id - addNoteByTime)));
    else if (timeHandle)
        info.shortName = LOC_RAW(timeHandleCommandNames[static_cast<size_t>(id - previousTimeHandle)]);
    else if (const auto* label = clipCommandName(id))
        info.shortName = LOC_RAW(label);
    else if (const auto* label = detailedEditName(id))
        info.shortName = LOC_RAW(label);
    else if (id == exportAlignedTrack)
        info.shortName = LOC_RAW("Export selected track from project start...");
    else if (id == trackpadPitch)
        info.shortName = LOC_RAW("Tune selected note with trackpad");
    else if (const char* name = navigationName(id))
        info.shortName = LOC_RAW(name);
    else if (const char* name = trackMixName(id)) {
        info.shortName = LOC_RAW(name);
        const auto* arrangement = processorRef_.getStandaloneArrangement();
        const int track = arrangement->getActiveTrackId();
        if (id == toggleMute)
            info.setTicked(arrangement->isTrackMuted(track));
        if (id == toggleSolo)
            info.setTicked(arrangement->isTrackSolo(track));
    } else if (id == openNotes)
        info.shortName = LOC_RAW("Open notes for keyboard tuning");
    else if (id == importVocal)
        info.shortName = LOC_RAW("Import vocal and open notes...");
    else if (id == nextNote)
        info.shortName = LOC_RAW("Next note");
    else if (id == previousNote)
        info.shortName = LOC_RAW("Previous note");
    else if (id == compareNote)
        info.shortName = LOC_RAW("Compare original and tuned note");
    else if (id == playPause)
        info.shortName = LOC(kPlayPause);
    else if (juce::isPositiveAndBelow(id - firstTrack, MaxTracks)) {
        const int track = id - firstTrack;
        info.shortName = Loc::format(LOC(kTrackTarget), juce::String(track + 1));
        info.setTicked(getStandaloneActiveTrack(processorRef_) == track);
    }
    const bool dyneOnly = (adjustment && adjustment->parameter == NoteParameter::Drift)
        || (note && note->parameter == NoteParameter::Modulation);
    info.setActive(!externalEditActive_ && !projectOperationBusy_ && (!dyneOnly || pianoRoll_.isOpenDyne())
                   && (!timeHandle || appliedExperimentalFeaturesEnabled_));
    const auto key = shortcut(id);
    if (key.isValid())
        info.addDefaultKeypress(key.getKeyCode(), key.getModifiers());
}

bool OpenTuneAudioProcessorEditor::perform(const InvocationInfo& invocation)
{
    using namespace KeyboardTuningCommands;
    if (externalEditActive_ || projectOperationBusy_ || isCurrentlyBlockedByAnotherModalComponent())
        return false;
    const auto id = invocation.commandID;
    if (onboardingOverlay_ != nullptr && onboardingOverlay_->isActive() && !dismissOnboarding())
        return false;
    const auto* adjustment = adjustmentForCommand(id);
    const auto* note = noteCommand(id);
    if (id == returnToDraft || id == draftMix) {
        if (!pianoRoll_.currentDraft()) {
            const auto& saved = pianoRoll_.suspendedDraft_;
            if (!saved) {
                a11y::announce(*this, LOC_RAW("No vocal draft"));
                return true;
            }
            const auto* arrangement = processorRef_.getStandaloneArrangement();
            const int track = arrangement->findTrackIndexByIdentity(saved->trackIdentity);
            if (!arrangement->hasActivePlacement(saved->trackIdentity, saved->placementId)) {
                pianoRoll_.suspendedDraft_.reset();
                a11y::announce(*this, LOC_RAW("The vocal clip has changed. Start a new draft."));
                return true;
            }
            enableKeyboardTuning();
            if (!openClipFromMenu({track, saved->placementId, saved->trackIdentity})) return true;
            pianoRoll_.resumeDraft();
        } else {
            pianoRoll_.grabKeyboardFocus();
            if (id == returnToDraft) pianoRoll_.describeCurveCursor();
        }
        if (id == draftMix) pianoRoll_.toggleDraftMix();
    } else if (id == exportTrack48)
        exportAudioRequested(MenuBarComponent::ExportType::Track48);
    else if (id == exportAlignedTrack)
        exportAudioRequested(MenuBarComponent::ExportType::Track);
    else if (clipCommandName(id) || id == readClipRange || id == splitSelectedClip)
        performClipCommand(id);
    else if (id == openNotes)
        openNotesForKeyboard(true);
    else if (id == readEditingContext)
        announceEditingContext();
    else if (id >= addNoteByTime && id <= addSingleAnchorByTime)
        showKeyboardPitchEdit(static_cast<KeyboardPitchEdit>(id - addNoteByTime));
    else if (id == autoCorrect || (id >= previousTimeHandle && id <= extendNextTimeHandle)) {
        if (id != autoCorrect && !appliedExperimentalFeaturesEnabled_)
            return false;
        if ((isWorkspaceView_ || !pianoRoll_.editedContentKey().isValid()) && !openNotesForKeyboard(false))
            return true;
        enableKeyboardTuning();
        pianoRoll_.grabKeyboardFocus();
        if (id == autoCorrect)
            autoTuneRequested();
        else
            pianoRoll_.useAccessibleTimeHandleControl(static_cast<TimeHandleControl>(id - previousTimeHandle),
                                                      processorRef_.getPosition());
    }
    else if (id == nextNote || id == previousNote || id == compareNote || id == trackpadPitch
             || id == drawCurve || id == editTail || adjustment || note || id == noteEq) {
        enableKeyboardTuning();
        if (isWorkspaceView_ || !pianoRoll_.editedContentKey().isValid()) {
            if (adjustment || note || id == noteEq || id == trackpadPitch || id == drawCurve || id == editTail) {
                a11y::announce(*this, LOC_RAW("Open the vocal clip and select one note"));
                return true;
            }
            if (!openNotesForKeyboard(false))
                return true;
        }
        pianoRoll_.grabKeyboardFocus();
        if (adjustment) {
            if (adjustment->parameter != NoteParameter::Drift || pianoRoll_.isOpenDyne()) {
                pianoRoll_.suspendPitchPreview();
                pianoRoll_.useAccessibleNoteControl(adjustment->action, adjustment->parameter);
            }
        } else if (note) {
            if (note->parameter != NoteParameter::Modulation || pianoRoll_.isOpenDyne()) {
                pianoRoll_.suspendPitchPreview();
                pianoRoll_.useAccessibleNoteControl(note->action, note->parameter);
            }
        } else if (id == noteEq) {
            pianoRoll_.suspendPitchPreview();
            pianoRoll_.useAccessibleNoteControl(NoteControl::Equalizer, NoteParameter::PitchCent);
        } else if (id == drawCurve || id == editTail)
            pianoRoll_.startNoteCurve(id == editTail);
        else if (id == trackpadPitch)
            pianoRoll_.startTrackpadPitch();
        else if (id == compareNote)
            pianoRoll_.compareSelectedNote();
        else {
            pianoRoll_.suspendPitchPreview();
            pianoRoll_.useAccessibleNoteControl(id == nextNote ? NoteControl::Next : NoteControl::Previous,
                                                NoteParameter::PitchCent);
        }
    } else if (id == importVocal)
        chooseAudioForImport(true);
    else if (id == playPause)
        playPauseToggleRequested();
    else if (id == readPosition)
        a11y::announce(*this, Loc::format(LOC_RAW("Playhead {0}"), TimelineNavigation::formatTime(processorRef_.getPosition())));
    else if (id == goToTime)
        showGoToTimeDialog();
    else if (trackMixName(id) != nullptr)
        performTrackMixCommand(id);
    else if (id >= backFive && id <= forwardThirty) {
        const double step = (id == backFive || id == forwardFive) ? 5.0 : 30.0;
        const bool forward = id == forwardFive || id == forwardThirty;
        jumpForKeyboard(processorRef_.getPosition() + (forward ? step : -step));
    }
    else if (juce::isPositiveAndBelow(id - firstTrack, MaxTracks))
        selectKeyboardTrack(id - firstTrack);
    else
        return false;
    return true;
}

void OpenTuneAudioProcessorEditor::performTrackMixCommand(juce::CommandID id)
{
    using namespace KeyboardTuningCommands;
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int track = arrangement->getActiveTrackId();
    const double gain = arrangement->getTrackVolume(track);
    const double step = juce::Decibels::decibelsToGain(1.0);
    switch (id) {
        case toggleMute: trackMuteToggled(track, !arrangement->isTrackMuted(track)); break;
        case toggleSolo: trackSoloToggled(track, !arrangement->isTrackSolo(track)); break;
        case lowerTrackVolume: trackVolumeChanged(track, static_cast<float>(gain / step)); break;
        case raiseTrackVolume:
            trackVolumeChanged(track, static_cast<float>(gain > 0.0 ? gain * step : 0.001));
            break;
        case resetTrackVolume: trackVolumeChanged(track, 1.0f); break;
        default: break;
    }
    const double volume = arrangement->getTrackVolume(track);
    const auto level = volume > 0.0
        ? juce::String(juce::Decibels::gainToDecibels(volume, -200.0), 1) + " dB"
        : LOC_RAW("Volume zero");
    const auto mute = arrangement->isTrackMuted(track) ? LOC_RAW("Track muted") : LOC_RAW("Track unmuted");
    const auto solo = arrangement->isTrackSolo(track) ? LOC_RAW("Track solo on") : LOC_RAW("Track solo off");
    a11y::announce(*this, describeTrack(track) + ", " + level + ", " + mute + ", " + solo);
    if (id != readTrackMix)
        menuBar_.menuItemsChanged();
}

namespace {
juce::String describeClipEntry(const StandaloneArrangement::ClipMenuEntry& clip)
{
    return Loc::format(LOC(kTrackTarget), juce::String(clip.key.trackId + 1)) + ", "
        + (clip.name.isEmpty() ? LOC(kClip) : clip.name) + ", "
        + Loc::format(LOC_RAW("Start {0}, duration {1}"),
            TimelineNavigation::formatTime(clip.startSeconds), TimelineNavigation::formatTime(clip.durationSeconds));
}
}

void OpenTuneAudioProcessorEditor::selectClipForKeyboard(const StandaloneArrangement::ClipMenuEntry& entry)
{
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int track = arrangement->findTrackIndexByIdentity(entry.key.trackIdentity);
    const auto id = entry.key.placementId;
    StandaloneArrangement::Placement clip;
    if (!arrangement->getPlacementById(track, id, clip)) {
        restoreKeyboardEditingFocus();
        a11y::announce(*this, LOC(kNoAudioClipSelected));
        return;
    }
    enableKeyboardTuning();
    if (track >= trackPanel_.getVisibleTrackCount())
        trackPanel_.setVisibleTrackCount(track + 1);
    pianoRoll_.suspendPitchPreview();
    processorRef_.getNoteAudition().stop();
    processorRef_.stopNotePitchAudition();
    processorRef_.setPosition(clip.timelineStartSeconds);
    processorRef_.recordControlCall(OpenTuneAudioProcessor::DiagnosticControlCall::Seek);
    arrangementView_.selectSinglePlacement(track, id);
    menuBar_.menuItemsChanged();
    restoreKeyboardEditingFocus();
    if (!isWorkspaceView_)
        pianoRoll_.focusNoteAtPlayhead(clip.timelineStartSeconds, false);
    a11y::announce(*this, describeClipEntry({{track, id, entry.key.trackIdentity}, clip.name,
        clip.timelineStartSeconds, clip.durationSeconds, true}));
}

void OpenTuneAudioProcessorEditor::showClipFinder()
{
    const auto entries = processorRef_.getStandaloneArrangement()->getClipMenuEntries();
    if (entries.empty()) {
        a11y::announce(*this, LOC(kNoAudioClipSelected));
        return;
    }
    const auto title = LOC_RAW("Find clip by name or time...");
    const auto search = LOC_RAW("Clip name or project time");
    auto* dialog = new juce::AlertWindow(title, LOC_RAW("Filter the clips, then press Tab to choose a result."),
                                         juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("search", {}, search);
    dialog->addComboBox("clips", {}, LOC_RAW("Matching clips"));
    dialog->addButton(LOC(kOK), 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(LOC(kCancel), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto* field = dialog->getTextEditor("search");
    auto* results = dialog->getComboBoxComponent("clips");
    field->setTitle(search);
    results->setTitle(LOC_RAW("Matching clips"));
    results->setTextWhenNothingSelected(LOC_RAW("No matching clips"));
    field->onTextChange = [dialog, field, results, entries] {
        const auto query = field->getText().trim();
        const auto time = TimelineNavigation::parseTime(query);
        const int previous = results->getSelectedId();
        int selected = 0;
        results->clear(juce::dontSendNotification);
        for (size_t index = 0; index < entries.size(); ++index) {
            const auto& clip = entries[index];
            const bool matchesTime = time && *time >= clip.startSeconds
                && *time < clip.startSeconds + clip.durationSeconds;
            if (query.isNotEmpty() && !clip.name.containsIgnoreCase(query) && !matchesTime)
                continue;
            const int id = static_cast<int>(index) + 1;
            results->addItem(describeClipEntry(clip), id);
            if (selected == 0 || id == previous || (previous == 0 && clip.isCurrent))
                selected = id;
        }
        results->setSelectedId(selected, juce::dontSendNotification);
        dialog->getButton(0)->setEnabled(selected != 0);
    };
    field->onTextChange();
    field->onReturnKey = [dialog, results] {
        if (results->getSelectedId() != 0)
            dialog->exitModalState(1);
    };
    field->onEscapeKey = [dialog] { dialog->exitModalState(0); };
    const auto editor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([editor, dialog, results, entries](int result) {
        if (editor == nullptr || editor->projectOperationBusy_)
            return;
        const int index = results->getSelectedId() - 1;
        if (result == 1 && juce::isPositiveAndBelow(index, static_cast<int>(entries.size())))
            editor->selectClipForKeyboard(entries[static_cast<size_t>(index)]);
        else
            editor->restoreKeyboardEditingFocus();
    }), true);
    field->grabKeyboardFocus();
}

void OpenTuneAudioProcessorEditor::showRenameClipDialog(StandaloneArrangement::PlacementSelectionKey key,
                                                         const juce::String& name)
{
    const auto title = LOC_RAW("Rename selected clip...");
    const auto label = LOC_RAW("Clip name");
    auto* dialog = new juce::AlertWindow(title, {}, juce::MessageBoxIconType::NoIcon, this);
    dialog->addTextEditor("name", name, label);
    dialog->addButton(LOC(kOK), 1, juce::KeyPress(juce::KeyPress::returnKey));
    dialog->addButton(LOC(kCancel), 0, juce::KeyPress(juce::KeyPress::escapeKey));
    auto* field = dialog->getTextEditor("name");
    field->setTitle(label);
    field->onTextChange = [field, dialog] { dialog->getButton(0)->setEnabled(field->getText().trim().isNotEmpty()); };
    field->onTextChange();
    field->onReturnKey = [dialog] {
        if (dialog->getButton(0)->isEnabled())
            dialog->exitModalState(1);
    };
    field->onEscapeKey = [dialog] { dialog->exitModalState(0); };
    const auto editor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
    dialog->enterModalState(true, juce::ModalCallbackFunction::create([editor, dialog, key](int result) {
        if (editor == nullptr || editor->projectOperationBusy_)
            return;
        editor->restoreKeyboardEditingFocus();
        if (result != 1)
            return;

        auto* arrangement = editor->processorRef_.getStandaloneArrangement();
        const int track = arrangement->findTrackIndexByIdentity(key.trackIdentity);
        const auto name = dialog->getTextEditorContents("name").trim();
        StandaloneArrangement::Placement clip;
        if (!arrangement->getPlacementById(track, key.placementId, clip)) {
            a11y::announce(*editor, LOC(kNoAudioClipSelected));
            return;
        }
        if (name.isEmpty() || name == clip.name || !arrangement->setPlacementName(track, key.placementId, name))
            return;
        editor->processorRef_.getUndoManager().addAction(std::make_unique<RenamePlacementAction>(
            editor->processorRef_, key.trackIdentity, key.placementId, clip.name, name));
        editor->arrangementView_.requestContentRedraw();
        editor->menuBar_.menuItemsChanged();
        editor->projectSession_.markDirty();
        a11y::announce(*editor, Loc::format(LOC_RAW("Clip renamed to {0}"), name));
    }), true);
    field->grabKeyboardFocus();
    field->selectAll();
}

void OpenTuneAudioProcessorEditor::performClipCommand(juce::CommandID id)
{
    using namespace KeyboardTuningCommands;
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int track = arrangement->getActiveTrackId();
    if (id == findClip) {
        showClipFinder();
        return;
    }
    if (id == previousClip || id == nextClip) {
        if (auto target = arrangement->adjacentClipOnActiveTrack(id == nextClip))
            selectClipForKeyboard(*target);
        else if (arrangement->getNumPlacements(track) == 0)
            a11y::announce(*this, LOC_RAW("Empty track"));
        else
            a11y::announce(*this, id == nextClip ? LOC_RAW("Last clip on track") : LOC_RAW("First clip on track"));
        return;
    }

    const auto placementId = arrangement->getSelectedPlacementId(track);
    StandaloneArrangement::Placement clip;
    if (!arrangement->getPlacementById(track, placementId, clip)) {
        a11y::announce(*this, LOC(kNoAudioClipSelected));
        return;
    }
    if (id == renameClip) {
        showRenameClipDialog({track, placementId, arrangement->getTrackIdentity(track)}, clip.name);
        return;
    }
    if (id == splitSelectedClip) {
        a11y::announce(*this, arrangementView_.splitPlacementsAt({{track, placementId}}, processorRef_.getPosition()));
        menuBar_.menuItemsChanged();
        return;
    }
    if (id == auditionClipStart || id == auditionClipEnd) {
        const auto* service = processorRef_.getContentRenderService();
        juce::AudioBuffer<float> audio;
        if (!StandaloneMediaOperations::renderClipEdgeAudition(*arrangement,
                [service](ContentKey key, PlaybackReadSource& source) {
                    return service && service->getPlaybackReadSource(key, source);
                }, track, placementId, id == auditionClipStart, audio)) {
            a11y::announce(*this, LOC_RAW("Audio content is unavailable"));
            return;
        }
        pianoRoll_.suspendPitchPreview();
        processorRef_.stopNotePitchAudition();
        if (processorRef_.isPlaying())
            pauseRequested();
        processorRef_.getNoteAudition().play(audio, TimeCoordinate::kRenderSampleRate, 0, audio.getNumSamples());
        return;
    }

    if (id != readClipRange) {
        const bool start = id == clipStartEarlier || id == clipStartLater;
        const double step = id == clipStartEarlier || id == clipEndEarlier ? -0.01 : 0.01;
        const double edge = (start ? clip.timelineStartSeconds : clip.timelineEndSeconds()) + step;
        const auto snapshot = processorRef_.getContentSnapshot(clip.contentKey);
        const auto edit = snapshot && edge >= 0.0
            ? planPlacementTrim(clip, *snapshot, track, start, edge) : std::nullopt;
        std::vector<std::unique_ptr<UndoAction>> actions;
        if (!edit || !commitPlacementEdit(processorRef_, *edit, actions)) {
            a11y::announce(*this, LOC_RAW("Clip boundary limit reached"));
            return;
        }
        for (auto& action : actions)
            processorRef_.getUndoManager().addAction(std::move(action));
        clip = edit->after;
        processorRef_.getNoteAudition().stop();
        processorRef_.stopNotePitchAudition();
        placementTimingChanged(track, arrangement->getSelectedPlacementIndex(track));
        arrangementView_.requestContentRedraw();
        menuBar_.menuItemsChanged();
    }

    const auto label = Loc::format(LOC(kSelectedPlacement), juce::String(track + 1),
        juce::String(arrangement->getSelectedPlacementIndex(track) + 1));
    a11y::announce(*this, label + ", " + clip.name + ", " + Loc::format(LOC_RAW("Start {0}, end {1}, duration {2}"),
        TimelineNavigation::formatTime(clip.timelineStartSeconds), TimelineNavigation::formatTime(clip.timelineEndSeconds()),
        TimelineNavigation::formatTime(clip.durationSeconds)));
}

void OpenTuneAudioProcessorEditor::enableKeyboardTuning()
{
    if (!appPreferences_.getAccessibilityModeEnabled()) {
        appPreferences_.setAccessibilityModeEnabled(true);
        syncSharedAppPreferences();
        menuBar_.menuItemsChanged();
    }
}

void OpenTuneAudioProcessorEditor::announceEditingContext()
{
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int track = arrangement->getActiveTrackId();
    auto message = Loc::format(LOC(kTrackTarget), juce::String(track + 1));
    StandaloneArrangement::Placement clip;
    if (arrangement->getPlacementById(track, arrangement->getSelectedPlacementId(track), clip)) {
        message << ", " << LOC(kClip);
        if (clip.name.isNotEmpty()) message << " " << clip.name;
        message << ", " << pianoRoll_.describeEditingNote();
    } else {
        message << ", " << LOC(kNoAudioClipSelected);
    }
    message << ", " << Loc::format(LOC_RAW("Playhead {0}"), TimelineNavigation::formatTime(processorRef_.getPosition()));
    if (pianoRoll_.currentDraft())
        message << ", " << LOC_RAW("Editing a vocal draft");
    else if (pianoRoll_.suspendedDraft_)
        message << ", " << LOC_RAW("Vocal draft paused. Command Shift D to resume");
    else
        message << ", " << LOC_RAW("No vocal draft");
    a11y::announce(*this, message);
}

bool OpenTuneAudioProcessorEditor::openNotesForKeyboard(bool announceClip)
{
    enableKeyboardTuning();
    const auto entries = processorRef_.getStandaloneArrangement()->getClipMenuEntries();
    if (entries.empty()) {
        if (isImportInProgress_)
            a11y::announce(*this, LOC_RAW("Importing audio..."));
        else
            chooseAudioForImport(true);
        return false;
    }

    const int active = getStandaloneActiveTrack(processorRef_);
    auto chosen = std::find_if(entries.begin(), entries.end(), [](const auto& clip) { return clip.isCurrent; });
    if (chosen == entries.end())
        chosen = std::find_if(entries.begin(), entries.end(), [active](const auto& clip) { return clip.key.trackId == active; });
    if (chosen == entries.end())
        chosen = entries.begin();
    if (!openClipFromMenu(chosen->key))
        return false;
    if (announceClip) {
        a11y::announce(pianoRoll_, Loc::format(LOC_RAW("Editing {0} on track {1}"), chosen->name,
                                              juce::String(chosen->key.trackId + 1)));
    }
    return true;
}

juce::String OpenTuneAudioProcessorEditor::describeTrack(int track) const
{
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int count = arrangement->getNumPlacements(track);
    auto label = Loc::format(LOC(kTrackTarget), juce::String(track + 1));
    label << ", " << (count == 0 ? LOC_RAW("Empty track")
                                 : Loc::format(LOC_RAW("Clip count {0}"), juce::String(count)));
    StandaloneArrangement::Placement first;
    if (count > 0 && arrangement->getPlacementByIndex(track, 0, first) && first.name.isNotEmpty())
        label << ", " << first.name;
    return label;
}

void OpenTuneAudioProcessorEditor::selectKeyboardTrack(int track)
{
    if (track >= trackPanel_.getVisibleTrackCount())
        trackPanel_.setVisibleTrackCount(track + 1);
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const bool changingTrack = track != arrangement->getActiveTrackId();
    auto clip = arrangement->getSelectedPlacementId(track);
    if (clip == 0)
        clip = arrangement->getPlacementId(track, 0);
    if (clip != 0) {
        arrangementView_.selectSinglePlacement(track, clip);
        if (changingTrack && appPreferences_.getAccessibilityModeEnabled() && !processorRef_.isPlaying()) {
            if (const auto time = restoreNotePosition()) {
                processorRef_.setPosition(*time);
                pianoRoll_.setKeyboardPlaybackAnchor(*time);
            }
        }
    } else {
        setWorkspaceFromCommand(true);
        applyPlacementSelectionContext(track, 0);
    }
    restoreKeyboardEditingFocus();
    menuBar_.menuItemsChanged();
    a11y::announce(*this, describeTrack(track));
}

juce::PopupMenu OpenTuneAudioProcessorEditor::makeTrackMenu()
{
    juce::PopupMenu menu;
    for (int track = 0; track < MaxTracks; ++track)
        menu.addCommandItem(&keyboardCommands_, KeyboardTuningCommands::firstTrack + track, describeTrack(track));
    return menu;
}

juce::PopupMenu OpenTuneAudioProcessorEditor::makeClipMenu()
{
    juce::PopupMenu menu;
    const auto safeEditor = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this);
    const auto entries = processorRef_.getStandaloneArrangement()->getClipMenuEntries();
    if (isImportInProgress_)
        menu.addSectionHeader(LOC_RAW("Importing audio..."));
    if (entries.empty()) {
        if (isImportInProgress_)
            return menu;
        menu.addItem(LOC_RAW("No clips. Import audio..."), [safeEditor] {
            if (safeEditor != nullptr)
                safeEditor->importAudioRequested();
        });
        return menu;
    }

    int previousTrack = -1;
    int ordinal = 0;
    for (const auto& entry : entries) {
        if (entry.key.trackId != previousTrack) {
            ordinal = 0;
            previousTrack = entry.key.trackId;
        }
        auto label = Loc::format(LOC(kTrackTarget), juce::String(entry.key.trackId + 1));
        label << ", " << LOC(kClip) << " " << juce::String(++ordinal);
        if (entry.name.isNotEmpty())
            label << ", " << entry.name;
        label << ", " << Loc::format(LOC_RAW("start {0} s, length {1} s"),
                                     juce::String(entry.startSeconds, 2), juce::String(entry.durationSeconds, 2));
        menu.addItem(label, true, entry.isCurrent, [safeEditor, key = entry.key] {
            if (safeEditor != nullptr)
                safeEditor->openClipFromMenu(key);
        });
    }
    return menu;
}

bool OpenTuneAudioProcessorEditor::openClipFromMenu(StandaloneArrangement::PlacementSelectionKey key)
{
    const auto* arrangement = processorRef_.getStandaloneArrangement();
    const int trackId = arrangement->findTrackIndexByIdentity(key.trackIdentity);
    auto plan = planPlacementSelectionContext(trackId, key.placementId, true);
    if (externalEditActive_ || projectOperationBusy_ || !plan
        || !applyPlacementSelectionPlan(std::move(*plan), true, false)) {
        ConfirmDialogContent::showMessage(this, LOC_RAW("Open clip in piano roll"),
                                          LOC_RAW("Cannot open this clip. Reopen the clip list and try again."));
        return false;
    }
    if (trackId >= trackPanel_.getVisibleTrackCount())
        trackPanel_.setVisibleTrackCount(trackId + 1);
    menuBar_.menuItemsChanged();
    pianoRoll_.grabKeyboardFocus();
    if (appPreferences_.getAccessibilityModeEnabled())
        if (auto* handler = pianoRoll_.getAccessibilityHandler())
            handler->grabFocus();
    return true;
}

void OpenTuneAudioProcessorEditor::openSelectedPlacementInPianoRoll()
{
    if (!isWorkspaceView_)
        return;

    // 记下钢琴卷帘自己的横向缩放。viewToggled 可能把编曲相机抄过来，
    // 居中时仍用这个缩放，不跟着编曲视图的缩放走。
    const double pianoPixelsPerSecond = pianoRoll_.timelineCamera().pixelsPerSecond;
    const bool centerNote = pianoRoll_.prepareNoteCenterOnClipEntry();
    viewToggled(false);
    if (centerNote && !pianoRoll_.centerNoteNearestPlayhead(pianoPixelsPerSecond))
        pianoRoll_.requestInitialF0View(pianoRoll_.editedContentKey());
}


// ============================================================================
// PianoRollComponent::Listener Implementation
// ============================================================================

bool OpenTuneAudioProcessorEditor::playheadPositionPreviewRequested(double timeSeconds)
{
    processorRef_.setPosition(timeSeconds);
    return false;
}

bool OpenTuneAudioProcessorEditor::playheadPositionChangeRequested(double timeSeconds)
{
    applyTransportSeek(timeSeconds);
    return false;
}

void OpenTuneAudioProcessorEditor::playPauseToggleRequested()
{
    // Toggle play/pause
    if (processorRef_.isPlaying()) {
        pauseRequested();
    } else {
        playRequested();
    }
}

void OpenTuneAudioProcessorEditor::stopPlaybackRequested()
{
    stopRequested();
}

bool OpenTuneAudioProcessorEditor::pointerShortcutRequested(KeyShortcutConfig::ShortcutId id)
{
    switch (id) {
        case KeyShortcutConfig::ShortcutId::Undo:
            if (shouldAcceptUndoRedoShortcut())
                undoRequested();
            return true;
        case KeyShortcutConfig::ShortcutId::Redo:
            if (shouldAcceptUndoRedoShortcut())
                redoRequested();
            return true;
        case KeyShortcutConfig::ShortcutId::PlayPause:
            playPauseToggleRequested();
            return true;
        case KeyShortcutConfig::ShortcutId::PlayFromStart:
            playFromStartToggleRequested();
            return true;
        case KeyShortcutConfig::ShortcutId::Stop:
            stopPlaybackRequested();
            return true;
        default:
            return false;
    }
}

bool OpenTuneAudioProcessorEditor::pointerShortcutBindingRequested(
    const KeyShortcutConfig::KeyBinding& binding)
{
    return arrangementView_.dispatchPointerShortcut(binding);
}

void OpenTuneAudioProcessorEditor::playFromStartToggleRequested()
{
    if (processorRef_.isPlaying()) {
        applyTransportPauseAtLastStart();
    } else {
        applyTransportPlayFromLastStart();
    }
}

void OpenTuneAudioProcessorEditor::autoTuneRequested()
{
    const auto result = pianoRoll_.applyAutoTuneToSelection();
    if (!result.applied()) {
        if (result.status != PianoRollComponent::AutoTuneApplyStatus::NoChange) {
            auto message = result.message();
            if (result.status == PianoRollComponent::AutoTuneApplyStatus::OriginalF0NotReady) {
                const auto snapshot = processorRef_.getContentSnapshot(pianoRoll_.editedContentKey());
                const auto reason = snapshot != nullptr && !snapshot->originalF0FailureReason.empty()
                    ? juce::String(snapshot->originalF0FailureReason)
                    : juce::String("OriginalF0 failure detail is unavailable at the content owner");
                message += "\n\nReason: " + reason;
            }
            ConfirmDialogContent::showMessage(&contentRoot_,
                                              LOC(kAutoDialog),
                                              message);
        }
        return;
    }

    projectSession_.markDirty();
}

void OpenTuneAudioProcessorEditor::pitchShiftRequested()
{
    const int trackId = getStandaloneActiveTrack(processorRef_);
    const int placementIndex = getStandaloneSelectedPlacementIndex(processorRef_, trackId);
    if (placementIndex < 0) return;

    const ContentKey contentKey = getStandaloneContentKey(processorRef_, trackId, placementIndex);
    if (!contentKey.isValid()) return;

    const auto currentSettings = processorRef_.getPitchShiftSettings(contentKey);

    auto* content = new PitchShiftDialogContent(currentSettings);
    content->setDialogParent(&contentRoot_);

    auto commands = processorRef_.getContentCommands();
    content->setOnConfirm([safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this),
                           contentKey, currentSettings, commands](const PitchShiftSettings& newSettings) {
        if (safeThis == nullptr) return;
        if (newSettings != currentSettings && commands != nullptr)
            commands->commitPitchShiftEdit(contentKey, newSettings);
    });

    content->setOnReset([safeThis = juce::Component::SafePointer<OpenTuneAudioProcessorEditor>(this),
                         contentKey, currentSettings, commands]() {
        if (safeThis == nullptr) return;
        const auto identity = PitchShiftSettings::identity();
        if (identity != currentSettings && commands != nullptr)
            commands->commitPitchShiftEdit(contentKey, identity);
    });

    auto options = juce::DialogWindow::LaunchOptions();
    options.content.setOwned(content);
    options.dialogTitle = LOC(kPitchShift);
    options.dialogBackgroundColour = UIColors::backgroundDark;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = false;
    options.resizable = false;
    options.componentToCentreAround = &contentRoot_;
    options.launchAsync();
}

void OpenTuneAudioProcessorEditor::pitchCurveEdited(int startFrame, int endFrame)
{
    DBG("Editor: Pitch curve edited frames " + juce::String(startFrame) + " to " + juce::String(endFrame));

    projectSession_.markDirty();
}

void OpenTuneAudioProcessorEditor::contentEdited()
{
    projectSession_.markDirty();
}

void OpenTuneAudioProcessorEditor::escapeKeyPressed()
{
// ESC equivalent to view toggle button: switch PianoRoll/ArrangementView and sync button state
    const bool targetWorkspaceView = !isWorkspaceView_;
    viewToggled(targetWorkspaceView);
}

void OpenTuneAudioProcessorEditor::currentToolChanged(ToolId tool)
{
    parameterPanel_.setActiveTool(static_cast<int>(tool));
}

void OpenTuneAudioProcessorEditor::parameterTargetWillChange(
    PianoRollComponent::Listener::ParameterTargetChangePolicy policy)
{
    if (policy == PianoRollComponent::Listener::ParameterTargetChangePolicy::Commit)
        parameterPanel_.commitPendingEdits();
    else
        parameterPanel_.cancelPendingEdits();
}

void OpenTuneAudioProcessorEditor::parameterTargetDidChange()
{
    syncParameterPanelFromSelection();
}

void OpenTuneAudioProcessorEditor::saveProjectAsRequested()
{
    if (rejectProjectOperationIfBusy())
        return;

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);

    PlatformFileDialogs::chooseSaveTarget(
        LOC(kSaveProject), juce::File(), ".otproj", "Projects",
        [safeThis](const juce::File& file) {
        if (safeThis == nullptr) return;

        if (file.existsAsFile()) {
            ConfirmDialogContent::launch(
                new ConfirmDialogContent(
                    LOC(kOverwriteExistingProject),
                    LOC(kOverwriteExistingProjectMessage),
                    { { LOC_RAW("Overwrite"), [safeThis, file] {
                            if (safeThis == nullptr) return;
                            safeThis->saveProject(file);
                        }, true },
                      { LOC(kCancel), nullptr, false } }),
                &safeThis->contentRoot_);
            return; // Don't continue in outer callback — the inner callback handles save
        }

        safeThis->saveProject(file);
    });
}

void OpenTuneAudioProcessorEditor::openRecentProjectRequested(const juce::File& file)
{
    if (rejectProjectOperationIfBusy())
        return;

    parameterPanel_.commitPendingEdits();

    if (!projectSession_.isDirty()) {
        openProjectFile(file);
        return;
    }

    juce::Component::SafePointer<OpenTuneAudioProcessorEditor> safeThis(this);
    ConfirmDialogContent::launch(
        new ConfirmDialogContent(
            LOC_RAW("Current project has unsaved changes"),
            LOC_RAW("Save changes to the current project before opening another?"),
            {               { LOC_RAW("Save"), [safeThis, file] {
                    if (safeThis == nullptr) return;
                    if (!safeThis->projectSession_.hasProjectPath()) {
                        // No project path: async save-as, then open recent file
                        PlatformFileDialogs::chooseSaveTarget(
                            LOC(kSaveProject), juce::File(), ".otproj", "Projects",
                            [safeThis, file](const juce::File& saveFile) {
                            if (safeThis == nullptr) return;

                            auto handleSaveAndOpen = [safeThis, file](const juce::File& saveFile) {
                                if (safeThis == nullptr) return;
                                safeThis->saveProject(saveFile, false, file);
                            };

                            if (saveFile.existsAsFile()) {
                                ConfirmDialogContent::launch(
                                    new ConfirmDialogContent(
                                        LOC(kOverwriteExistingProject),
                                        LOC(kOverwriteExistingProjectMessage),
                                        { { LOC_RAW("Overwrite"), [safeThis, saveFile, handleSaveAndOpen] {
                                                handleSaveAndOpen(saveFile);
                                            }, true },
                                          { LOC(kCancel), nullptr, false } }),
                                    &safeThis->contentRoot_);
                                return;
                            }
                            handleSaveAndOpen(saveFile);
                        });
                        return;
                    }
                    safeThis->saveProject(juce::File(), false, file);
                  }, true },
{ LOC_RAW("Do Not Save"), [safeThis, file] {
                     if (safeThis == nullptr) return;
                     safeThis->openProjectFile(file, true);
                 }, false },
              { LOC(kCancel), nullptr, false } }),
        &contentRoot_);
}

void OpenTuneAudioProcessorEditor::clearRecentProjectsRequested()
{
    projectSession_.clearRecentProjects();
    syncRecentProjectsToMenu();
}

void OpenTuneAudioProcessorEditor::updateTitleWithProjectPath()
{
    const auto name = projectSession_.getProjectName();
    juce::String title = "OpenTune - " + name;
    if (projectSession_.isDirty()) {
        title += " *";
    }
    if (auto* dw = getTopLevelComponent()) {
        dw->setName(title);
    }
}

void OpenTuneAudioProcessorEditor::syncRecentProjectsToMenu()
{
    const auto files = projectSession_.getRecentProjects();
    menuBar_.setRecentProjects(files);
}

void OpenTuneAudioProcessorEditor::refreshAllUIFromProject()
{
    menuBar_.menuItemsChanged();
    juce::ScopedValueSetter<bool> applyingProjectUi(applyingLoadedProjectUi_, true);

    cancelPendingUpdate();
    pendingContentChangedKey_ = {};
    pianoRoll_.setEditedContentAndProjection(ContentKey{}, nullptr, nullptr, 0.0, {});

    // Sync track panel with restored arrangement
    syncTrackColorsToPanel();
    for (int i = 0; i < OpenTuneAudioProcessor::MAX_TRACKS; ++i) {
        trackPanel_.setTrackMuted(i, getStandaloneTrackMuted(processorRef_, i));
        trackPanel_.setTrackSolo(i, getStandaloneTrackSolo(processorRef_, i));
        trackPanel_.setTrackVolume(i, getStandaloneTrackVolume(processorRef_, i));
    }

    // 轨道头数量存在编曲模型里：新工程按保存值恢复，旧工程按占用轨道推断。
    int visibleCount = trackPanel_.getVisibleTrackCount();
    if (auto* arrangement = processorRef_.getStandaloneArrangement())
        visibleCount = arrangement->getVisibleTrackCount();
    trackPanel_.setVisibleTrackCount(visibleCount);
    arrangementView_.setVisibleTrackCount(visibleCount);
    trackPanel_.setActiveTrack(getStandaloneActiveTrack(processorRef_));

    // Sync piano roll to current selection
    const int activeTrack = getStandaloneActiveTrack(processorRef_);
    const int placementIndex = getStandaloneSelectedPlacementIndex(processorRef_, activeTrack);
    syncPianoRollFromPlacementSelection(activeTrack, placementIndex);
    arrangementView_.requestContentRedraw();
}

} // namespace OpenTune
