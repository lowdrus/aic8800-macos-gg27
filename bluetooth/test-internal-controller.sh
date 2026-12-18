#!/bin/bash
# GG27: experimental AIC8800 controller-name test. No NVRAM or Windows disk writes.
set -euo pipefail
EFI=/Volumes/EFIM2
DEV=/dev/disk1s1
OC="$EFI/EFI/OC"
INFO="$OC/Kexts/AIC8800BTInjector.kext/Contents/Info.plist"
URL="https://raw.githubusercontent.com/lowdrus/aic8800-macos-gg27/9d4565313d4b5ea2a01ab15aa9bce4ec8304c4af/bluetooth/AIC8800BTInjector.kext/Contents/Info.plist"
SHA="9058a2e5b77453d0bb114fd3a4919a7a3370d0d16979d3fdac6c103d9a0d6c60"
fail() { printf 'ABORTADO: %s\n' "$*" >&2; exit 1; }
[ "$(/usr/bin/sw_vers -buildVersion)" = "26B131" ] || fail "build diferente de 26B131"
[ "$(/usr/bin/uname -m)" = x86_64 ] || fail "arquitetura diferente de x86_64"
# Verify the physical target before any write; never guess disk number.
DISK_INFO="$(/usr/sbin/diskutil info disk1)" || fail "não foi possível identificar disk1"
printf '%s\n' "$DISK_INFO" | grep -Ei 'Device / Media Name:.*KNUP M2 SATA 128GB' >/dev/null || fail "disk1 não confirmado como KNUP M2 SATA 128GB"
PART_INFO="$(/usr/sbin/diskutil info disk1s1)" || fail "não foi possível confirmar disk1s1"
printf '%s\n' "$PART_INFO" | grep -Ei 'Partition Type:.*EFI' >/dev/null || fail "disk1s1 não confirmado como EFI"
if ! /sbin/mount | grep -F "$DEV on $EFI (" >/dev/null; then
  if /sbin/mount | grep -F " on $EFI (" >/dev/null; then fail "$EFI já está ocupado por outro volume"; fi
  sudo mkdir -p "$EFI"
  sudo /sbin/mount_msdos "$DEV" "$EFI"
fi
/sbin/mount | grep -F "$DEV on $EFI (" >/dev/null || fail "montagem não confirmada"
[ -f "$OC/config.plist" ] && [ -f "$INFO" ] && [ -d "$OC/Kexts/itlwm.kext" ] || fail "estrutura esperada não encontrada"
[ ! -L "$INFO" ] || fail "Info.plist é um link"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$INFO")" = com.lowdrus.driver.AIC8800BTInjector ] || fail "injetor não é o esperado"
HAVE="$(/usr/bin/shasum -a 256 "$INFO" | awk '{print $1}')"
if [ "$HAVE" = "$SHA" ]; then
  printf 'O injetor candidato já está presente. Desligue o PC e faça boot a frio.\n'; exit 0
fi
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$INFO")" = 0.2.0 ] || fail "versão atual não é 0.2.0; revisão manual necessária"
STAMP="$(date +%Y%m%d-%H%M%S)"
BACKUP="$OC/Backups/BT-GG27-$STAMP"
mkdir -p "$OC/Backups"
mkdir "$BACKUP"
cp "$OC/config.plist" "$BACKUP/config.plist"
cp "$INFO" "$BACKUP/Info.plist"
cmp "$INFO" "$BACKUP/Info.plist"
cmp "$OC/config.plist" "$BACKUP/config.plist"
NEXT="$INFO.next-$STAMP"
trap 'rm -f "$NEXT"' EXIT
/usr/bin/curl -fLSs --connect-timeout 15 --max-time 60 "$URL" -o "$NEXT"
[ "$(/usr/bin/shasum -a 256 "$NEXT" | awk '{print $1}')" = "$SHA" ] || fail "SHA-256 inesperado"
 /usr/bin/plutil -lint "$NEXT"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$NEXT")" = 0.3.1 ] || fail "versão candidata inesperada"
[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$NEXT")" = com.lowdrus.driver.AIC8800BTInjector ] || fail "identificador candidato inesperado"
mv -f "$NEXT" "$INFO"
[ "$(/usr/bin/shasum -a 256 "$INFO" | awk '{print $1}')" = "$SHA" ] || fail "falha ao validar arquivo instalado; restaure backup"
cmp "$OC/config.plist" "$BACKUP/config.plist"
sync
printf '\nCANDIDATO INSTALADO (não validado em hardware).\nBackup: %s\n' "$BACKUP"
printf 'Desligue, retire o PC da tomada por 30 segundos e ligue pelo OpenCore do M.2.\n'
printf 'Após o boot: system_profiler SPBluetoothDataType\n'
printf 'Rollback, com a EFI do M.2 montada: cp "%s/Info.plist" "%s"\n' "$BACKUP" "$INFO"
