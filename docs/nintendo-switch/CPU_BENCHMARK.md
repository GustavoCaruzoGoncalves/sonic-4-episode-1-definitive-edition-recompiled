# Medição do processador (jogo real, sem imagem)

26/12/2026, Switch V1 (Tegra X1), 1020 MHz, três núcleos, sem overclock. `sonic4-cpu.nro` repete a gravação
`bench.rec` (2.745 quadros: abertura, menus e fase). Código PPU/SPU AOT, som e comandos RSX rodam como no jogo;
os desenhos são contados e descartados. **O custo do renderer Vulkan não está aqui.**

| Trecho | Média | Pior segundo | Núcleos ocupados (pico) | Mediana do p95 | Quadro mais longo |
|---|---|---|---|---|---|
| Menus (26 s) | 59,9 fps | 58,9 | 1,52 (2,24) | 16,7 ms | 50,1 ms |
| Fase (15 s, 290 desenhos/quadro) | 56,9 fps | 51,6 | 2,55 (2,86) | 30,6 ms | 37,0 ms |

Uma execução; falta repetir para conhecer a variação.

| Thread, na fase | % de um núcleo |
|---|---|
| `DRAW_THREAD` | 81 |
| SPU `CriSr` (som) | 76 |
| `ppu main` | 40 |
| `_cellsurMixerMain` (som) | 35 |
| `video clock` (comandos RSX) | 13 |

Memória: 538 MiB para o jogo e 630 MiB de heap, de 3.189 MiB.

## Leitura
- O código AOT funciona no Tegra X1 e segue a gravação até o fim.
- Ainda não segura 60 fps na fase, e o renderer vai somar trabalho.
- O som usa cerca de 1,1 núcleo. É o primeiro alvo.

## Erros encontrados até aqui
1. **Memória:** o runtime abre os 4 GiB com um só `mprotect`; a camada do Switch tentava ocupar tudo. Agora isso é só reserva.
2. **Variáveis por thread:** o Clang lê `TPIDR_EL0`, que a libnx não preenche. Cada thread o preenche ao começar.
3. **Tiles comprimidos:** o teste sem imagem não tem motor de desenho para responder à troca. Resolvido no módulo de medição.

Repetir: `scripts/switch_dev.py test build/switch/sonic4-cpu.nro --get game/bench.csv` e depois `scripts/switch_bench_report.py PASTA`.

## Jogo completo, gravação alinhada à fase (26/12/2026)

Splash Hill Zone Act 1, Switch V1 no portátil, carregando, sem overclock (1020/307,2/1331,2 MHz).
A gravação espera o começo da fase (`NX_REPLAY_GATE`), então os desenhos por quadro coincidem entre as
execuções. Uma execução de cada; diferenças abaixo de ~1 FPS não querem dizer nada.

- **Pesado**: segundos 5 a 11 da fase, até 232 desenhos por quadro.
- **Leve**: do segundo 16 em diante. Nesta gravação o Sonic fica preso no primeiro loop, então este trecho
  não representa o resto da fase.

| Variante | Pesado (FPS) | Pior segundo | Leve (FPS) | Núcleos ocupados (leve) | Maior quadro (ms) |
|---|---|---|---|---|---|
| 1080p | 38,9 | 29,7 | 58,1 | 2,84 | 70,9 |
| **720p (usada no portátil)** | **41,8** | **31,1** | **59,9** | **2,75** | **64,7** |
| 720p, ThinLTO | 41,2 | 31,4 | 59,7 | 2,77 | 74,4 |
| 720p, prioridade maior na thread principal | 34,4 | 23,5 | 58,9 | 2,76 | 80,9 |
| 720p, sem descartar objetos fora da tela | 39,4 | 30,0 | 59,8 | 2,75 | 60,9 |

Tempo de processador por quadro, em ms (720p):

| Thread | Leve | Pesado |
|---|---|---|
| Som SPU | 11,5 | 21,0 |
| Desenho (`DRAW_THREAD`) | 11,0 | 14,7 |
| Comandos de vídeo e Vulkan (`video clock`) | 10,0 | 13,5 |
| Mixer de som | 6,0 | 8,8 |
| Lógica | 5,6 | 11,6 |

A 60 FPS há 50 ms de processador por quadro nos três núcleos. O trecho leve usa cerca de 46, sem folga.
O pesado precisa de mais do que isso, e o limite ali é a CPU. Temperatura do chip: 44 a 49 °C.

As medições anteriores a esta seção não alinhavam o começo da fase e não devem ser comparadas entre si.

## Segunda rodada: código e clocks (26/12/2026, tarde)

Gravação nova, que repete o botão de início e se alinha à fase (`NX_REPLAY_GATE=3000`). Uma execução de cada.
"FPS pesado" e "leve" como na seção anterior; tempos em ms de processador por quadro.

