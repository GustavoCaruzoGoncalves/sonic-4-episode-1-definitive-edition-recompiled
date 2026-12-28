# Otimização do Sonic 4 Episode I Recompiled no Android (Vulkan)

Estado em 23/12/2026. Todos os números foram medidos nos dois aparelhos; o que não
foi medido está marcado como pendente.

## Resultado

**As duas metas ainda não foram atingidas.** Partes leves da fase já ficam em 50 a
60 FPS. O trecho pesado de Splash Hill não chega a 60 em nenhum dos aparelhos.

| Aparelho | Meta | FPS médio, início | FPS médio, agora | Trecho pesado, agora |
|---|---|---:|---:|---:|
| Moto G42 (Snapdragon 680, Adreno 610) | 1920×1080 a 60 | 38,6 | 40,6 a 43,2 (antes da divisão de núcleos) | 36 a 39 |
| Tectoy On (MT6765, PowerVR GE8320) | 1280×720 a 60 | 22,9 a 23,4 | 44,5 a 45,9 (antes da divisão de núcleos) | 39 a 42 |

- O Tectoy quase dobrou. O G42 ganhou de 5% a 12%.
- O áudio, que falhava de 15 a 26 vezes por segundo, agora falha entre 0 e 1.
- O início foi medido antes do relógio de simulação fixo (`FRAME_TIMING.md`), que
  outra frente de trabalho adicionou no meio do período. A comparação de FPS entre
  as duas colunas inclui esse efeito.
- Cada execução varia de 3 a 6 FPS no trecho pesado. Diferenças menores que isso não
  são tratadas aqui como ganho.

## Como foi medido

- Mesma entrada gravada em todas as execuções (`PAD_REPLAY`), Splash Hill Ato 1.
- Janela principal: swaps 1300 a 2300. "Leve" é 1300 a 1590, "pesado" é 1840 a 2300.
- Imagem 16:9, 1080p no G42 e 720p no Tectoy, sem redução automática de resolução.
- O Vulkan estava em uso nos dois: Vulkan 1.1.128 no G42 e driver PowerVR no Tectoy.
- Ferramentas: `tools/perf/android_bench.py`, `tools/perf/android_pgo.sh`, simpleperf,
  timestamps de GPU (só no G42; o GE8320 não os oferece) e traços de clock da GPU.

Desde o relógio fixo, dois números importam:

- **swaps/s**: quantos quadros aparecem na tela.
- **passos/s**: velocidade do jogo. O certo é 59,94. Abaixo disso o jogo fica lento.

## Diagnóstico inicial

| | Moto G42 | Tectoy On |
|---|---|---|
| Gargalo | **GPU** | **CPU** |
| FPS médio / mínimo | 38,6 / 27,2 | 23,4 / 8,7 |
| Tempo de quadro P95 / P99 | 32,7 / 50,5 ms | 106,9 / 110,5 ms |
| Maior custo | 25,7 ms de GPU por quadro | 64,6 ms por quadro na thread de desenho |
| Passos/s hoje, trecho pesado | 59,9 | 38 a 60 |

- **G42**: a GPU já trabalha no clock máximo. O jogo mantém a velocidade certa, mas
  nem todo quadro fica pronto a tempo.
- **Tectoy**: os oito Cortex-A53 executam em ordem e param a cada falta de cache, e o código
  PPU traduzido era grande demais para o cache de instruções. No trecho pesado o jogo
  ainda perde velocidade.

### Os 98,7% de acerto

A métrica (`44215 de 44795`) é do **cache de vértices convertidos** do próprio
projeto, e não do cache de vértices da GPU. Ela conta draws cujos vértices já estavam
convertidos e na memória da GPU. É o equivalente aos patches 2062 e 2063 do Vekta:
chave de índices, chave de vértices, buffers reutilizados diretamente e liberação pelo
serial de commit. O valor é acumulado desde o início e cai para 97,3% durante a fase.

Conferência: 96.176 acertos comparados byte a byte com uma conversão nova, nenhuma
diferença. Por isso não havia o que portar desses dois patches.

## O que foi implementado

### Processador

