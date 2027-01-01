# Renderer nativo: protótipo do Episode I

Branch `exp/native-renderer`. Monta um registro de cada desenho a partir das funções da SEGA e, no modo direto, entrega os desenhos de malha ao backend Vulkan sem a preparação genérica do RSX. Nos modos 7 e 9, os comandos RSX das funções cobertas **não são mais escritos nem lidos**. O resto do quadro (2D, desenhos por vetor, limpezas, alvos, cópias, sincronização) continua no RSX.

## Como funciona

1. **Ganchos** (`hooks.py`, `nr_hooks.h`): 14 funções da biblioteca NN da SEGA avisam o registro ao serem chamadas. O registro é montado com os **argumentos** delas, não com os comandos RSX que elas escrevem.
2. **Registro** (`nr_record.*`): guarda só o que mudou desde o desenho anterior: matrizes, vetores, programas, constantes de pixel, texturas, estado gráfico, vértices e índices.
3. **Resto da fila:** o que nenhum gancho cobre é lido das palavras que sobram. Um escritor esquecido aparece no registro em vez de sumir.
4. **Comparação** (`nr_compare.c`): a cada desenho, no consumidor, confere registradores, constantes, programa, constantes de pixel e geometria.

| Modo (`NR_MODE`) | Efeito |
|---|---|
| 0 | Desligado |
| 1 | Monta e lê o registro |
| 2 | Também compara com o RSX |
| 3 | Confere cada chamada ao Vulkan: caminho direto contra caminho RSX; desenha pelo RSX |
| 4 | Desenha direto o que pode |
| 5 | Alterna os dois caminhos, para medir (`NR_SHIFT=3`: grupos de 8 quadros; `NR_SWAP=1`: inverte) |
| 6 | Controle da medição: os dois lados pelo RSX |
| **7** | **Lista nativa: as funções cobertas não escrevem comandos RSX** |
| 8 | Confere a lista: o original ainda escreve, e o estado montado só pela lista é comparado com o do RSX a cada chamada |
| 9 | Alterna grupos de 8 quadros nativos com o jogo sem gancho nenhum, para medir |
| 10 | Controle do modo 9 |
| 11 | Como o 7, conferindo cada chamada ao Vulkan com a do caminho RSX |

`NR_ALL=1` é necessário nos modos 3 a 6 (ver "Opacos").

Só vale para o executável europeu: os endereços estão em `nr_record.c` e `hooks.py`.

## Autoria dos comandos

Medida com `lab/nr_who`, que marca cada palavra da fila com a função que a escreveu:

| | Fase 1 | Primeiro chefe |
|---|--:|--:|
| Desenhos por quadro | 128,6 | 497,3 |
| Pela malha (`0014FCE0`) | 88% | 96% |
| Pelas outras duas (`001519CC`, `00150A2C`) | 12% | 4% |

## Registro contra RSX

Com o código final: 14,0 milhões de desenhos, **nenhum sem registro e nenhuma diferença**. São 16 fases e a gravação longa do chefe, com Splash Hill, Casino Street, Lost Labyrinth, Mad Gear, chefes e três fases especiais. As fases foram percorridas com a mesma gravação de controle, então cada uma só mostra o começo.

- **Não coberto:** E.G.G. Station (só apareceu a tela de título), mods, ultrawide e Super Sonic.
- **O comparador foi testado:** com erros plantados no registro, ele os acusou.
- **Erro real encontrado:** a cor de borda de uma textura divergia em três zonas. O jogo guarda o último valor enviado, supõe zero no início e não envia zero; o RSX continua com `FF000000`. O registro agora segue a mesma regra.

## Desenho direto

O primeiro desenho de um material passa pelo caminho RSX, e a preparação é guardada. Os seguintes, com o mesmo estado nativo, a reutilizam. A cada quadro são conferidos de novo os alvos, o conteúdo das texturas e os bytes dos dois programas.

- **Fidelidade:** 1,49 milhão de desenhos conferidos chamada a chamada no chefe, em Lost Labyrinth e em Mad Gear, nenhum diferente.
- **Cobertura no chefe:** 99,8% dos desenhos de malha que o modo alcança. Texturas que também são alvo de renderização, desenhos por vetor e 2D ficam no RSX.
- **Opacos:** quase não existem como estado. O jogo desenha quase todas as malhas com mistura e teste de alfa ligados. Como a ordem dos desenhos não muda, o caminho direto atende todas.

CPU da thread do RSX por quadro, grupos alternados de 8 quadros na mesma execução, duas ordens:

| | RSX → direto | Ordem invertida | Controle |
|---|--:|--:|--:|
| Fase 1 | −9,4% | −9,7% | +0,1% |
| Primeiro chefe | −12,4% | −13,4% | −0,6% |
| Mad Gear 1 | −13,9% | −14,7% | não medido |

Alternar quadro a quadro engana: os ímpares custam 13% a mais mesmo sem mudança nenhuma. O computador estava carregado, então valem as proporções, não os ms.

## Sem comandos RSX

Arquivos: `nr_list.*` (thread do jogo) e `nr_play.inc` (thread do RSX).