| Variante | Pesado | Leve | Vídeo | Desenho | Mixer | Decisão |
|---|---|---|---|---|---|---|
| Base (720p) | 39,3 | 59,8 | 9,83 | 11,07 | 6,02 | |
| Leituras de memória embutidas no código | 35,6 | 56,0 | 9,94 | 12,94 | 6,40 | Descartada: pior |
| O mesmo com `-O2` | 35,1 | 55,0 | 9,97 | 12,99 | 6,89 | Descartada: pior |
| Funções quentes lado a lado + visibilidade em NEON | 42,5 | 59,8 | 9,28 | 11,10 | 6,03 | **Em uso** |
| O anterior + permutações vetoriais em NEON | 42,3 | 59,9 | 9,28 | 11,16 | 5,35 | **Em uso**; pior segundo do trecho leve: 59,8 |
| `-fsplit-machine-functions` | – | – | – | – | – | Descartada: o jogo congela na abertura |
| 1080p, dock simulada, clocks de portátil | 39,4 | 58,2 | 10,29 | 11,35 | 6,38 | |
| 1080p, dock simulada, clocks oficiais da dock | 39,9 | 58,7 | 10,19 | 11,32 | 6,31 | |
| 720p, clocks oficiais da dock | 40,1 | 59,7 | 9,71 | 11,01 | 6,00 | |

- O trecho pesado varia cerca de 1,5 FPS com o segundo em que a amostra cai (161 a 171 desenhos por quadro).
- **Clocks da dock** (GPU 307 → 768 MHz, RAM 1331 → 1600 MHz, CPU igual em 1020 MHz): +0,5 FPS. O limite é a
  CPU. Teste autorizado pelo dono do console, com o carregador oficial (`NX_TEST_DOCK_CLOCKS=1`, só em
  gravações). Os valores anteriores voltaram ao fim, e o log confirma.
- **Tamanho do código importa mais que o número de instruções.** Embutir as leituras aumentou o código em
  5,7 MB e piorou a thread de desenho em 17%: a CPU espera as instruções chegarem ao cache.
- As trocas por NEON foram comparadas com o código original no próprio console: 200 mil casos (`NX_VMX_TEST=1`)
  e 300 mil caixas de visibilidade (`-DRSX_VB_CHECK`), sem nenhuma diferença.

## A primeira fase inteira, jogada pelo usuário (26/12/2026, noite)

O usuário jogou Splash Hill Act 1 com `PAD_RECORD`; cada medição reproduz esses comandos (`PAD_REPLAY`). A
reprodução começa no passo exato em que a fase começa e registra a posição da câmera a cada 30 passos: em
todas as execuções abaixo os 127 pontos coincidem com os da partida original. Portátil, 720p, sem overclock.
Tempos em ms de processador por quadro.

| Versão | FPS médio | Pior segundo | Segundos < 55 (de ~65) | Som SPU | Total | Decisão |
|---|---|---|---|---|---|---|
| Partida do usuário | 50,1 | 26,8 | 49 | 17,5 | 56,3 | |
| Reprodução da mesma versão | 50,2 | 26,4 | 49 | 17,4 | 56,1 | referência |
| `SPU_FLOAT_RZ=1` (só ligado) | 50,5 | 28,8 | 46 | 17,1 | 55,7 | |
| O mesmo, fixado na compilação | 50,9 | 28,4 | 41 | 16,4 | 55,0 | **Em uso** |
| Valores da SPU em registradores vetoriais | 52,1 | 26,3 | 40 | 15,6 | 53,5 | **Em uso** |
| `SPU_MFC_LOOKUP_CACHE=1` | 56,3 | 30,7 | 19 | 9,7 | 45,4 | **Em uso** |
| Ponto flutuante sem conferir a faixa | 56,8 | 32,9 | 17 | 9,1 | 44,4 | Descartado: resultado diferente |
| Checagens de escalonamento só nos laços | 56,3 | 35,5 | 18 | 9,0 | 44,7 | Descartado: sem ganho |
| Núcleo 2 sem som | 57,2 / 56,8 | 39,4 / 32,3 | 13 / 15 | 9,0 / 9,7 | 44,4 / 45,4 | **Em uso** |
| Desenho sozinho no núcleo 2 | 52,3 | 19,6 | 36 | 10,0 | 47,1 | Descartado |
| Prioridade maior para o desenho | 55,7 | 29,6 | 22 | 9,2 | 45,8 | Descartado |
| `PS3RECOMP_GCM_PPU_PUT_KICK=1` | 56,6 | 40,8 | 17 | 9,0 | 44,6 | Descartado: sem ganho |

- **`SPU_MFC_LOOKUP_CACHE`** evita uma trava a cada acesso ao DMA da SPU. Vinha desligado, também no Android.
- **Registradores vetoriais** (`runtime/switch/spu_vector.py`): a rotina `CB8` caiu de 70.679 para 13.829
  instruções. O Android compila o mesmo código e deve ganhar com a mesma mudança.
- **Conferência de faixa:** a SPU trata 1/0 como um número muito grande, e vezes 0 dá 0; a CPU daria um valor
  inválido. Isso acontece cerca de 30 vezes por segundo no som, então as conferências ficam.
- Os avisos entre threads custam 3,4 µs cada e 0,3% do tempo: medido (`NX_WAKE_COST=1`), não vale otimizar.
