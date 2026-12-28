# Moto G9 Play

Medido em 27/12/2026. SoC "bengal", 4 × 2,00 + 4 × 1,80 GHz, Adreno 610, driver 512.502.0, Vulkan 1.1.128, 3,6 GB de RAM, tela de 720 × 1600 a 60 Hz. Na bateria, sem cabo.

**Escolha do Automático: 600p.** Aceitou 59,7 FPS com alguns atrasos que não vêm da GPU.

## Resolução fixa, uma rodada de 60 s cada

| Altura | FPS | 1% low | 0,1% low | P95 (ms) | P99 (ms) | Atrasados | GPU média / P95 (ms) | GPU no quadro | Gargalo |
|---|---|---|---|---|---|---|---|---|---|
| 540p | 59,8 | 34,4 | 23,6 | 19,7 | 23,3 | 152 | 12,8 / 16,7 | 77% | CPU |
| 600p | 59,6 | 34,8 | 24,1 | 19,6 | 23,1 | 132 | 13,4 / 17,7 | 80% | CPU |
| 720p | 58,5 | 31,8 | 16,0 | 21,2 | 23,6 | 335 | 15,6 / 20,7 | 93% | GPU |
| 900p | 48,3 | 26,1 | 11,8 | 26,7 | 30,4 | 1619 | 20,6 / 26,3 | 100% | GPU |
| 1080p | 37,5 | 19,8 | 8,4 | 34,5 | 38,5 | 2163 | 26,6 / 34,2 | 100% | GPU |

De 540p a 600p os atrasos não mudam: ali o limite é a CPU. Acima disso, a GPU passa a atrasar também.

## Comparação

| Configuração | FPS | 1% low | 0,1% low | P95 (ms) | P99 (ms) | Atrasados | GPU (ms) |
|---|---|---|---|---|---|---|---|
| Original (padrão do launcher, sem automático) | 56,9 | 26,0 | 14,7 | 22,2 | 27,3 | 463 | 16,8 |
| **Automático (600p)** | **59,7** | **33,7** | 19,3 | 19,2 | 23,2 | **110** | 13,5 |
| 540p fixo, o que o modo Desempenho aceitaria | 59,8 | 34,5 | 23,2 | 18,8 | 22,6 | 96 | 12,7 |
| Manual: 660p fixo | 59,4 | 32,4 | 18,5 | 19,7 | 23,4 | 153 | 14,4 |

O modo Desempenho não foi buscado pelo launcher neste aparelho; a linha é a medição de 540p feita durante a busca do Automático.

A configuração original foi medida com a bateria mais quente (45,5 °C) que a do Automático (cerca de 42 °C).

## 19 minutos seguidos

Doze vezes o ato, com os menus entre elas, dinâmica entre 540p e 600p:

| Rodada | FPS | 1% low | Atrasados | Bateria no fim |
|---|---|---|---|---|
| 1 | 59,63 | 32,6 | 118 | 43,1 °C |
| 4 | 59,66 | 31,0 | 97 | 44,5 °C |
| 6 | 59,54 | 31,3 | 124 | 46,0 °C |
| 9 | 59,53 | 30,5 | 138 | 45,6 °C |
| 11 | 59,62 | 33,8 | 108 | 47,0 °C |
| 12 | 59,65 | 32,1 | 114 | 46,1 °C |

Nenhuma perda ao longo da sessão. A dinâmica desceu a 540p em seis das doze rodadas, uma vez em cada, e não oscilou.

## Outras verificações

- Economia de energia ligada pelo sistema: o jogo percebeu, não subiu a resolução e manteve 59,6 FPS.
- Sessão normal pelo botão Jogar: usou 600p e entrou no histórico do perfil. Ficou parada no aviso de salvamento, então prova o registro, não o desempenho.
- Qualidade visual: em 540p e 600p os contornos ficam um pouco mais suaves; cenário, reflexos e cores são os mesmos.
