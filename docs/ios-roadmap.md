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
- [x] Replacement MP4 movies, tried on an iPhone 14 Pro and working (including a renamed fan intro in place of the LEGO logo movie)
- [x] Interface inventory: [interface-inventory.md](interface-inventory.md)

## Next

1. **Scalable text.** The typeface is chosen: Courier Prime Bold, the typewriter
   face Manic Miners uses, for all text including the menus. Step one is in
   (see [ios-changes.md](ios-changes.md)): the game's bitmap sheets are
   redrawn from the font at load time. Still to do: draw text at the screen's
   resolution instead of into the 640 x 480 picture, which comes with the
   layout engine below, and the accented letters, which keep the old bitmaps.

## Later

2. **Asset pipeline.** Load converted Manic Miners textures (button sets with
   their normal, `H` and `P` variants, radar icons, panels) in place of the
   baked bitmaps, in a way that works without them.
3. **A layout engine for the HUD.** The widescreen margin hook,
   `directdraw_widescreen_margin`, is the starting point: panels placed by
   screen size, with safe-area insets.
4. **Full-screen pages.** Worker menu, build and vehicle pickers, priorities
   and the objective prompt as pages that cover the screen and slide in.
5. **A setting, and docs.** Choose mobile or original layout in `LegoRR.ini`
   and the app; document both.
6. **Android**, once the iOS layout is settled.

## Not planned

- Bundling Manic Miners assets in the app or the repository.
- Replacing the game logic: the units stay the game, and changes go in
  miniwin or in marked library substitutions ([AGENTS.md](../AGENTS.md)).
