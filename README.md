# Fire

A fire effect for the [Pimoroni Interstate 75 W](https://shop.pimoroni.com/products/interstate-75-w) (RP2350) driving a 128x64 HUB75 RGB LED matrix panel.

Pieced together from some code I found [here](https://lodev.org/cgtutor/fire.html), with a lot of tuning until I got the randomisation effect that I wanted. It started life on an Adafruit Matrix Portal and a 64x32 panel, using Adafruit's Protomatter library.

![](images/fire.jpg)

## How it works

The panel is driven by a small PIO + DMA driver (`src/hub75_pio.h`) instead of a bit-banged library. Protomatter doesn't work reliably on the RP2350, and PIO/DMA keeps the display refresh independent of the fire calculation. Colours are 10 bits per channel, which gives the flames much smoother gradients than the 5-6 bits per channel of the original.

The driver is adapted from [Pimoroni's HUB75 driver](https://github.com/pimoroni/pimoroni-pico/tree/main/drivers/hub75) (MIT) and the HUB75 PIO programs from Raspberry Pi's pico-examples (BSD-3-Clause). `src/hub75.pio.h` is generated from `src/hub75.pio`:

```
pioasm -o c-sdk src/hub75.pio src/hub75.pio.h
```

## Orientation

By default the fire is built for a panel mounted on its side, so the flames rise along the 128-pixel axis. For an upright panel, set `FIRE_ROTATED` to `0` in `src/main.cpp`, or add `-DFIRE_ROTATED=0` to `build_flags`.

## How to build and install

You need [PlatformIO](https://platformio.org/).

```
pio run
```

This produces `.pio/build/interstate75w/firmware.uf2`. Hold the BOOT button while connecting the board over USB, then copy that file to the `RP2350` drive that appears. The board reboots into the fire.

Power the panel from a proper 5V supply, as USB alone can't drive a 128x64 panel at full brightness.

## License

MIT, see [LICENSE](LICENSE). The HUB75 driver is adapted from Pimoroni and Raspberry Pi code, whose licences are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## The original

The Matrix Portal M4 / 64x32 version is in the git history, up to commit `c3cf942`.
