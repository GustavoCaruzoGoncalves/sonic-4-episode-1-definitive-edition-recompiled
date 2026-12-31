# 60 FPS na fase inteira: Splash Hill Act 1 no Nintendo Switch

Meta: 60 FPS estáveis em toda a fase, também ao quebrar paredes e nos trechos com muitas rings, sem mudar a
imagem, o som ou a jogabilidade.

**Situação em 27/12/2026:** média de 59,9 FPS em todos os trechos medidos, inclusive a parede, em três rodadas
seguidas (`vecb1` a `vecb3`); em outras dez, a parede ficou entre 59,5 e 59,9. Ainda restam 9 quadros acima de 20 ms na fase, sempre nos mesmos pontos. Falta a
confirmação do usuário jogando.

Aparelho: Switch V1 (Erista), portátil, 720p, sem overclock (CPU 1020 MHz, 3 núcleos; GPU 307 MHz).
Nenhum número aqui vem de PC, Android ou emulador.

## Como é medido

O usuário jogou a fase uma vez. Cada medição repete esses comandos no console, a partir do passo exato em que
a fase começa (`PAD_REPLAY`), e compara a posição da câmera em 127 pontos com a partida original. Só valem
execuções com os 127 pontos iguais; **todas as desta página têm**. Duas execuções da mesma versão deram 56,8 e
56,7 FPS.

- Por segundo e por thread: `sonic4.log`. Por quadro: `frames.csv` (`NX_FRAMES`), lido por
  `scripts/switch_frames.py`.
- Funções mais caras: `NX_PROFILE`, lido por `scripts/switch_profile.py`. É ligado só em execuções próprias.
- "Atrasado" é o quadro que ficou mais de 18,67 ms na tela.
- O contador de FPS do jogo não é usado, e a simulação roda sempre a 59,94 passos por segundo.

## Resultado

Fase inteira, na gravação do usuário. Cada coluna é uma versão; onde há mais de uma rodada, estão todas.

| | Partida original | Início desta etapa¹ | Som, hashes e memória de shaders² | Chamadas nativas³ | Versão atual⁴ |
|---|---|---|---|---|---|
| FPS médio | 50,1 | 58,6 | 59,5 / 59,5 / 59,6 | **59,8 / 59,8 / 59,8** | **59,9 / 59,9 / 59,9** |
| 1% low | – | 29,8 | 35,8 / 35,0 / 35,3 | **40,8 / 43,2 / 42,0** | **49,2 / 49,6 / 49,5** |
| 0,1% low | – | 21,4 | 27,7 / 25,6 / 23,7 | 25,4 / 32,0 / 27,8 | **36,1 / 36,9 / 36,5** |
| P95 (ms) | – | 20,9 | 19,6 / 19,6 / 19,5 | 18,7 / 19,0 / 19,0 | **17,7 / 17,7 / 17,7** |
| P99 (ms) | – | 27,6 | 24,3 / 23,9 / 23,2 | 20,3 / 20,2 / 20,4 | **18,5 / 18,5 / 18,4** |
| P99,9 (ms) | – | 42,8 | 33,4 / 33,8 / 38,9 | 30,8 / 27,7 / 31,4 | **25,0 / 24,8 / 25,4** |
| Maior quadro (ms) | 61,5 | 48,0 | 36,3 / 41,0 / 46,1 | 50,2 / 33,9 / 37,8 | **30,0 / 28,2 / 30,3** |
| Segundos abaixo de 55 FPS (de ~65) | 49 | 7 | 1 / 1 / 1 | 1 / 0 / 1 | **0 / 0 / 0** |
| Processador por quadro (ms, 3 núcleos) | 56,3 | 41,1 | 38,4 / 38,3 / 38,0 | **32,1 / 31,7 / 31,6** | **26,1 / 26,0 / 25,9** |

