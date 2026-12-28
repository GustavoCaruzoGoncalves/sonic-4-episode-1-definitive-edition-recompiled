# Especificação única das opções gráficas

Uma descrição só, usada pelas quatro plataformas: `launcher/src/graphics_options.rs` (nome, variável, quando vale, por que falta) e `runtime/common/graphics_settings` (leitura, mudança ao vivo, relato).

## Camadas

| Camada | Onde |
|---|---|
| Definição | `graphics_options::Opt` e `ALL` |
| Interface | `launcher/src/ui/graphics.rs`; textos em `launcher/locales/*.json` |
| Persistência | `GraphicsConfig` em `launcher/src/config.rs`, salvo em `launcher_config.toml` |
| Validação | `GraphicsConfig::clamp` no launcher; `gfx_parse` no runtime |
| Aplicação | `graphics_settings.c`, lido pelos três renderizadores Vulkan e pelo laço de quadros |
| Capacidades | `graphics_options::Capabilities`: driver da GPU mais o que o renderizador relatou na última sessão |

## Opções

"Na hora": muda com o jogo aberto em Windows, Linux e Android com Vulkan. No Switch o launcher fecha para o jogo abrir, então tudo vale no próximo início.

| Opção | Variável | Valores | Quando vale |
|---|---|---|---|
| **Renderer, Resolução e Saída** | | | |
| Renderer | `PS3RECOMP_GRAPHICS_BACKEND` | vulkan, opengl (PC) | próximo início |
| GPU | `PS3RECOMP_VK_DEVICE` | nome; vazio = automática | próximo início |
| PS3 Resolution | `PS3_VIDEO_RES` | 720p, 1080p | próximo início |
| Resolução | `PS3RECOMP_VK_WIDTH/HEIGHT` (PC), `RSX_VK_TARGET_RES` (portáteis) | PC: até 7680×4320; portáteis: 360 a 1080 linhas | próximo início |
| Cena 3D (portáteis) | `RSX_VK_OFFSCREEN_RES` | auto, 720, native | próximo início |
| Modo de exibição | `PS3RECOMP_FULLSCREEN` | janela, tela cheia sem bordas | próximo início |
| Proporção, Ultrawide | `PS3RECOMP_ASPECT_RATIO` | auto, 16:9, 4:3, stretch | próximo início |
| Filtro de escala | `PS3RECOMP_VK_OUTPUT_FILTER` | linear, nearest | na hora |
| Anisotropia | `PS3RECOMP_VK_ANISO` | auto, 2, 4, 8, 16 | na hora |
| **VSync, Ritmo e Pipeline Vulkan** | | | |
| Present Mode | `RSX_VK_PRESENT_MODE` | mailbox, fifo, immediate | na hora |
| Limite de FPS | `PS3RECOMP_FPS_LIMIT` | 0 (sem limite), 30 a 1000 | na hora |
| Frame Wait | `PS3_FRAME_WAIT` | 0 a 33 ms | na hora |
| Strict GPU Sync | `RSX_VK_SYNC` | 0, 1 | na hora |
| Full Barrier | `VK_DRAW_BATCH_FULL_BARRIER` | 0, 1 | na hora |
| Telemetria de FPS | `PS3RECOMP_VK_FPS` | 0, 1 | na hora |
| Draw Batching | `VK_DRAW_BATCH` | 0, 1 | próximo início |
| Direct Present | `PS3RECOMP_VK_DIRECT_PRESENT` | 0, 1 | próximo início |
| Guest SPIR-V | `PS3RECOMP_VK_GUEST_PROGRAMS` | 0, 1 | próximo início |
| Cache de pipeline | `PS3RECOMP_VK_PIPELINE_CACHE` | arquivo | próximo início |
| **Opções Avançadas no Estilo RPCS3** | | | |
| Anti-Aliasing | `PS3RECOMP_VK_MSAA` | 0, auto, 2, 4, 8 | próximo início |
| Shader Mode | `PS3RECOMP_VK_SHADER_MODE` | sync, async | próximo início |
| Threads de shader | `PS3RECOMP_VK_SHADER_WORKERS` | 0 (pelos núcleos), 1 a 8 | próximo início |
| Shader Quality | `PS3RECOMP_VK_SHADER_QUALITY` | auto, low, high, ultra | amostragem na hora; o resto no próximo início |
| WCB, WDB, RCB, RDB | `PS3RECOMP_RSX_*` | 0, 1 | próximo início |
| Strict Rendering | `PS3RECOMP_RSX_STRICT` | 0, 1 | próximo início |
| Multithreaded RSX | `PS3RECOMP_RSX_MT` | 0, 1 | próximo início |
| Disable ZCull | nenhuma | desabilitada em todas | não se aplica |

## Regras

- Uma opção que o aparelho não tem continua na tela, apagada, com o motivo logo abaixo (`Opt::unavailable`).
- Um valor que a GPU ou a tela não oferece aparece na lista, sem poder ser escolhido, com o motivo no texto.
- Quando o renderizador usa algo diferente do pedido, o cartão "Em uso na última sessão" mostra pedido, usado e motivo.
- Nada reinicia o jogo sozinho.
- **Async deixa de desenhar um objeto até o shader ficar pronto.** Por isso o padrão em Android e Switch é Síncrono. No PC o padrão continua Async, como antes.
- PS3 Resolution não muda a imagem: o jogo desenha em 1920 × 1080 nos dois modos. O texto de ajuda diz isso.
