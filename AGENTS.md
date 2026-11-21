# OpenTune VoiceOver development

Read [HANDOFF.md](HANDOFF.md) before changing the accessibility workflow. This is a fork of OpenTune. The primary editing workflow is the macOS standalone app with VoiceOver. Logic Pro is the user's DAW and the Audio Unit build is a separate workflow.

## Accessibility

- Provide a complete keyboard path for each editing action. Use named menu items, controls with accessible roles and values, and explicit focus restoration after dialogs or view changes.
- Distinguish tracks, audio clips and detected notes in labels and announcements. Report the target and resulting value or time. Keep pointer and keyboard edits consistent and reuse the existing undo path.
- Preserve the workflow where seeking selects the relevant vocal note on the active track, and choosing a note moves the playhead. Preserve silent adjustments during held K or L, isolated vocal audition during the hold, and full project playback on Space.
- Check shortcuts against the existing command map. Preserve existing behaviour in OpenTune and OpenDyne outside the scope of a change, and exercise the affected mode or both when sharing an editing path.
- Test by keyboard and VoiceOver on macOS when available. Report automated tests separately from real VoiceOver speech, focus and audio checks.

## Build and files

- Build the standalone app from the outer project folder using `bash ./Build-Standalone.command`. The app, build log and downloaded build tools are under `Build-cache/`. See `HANDOFF.md` for locations and tests.
- Keep user projects and audio, build output, caches, downloaded dependencies and machine-specific paths out of commits. Leave user files in place while developing.
- Update `HANDOFF.md` when capabilities, build instructions or verification status change.