¹ `base2`. ² `lanes2a`, `drun1`, `drun2`. ³ `native3a`, `native3b`, `native3c`. ⁴ `vecb1` a
`vecb3`; mudanças em "Da versão ³ à atual". As pastas estão em
`build/switch/runs/`.

### Por trecho (FPS)

| Trecho | Passos do jogo | Início¹ | Antes das chamadas nativas² | Com elas³ | Versão atual⁴ |
|---|---|---|---|---|---|
| Primeira queda | 3510–3600 | 52,2 | 57,0 / 57,9 / 58,5 | **60,0 / 59,9 / 60,0** | **59,9 / 59,9 / 59,9** |
| Rings | 4530–4630 | 54,3 | 59,6 / 59,8 / 59,6 | **59,9 / 59,9 / 59,9** | **60,0 / 59,9 / 59,9** |
| Parede | 5570–5670 | 43,9 | 49,1 / 48,8 / 49,7 | 54,2 / 56,0 / 55,6 | **59,9 / 59,9 / 59,9** |
| Queda perto do fim | 6270–6430 | 55,5 | 58,7 / 59,1 / 59,1 | **59,9 / 60,0 / 59,9** | **59,9 / 59,9 / 59,9** |

Os trechos foram identificados pelo pico de desenhos e de som.

### Dez rodadas seguidas

A versão atual repetiu a fase dez vezes (`soak1` a `soak10`, cerca de 20 minutos), sempre pelo mesmo caminho.

| Medida | Menor | Maior |
|---|---|---|
| FPS médio na fase | 59,91 | 59,92 |
| FPS na parede | 59,5 | 59,9 |
| Pior segundo (FPS) | 59,1 | 59,9 |
| 1% low | 48,2 | 49,7 |
| Maior quadro (ms) | 27,6 | 33,1 |
| Processador por quadro (ms) | 26,0 | 27,0 |
| Temperatura (°C) | 48,2 | 49,1 |

Não houve queda nem piora com o tempo. O jogo foi reaberto a cada rodada, então isto não mede vazamento de memória
numa única sessão longa.

### Da versão ³ à atual

Cada linha soma à anterior. CPU: ms de processador por quadro, todas as threads.

| Mudança | CPU | Parede (FPS) | Observação |
|---|---|---|---|
| Diagnósticos do som fora do caminho; cópia parcial de constantes | 31,3 | 55,6–56,0 | |
| Reaproveitar conjuntos de descritores (`nx_vk_sets.h`) | – | 56,7–57,3 | |
| Escalonador mais enxuto e mais diagnósticos fora | 30,6 | 56,5–57,4 | Mesmas decisões em 400 mil passos |
| Leituras da memória do jogo sem teste (`--native-mem 1`) | 28,2–29,0 | 57,3–58,6 | |
| Gravações com um teste só (`--native-mem 2`) | 27,9–28,8 | 58,3–58,9 | Dentro do ruído |
| Driver de vídeo com Clang e perfil | 27,7–27,9 | 58,9–59,2 | |
| Lista de pipelines gravada por outra thread | 27,8–28,0 | 58,5–59,1 | Maior quadro: 38–40 → 29–30 ms |
| Vídeo com prioridade sobre a lógica e o desenho; todos os núcleos livres | 27,9–28,1 | 58,9–59,0 | Quadros atrasados: 152–167 → 39–41 |
| Blocos de 16 bytes inteiros; matrizes com vetores em registradores | 27,1–28,0 | 59,0–59,5 | |
| Filtro do mixer corrigido; cache de vértices limpo em lotes | **25,9–26,1** | **59,9** | Quadros atrasados: 21–29 |

**O filtro do mixer** (`func_001CCAE4`) rodava com os registradores vetoriais na memória e cerca de 20 instruções
em volta de cada conta, para tratar resultados inválidos como o PS3. O processador faz isso sozinho (bit DN do
FPCR). Isolado no console: 8,25 → 2,12 µs por chamada. A saída é igual bit a bit em 64 chamadas seguidas no estado
real do jogo, e em 200 mil contas aleatórias com o ajuste que o jogo usa. O mixer caiu de 4,5 para 3,1 ms por
quadro, em toda a fase.

