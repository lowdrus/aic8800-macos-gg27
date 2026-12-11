# AIC8800D80 no macOS 27 (HAO) – instruções de teste

Build deste repositório: `AirportItlwm.kext` (base AirportItlwm-Tahoe + backend AIC8800 do
kraveyard/AIC8800-macOS + PR #2 UGREEN/scans), com:

- cadeia do dongle "Driver Free WiFi 6 BT+AX900": `1111:1111` (CD, CDBs vendor F3/F2) → `a69c:8d80` (bootloader) → `a69c:8d81` (Wi-Fi na interface 2);
- chip aceito: revisões U02 e U03 (mesmo firmware no driver Linux); a variante H é recusada; o log mostra a revisão;
- `1111:1111` só é tocado se o nome do produto USB parecer AIC (88M80, 8BM80, AIC, WIFI6...).

## OpenCore (`Kernel -> Add`)

| Chave | Valor |
|---|---|
| BundlePath | `AirportItlwm.kext` |
| ExecutablePath | `Contents/MacOS/AirportItlwm` |
| PlistPath | `Contents/Info.plist` |
| Arch | `x86_64` |
| MinKernel | `25.0.0` |
| MaxKernel | `26.99.99` (GG27 usa kernel Darwin 27 = 26.x com IO80211Family do Tahoe) |
| Enabled | `true` |

Não carregar outro AirportItlwm/itlwm ao mesmo tempo. Testar primeiro na VM com o dongle em passthrough.
Boot-args de depuração: `-v keepsyms=1 debug=0x100`.

## Log

```
sudo log show --last 10m --style compact --predicate 'eventMessage CONTAINS "AIC8800"'
```

Esperado: `vendor mass-storage mode` → `vendor eject (F3/F2) starting` → `bootloader mode` →
`chip id ..., revision 07 (U03), same firmware, continuing` → `firmware uploaded (562 frames)` → `firmware up, registering`.

## Bluetooth

Ainda não incluído neste kext. Depois do firmware, o dongle expõe BT HCI padrão (classe E0/01/01) nas interfaces 0/1.
Plano: BlueToolFixup + NVRAM (`bluetoothExternalDongleFailed=00`, `bluetoothHostControllerSwitchBehavior=always`,
`bluetoothInternalControllerInfo=0000…`), seguindo yokitea/aic8800-macos (provado no Sequoia). Não testado no GG27.

## Bluetooth (build `bluetooth.yml`)

Verificado (só leitura) no slice x86_64 do `bluetoothd` do macOS 27.2 (26B131, SOURCE_VERSION 2701.7.2), que roda nativo em Intel:
os patches do BlueToolFixup (vendor check, bad chipset 1999 e 5999, SkipUpdateFilePath no BlueTool) e os patches AIC
(bmRequestType 0x21→0x20, external dongle failed, LE_Read_Buffer_Size V1 com offsets novos 0x6D/0x29) têm exatamente 1 ocorrência cada.

Kexts (ordem no OpenCore): `Lilu.kext` → `BlueToolFixup.kext` (deste build) → `AIC8800BTInjector.kext` → `AirportItlwm.kext`.
Os dois de BT com `MaxKernel` `26.99.99`.

boot-args: `-btlfxaic -btlfxboardid -btlfxbeta -lilubetaall` (o `-btlfxaicadv` só se o BT falhar ao ligar com erro de advertising).

NVRAM `7C436110-AB2A-4BBB-A880-FE41995C9F82`: `bluetoothExternalDongleFailed` = `00` (Data),
`bluetoothHostControllerSwitchBehavior` = `always` (String), `bluetoothInternalControllerInfo` = 16 bytes zero (Data).
