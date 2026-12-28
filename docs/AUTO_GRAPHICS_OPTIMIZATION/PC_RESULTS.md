# PC

Ryzen 7 5700X (8C / 16T), 31,3 GB, RTX 5060 de 8 GB, driver 620.73.04, Vulkan 1.4.357. Medido em 27/12/2026.

**Como foi medido:** em tela virtual, com janela de 640 × 360, para não ocupar a área de trabalho. A cena foi desenhada na resolução indicada e reduzida para a janela. O tempo de GPU da cena é real; falta repetir em tela cheia no monitor.

## Linux, pelo launcher

| Modo | Escolha | FPS | 1% low | Atrasados | GPU média / P95 (ms) | GPU no quadro |
|---|---|---|---|---|---|---|
| Automático | 1440p, MSAA 4×, AF 16× | 59,84 | 49,0 | 7 | 0,95 / 1,25 | 6% |
| Qualidade | 2160p, MSAA 4×, AF 16× | 59,86 | 50,5 | 5 | 1,81 / 2,25 | 11% |
| Desempenho | 1440p, MSAA 4×, AF 16× | 59,84 | 49,4 | 5 | 0,95 / 1,15 | 6% |

O Automático para na altura da tela, que no teste era uma tela virtual de 1440 linhas. Desempenho chega ao mesmo ponto porque nada pesa para esta GPU.

## Linux, cada configuração com cache de pipelines vazio

| Configuração | FPS | 1% low | 0,1% low | P95 (ms) | P99 (ms) | Atrasados | GPU (ms) |
|---|---|---|---|---|---|---|---|
| Original: 1080p sem filtros | 59,51 | 33,8 | 12,3 | 17,0 | 17,2 | 15 | 0,43 |
| Automático | 59,52 | 34,3 | 12,7 | 17,0 | 17,2 | 14 | 0,97 |
| Qualidade | 59,52 | 34,1 | 12,6 | 17,1 | 17,4 | 14 | 1,88 |

As três são iguais no ritmo: os atrasos são de shaders sendo criados e do carregamento do ato, que dura até 117 ms. A GPU sobra em todas.

Uma sessão normal de 2 minutos e meio pelo botão Jogar, a 2160p, ficou em 59,8 FPS e entrou no histórico. Não houve sessão longa no PC.

## Windows

| | Resultado |
|---|---|
| Runtime | compilado e executado no Wine: completa o ato, mede e grava o relatório |
| FPS no Wine | 34,6, com GPU em 0,67 ms: limitado pela cópia da janela de 720p na tela virtual, não pela placa |
| Launcher | compila para Windows |
| **Windows nativo com RTX 5060** | **não testado** |

O número do Wine não serve como medida de desempenho.

## Read Color Buffers derruba o PC para 30 FPS

| Configuração (1080p) | FPS | 1% low | GPU (ms) |
|---|---|---|---|
| Read Color Buffers ligado | 29,8 | 18,5 | 2,48 |
| Shaders assíncronos, 3 threads | 59,9 | 51,0 | 0,43 |

Com ele, a CPU espera a GPU devolver a imagem em todo quadro, e o jogo cai para um quadro a cada dois. O launcher mostra "Sincronização" como gargalo. O automático não desliga essa opção, porque ela existe para corrigir a imagem: quem a ligou precisa desligá-la.