**O cache de vértices**, ao encher, descartava de uma vez tudo o que estava parado há 30 quadros: 8 a 11 ms. Agora
descarta 64 por vez. O vídeo no pico perto do passo 5660 caiu de 21 para no máximo 11,7 ms.

**Regressão encontrada e corrigida:** a primeira versão de `--native-mem 2` fechava ao abrir, porque usava uma
tabela antes de ela existir. `run.py` agora recusa um programa com essa ordem trocada.

## O que acontece ao quebrar paredes e nas rings

Comparação, por amostras, de um trecho normal com os picos da gravação (custo por passo do jogo):

| Thread | Normal | Rings (passos 4540–4630) | Parede (5570–5670) |
|---|---|---|---|---|
| Lógica | 1,0 | 2,8× | 2,9× |
| Desenho | 1,0 | 2,2× | 2,0× |
| Vídeo | 1,0 | 2,8× | 2,2× |
| Som SPU | 1,0 | 4,2× | **13×** |

- **Não há função dominante nem crescimento quadrático.** As rotinas que mais crescem são as mesmas de um
  trecho normal: acesso à memória do jogo, chamadas, matrizes, comandos de vídeo.
- Ao quebrar uma parede, muitos efeitos sonoros começam juntos, e o som sobe 13 vezes.
- Por isso o caminho é baratear todo o código traduzido, e não trocar o algoritmo de um objeto.

## Por que um quadro atrasa

Tempo de cada thread num quadro (ms): processador, espera voluntária e tempo **pronta, mas sem núcleo**.

| Duração do quadro | Quadros | Desenho | Vídeo | Lógica |
|---|---|---|---|---|
| até 17,5 | 2905 | 11,1 / 4,2 / 0,8 | 9,4 / 2,9 / 3,8 | 5,8 / 7,9 / 2,5 |
| 20 a 25 | 231 | 14,3 / 4,6 / 2,5 | 11,8 / 0,9 / **8,7** | 10,5 / 5,0 / 6,0 |
| acima de 25 | 64 | 18,0 / 7,6 / 4,8 | 14,3 / 3,7 / **12,4** | 16,9 / 3,9 / 9,6 |

Em metade dos quadros atrasados nenhuma thread passa de 14 ms de processador. A thread de vídeo perde o núcleo
para o som e para a lógica, que ainda tem folga.

A GPU não é o limite: nos quadros atrasados da parede a espera média por ela foi de 0,1 a 0,9 ms, com casos
isolados de até 6,5. Com os clocks oficiais da dock (GPU 2,5 vezes mais rápida) o ganho foi de 0,5 FPS.

## Os quadros lentos que se repetiam

Eram nove, sempre nos mesmos passos, e nenhum era falta de potência. Uma linha do tempo das esperas de cada thread
(`NX_TIMELINE`, `NX_WAIT_MS`) mostrou quem esperava quem.

| Passos | Causa | Correção | Antes | Depois |
|---|---|---|---|---|
| 5581–5608 (parede) | A fila de comandos 3D era um bloco único de 1 MB. A cada volta o desenho parava até 16 ms, até o vídeo ler tudo | Fila em pedaços de 32 KB (`GCM_FIFO_SEGMENT`, código comum) | 4 a 9 por fase, 20 a 31 ms | nenhum em 6 rodadas |
| 3585, 3734 | Um passo de desenho adiado prendia buffers, e o vídeo esperava a GPU terminar tudo | Esperar só o envio certo, ou usar o buffer seguinte | 24,9 e 25,4 ms | 15,9 e 16,4 ms |
| 4383 | Memória de modelos criada em blocos de 32 MB | Blocos de 8 MB | 21,7 ms de vídeo | cerca de 12 ms |
| 3500 | Telas novas de 1080p | Nenhuma ainda | 27 a 31 ms | 23 ms |