| Mudança | Efeito medido |
|---|---|
| Código PPU menor: acessos à memória e chamadas em formas compactas | `.text` de 35,1 para 18,5 MB; Tectoy de cerca de 23 para 42,4 FPS |
| Eliminação de campos CR que ninguém lê | `.text` de 15,9 MB; Tectoy 45,9 FPS |
| Otimização guiada por perfil (PGO), gravada nos dois aparelhos | Tectoy 44,6 e 44,2 → 45,0 e 49,2; G42 41,7 e 42,0 → 42,5 e 43,3 |
| Tabela de hash para as funções do sistema (NID) | Sem ganho comprovado; mantida por fazer menos trabalho |
| Caminho curto para `cellSyncMutexTryLock/Unlock` | Inconclusivo (47,9 e 44,1 contra 46,4 e 45,4); mantido |
| SPU: tabela única de blocos já verificados, sem conflitos e com limpeza por geração | Tectoy, trecho pesado: 33,8 / 34,2 / 34,5 → 35,3 / 35,5 / 35,3 FPS; tempo da SPU 6% menor |
| Escritas na memória do jogo com menos consultas, e retorno de função sem passar pelo resolvedor de TLS do Android | Tectoy, trecho pesado: 34,0 / 35,5 / 35,6 → 36,4 / 36,5 / 36,8 FPS. A mesma versão deu 34,7 / 35,2 / 35,1 meia hora depois, então o ganho é pequeno e incerto |
| PGO regravado depois dessas mudanças | Inconclusivo no Tectoy (34,7 / 35,2 / 35,1 → 36,0 / 35,2 / 36,8) e no G42; mantido por corresponder ao código atual |
| **Divisão de núcleos**: som auxiliar nos núcleos lentos e, onde todos os núcleos têm o mesmo desenho, também a thread RSX | Tectoy, pesado: 37,5 / 36,5 / 36,0 → **40,9 / 38,9 / 41,9** FPS, simulação de 47 a 55 para 54 a 60 passos/s. G42, pesado: 34,8 / 36,3 / 36,4 → **38,2 / 36,4 / 39,0**; swaps 1600 a 1840: 39,6 / 46,5 / 45,9 → **59,6 / 59,6 / 58,8** |

Antes da divisão, no Tectoy, a thread de desenho rodava 772 ms por segundo e esperava um
núcleo livre por outros 200 ms; a principal esperava 170 ms e a RSX, 163 ms.
`PS3RECOMP_CORE_PLAN=0` volta ao comportamento anterior.

SPU, escritas e PGO regravado foram medidos alternando os APKs, três rodadas de cada. Neles,
o G42 não teve diferença clara, porque o limite lá é a GPU. As checagens feitas são as
mesmas de antes.

A eliminação de CR foi conferida com mais de 500 milhões de testes em tempo de
execução, sem divergência (`PS3_NATIVE_AOT_CR_VERIFY`).

### Placa de vídeo

| Mudança | Efeito medido no G42 |
|---|---|
| Saídas de cor não usadas saem do shader, e o alvo é preparado para leitura no fim do passe | GPU de 25,69 para 22,66 ms; 37,5 → 41,8 FPS |
| Fim da divisão do passe principal, uma por quadro | Sem ganho mensurável; mantido por fazer menos trabalho |

### Áudio

O jogo gera blocos em rajadas quando a CPU está ocupada, e a saída não esperava por
eles. Agora a mixagem:

- espera um bloco atrasado enquanto o aparelho ainda tem som na fila;
- repõe a reserva depois de esvaziar;
- roda com prioridade de áudio.

A SDL também recebe o tamanho de bloco pedido pelo jogo.

| Falhas por segundo (carga / leve / pesado) | Antes | Depois |
|---|---|---|
| Moto G42 | 14,6 / 17,2 / 21,5 | 0,1 / 0,2 / 0,3 a 0,9 |
| Tectoy On | 4,0 / 6,6 / 26,1 | 0,0 / 0,0 / 0,0 a 0,5 |

Falta a confirmação de ouvido.

## O que foi tentado e descartado

Estas ideias foram implementadas ou simuladas, medidas e retiradas.

| Ideia | Resultado |
|---|---|
| Descartar objetos fora da tela | Correto: 19.843 draws conferidos pela GPU, nenhuma amostra visível. Sem ganho: 42,1 → 41,3 FPS no G42 e 44,5 → 44,6 no Tectoy. O Adreno já descarta essa geometria quase de graça |
| Desligar a mistura alfa onde o alfa é comprovadamente 1 | Correto: 79.333 trechos conferidos, nenhum pixel com alfa menor que 1. Sem ganho: 25,5 → 25,6 ms. São 72% dos draws, mas só 0,48 das 2,75 telas pintadas com mistura |
| Malhas invisíveis para esconder o fundo atrás dos blocos | Sem ganho: 25,6 → 26,3 ms |
| Profundidade em 24 bits | Ajuda só no trecho leve (52 → 55 FPS); a leitura de profundidade pelo jogo precisa de 32 bits |
| Não carregar nem salvar o estêncil | Sem ganho |
| Mixer de som nos núcleos lentos do Tectoy | Falhas de áudio subiram de 0,1 a 0,4 para 1,0 a 1,7 por segundo |
| Limite de FPS como causa da perda (60 contra ilimitado) | Hipótese descartada no Tectoy: 34,4 / 37,0 contra 37,2 / 34,9 / 37,3 |
| SPU presa aos núcleos rápidos | Sem ganho no Tectoy em quatro rodadas: 35,4 / 34,5 / 36,5 / 37,1 → 34,6 / 37,4 / 35,0 / 35,6 |

## O que ainda impede a meta

### Moto G42

