# Desempenho no Switch: clocks, ports parecidos e o que serve para o Sonic 4

Cada item é marcado como **fato** (documentação, código ou medição nossa), **relato** (alguém afirma, sem
medição que possamos conferir) ou **hipótese**. Medições nossas: Switch V1 (Erista), sem overclock.
Os números do jogo estão em [CPU_BENCHMARK.md](CPU_BENCHMARK.md).

## 1. Clocks

### Perfis oficiais

O sistema escolhe uma "configuração de desempenho" conforme o modo (portátil ou dock) e o que o aplicativo
declarou. Tabela da [documentação do switchbrew](https://switchbrew.org/wiki/PTM_services):

| Configuração | CPU (MHz) | GPU (MHz) | RAM (MHz) | Quando |
|---|---|---|---|---|
| `0x00020003` | 1020 | 307,2 | 1331,2 | Portátil, padrão. **É a que medimos** |
| `0x00020004` | 1020 | 384 | 1331,2 | Portátil, GPU maior |
| `0x92220008` | 1020 | 460,8 | 1331,2 | Portátil, GPU máxima |
| `0x00010001` | 1020 | 768 | 1600 | Só na dock |
| `0x92220009` / `0x9222000A` | 1785 | 76,8 | 1600 / 1331,2 | Reforço de CPU, para carregamentos |

- **Fato:** a CPU fica em 1020 MHz no portátil e na dock. A dock só aumenta GPU e memória.
- **Fato:** o reforço de CPU reduz a GPU ao mínimo ([`CpuBoostMode` 1](https://switchbrew.org/wiki/APM_services)).
  Serve para telas de carregamento, não para jogar.
- **Fato:** pela libnx, `appletSetCpuBoostMode` aceita só 0 e 1
  ([apm.h](https://switchbrew.github.io/libnx/apm_8h.html)).
- **Relato:** jogos comerciais usam 460 MHz de GPU no portátil e o reforço de CPU ao carregar
  ([Nintendo Life, sobre a análise da Digital Foundry](https://www.nintendolife.com/news/2019/05/digital_foundry_finds_mortal_kombat_11_also_using_switchs_boost_mode)).

### Padrão ou overclock

Os valores da tabela são perfis do próprio sistema. Outros valores, ou os mesmos fora do modo previsto,
são overclock. O [sys-clk](https://github.com/retronx-team/sys-clk/) lista os limites oficiais (CPU 1020,
GPU 460 no portátil e 768 na dock) e avisa que limita pedidos "to protect the battery from excessive
strain". Não usamos nem configuramos o sys-clk.

### Núcleos

**Fato:** o aplicativo tem três núcleos; o quarto fica com o sistema. Nosso teste confirmou 3 disponíveis.

### Decisão pendente do usuário

Nada disto foi ligado.

| Pedido oficial | Ganho esperado | Consumo | Risco |
|---|---|---|---|
| Reforço de CPU só nas telas de carregamento | Carregar mais rápido (CPU +75%) | Mais calor por poucos segundos | Animação da tela de carga pode cair, pois a GPU vai a 76,8 MHz |
| GPU 384 ou 460 MHz no portátil | Nenhum hoje: até 768 MHz deu só +0,5 FPS no teste | Maior o tempo todo | Gastar bateria sem ganho |

## 2. Ports e projetos comparáveis

**Não encontrei nenhum port de jogo de PS3 para Switch**, nem homebrew nem com análise técnica pública.

| Projeto | Origem | Vídeo no Switch | Resolução e FPS | O que ensina |
|---|---|---|---|---|
| [Unleashed Recompiled NX](https://www.gamebrew.org/wiki/Unleashed_Recompiled_Switch) | Recompilação de Xbox 360 | NVK | Relato: recomenda overclock e "30FPS 400p or lower" | O mais parecido conosco. Sem overclock, um jogo dessa geração é limitado pela CPU |
| [Marathon Recompiled NX](https://www.gamebrew.org/wiki/Marathon_Recompiled_NX_Switch) | Recompilação de Xbox 360 | NVK, Mesa 26.1.1 | Relato: overclock fortemente recomendado | O mesmo driver que usamos roda jogos inteiros |
| [DK64Recomp-NX](https://github.com/Trinalord777/DK64Recomp-NX) | Recompilação de N64 | OpenGL (GLideN64) | 960x720, 30 FPS | "At 60 fps the CPU clock matters most" |
| [BM64Switch](https://github.com/paulodiasred/BM64Switch) | Recompilação de N64 | OpenGL (Fast3D) | Relato: 60 FPS | Uma CPU de N64 traduzida cabe com folga |
| [RPCS3 em ARM64](https://rpcs3.net/blog/?p=2011) | Emulador de PS3 | — | Relato: [Raspberry Pi 5 com overclock, 272p a 30 FPS](https://www.tomshardware.com/video-games/playstation/sony-playstation-3-emulator-rpcs3-now-natively-supports-arm64-architecture-including-raspberry-pi-5) | Emular PS3 não caberia no Switch. Recompilar antes, no PC, é o que torna possível |

- **Fato:** o RPCS3 acelera a SPU em ARM com `SDOT`/`UDOT`
  ([Tom's Hardware](https://www.tomshardware.com/video-games/playstation/rpcs3-ps3-emulator-gets-cell-cpu-breakthrough-that-improves-performance-in-all-games)).
  Essas instruções são do ARMv8.2; o Cortex-A57 do Switch é ARMv8.0. **Não servem aqui.**
- **Relato:** jogos comerciais do Switch usam resolução dinâmica para segurar o tempo de quadro, como
  [Breath of the Wild](https://www.nintendolife.com/news/2017/03/zelda_breath_of_the_wild_uses_dynamic_resolution_scaling_to_maintain_performance).
- Distribuição de threads, áudio, cache e NEON desses ports não estão documentados nas páginas consultadas.
  Não tirei conclusões sobre eles.

## 3. O que vale para o Sonic 4

| # | Mudança | Ganho | Custo | Risco | Estado | Como medir |
|---|---|---|---|---|---|---|
| 1 | Runtime em Clang `-O3` com o perfil (PGO) do Android | Menus: 1,81 → 1,67 núcleo | Baixo | Baixo | Feito | Núcleos ocupados na mesma gravação |
| 2 | Não acordar threads quando ninguém espera | ~90% dos avisos eram inúteis | Baixo | Médio: aviso perdido trava | Feito | Contador `[switch-wake]` |
| 3 | Desenhar em 720p no portátil (o jogo usa 1080p) | Medido: 53,9 → 55,8 FPS na gravação; trecho leve de 58,1 para 59,9 | Baixo | Bordas mais simples | Feito | `RSX_VK_TARGET_RES=1080` contra `720` |
| 4 | Lista de shaders pronta | Fim das travadas de 300 a 400 ms | Baixo | Nenhum | Feito | Maior quadro |
| 5 | Prioridade maior para a thread principal | Medido: **piora**, 41,8 → 34,4 FPS no trecho pesado | Baixo | — | Descartado | Mesma gravação |
| 6 | Som SPU mais barato (11,5 ms por quadro) | O maior alvo isolado | Alto: custo espalhado por dezenas de rotinas, as 4 maiores somam 42% | Som diferente | A estudar | Perfil por amostras e comparação do som |
| 7 | Percurso dos comandos RSX (61% de um núcleo) | Médio | Médio | Imagem errada | A estudar | Perfil da thread `video clock` |
| 8 | ThinLTO no runtime | Medido: nenhum (41,8 → 41,2 e 59,9 → 59,7) | Médio | Compilação mais complexa | Descartado | Mesma gravação |
| 10 | Acesso à memória do jogo mais curto (`ppu_fx_ld32` e parentes) | ~40% do custo das threads de lógica e desenho está nessas funções auxiliares | Médio | Leitura especial perdida | Embutir foi pior (cache de instruções). Encurtar sem aumentar o código: a estudar | Mesma gravação |
| 11 | Desligar o descarte de objetos fora da tela | Medido: nenhum | — | — | Descartado | `PS3RECOMP_ENG_CULL=0` |
| 12 | Instruções vetoriais do PS3 em NEON, no lugar de laços por byte | Medido: mixer -11% | Baixo | Nenhum: conferido | Feito | Mesma gravação |
| 13 | Funções quentes lado a lado e visibilidade em NEON | Medido: thread de vídeo -6% | Baixo | Nenhum: conferido | Feito | Mesma gravação |
| 9 | Resolução dinâmica | Só ajuda se a GPU limitar | Médio | Imagem variando | Só se a dock precisar | Tempo de GPU na dock |