Com a fila em pedaços de 32 KB (2 rodadas): 99,9% dos quadros abaixo de 19,1 ms, 0,1% low de 48,8 a 48,9 FPS (antes
35 a 41). A CPU não mudou.

## O compilador AOT

1. **Registradores do PS3 em variáveis locais** (`runtime/switch/ppu_registers.py`). O tradutor guarda cada
   registrador em memória, e o compilador era obrigado a gravar e reler tudo em volta de cada acesso à memória do
   jogo. O novo passo faz uma análise de fluxo por função: grava no contexto só o que mudou, e só onde alguém de
   fora pode ler. Converte 10.955 de 10.956 funções. Acessos à memória -43%, instruções -7,5%. Sozinho **não
   ganhou tempo** (56,4 contra 56,7 FPS), porque desfez o perfil de 1.275 funções; ver o item 2.
2. **Perfil próprio** (`configure.py --train`). O perfil de otimização era de um Android e cobria 4.532 funções.
   O novo é colhido no Switch, nesta fase, com o código atual, e cobre 17.935, incluindo o som e o renderizador.
3. **`-O2` no código traduzido.** Sem o perfil certo, código maior era pior: embutir as leituras de memória
   custou 17% na thread de desenho. Com ele, só o que é quente cresce.
4. **SPU em registradores vetoriais** e **instruções vetoriais em NEON**: ver
   [CPU_BENCHMARK.md](nintendo-switch/CPU_BENCHMARK.md).

5. **Som: só o necessário** (`runtime/switch/spu_lanes.py`). O processador de som do PS3 só grava 16 bytes por
   vez. Para mudar um número, o código traduzido lia 16, trocava 4 e gravava 16. Uma análise do programa inteiro
   troca isso por acessos do tamanho certo e tira cópias de registradores que ninguém lê. Som: 8,1 → 6,9 ms.
   Conferido no PC em 1.776 execuções a partir de 595 estados reais: nenhum byte diferente.
6. **Chamadas nativas** (`configure.py --native-ppu`, de `experiments/ppu-whole-program/`). 10.863 das 10.978
   funções do jogo passam a receber argumentos e devolver resultados em registradores, em vez de pela memória.
   Lógica: 6,1 → 4,0 ms. Desenho: 11,8 → 8,2 ms. É o maior ganho desta etapa.

## O renderizador

- **Detecção de mudanças** (`nx_hash.h`): vértices e texturas são conferidos com as instruções de AES do
  processador. Vídeo: 9,9 → 8,9 ms.
- **Análise de shaders memorizada** (`nx_program_memo.h`): a mesma análise era refeita a cada desenho.
- **Constantes em bloco** (`nx_dispatch_run.h`): vídeo 8,86 → 8,59 ms.
- Teste no PC contra o código original: `runtime/switch/tests/renderer.sh`.
- **Troca de imagens nas cópias de tela inteira** (no renderizador de `runtime/android`, ligada por padrão): quando o jogo copia
  uma tela inteira para outra, as duas trocam de imagem em vez de a GPU redesenhar tudo. Para desligar no jogo: `PS3RECOMP_VK_COPY_SWAP=0`.

| Troca de imagens (portátil, fase inteira) | Desligada | Ligada |
|---|---|---|
| GPU por quadro, alternando na mesma rodada (ms) | 6,72 / 6,75 | **5,57 / 5,57** (-17%) |
| Quadros acima de 18 ms, 3 pares | 50 / 49 / 60 | 55 / 64 / 46 |
| Quadros acima de 20 ms | 1 / 3 / 1 | 1 / 2 / 1 |
| P99,9 (ms) | 19,42 / 19,66 / 19,27 | 19,66 / 19,29 / 19,04 |

O ganho é folga de GPU, não FPS: no portátil quem limita é o processador, cujo tempo não mudou. Dock, bateria e
temperatura ainda não foram medidos com ela.