O trecho pesado leva de 25 a 28 ms de GPU; o limite é 16,7 ms. Faltam cerca de
**9 a 11 ms**.

| Parte do quadro, trecho pesado | Tempo de GPU |
|---|---:|
| Passe principal | 18,7 a 20,8 ms |
| Fundo | 3,4 a 3,7 ms |
| Cópias de tela cheia | cerca de 4 ms |
| HUD | 0,3 a 1,1 ms |

Testes que alteram a imagem, usados só para localizar o custo:

- sem nenhuma mistura alfa: 26,8 → 19,5 ms;
- pintando um único pixel por quadro: média de 22,1 → 7,0 ms.

O custo está em **pintar pixels**, sobretudo os blocos do cenário com textura
transparente. Mesmo sem mistura nenhuma, 1080p não caberia em 16,7 ms.

### Tectoy On

No trecho pesado, por quadro: 18 a 21 ms na thread de desenho, 17 a 19 ms na principal
e 15 a 18 ms na RSX. O limite é mesmo a CPU: pintando um único pixel, o trecho pesado
ficou em 37,5 e 36,0 FPS, contra 36,5 e 37,1 do normal. Além delas, os processadores de áudio (SPU e mixagem) ocupam cerca
de 1,3 núcleo. A thread de desenho precisa ficar abaixo de 16,7 ms.

## Próximas oportunidades

1. **G42**: precisão de 16 bits nas contas de cor. O erro máximo previsto é de um nível
   em 256, o que exige validação da imagem e uma decisão de quem mantém o projeto.
2. **G42**: juntar passes para evitar cópias e recargas do alvo de 1080p.
3. **G42**: recortar o miolo opaco dos blocos. Teto otimista de 2 a 3 ms.
4. **Tectoy**: reduzir o custo da mixagem e do SPU, e as verificações de memória da
   thread RSX. A thread principal gasta cerca de 22% do tempo repetindo
   `cellSyncMutexTryLock` enquanto a SPU do mixer segura a trava: quanto mais rápida a
   SPU, menor essa espera.

## Problemas encontrados

- **Travamento raro na abertura**: uma execução no Tectoy parou com o áudio girando em
  `cellSyncMutexTryLock`. Não se repetiu em 44 aberturas. A causa é desconhecida, e não
  dá para descartar que venha destas mudanças. O log agora registra quem segura a
  trava: `[SYNC] TryLock stuck`.
- **Save sobrescrito**: um benchmark sobrescreveu o save do usuário no G42. Ele foi
  restaurado e conferido, e a ferramenta passou a usar uma pasta separada.
- **Pequenas paradas na primeira execução**: a compilação de shaders no meio da fase
  causa picos de 0,2 a 0,6 s.

## Pendente

- Sessão longa (30 minutos ou mais) nos dois aparelhos.
- Outras fases além de Splash Hill Ato 1.
- Tempos separados de FIFO e de leitura de vértices, pedidos na auditoria.
- Listras vermelhas e escuras na água do mapa, vistas no celular; causa desconhecida.

## Arquivos

Caminhos a partir de `runtime/android/ps3-native/`, salvo indicação.

| Área | Arquivos |
|---|---|
| Código PPU | `src/android_aot_fast.*`, `cmake/android_aot_cr.py`, `cmake/android_aot_fast.py`, `cmake/NativeModule.cmake`, `external/ps3recomp/runtime/ppu/` |
| PGO | `CMakeLists.txt` (`PS3_NATIVE_PGO`), `cmake/android_pgo.profdata`, `tools/perf/android_pgo.sh` (raiz) |
| Vulkan e desenho | `external/ps3recomp/libs/video/rsx_vulkan_backend.c`, `rsx_draw_engine.c` |
| Áudio | `external/ps3recomp/libs/audio/cellAudio.c`, `audio_pace.h`, `src/android_sdl_main.cpp`, `SDLAudioManager.java` (app) |
| Sincronização | `src/native_scheduler.cpp`, `src/native_guard.cpp`, `external/ps3recomp/libs/sync/cellSync.c`, `external/ps3recomp/runtime/spu/spu_coherency.c` |
| Medição | `tools/perf/android_bench.py` (raiz) |

## Variáveis de diagnóstico

| Variável | Uso |
|---|---|
| `PS3RECOMP_VK_GPU_TIMER=1` | Tempo de GPU por quadro |
| `PS3RECOMP_VK_PASS_TIMER=1` | Tempo de GPU por passe |
| `PS3RECOMP_VK_DRAW_DUMP=N` | Estado e pixels de cada draw do quadro N |
| `PS3RECOMP_VK_STRIP_OUTPUTS=0`, `PS3RECOMP_VK_EARLY_SAMPLE=0` | Desligam as otimizações de vídeo |
| `AUDIO_RATE=1` | Falhas de áudio por segundo |
| `PS3RECOMP_AUDIO_CUSHION=0`, `PS3RECOMP_AUDIO_PRIORITY=0` | Desligam as correções de áudio |
