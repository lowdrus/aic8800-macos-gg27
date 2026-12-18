# GG27 Bluetooth — teste de identificação do controlador (26B131)

## Estado
**Candidato experimental; NÃO instalado, NÃO validado em hardware.** Branch isolada, sem alteração em main ou itlwm-heliport. A revisão é de um injetor codeless, portanto não precisa de compilação do driver Wi-Fi nem de BlueToolFixup.

## Evidências no ASUS Z97M-PLUS/BR
- Host macOS 27.2.1, build 26B131, x86_64.
- IORegistry: IOUSBHostDevice AIC 8800D80, VID 0xa69c, PID 0x8d81, classe 0xef, interfaces 0 e 1 Bluetooth (classe 0xe0, subclasse/protocolo 1), interface 2 Wlan com AicItlwmUSBNub/itlwm/en0. O dispositivo e as interfaces já exibem as propriedades idVendor, idProduct e USB Vendor Name.
- A fatia x86_64 de /usr/sbin/bluetoothd contém as referências no fluxo GetProductAndVendorID: IOServiceMatching(IOUSBHostDevice), IORegistryEntryCreateCFProperties (0x100107171), CFDictionaryGetValue para USB Vendor Name, USB Product Name, idVendor e idProduct (0x1001071a9–0x1001071f3), CFNumberGetValue para os identificadores (0x10010723a/0x100107256).
- O log usa CFStringGetCStringPtr (0x1001072d5/0x1001072e9), que pode retornar null mesmo quando há uma CFString: não é prova suficiente de que a propriedade inexista.
- CFStringCompare (0x100107384) compara o nome de produto contra a constante exata "Bluetooth USB Host Controller" (0x1009965e3). A igualdade entra na seleção do controlador interno (0x100107423); o outro ramo consulta as interfaces e registra candidatos externos. O briefing contém repetidas mensagens "Use internal Bluetooth USB Host Controller" sem obtenção dos identificadores. O injetor atual atribui "AIC8800 Bluetooth", nome diferente.
- Hipótese de trabalho: a aplicação do nome interno exato permite a seleção, sem falsificar VID/PID e sem alterar o perfil da interface Wi-Fi. Outros obstáculos poderão aparecer depois, inclusive firmware de BT e comandos HCI.

## Mudança
A versão 0.3.1 altera somente os valores USB Product Name e kUSBProductString das duas personalidades IOUSBHostDevice e os identificadores de versão. As personalidades de interface e os VID/PID ficam iguais. plutil -lint: OK. SHA-256 do Info.plist candidato: 9058a2e5b77453d0bb114fd3a4919a7a3370d0d16979d3fdac6c103d9a0d6c60.

## Instalação experimental
No Terminal do ASUS, executar o instalador fixado ao commit:
```bash
/bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/lowdrus/aic8800-macos-gg27/53efc05155249f5f4cc1e9dcc8157f47fbc3cc77/bluetooth/test-internal-controller.sh)"
```
O script verifica build, arquitetura, identificação do disco KNUP M2 SATA 128GB e EFI, estrutura OpenCore e versão do injetor; monta só disk1s1 com mount_msdos se necessário, guarda o config.plist e Info.plist na própria EFI, valida SHA-256 e sintaxe e instala somente o Info.plist. Não toca no disk0, NVRAM, itlwm ou config ativo. Caso a identidade do disco não seja confirmada, aborta. A troca requer boot a frio realizado pelo usuário. O script imprime o caminho de rollback e não reinicia a máquina.

Após o boot: verificar system_profiler SPBluetoothDataType, ioreg e o log do bluetoothd; só considerar resolvido quando o controlador tiver um endereço válido, State On, descoberta e pareamento real, e Wi-Fi permanecer conectado. Se falhar, usar rollback impresso, fazer boot a frio e investigar a próxima falha HCI.

## GPU
O host reporta NVIDIA 0x10de:0x1401, 3 MB VRAM e nenhum kext carregado. O Mac atual não contém AppleIntelHD5000Graphics.kext nem AppleIntelFramebufferAzul.kext. A aceleração GTX 960 Maxwell no Golden Gate não está demonstrada; não instalar Web Drivers antigos de forma especulativa. A rota de experimentação sem comprar GPU é Intel HD 4600, mas exige ativar a iGPU na BIOS, conectar o monitor à placa-mãe, confirmar dispositivo PCI, e portar o conjunto de patches Haswell ao HAO. Root patches modificam o macOS fora da EFI e exigem autorização prévia. O HAO upstream demonstra HD 4000, não prova compatibilidade Haswell nessa configuração. Nenhum patch de GPU foi aplicado.

## Limites de execução
O Codex consegue ler o estado do host e escrever a branch GitHub, mas o ambiente de execução bloqueia sudo, diskutil e log show. A EFI não está montada. O teste físico e a senha sudo dependem do usuário. Não houve escrita em EFI, disco Windows, NVRAM ou sistema.