Imagem conferida a olho, não pixel a pixel: três momentos quase iguais com e sem ela (loop, salto, inimigo) batem, e
outras cinco fotos com ela não mostram falha. Falta a parede quebrando e as outras fases.

### Ícones de botões e opções gráficas (27/12/2026)

Três rodadas de cada versão, todas no mesmo trajeto. As duas primeiras colunas foram alternadas; a terceira veio logo depois.
Opções gráficas nos valores padrão. As diferenças estão dentro da variação entre rodadas.

| | Antes (`cs`) | Com ícones (`glyphs`) | Ícones e opções gráficas (`gfx`) |
|---|---|---|---|
| FPS médio | 59,92 / 59,93 / 59,93 | 59,92 / 59,92 / 59,92 | 59,93 / 59,93 / 59,93 |
| 1% low | 52,8 / 53,7 / 53,4 | 53,1 / 53,1 / 53,2 | 53,7 / 52,9 / 52,3 |
| P99,9 (ms) | 19,30 / 18,91 / 19,33 | 19,36 / 19,03 / 19,11 | 18,94 / 19,28 / 19,75 |
| Maior quadro (ms) | 23,9 / 22,7 / 23,1 | 23,3 / 24,0 / 23,0 | 23,5 / 22,6 / 23,9 |
| Processador por quadro (ms) | 27,2 / 26,3 / 26,4 | 26,2 / 26,0 / 26,8 | 26,3 / 27,0 / 26,9 |

### MSAA 2x com anisotropia 16x (27/12/2026)

Versão `gfx2`, três rodadas de cada, intercaladas, no portátil. Ficam desligadas por padrão.

| | Padrão | MSAA 2x e anisotropia 16x |
|---|---|---|
| FPS médio | 59,92 / 59,92 / 59,92 | 59,92 / 59,91 / 59,91 |
| Maior quadro (ms) | 24,7 / 23,6 / 23,9 | 45,0 / 45,5 / 46,6 |
| 0,1% low | 44,6 / 47,6 / 46,5 | 34,1 / 33,9 / 33,5 |
| Processador por quadro (ms) | 27,1 / 26,2 / 27,1 | 28,8 / 29,8 / 30,1 |
| Chip (°C) | 50,1 / 50,4 / 50,7 | 52,0 / 52,2 / 52,2 |

O quadro longo é sempre o do passo 3500, em que o jogo cria telas novas. MSAA e anisotropia não foram medidos em separado.

### O jogo inteiro, jogado pelo usuário (27/12/2026)

Pacote de produção, instalado e preparado pelo launcher: 4866 segundos registrados, do início ao fim do jogo.
Duas opções da tela Gráficos não estavam no padrão: vídeo em segunda thread (`PS3RECOMP_RSX_MT=1`) e shaders
assíncronos (`PS3RECOMP_VK_SHADER_MODE=async`).

| | Segundos |
|---|--:|
| Total | 4866 |
| Abaixo de 55 FPS | 448 |
| Abaixo de 45 FPS | 160 |

A maior parte ficou em 59–60 FPS. A última fase concentra quase toda a queda, com trechos de 38–41 FPS.

Efeito das duas opções juntas na fase 1, duas rodadas de cada (não foram separadas uma da outra):

| | 1% low (FPS) | Quadros acima de 20 ms |
|---|--:|--:|
| Padrão | 53,2 / 52,5 | 2 / 3 |
| Com as duas opções | 49,3 / 49,4 | 19 / 16 |

Os quadros lentos com as opções se juntam nos passos 5583–5609, a parede. No Switch o launcher agora fixa as duas
no padrão, junto com o número de threads de shader, e corrige a configuração já gravada.

Na última fase, abaixo de 45 FPS, cada quadro de cerca de 25 ms tem 18,1 ms na thread de vídeo, 13,4 na de desenho,
9,9 no som e 7,0 na lógica, com 2,2 núcleos ocupados. Essas medidas são com as duas opções ligadas. Se o limite ali
é a GPU ou a CPU ainda não se sabe: com o padrão, só o corredor e o primeiro chefe foram medidos (60 FPS no chefe).

