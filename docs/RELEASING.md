<!-- SPDX-License-Identifier: GPL-3.0-only -->
<!-- Copyright (C) 2026 r10makesbeats -->
# Releasing r10.groove

For the owner and for coding sessions. A release is a git tag: GitHub builds it from source with the shared FM-1
builder, tests it, signs it, and leaves a draft; the owner publishes the draft; publishing deploys the site.

Use numeric tags such as `v1.0.0` for stable releases or `v1.0.0-rc1` for test candidates.
The installer sorts RC numbers numerically and offers stable releases by default. For 1.0.0 the product
ID is `FM-1_4770010000`. Confirm the full HELLO string to distinguish candidates from the stable build.
Nothing is bumped by hand: the version comes from the tag (`fm1-base/tools/build.py --release` puts it in the
package, `FM-1_4770000310` for 0.3.10). A tag with a suffix (`v0.3.1-rc1`) becomes a pre-release instead.

## 1.0 acceptance checklist

Record the commit, artifact SHA-256, FM-1 hardware revision, power source, CPU mode, firmware version,
tester and result for each run. Leave hardware items open until actually performed with permission.

- [ ] Run `sh tools/test.sh` and `tests/web/test_companion.sh` with Emscripten 6.0.10 and Node 24.
  Build the candidate and run `tools/target_budget.sh` on the production disassembly. Build all three
  diagnostic variants. Keep diagnostic images and generated .r10g examples out of the release assets.
- [ ] Build the site with `tools/make_pages.sh`, run `tools/check_public.sh --site` against its output,
  then exercise `web/site/tests/page_check.mjs` in headless Chrome with a locally generated example.
- [ ] On a test unit, preserve the stock package and back up current RAM and every used slot. Upgrade
  from 0.5.14, verify full identity, reconnect USB and power-cycle. Check existing projects, hats,
  CODEC, defaults and kits. Save a named copy elsewhere, reload and compare against the original.
- [ ] Follow the guide from empty boot. Check knob pickup, hints, GEN preview cancel/commit, SAVE at stop,
  live record, MIDI in/out and external clock. Compare LOW LAT and POWER under a dense arrangement.
  Record GLO → DEVICE diagnostics, telemetry, any dropouts and any unexpected steals.
- [ ] Audition all three examples and the new instrument sounds on headphones and line out. Listen for
  note clicks, runaway tails, punch-in level jumps and audible differences after saving and reopening.
- [ ] Exercise PROJECTS with a spare slot. Cancel replacement, restore while playing (refused), then
  stop, restore, verify readback and LOAD. Test unplug recovery during project transfer on a spare slot.
  Confirm editor reconnect and stable update, rollback warnings and stock recovery per FLASHING.md.
- [ ] Review the draft, checksums, provenance, licence notices, compatibility notes and recovery path.
  Only publish after owner approval.

## Each release

1. On `main`, everything committed and pushed, the Tests workflow green.
2. Tag and push:

       git tag v0.3.0 && git push origin v0.3.0

3. **Build and attest firmware** (`.github/workflows/release.yml`) runs: it makes a draft release, then the shared
   builder (`zvenson/fm1-build@v1`) runs `./build.sh --release 0.3.0` and `./build.sh --rfm1 --release 0.3.0`,
   runs `tools/test.sh` (a failure stops the release), signs build provenance for every asset and attaches them to
   the draft, and a last job checks the sums and the signatures. Assets: `r10.groove-0.3.0.fwsc`,
   `r10.groove-0.3.0-app.bin`, `r10.groove-0.3.0.rfm1`, `firmware.json`, `SHA256SUMS`.
   Watch it: `gh run watch` (or the Actions tab).
4. Read the draft's notes (GitHub generates them from the commits) and write them for players: what is new, what
   changed in the sound, whether projects carry over.

       gh release view v0.3.0
       gh release edit v0.3.0 --notes-file notes.md      # if rewritten

5. Publish it:

       gh release edit v0.3.0 --draft=false

