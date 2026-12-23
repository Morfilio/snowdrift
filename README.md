# Snowdrift

Snow for the Omarchy desktop. It falls behind your windows, piles up on top of them, and breaks off when they move.

![Snow lying on two windows while the snow of a third, just closed, tumbles down](preview.png)

- Drifts build up along the top of every window, uneven and hanging over the edge.
- Switch workspace or close a window and its snow cracks into clumps that fall over whatever is there now. Some land on the next window.
- Drag a floating window to shake snow off it. Run the pointer along a drift to wipe it away.
- The pointer stirs the air, and the flakes drift along with it.
- A breeze that keeps turning, with gusts that blow powder off the drifts.
- It snows harder when it is snowing outside.
- Clicks go through it, it follows light and dark themes, and it stops while a window is fullscreen or animations are turned off.

## Install

```bash
omarchy plugin add https://github.com/Morfilio/snowdrift --enable
```

The first start compiles the snow, which takes a few seconds. That needs `gcc`, `pkgconf`, `wayland`, `wayland-protocols`, `json-c` and `libglvnd`; a notification names any that are missing. `jq` and `curl` fetch the weather. The build goes in `~/.cache/io.github.morfilio.snowdrift`.

## Update

```bash
omarchy plugin update io.github.morfilio.snowdrift
omarchy restart shell
```

## Weather

Every 15 minutes it asks [Open-Meteo](https://open-meteo.com) for the snowfall and wind at the place set in Omarchy's weather panel, or where `geo.omarchy.org` puts you if none is set. To turn that off, add `"weather": false` to the plugin's entry in `~/.config/omarchy/shell.json`:

```json
{ "id": "io.github.morfilio.snowdrift", "weather": false }
```

## Performance

A native Wayland client draws the snow at 60 frames a second and repaints only what moved. On a 4K screen with an NVIDIA card it takes about 3% of one CPU core with windows covering the desktop and 5% with the wallpaper showing. Hyprland takes about another 5% to compose the frames.

## Remove

```bash
omarchy plugin remove io.github.morfilio.snowdrift
rm -r ~/.cache/io.github.morfilio.snowdrift
```

## Credits

The falling snow and the way the pointer stirs it are modelled on the [Starlink](https://starlink.com) homepage. `native/wlr-layer-shell-unstable-v1.xml` comes from [wlr-protocols](https://gitlab.freedesktop.org/wlroots/wlr-protocols), © 2017 Drew DeVault, under the license at its top.

[MIT](LICENSE)