A lista de pipelines do pacote passou a ter as 399 do jogo inteiro. Sem nenhum cache, elas são preparadas em
3,97 s em segundo plano, na abertura; na segunda vez, em 0,18 s. A fase 1 rodou a 59,92 FPS nas duas, com pior
quadro de 24,3 e 23,9 ms (uma rodada de cada, no programa de testes).

### Última fase, primeiro chefe (28/12/2026)

Trecho: passos 7904 a 10290 da partida do usuário na E.G.G. Station, cerca de 550 desenhos por quadro. A GPU gasta
6 ms; o limite era a CPU, primeiro na thread de vídeo e depois na de desenho. Uma rodada por linha, no Switch.

| Mudança (cada linha soma à anterior) | FPS | 1% low | P99 (ms) | Vídeo (ms) | Desenho (ms) | Atrasados |
|---|--:|--:|--:|--:|--:|--:|
| Leitor de comandos próprio (`NX_WALK`) | 47,9 | 38,6 | 24,8 | 19,4 | 13,0 | 1695 |
| Desenho que repete o estado do anterior | 57,6 | 45,5 | 21,0 | 15,3 | 12,6 | 345 |
| Chamadas ao Vulkan em outra thread | 57,1 | 42,6 | 22,0 | 11,4 | 14,0 | 430 |
| Desenho com a prioridade do vídeo | 59,9 | 49,4 | 18,0 | 11,0 | 13,0 | 17 |
| Código do jogo mais leve (`ppu-hot`) | 59,9 | 55,8 | 17,4 | 10,8 | 12,4 | 3 |
| Vozes em silêncio e desenhos v2 (`hot2`), 1ª rodada | **59,9** | **57,3** | **17,4** | 10,4 | 12,6 | **0** |
| O mesmo, 2ª rodada | **59,9** | **57,0** | **17,4** | 10,8 | 12,8 | **1** |

Sem nenhuma delas, uma rodada anterior deu 43,8 FPS. O atalho do som baixa a thread SPU de 5,7 para 4,2–4,4 ms, sem
mudar o FPS aqui.

Conferências no console, com o caminho original rodando junto: 2.126.867 desenhos e 6 milhões de vozes, 0 diferenças.

**O caminho não se repete por inteiro.** Nos passos 9060 e 9540 a luta toma um de dois rumos, também entre rodadas
da mesma versão e com o código antigo. A causa não é conhecida. Por isso as rodadas acima não têm todas o mesmo
caminho, e a gravação da fase inteira não chega ao chefe final: a repetição `full-hot2-1` ficou no primeiro chefe
(59,9 FPS, sem erros). **O chefe final ainda não foi medido com estas mudanças.**

### A lista de pipelines tinha envelhecido (30/12/2026)

Um jogador com Moto G75 relatou 23 a 25 FPS com CPU e GPU folgadas. No G9 Play, a mesma gravação da fase 1 deu 59,0 FPS na 1.1.0 e
na 1.1.1 (duas rodadas de cada, GPU 10,8 e 10,4 ms): a 1.1.1 não perdeu desempenho ali. O que apareceu foi a lista dos pacotes, gravada
antes da correção do teste de alfa: dos 35 pipelines da fase 1, 15 estavam nela.

- Os registradores do teste de alfa saíram da identificação do pipeline: o teste está no texto do shader.
- `tools/perf/pipeline_list.py alpha` acrescenta a versão com teste de cada pipeline; `merge` junta listas; `cover` diz quanto uma lista cobre.
- Dos 471 pipelines de partidas reais no Switch, a lista do Android 1.1.1 tinha 21, a do Switch 1.1.1 tinha 370, e a nova tem todos.
- O Android leva a mesma lista do Switch (820; eram 50), e o Switch passa a usar o mesmo arquivo
  (`android/app/src/main/assets/pipeline_seed.list`, que fica fora do repositório por conter textos de shaders do jogo).