6. Publishing starts **Pages** (`.github/workflows/pages.yml`): it downloads every published release's `.fwsc`
   (browsers cannot fetch GitHub's release files themselves), writes the releases list, runs
   `tools/make_pages.sh` and deploys <https://r10makesbeats.github.io/r10.groove/>. Check the installer offers the
   new version. If the deploy job fails with "Tag vX.Y.Z is not allowed to deploy to github-pages", the
   environment rule below (setup step 3) is missing: run `gh workflow run pages.yml --ref main` (it deploys every
   published release the same way), then add the rule.
7. The FM-1 Firmware Hub picks the new release up by itself within about three hours (once r10.groove is listed:
   below).

A failed build leaves the draft: fix, move the tag (`git tag -f v0.3.0 && git push -f origin v0.3.0`) and the
workflow rebuilds into the same draft. It refuses to rebuild a published release: make a new version instead.
Rebuild the site without a release: `gh workflow run pages.yml`.

## One-time setup

1. Create the repository (private first, for the review) and push:

       gh repo create r10makesbeats/r10.groove --private --source . --remote origin --push

2. Review it on GitHub, then make it public: `gh repo edit r10makesbeats/r10.groove --visibility public
   --accept-visibility-change-consequences`. Tag only after this: on a free account the build-provenance
   attestations and GitHub Pages need a public repository (the release workflow's attest step fails on a private
   one).
3. Settings → Pages → Build and deployment → Source: **GitHub Actions**. (Or: `gh api -X POST
   repos/r10makesbeats/r10.groove/pages -f build_type=workflow`.) Then Settings → Environments → github-pages →
   Deployment branches and tags → Add rule → Tag, pattern `v*`: GitHub only lets `main` deploy by default, and a
   published release runs the site workflow on its tag.
4. Settings → Actions → General: Actions allowed, including reusable workflows from other repositories
   (`zvenson/fm1-build`). The workflows ask for the token permissions they need themselves.
5. Optional: Settings → General → Features → Issues on (it is by default); the bug form is
   `.github/ISSUE_TEMPLATE/bug_report.yml`.

## The FM-1 Firmware Hub

The Hub (thefirmwarehub.com) lists a firmware after a submission, not automatically: it does not read
`firmware.json` for discovery (that file is for RemoteFM1, M-Flasher and other readers). What it needs
(thefirmwarehub.com/submit/, read 2026-12-02):

- A public repository with the complete source browsable at each release's tag, an open licence (GPL-3.0 is fine),
  and a GitHub release with the `.fwsc` attached (the packages carry fm1-base's update loader, as required).
- An `FM-1_` identity no other firmware uses: r10.groove answers `FM-1_4770XXYYZZ` since 0.3.10 (`id_prefix` in
  `app/fm1.toml`). 0.3.9 and older answered `FM-1_47XXYYZZ`, which the Hub's check refused on 2026-12-05: another
  card holds `FM-1_470..` to `474..`. The site reads the old form as r10.groove only up to 0.3.9
  (`web/site/releases.js`). Before any other change of it, check the submit page's "Is my identity free?" and the
  list at thefirmwarehub.com/kb/#ids.
- Both flash parts accepted (`856014` and `B36014`): r10.groove does.
- **`fmhub.json` in the repository's root** (the card's text; the name and the version come from the repository
  and its releases, and the check refuses a key it does not know).

  `what` is plain text up to 300 characters; `kinds` is one of synth, groove, drums, chords, tracker, other;
  `image` a square PNG of 240 to 1024 px, at most 300 KB; `sounds` says where any samples, banks or recordings come
  from. Since 0.5.9 SNICK and FIZZ use Matthew Cieplak's ER-99 hi-hat recording under GPL-3.0.
  Keep the licensed source in `fmhub.json` and the provenance and processing details in NOTICE. Optional: `color`
  (`#RRGGBB`, bright), `video`, `play`, `editor`, `cheat` (https links).
- It must have run on a real FM-1, and leaving it again (back to stock) must work: the form asks how it was tested.

Steps: commit `fmhub.json`, push the first release, then send the form on thefirmwarehub.com/submit/ with the
repository's URL. The Hub mails a confirmation link; it shows a code `hub-XXXXXXXX`: add it to `fmhub.json` as
`"verify": "hub-XXXXXXXX"` and push. The Hub checks the repository and the release by itself, then its maintainer
reviews it (test site first, then live). From then on it offers the newest release with a `.fwsc` within about three
hours; a 0.x version gets a beta tag on its card. The **Built from source** badge comes from the release workflow's
attestations (signed by `zvenson/fm1-build/.github/workflows/build.yml@v1`); check one yourself:

    gh attestation verify r10.groove-0.3.0.fwsc --repo r10makesbeats/r10.groove \
      --signer-workflow zvenson/fm1-build/.github/workflows/build.yml

## Notes for coding sessions

- The guard: `tools/check_public.sh` refuses private files and text (coding-session notes, `.claude/`, `.planning/`,
  project backups, keys, home-folder paths, mail addresses, tokens) in git and, with `--site DIR`, in the built site;
  it runs first in Tests and in the release, and on the site before every deploy. Once per clone,
  `tools/install_hooks.sh` makes it a pre-commit hook. Never weaken it to let something through: fix the file.
- Never push tags, publish releases or change the repository's settings unless the owner asks in that session.
- The release workflow's layout lines (`pkg=r10.groove`, `fm1-base/`, `./build.sh`, `tools/test.sh`) are this
  repository's; the builder call and the attestation steps are fm1-base's template's and stay as they are (the Hub
  recognises that builder at that tag).
- A local release build (`./build.sh --release X.Y.Z`, copied to `dist/`) is for flashing a test FM-1 only; the
  published packages are always the ones GitHub built.
- Releases exclude the on-device bench. Use `--dev` for calibration, `--dev-live` for song/live/livex
  and `--dev-lab` for micro/cache/cont. Build production last. Run the size checks and budget on that build.
  Never publish a diagnostic image. All three share the numeric identity of the corresponding release.
