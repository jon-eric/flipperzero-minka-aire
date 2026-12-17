# Minka-Aire remote for Flipper Zero

Controls older Minka-Aire ceiling fans and their lights from a Flipper Zero. It generates the
remote's signals itself, so there is nothing to record first.

Tested with WC210 remotes and their fans, on Unleashed firmware 0.97.

## Supported fans

| Remote                                             | Supported |
| -------------------------------------------------- | --------- |
| WC210: red LED, "32-bit", 16 DIP switch settings   | Yes       |
| WCS212, WCS213: green LED, "256-bit"               | No        |

The remote transmits at 303.875 MHz. Stock Flipper firmware blocks transmitting there in some
regions, including the US. The app respects that and shows a message instead of transmitting.

## Using it

```
Light   <   Lower    >
Fan     <   Medium   >
Room    <   Dining   >
```

Up and down pick a row, left and right change its value, and OK acts on it:

- **Light:** tap to toggle, hold to dim or brighten.
- **Fan:** set the fan to the speed shown.
- **Room:** add, rename, or delete rooms, and set their addresses.

Changing a value never transmits. The fan doesn't report back, so the screen shows what you have
picked, not what the fan is doing.

### Setting a room's address

Each fan has an address, set by the DIP switches in its remote. Open the room, choose **Learn from
remote**, and hold any button on the original remote close to the Flipper. Without the remote, you
can step through the 64 possible addresses by hand.

Rooms are saved on the SD card in `apps_data/minka_aire_remote/rooms.conf`.

## Building

Install [uFBT](https://github.com/flipperdevices/flipperzero-ufbt), then run these from this
directory:

```
ufbt update --index-url=https://up.unleashedflip.com/directory.json   # Unleashed SDK
ufbt                                                                  # build to dist/
ufbt launch                                                           # install over USB and run
```

For stock firmware, use `ufbt update` without the `--index-url`.

### Tests

The protocol code has no Flipper dependencies, so its tests run on a PC with any C compiler:

```
cc -std=c11 minka_protocol.c tests/test_protocol.c -o test_protocol && ./test_protocol
```

Pass it RAW `.sub` recordings of your own remote to also check that the encoder produces the same
waveforms. `tools/decode_sub.py` prints the button presses in a recording.

## Protocol

303.875 MHz, OOK. The frame layout is the same as a Holtek HT12E encoder's: a short high sync
pulse, then 12 bits, most significant first.

| Part             | Low    | High   |
| ---------------- | ------ | ------ |
| Sync             |        | 336 µs |
| `0`              | 336 µs | 672 µs |
| `1`              | 672 µs | 336 µs |
| Gap after frame  | 11.8 ms |       |

The first 6 bits are the address. Every one seen so far starts with `0` and ends with `1`, which
suggests that the four bits in between are the DIP switches.

The last 6 bits are the buttons, where `0` means pressed:

| Button      | Bits     |
| ----------- | -------- |
| Upper light | `110110` |
| Lower light | `111110` |
| Fan off     | `111101` |
| Fan low     | `110111` |
| Fan medium  | `101111` |
| Fan high    | `011111` |
| Released    | `111111` |

The remote repeats the button's frame for as long as it is held, then usually sends 2 to 4 released
frames. A quick tap is 5 to 9 button frames.

Upper light pulls two lines low, and one of them is fan low. If the two lines don't release
together, a real remote can send a stray fan low frame. The app never sends it.

Flipper's Sub-GHz app decodes these frames as 12-bit CAME. Check the key before saving one: if it
ends in `3F`, `7F`, `BF`, or `FF`, it is the released frame, and sending it does nothing.

## License

[MIT](LICENSE)