| G9 Play, fase 1, sem nenhum cache | FPS | Fora da lista, dos 35 |
|---|--:|--:|
| Sem lista | 54,9 | 35 |
| Lista da 1.1.1, duas rodadas | 58,3 e 58,0 | 20 |
| Lista nova, duas rodadas | 59,2 e 59,1 | 0 |

Se era esta a causa no aparelho dele não foi conferido: falta o log. Em outro Moto G75 a 1.1.1 rodou bem, segundo o autor.

## Um defeito encontrado no caminho

A tela de carregamento da fase podia ficar infinita. As threads de som têm uma prioridade que o sistema não
interrompe. Duas delas, perguntando sem parar por uma trava, ocupavam os dois núcleos do som, e a dona da trava
nunca mais rodava. Reservar um núcleo sem som, feito no mesmo dia, tornou isso frequente: travou na 4ª de 4
tentativas. Agora quem pergunta por mais de 2 ms sem descansar cede o núcleo (`nx_spin_note`). Depois da
correção: 20 carregamentos seguidos sem travar.

## Tentativas descartadas

| Tentativa | Resultado |
|---|---|
| Ponto flutuante do som sem conferir a faixa | Mais rápido, mas com resultado diferente em silêncio |
| Leituras de memória embutidas, sem o perfil certo | -17% na thread de desenho |
| ThinLTO | Sem ganho |
| Checagens do escalonador só nos laços | Sem ganho |
| Thread de vídeo dividida em duas | Suspensa antes de escrita: nos quadros atrasados o vídeo fica abaixo de 16,7 ms |
| `-fsplit-machine-functions` | O jogo não termina de abrir, também depois da correção acima |
| Desenho sozinho no núcleo 2 | 52,3 FPS |
| Repetir o treino do perfil sem mudar o código | Sem ganho mensurável |
| Prioridade da lógica e do desenho igual à do vídeo | Quadros atrasados: 17–20 → 44–69 |
| Laço próprio para comandos 3D comuns | Sem ganho: 8,45–8,48 ms de vídeo contra 8,35–8,53 |
| Modelos animados lendo só os ossos com peso (`PS3RECOMP_VK_SKIP_BONES`) | GPU 5,31 / 5,33 ms com, 5,31 / 5,28 sem: sem ganho. No Moto G52 ajuda |
| Texturas BC opacas desenhadas sem mistura (`opaque-more`) | GPU 5,69→5,88 e 5,84→5,62 ms, alternando na mesma rodada: sem ganho |
| Encerrar a espera do jogo pelo vídeo assim que ele responde, em vez de dormir 30 µs por vez (`gpu-wait`) | Desenho 7,0 → 5,6 ms, mas quadros acima de 18 ms variaram nos dois sentidos (106→67, 67→52, 81→60) e o P99,9 ficou um pouco pior; fica desligado |

## Em aberto

- **Um quadro acima de 20 ms**, no passo 3500: o jogo cria telas novas de 1080p. Fica em 23 ms.
- **Troca de cena** (passo 3321, fora da fase): cerca de 45 ms.
- **Paradas da imagem.** As de 0,2 a 1 s vinham da própria medição, que gravava no cartão durante o jogo. Uma
  causa real era a lista de pipelines, que também abria um arquivo no meio de um desenho. Em `memo2` a explicação
  é provável, não provada.
- **Imagem.** Quatro momentos conferidos a olho contra uma versão anterior, sem diferença visível. Não são o mesmo
  quadro, e nenhum mostra a parede.
- **Última fase.** O primeiro chefe chegou a 59,9 FPS; o chefe final (46–57 FPS na partida gravada) falta medir com o usuário jogando.
- Faltam: 20 carregamentos seguidos com a versão final e a dock real.
