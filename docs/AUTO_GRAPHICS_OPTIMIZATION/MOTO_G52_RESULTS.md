# Moto G52

Medido em 27/12/2026. Snapdragon 680 (SM6225), 4 × 2,40 + 4 × 1,90 GHz, Adreno 610, driver 512.502.0, Vulkan 1.1.128, 3,6 GB de RAM, tela de 1080 × 2400 a 90 Hz. Ligado ao computador por USB.

**Escolha do Automático: 660p**, com 59,9 FPS. **720p também segura quase 60 FPS**, com menos folga. Full HD não é viável nesta versão do jogo: 42,9 FPS.

## Resolução fixa, uma rodada de 60 s cada

| Altura | FPS | 1% low | 0,1% low | P95 (ms) | P99 (ms) | Atrasados | GPU média / P95 (ms) | GPU no quadro | Gargalo |
|---|---|---|---|---|---|---|---|---|---|
| 540p | 59,9 | 39,5 | 24,6 | 18,5 | 20,7 | 50 | 12,0 / 16,0 | 72% | CPU |
| 600p | 59,9 | 38,8 | 24,8 | 18,2 | 20,7 | 50 | 12,5 / 16,2 | 75% | CPU |
| 720p | 59,7 | 37,6 | 22,1 | 19,3 | 21,4 | 88 | 14,9 / 18,3 | 89% | GPU |
| 810p | 58,1 | 35,1 | 17,5 | 21,0 | 23,6 | 288 | 16,5 / 20,8 | 99% | GPU |
| 900p | 54,1 | 31,9 | 14,2 | 23,3 | 25,5 | 815 | 18,4 / 23,1 | 100% | GPU |
| 1080p | 42,9 | 25,4 | 11,6 | 29,4 | 32,5 | 2151 | 23,2 / 29,2 | 100% | GPU |

A tela é 20:9: em "720p" o jogo desenha 1600 × 720, e em 1080p, 2400 × 1080.

## Comparação

| Configuração | FPS | 1% low | 0,1% low | P95 (ms) | P99 (ms) | Atrasados | GPU (ms) |
|---|---|---|---|---|---|---|---|
| Original (padrão do launcher, sem automático) | 58,9 | 34,6 | 18,4 | 20,3 | 22,8 | 200 | 15,9 |
| **Automático: 660p** | **59,9** | **38,7** | 25,5 | 18,9 | 21,1 | **68** | 13,8 |
| Desempenho: 540p | 59,8 | 36,2 | 21,8 | 18,2 | 21,7 | 55 | 11,9 |
| Manual: 720p fixo | 59,7 | 37,6 | 22,1 | 19,3 | 21,4 | 88 | 14,9 |

A original foi medida com a bateria a 43 °C; as outras, entre 38 e 42 °C.

## 19 minutos seguidos

Doze vezes o ato, com os menus entre elas, dinâmica entre 540p e 660p:

| Rodada | FPS | 1% low | Atrasados | Bateria |
|---|---|---|---|---|
| 1 | 59,73 | 33,1 | 68 | 42 °C |
| 4 | 59,74 | 35,8 | 79 | 42 °C |
| 8 | 59,82 | 37,2 | 60 | 43 °C |
| 11 | 59,64 | 31,9 | 77 | 43 °C |
| 12 | 59,78 | 34,8 | 73 | 43 °C |

As doze ficaram entre 59,62 e 59,85 FPS. A dinâmica desceu a 600p em sete delas, uma vez em cada, e nunca precisou de 540p. O Android não acusou aquecimento.

## Modo Qualidade

O launcher buscou três vezes, com o mesmo aparelho cada vez mais quente:

| Busca | 720p: atrasados | 720p: FPS | Escolha |
|---|---|---|---|
| 1ª | não chegou a medir | – | 600p, por um erro na busca, já corrigido |
| 2ª, 43 °C | 94 (2,5%) | 59,5 | 660p |
| 3ª, 43 °C, com o limite do modo em 3% | 140 (3,8%) | 59,3 | 660p |

Com o aparelho mais frio, 720p teve de 85 a 88 atrasos (2,2 a 2,4%), dentro do limite atual. Portanto, 720p está na fronteira do que este telefone sustenta: uma busca com ele frio pode escolher 720p. Quem preferir 720p fixo pode escolher em Manual.

## Outras verificações

- **Primeira abertura:** o launcher já inicia em Automático e oferece "Otimizar agora" abaixo do botão Jogar.
- **Botão Jogar:** a partida usou a altura escolhida e entrou no histórico. Ficou parada no aviso de salvamento, então prova o registro, não o desempenho.
- **Qualidade visual:** entre 540p e 720p mudam só os contornos finos; em 1080p a textura das pedras fica mais nítida. Capturas em `screenshots/`.

## Medições de outro trabalho em andamento

Em outra versão do runtime, com otimizações que ainda não estão nesta, 1080p em 20:9 fez cerca de 51 FPS, e 1080p em 16:9, com faixas laterais, 58,9 FPS. Quando essas mudanças entrarem, basta medir de novo: a escolha pode subir.