1. Cada função coberta põe os dados em uma lista e o corpo original não roda.
2. Na fila fica só um marcador de duas palavras: "toque a lista até aqui". Ele mantém a ordem com o que ainda passa pelo RSX. Marcadores seguidos viram um só.
3. Ao achar o marcador, a thread do RSX aplica só os valores que mudaram e desenha. Um material já preparado vai direto ao Vulkan.
4. As escritas que o original faria na memória do jogo são refeitas. Sem espaço na fila para um marcador, a função original roda e resolve do jeito dela.

**Conferência no PC:** 9,0 milhões de chamadas em seis fases (modo 8), nenhuma diferença de registradores, constantes, programa, lotes de índices ou memória do jogo; 435 mil desenhos (modo 11), nenhuma chamada ao Vulkan diferente. Chefes e as outras fases não foram conferidos neste modo.

**Medição no PC**, ms de CPU por quadro, original → nativo, duas ordens:

| | Thread do RSX | Thread do jogo |
|---|--:|--:|
| Fase 1 | −16,7% / −15,0% | −9,7% / −10,2% |
| Primeiro chefe | −25,3% / −22,3% | −15,1% / −14,9% |
| Mad Gear 1 | −24,0% / −23,4% | −5,8% / −11,3% |
| Controle (fase 1; chefe) | −1,3%; +0,5% | +0,2%; +1,2% |

O PC estava muito carregado: valem as proporções, não os ms. Repetir com a máquina livre.

### Tectoy On (Android 10, MT6765, PowerVR GE8320)

App de teste separado (`com.sonic4recomp.nrtest`), 136 mil desenhos conferidos no aparelho (modo 11), nenhum diferente. CPU por quadro, original → nativo, duas ordens:

| | Thread do RSX | Thread do jogo |
|---|--:|--:|
| Fase 1 | −19,6% / −16,9% | −5,4% / −6,3% |
| Mad Gear 1 | −21,9% / −17,3% | −9,1% / −8,1% |
| Controle (fase 1) | −1,9% | −0,6% |

FPS, duas execuções de cada modo (média; pior segundo):

| | Original | Nativo |
|---|--:|--:|
| Fase 1, 1520×720 | 39,1 / 39,2; 38,3 / 38,4 | 39,1 / 39,1; 38,3 / 38,4 |
| Mad Gear 1, 1520×720 | 33,3 / 33,1; 28,8 / 28,5 | 33,8 / 33,9; 33,0 / 29,6 |
| Fase 1, 1013×480 | 60,0 / 60,0; 59,8 / 59,8 | 58,6 / 59,9; 54,2 / 59,4 |
| Mad Gear 1, 1013×480 | 37,9 / 38,0; 31,9 / 30,3 | 40,0 / 40,0; 39,6 / 39,7 |

- **Em 1520×720 a GPU segura o jogo:** a CPU economizada vira espera pela GPU (6 a 7 ms por quadro no original, 8 a 13 no nativo), e o FPS quase não muda.
- **Em 480p a espera some.** Mad Gear sobe 5% na média e o pior segundo vai de cerca de 31 para 39,6. O limite passa a ser a thread do jogo (22 ms por quadro), não a do RSX (14 ms).
- Na fase 1 em 480p os dois batem no limite de 60. Uma das rodadas nativas teve uma queda a 54,2 que não se repetiu; causa não investigada.

## Custo de montar o registro (modo 1, PC, Ryzen 7 5700X)

ms de CPU por quadro, duas execuções ao mesmo tempo em cada cena:

| | Fase 1 | Primeiro chefe |
|---|--:|--:|
| Montar o registro | 0,22 / 0,24 | 0,41 / 0,36 |
| Ler o registro no consumidor | 0,06 / 0,07 | 0,12 / 0,10 |
| Funções originais com gancho, hoje | 0,43 / 0,48 | 1,14 / 1,29 |
| Palavras da fila que continuariam, por desenho | 34 | 13,5 |

- Os tempos incluem as próprias leituras de relógio, cerca de 12 ganchos por desenho.
- Neste modo o jogo faz os dois trabalhos. O ganho real está em "Sem comandos RSX".

## Limites

- A comparação de escritas na memória do jogo cobre as variáveis fixas, por amostragem, e não o resto da memória. Fora delas, a lista de efeitos vem da leitura das funções.
- **Android:** o preparador do código (`android_aot_cr.py`) lê o texto das funções. Um `return` visível no gancho o fez zerar valores a preservar, e o jogo **original** perdia quase metade dos desenhos. Por isso o gancho é a macro `NR_HOOK`; o código preparado deve ficar igual ao do produto fora essas linhas.
- Os registradores 0300, 033C, 0340, 0344, 035C, 0360 e 0364 são escritos só na abertura, antes do primeiro gancho, e ficam fora do registro.
- A posição dos dados de vértice é conferida, mas não o conteúdo. O caminho nativo ainda vai precisar perceber quando ele muda.

## Repetir

```bash
runtime/common/native_renderer/lab/sync.sh
```
```bash
T=80 runtime/common/native_renderer/lab/play.sh nr teste act NR_MODE=2 NR_A=2000 NR_B=2900 NR_OUT=nr.txt NR_EXIT=1
```

O resultado fica em `build/nr/runs/teste/nr.txt`. `build/nr/cmds.txt` e `build/nr/objs` vêm de uma compilação Linux de produção.
