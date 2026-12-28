# Ambiente de desenvolvimento

Versões em uso em 26/12/2026.

| Peça | Versão | Onde fica |
|---|---|---|
| Console | Switch V1 (Erista), firmware 22.5.0, Atmosphère 1.11.2, emuMMC | rede local |
| devkitA64 | GCC 15.2.0, r29.2-1 | `build/switch/devkitpro` |
| libnx | 4.12.0-1 | `build/switch/devkitpro/libnx` |
| Clang | NDK 28.2.13676358 (Clang 19) | SDK do Android |
| Podman | 4.9.3, sem root | só para o driver |
| Driver gráfico | NVK, Mesa 26.3.1 | `build/switch/nvk`; ver [NVK_BUILD.md](NVK_BUILD.md) |

O devkitPro fica dentro de `build/switch`, sem instalação no sistema. Os drivers e as bibliotecas gráficas do PC não são usados nem alterados.

## Antes de compilar
1. O código traduzido do jogo, gerado por `build-android.sh` (`build/android-aot`).
2. O executável original decifrado em `build/switch/game/self/EU_Retail.ELF`. Sem ele a compilação funciona, mas sem as chamadas nativas, e o jogo fica mais lento.
3. O driver compilado e o glslang para Switch (`build/switch/glslang/install`). Sem eles sai apenas o programa sem imagem.

## Compilar

    export DEVKITPRO=$PWD/build/switch/devkitpro
    export CLANG=<NDK>/toolchains/llvm/prebuilt/linux-x86_64/bin/clang++
    scripts/build-switch.sh

O resultado é `build/switch/sonic4-game.nro`. O runtime do Android é copiado para `build/switch/tree` na primeira vez e a compilação usa a cópia; `--refresh` faz uma nova.

## Enviar e testar
`scripts/switch_dev.py`, descrito em [DEV_LINK.md](DEV_LINK.md). Logo depois de enviar um programa, o cartão SD ainda está gravando: espere uns 20 segundos antes de medir. Uma execução iniciada sem essa espera teve pausas na abertura e invalidou a gravação de botões.

## Refazer o perfil de otimização
O compilador usa contagens de uma partida real (`runtime/switch/switch.profdata`). Uma função que muda de forma perde as suas. Depois de mudanças em código quente:
1. Compile com `configure.py --train <objetos do libclang_rt.profile>`.
2. Rode a fase no console. O programa grava `game/switch.profraw` ao terminar.
3. Converta com `llvm-profdata merge` e compile de novo com `NX_PROFDATA`.

## Testes no PC

    runtime/switch/tests/renderer.sh     # atalhos do renderizador contra o original
    runtime/switch/tests/scheduler.sh    # escalonador contra o original
    runtime/switch/tests/spu_lanes.sh    # otimizações do código da SPU
    python3 runtime/switch/dev/tests/test_devlink.py
