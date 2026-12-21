# Sonic 4 Recompiled

Recompilação nativa, não oficial e feita por fãs de **Sonic the Hedgehog 4: Episode I**
(PlayStation 3, EU, `NPEB00153`) para **Windows x64**, **Linux x86-64** e **Android ARM64**.

> **Beta (`0.9.0-beta.1`).** Esta versão ainda está em desenvolvimento. Espere bugs,
> travamentos e recursos incompletos. Leia [Problemas conhecidos](#problemas-conhecidos)
> e [CHANGELOG.md](CHANGELOG.md) antes de instalar.

Este projeto **não inclui arquivos do jogo, assets nem chaves de PlayStation 3**.
Para jogar você precisa da sua própria cópia legal: o `.pkg` da PSN e a licença `.rap`.
A importação pede somente esses dois arquivos, juntos em um ZIP ou separados.
Detalhes em [docs/KEYS.md](docs/KEYS.md).

Não afiliado, endossado ou patrocinado por SEGA, Sonic Team ou Sony Interactive Entertainment.

A apresentação das releases segue o mesmo cuidado de distribuição de projetos como o
[Project Vekta](https://github.com/gustavomorinaga/project-vekta): pacotes por plataforma,
instruções claras e nenhum arquivo proprietário.

## O que é

O código PowerPC (PPU) e SPU do jogo é traduzido antecipadamente para C/C++ e ligado a
um runtime nativo (Vulkan ou OpenGL, áudio, input, saves). Não há emulador nem JIT em execução.

| Componente | Caminho |
|---|---|
| Launcher Windows/Linux | `launcher/` |
| Preparação PKG + RAP | `prep/` |
| Runtime Windows | `runtime/windows/` |
| Runtime Linux | `runtime/linux/` |
| Runtime Android | `runtime/android/` |
| App Android | `android/` |
| Empacotamento | `packaging/`, `scripts/package-linux.sh`, `scripts/package-windows.sh` |

## Requisitos

- Sua cópia de Sonic the Hedgehog 4: Episode I EU (`NPEB00153`) e o `.rap`.
- **Windows**: Windows 10/11 x64, GPU com Vulkan ou OpenGL 3.3, [VC++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- **Linux**: x86-64, SDL2, Vulkan loader, OpenGL, SPIRV-Cross. Veja `packaging/linux/check-deps.sh`.
- **Android**: Android 10+, ARM64, Vulkan.

A primeira importação precisa de rede para obter as fontes públicas do `key_vault` do RPCS3.
As importações seguintes reutilizam o cache local.

## Download

As builds Beta ficam na página de [Releases](../../releases), marcadas como pré-lançamento.

### Linux

- `Sonic4-Recompiled-Linux-x86_64-Portable-v0.9.0-beta.1.tar.gz` — versão portátil
- `Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.1.AppImage` — portátil com execução simples
- `Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.1.deb` — Debian, Ubuntu, Linux Mint
- `Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.1.rpm` — Fedora e compatíveis

### Windows

- `Sonic4-Recompiled-Windows-x64-Portable-v0.9.0-beta.1.zip` — versão portátil
- `Sonic4-Recompiled-Windows-x64-Setup-v0.9.0-beta.1.exe` — instalador por usuário

### Android

- `Sonic4-Recompiled-Android-ARM64-v0.9.0-beta.1.apk`

Cada release inclui `SHA256SUMS.txt`.

Guia completo: [docs/INSTALL.md](docs/INSTALL.md) e [docs/UPDATE.md](docs/UPDATE.md).

## Diferença entre os formatos

| Formato | Quando usar | Dados pessoais |
|---|---|---|
| Portátil Linux/Windows | Testar sem instalar | Ficam no perfil do usuário, não na pasta do programa |
| AppImage | Linux sem pacote do sistema | Idem |
| `.deb` / `.rpm` | Instalação no menu de aplicativos | Preservados ao atualizar ou remover o pacote |
| Instalador Windows | Atalhos e desinstalação pelo sistema | `%LOCALAPPDATA%\Sonic4Recomp` permanece |
| APK Android | Instalação no aparelho | Dados do app permanecem na atualização com a mesma assinatura |

## Como jogar

1. Instale ou extraia o pacote da sua plataforma.
2. Abra o launcher.
3. Importe um ZIP com PKG + RAP, ou os dois arquivos separados.
4. Aguarde a preparação e pressione **Jogar**.

Idiomas do launcher: English, Português (Brasil), Português (Portugal), Español, Français, Deutsch, Italiano, 日本語, 한국어, 简体中文, 繁體中文, Русский, Nederlands, Polski, Türkçe, Українська.

## Problemas conhecidos

- Versão Beta, ainda em desenvolvimento.
- Apenas a edição EU (`NPEB00153`) é suportada.
- Recursos online (Leaderboards/PSN) não funcionam.
- A primeira importação precisa de rede.
- Atualizações `.deb`/`.rpm` pedem autorização do sistema.
- No Android, uma assinatura diferente impede a atualização; o app não desinstala a versão anterior.

## Compilação

Veja [BUILDING.md](BUILDING.md).

```bash
./scripts/build-linux.sh --with-launcher
./scripts/package-linux.sh
```

## Licença

O código deste projeto está sob a [licença MIT](LICENSE). Componentes de terceiros mantêm as próprias licenças em [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

"Sonic the Hedgehog" e "SEGA" são marcas da SEGA Corporation. "PlayStation" e "PS3" são marcas da Sony Interactive Entertainment.
