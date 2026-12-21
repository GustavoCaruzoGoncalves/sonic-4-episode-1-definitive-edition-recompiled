# Instalação — Sonic 4 Recompiled Beta

Esta é uma versão **Beta**, ainda em desenvolvimento. Ela não inclui arquivos do jogo, RAP nem chaves.

Você precisa da sua própria cópia legal de *Sonic the Hedgehog 4: Episode I* (EU, `NPEB00153`): o `.pkg` e o `.rap`.

Os dados pessoais ficam separados do programa:

| Sistema | Dados do usuário |
|---|---|
| Linux | `~/.local/share/Sonic4Recomp` (ou `$XDG_DATA_HOME/Sonic4Recomp`) |
| Windows | `%LOCALAPPDATA%\Sonic4Recomp` |
| Android | armazenamento interno do aplicativo |

Atualizar ou desinstalar o launcher **não apaga** configuração, biblioteca, saves, cache nem idioma.

## Linux portátil

1. Baixe `Sonic4-Recompiled-Linux-x86_64-Portable-v0.9.0-beta.1.tar.gz`.
2. Extraia e execute `Sonic4RecompLauncher`.
3. Se o jogo não iniciar, rode `./check-deps.sh`.

## Linux AppImage

```bash
chmod +x Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.1.AppImage
./Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.1.AppImage
```

## Linux Debian / Ubuntu / Mint

```bash
sudo apt install ./Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.1.deb
```

O launcher aparece no menu como **Sonic 4 Recompiled**.

Dependências: `libsdl2-2.0-0`, `libvulkan1`, `libgl1`, `libopengl0`, `libspirv-cross-c-shared0`.

Desinstalar:

```bash
sudo apt remove sonic4-recompiled
```

## Linux Fedora

```bash
sudo dnf install ./Sonic4-Recompiled-Linux-x86_64-v0.9.0-beta.1.rpm
```

Dependências: `SDL2`, `vulkan-loader`, `mesa-libGL`, `spirv-cross`.

## Windows portátil

Extraia `Sonic4-Recompiled-Windows-x64-Portable-v0.9.0-beta.1.zip` e abra `Sonic4RecompLauncher.exe`.

## Windows instalador

Execute `Sonic4-Recompiled-Windows-x64-Setup-v0.9.0-beta.1.exe`. A instalação é por usuário, em `%LOCALAPPDATA%\Programs\Sonic4Recomp`, com atalho no menu Iniciar. A desinstalação remove o programa e preserva `%LOCALAPPDATA%\Sonic4Recomp`.

## Android

Instale `Sonic4-Recompiled-Android-ARM64-v0.9.0-beta.1.apk`. Atualizações posteriores precisam da mesma assinatura. Se a assinatura for diferente, o aplicativo informa o erro e **não** desinstala a versão existente.

## Importação

No launcher, escolha um ZIP com PKG + RAP ou os dois arquivos separados. Não é necessário fornecer um arquivo `.keys`. A primeira importação precisa de rede.
