# Cryptex

A Pebble watchface made of block digits, like the rings of a cryptex. The middle row is the
time; the rows either side show the date, battery, temperature or steps; the top and bottom rows
are random digits. Each column spins like a ring, neighbouring columns in opposite directions.

- **Grid:** four columns by five rows of block digits. Glyphs are as wide as the gaps between
  them, and every cell is full. The three middle rows are white; the top and bottom rows are
  grey random digits hanging off the screen.
- **Rows:** the rows above and below the time can each be weekday and day (`FR27`), date
  (`11/27`), year, battery and temperature together (`8541`), temperature, battery, steps,
  random digits or blank. Battery digits are yellow, or orange at 30% and below (white on
  black-and-white watches).
- **Look:** the time row can be left plain or marked with a solid bar or an outline in a colour
  of your choice. The spinning animation can be switched off.
- **Phone link:** when the phone disconnects the watch buzzes and the row above the time reads `NOBT`.
- **Temperature:** from [Open-Meteo](https://open-meteo.com) using the phone's location, refreshed
  every 30 minutes. Location and weather are only looked up when a row shows the temperature.
- The digits are drawn in code, so there are no font resources and it scales to every Pebble.

## Build and install

    pebble build
    pebble install --emulator emery        # Time 2 emulator
    pebble install --adb <device-serial>   # watch, through a USB-connected Android phone

## Credits

The design follows [Slides of Time](https://apps.repebble.com/slides-of-time_555283c7efff0cc8e50000b0)
by Morris, itself based on the Enigma watchface by Alex Kirov and Neal Patel shown during the
Pebble Time Kickstarter. The code and glyphs here are written from scratch.

## Licence

MIT; see `LICENSE`.
