# Arquitetura do target Switch

O jogo é o mesmo código traduzido (AOT) do Android, ligado ao mesmo runtime e ao mesmo renderizador Vulkan. `runtime/switch` contém só o que o console exige e as otimizações dele. **Nenhum arquivo das outras plataformas é modificado.**

## Do código original ao NRO

    código traduzido + runtime Android + runtime comum      (cópia em build/switch/tree)
            │  configure.py: mudanças em cópias, feitas na compilação
            ▼
    Clang com perfil (jogo, SPU, runtime)  +  GCC (runtime/switch)
            │  libnx, SDL2, NVK, glslang
            ▼
    sonic4-game.nro

`patch_sources.py` troca trechos exatos. Se o arquivo original mudar e o trecho não existir mais, a compilação para com erro.

## Peças próprias

| Peça | Arquivo | Por que existe |
|---|---|---|
| Memória do jogo | `src/nx_memory.c` | Reserva 4 GiB e ocupa blocos de 2 MiB quando usados. O Horizon não faz isso sozinho |
| Exceções | `src/nx_exception.s`, `src/nx_crash.c` | Primeiro acesso a um bloco; relatório de falha |
| Threads | `src/nx_threads.c` | Prioridades para 3 núcleos, avisos sem chamada ao sistema quando ninguém espera |
| Arquivos | `src/nx_posix.c` | `rename` não substitui um arquivo no cartão SD |
| Tela | `src/nx_window.c` | Janela nativa; 720p no portátil, 1080p na dock |
| Som | `src/nx_audio.c` | O driver da SDL atrasava cada vez mais |
| Controles, vibração, toque | `src/nx_input.cpp`, `touch/` | Uma thread junta as fontes, e uma não anula a outra |
| Registro | `src/nx_log.c` | Memória primeiro, cartão depois |
| Controle pelo PC | `dev/` | [DEV_LINK.md](DEV_LINK.md) |

## Transformações do código do jogo

| Passo | Efeito |
|---|---|
| `experiments/ppu-whole-program` | Funções da PPU recebem argumentos e devolvem resultados em registradores reais |
| `vmx_neon.py` | Instruções vetoriais da PPU em NEON |
| `spu_lanes.py`, `spu_vector.py` | Registradores da SPU sem idas à memória |
| `quiet.py` | Diagnósticos que ninguém liga no console viram constantes |
| `hot_functions.ld` | Funções quentes próximas na memória |

## Threads principais

| Thread | Trabalho |
|---|---|
| `ppu main` | lógica do jogo |
| `ppu DRAW_THREAD` | monta os comandos gráficos |
| `video clock` | lê os comandos, prepara os desenhos e grava o Vulkan |
| `spu CriSr` | decodifica o som |
| `ppu _cellsurMixerMain` | mistura o som |

As de som têm prioridade maior, porque cada bloco tem prazo. As demais dividem os três núcleos.

## Saves
`game/gamedata`: escrita em arquivo temporário, cópia do anterior e recuperação ao abrir, se a troca foi interrompida.

## O que mudou da arquitetura prevista
O relatório inicial recomendava o runtime do Android com Vulkan pelo NVK, se ele se mostrasse viável. Foi, e a escolha se manteve. A previsão de que a CPU seria o maior risco também se confirmou: a GPU tem folga em 720p, e o trabalho de otimização é quase todo na CPU.
