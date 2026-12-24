# iOS roadmap

[Project overview](../README.md) · [What changed](ios-changes.md) · [Divergences](divergences.md)

The goal: a full-screen interface that is comfortable on small screens across
the iPhone and iPad range, and keeps the game's look. Worker, build, vehicle,
priorities and objective screens become scrolling or slide-in full-screen
pages. The mobile layout is selectable against the original one, with mobile as
the default on iOS. Android waits.

Nothing below is promised for a date. A box is ticked when it is built and, for
anything you can see, tried on a phone.

## Done

- [x] iOS app and unsigned IPA from CI
- [x] Full-screen display, fitted to the safe area
- [x] Touch input: tap, two-finger pan, pinch zoom
- [x] Original `.avi` movies through a bundled FFmpeg
- [x] Manic Miners unpacking tool (Pak Tool): sounds to `.ogg`, textures to `.png`
- [x] The `MM` asset folder layout
- [x] Replacement MP4 movies, built (not yet seen running on a device)

## Next

1. **Try the MP4 movies on a phone.** Put the Manic Miners MP4s, renamed as in
   [ios-changes.md](ios-changes.md), beside the AVIs and watch `mbats` first.
2. **Inventory the interface.** List every panel, button and menu the game
   draws, from `Panels640x480` and `Buttons640x480` in `Lego.cfg`, and mark
   which need a mobile layout.
3. **Scalable text.** The fonts are bitmap sheets (`FONT5_HI`, `ToolTipFont`,
   `MBriefFONT` and the rest). The original typeface will be supplied, then the
   text is drawn at any size instead of from the bitmaps.

## Later

4. **Asset pipeline.** Load converted Manic Miners textures (button sets with
   their normal, `H` and `P` variants, radar icons, panels) in place of the
   baked bitmaps, in a way that works without them.
5. **A layout engine for the HUD.** The widescreen margin hook,
   `directdraw_widescreen_margin`, is the starting point: panels placed by
   screen size, with safe-area insets.
6. **Full-screen pages.** Worker menu, build and vehicle pickers, priorities
   and the objective prompt as pages that cover the screen and slide in.
7. **A setting, and docs.** Choose mobile or original layout in `LegoRR.ini`
   and the app; document both.
8. **Android**, once the iOS layout is settled.

## Not planned

- Bundling Manic Miners assets in the app or the repository.
- Replacing the game logic: the units stay the game, and changes go in
  miniwin or in marked library substitutions ([AGENTS.md](../AGENTS.md)).
