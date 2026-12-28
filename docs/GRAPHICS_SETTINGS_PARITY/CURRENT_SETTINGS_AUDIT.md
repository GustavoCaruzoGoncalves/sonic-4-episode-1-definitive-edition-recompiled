# Auditoria: o que existia antes

Situação do código em 26/12/2026, antes desta mudança. "Lida" significa que o runtime daquela plataforma consultava a variável; não basta o menu mostrar a opção.

| Opção | Variável | Windows | Linux | Android | Switch |
|---|---|---|---|---|---|
| Renderer | `PS3RECOMP_GRAPHICS_BACKEND` | Vulkan, OpenGL | Vulkan, OpenGL | só Vulkan | só Vulkan |
| GPU | `PS3RECOMP_VK_DEVICE` | lida | lida | lida | lida |
| PS3 Resolution | `PS3_VIDEO_RES` | não lida | lida | não lida | não lida |
| Resolução da imagem | `PS3RECOMP_VK_WIDTH/HEIGHT` ou `RSX_VK_TARGET_RES` | lida | lida | só 720 ou 1080 no menu | só 720 ou 1080 no menu |
| Filtro de escala | `PS3RECOMP_VK_OUTPUT_FILTER` | só no OpenGL | lida | lida | lida |
| Anisotropia | `PS3RECOMP_VK_ANISO` | lida | lida | lida; "auto" ignorava o valor do jogo | igual ao Android |
| Present Mode | `RSX_VK_PRESENT_MODE` | lida, sem avisar se o modo faltava | igual | igual | igual |
| Strict GPU Sync | `RSX_VK_SYNC` | lida | lida | lida | lida |
| Draw Batching | `VK_DRAW_BATCH` | lida | lida | lida | lida |
| Full Barrier | `VK_DRAW_BATCH_FULL_BARRIER` | lida | lida | **não existia** | **não existia** |
| Direct Present | `PS3RECOMP_VK_DIRECT_PRESENT` | lida | lida | lida | lida |
| Guest SPIR-V | `PS3RECOMP_VK_GUEST_PROGRAMS` | lida | lida | lida | obrigatória |
| Telemetria de FPS | `PS3RECOMP_VK_FPS` | lida | lida | lida | lida |
| Frame Wait | `PS3_FRAME_WAIT` | não lida em ms | lida | **não existia** | **não existia** |
| Cache de pipeline | `PS3RECOMP_VK_PIPELINE_CACHE` | lida | lida | lida | lida |
| MSAA 2×/4×/8× | `PS3RECOMP_VK_MSAA` | lida | lida | **não existia** | **não existia** |
| Shader Mode | `PS3RECOMP_VK_SHADER_MODE` | lida | lida | **não existia** | **não existia** |
| Número de workers | nenhuma | fixo em 4 | fixo em 4 | **não existia** | **não existia** |
| Shader Quality | `PS3RECOMP_VK_SHADER_QUALITY` | lida | lida | **não existia** | **não existia** |
| WCB, WDB, RCB, RDB | `PS3RECOMP_RSX_*` | lidas | lidas | **não existiam** | **não existiam** |
| Strict Rendering | `PS3RECOMP_RSX_STRICT` | lida | lida | **não existia** | **não existia** |
| Multithreaded RSX | `PS3RECOMP_RSX_MT` | lida | lida | **não existia** | **não existia** |
| Disable ZCull | nenhuma | sem efeito possível | igual | igual | igual |

## O que era só interface

- **Filtro de escala no Windows com Vulkan** e **PS3 Resolution no Windows**: o menu salvava e enviava, e o runtime não lia.
- **Disable ZCull**: nenhum renderizador faz consultas de oclusão na GPU. O jogo sempre recebe "visível", então não há o que desligar.
- **FXAA, FSR e os dois modos com interpretador**: aparecem no menu do PC como "sem suporte". Não estão implementados em lugar nenhum, e continuam assim.
- Nada mudava com o jogo aberto: toda opção era lida uma vez, no início.

## Defeitos encontrados no PC durante o trabalho

1. Com MSAA, o que a CPU escrevia num alvo de cor se perdia na resolução seguinte.
2. Com MSAA, a profundidade era lida de volta desatualizada.
3. Ao fechar, os anéis de memória eram liberados duas vezes quando o segundo slot era o atual, o que podia derrubar o processo.

Os três foram corrigidos em Linux e Windows (`rsx_vulkan_backend.c`).
