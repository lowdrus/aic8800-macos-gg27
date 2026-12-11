# AIC8800D80 Wi-Fi + Bluetooth for macOS 27 Golden Gate (HAO)

Driver for the AICSemi AIC8800D80 USB dongle ("Driver Free WiFi 6 BT+AX900", `1111:1111` → `a69c:8d80` → `a69c:8d81`)
on **macOS 27.2.1 Golden Gate (26B131) installed on an Intel PC through [HAO](https://github.com/lythka/hao-patcher)**.

Why "Tahoe" still appears in the code: macOS 27 has no Intel Wi-Fi stack of its own. HAO runs the Darwin 27 kernel
with the **Intel kernel extensions, IO80211Family and airportd taken from macOS 26 Tahoe**. This driver plugs into that
Tahoe Wi-Fi stack, so it is built from the AirportItlwm-**Tahoe** base, and the Xcode target is still called
`AirportItlwm-Tahoe`. The target system is Golden Gate.

Based on [kraveyard/AIC8800-macOS](https://github.com/kraveyard/AIC8800-macOS) v0.1.0 and its PR #2, with:
Pandora `1111:1111` mode switch, the `a69c:8d81` personality, chip revisions U02/U03, `MaxKernel 26.99.99`, and a
BlueToolFixup patch for the macOS 27 `bluetoothd` (folder `bluetooth/`).

**Status: experimental, not tested on hardware yet.** Expect kernel panics; keep a spare EFI.
See [OPENCORE-GG27.md](OPENCORE-GG27.md) for OpenCore entries, boot-args and NVRAM.

* [Original user guide](docs/README.md) · [Protocol notes](docs/PROTOCOL.md)

## Build

Build on macOS with Xcode 26:

```
cd third_party/airportitlwmtahoe/src/airportitlwmtahoe/src/itlwm
xcodebuild -project itlwm.xcodeproj -target AirportItlwm-Tahoe -configuration Release \
  SYMROOT=$PWD/build OBJROOT=$PWD/build/obj CODE_SIGNING_ALLOWED=NO
```

The optional stage-2 diagnostic kext builds with `kext/build.sh`.

## Firmware and licence

The driver code is GPL-2.0 (see `LICENSE`). The AIC8800 firmware embedded in
`hal_aic/AICLoaderSeq.h` is AICSemi's proprietary firmware and is not covered by
the GPL. It is included here for interoperability, so that the built kext works
out of the box. AIC has not published an explicit redistribution licence; if you
are the rights holder and want it removed, open an issue and it will be taken
down promptly. See `NOTICE` for the full third-party list.

Usbmon captures are not distributed with this repository: they contain WPA2
session keys and device identifiers.
