# Android

Vulkan é a única API gráfica; nada de OpenGL ES voltou.

## O que o Android ganhou

| Opção | Antes | Agora |
|---|---|---|
| MSAA 2×, 4×, 8× | não existia no renderizador | alvos multiamostrados, resolução e pipelines próprios em `rsx_vulkan_backend.c` |
| Anisotropia, filtro de saída | lidos só no início; "auto" ignorava o valor do jogo | mudam também com o jogo aberto; "auto" segue o jogo |
| Shader Mode e threads | só síncrono | compilação em segundo plano com 1 a 8 threads |
| Shader Quality | não existia | precisão no SPIR-V (`rsx_shader_spirv.cpp`), taxa de amostragem e sombreamento por amostra (Ultra) |
| WCB, WDB, RCB, RDB | não existiam | leitura e escrita dos buffers em `rsx_draw_engine.c` |
| Strict, Multithreaded RSX, Full Barrier | não existiam | passe próprio e thread de apresentação (`rsx_present_thread.h`) |
| Frame Wait em ms | não existia | igual ao PC; Frame Wait e limite de FPS mudam com o jogo aberto |
| PS3 Resolution | fixa em 720p | 720p ou 1080p |

## Do launcher ao jogo

O launcher grava `files/bench.env`. O mesmo arquivo é o canal ao vivo: o runtime o relê quando muda. Em `files/sonic4.log` ficam as linhas `[graphics]` que alimentam o cartão "Em uso na última sessão".

## Particularidades

- **Modo de exibição** aparece apagado: o Android sempre mostra o jogo em tela cheia.
- **GPU** mostra a GPU do aparelho, sem seletor, porque só existe uma.
- **Resolução**: 360 a 1080 linhas, mais a resolução da cena 3D, que é o ajuste com maior efeito no desempenho.
- **Shader Mode padrão: Síncrono.** O Async deixa de desenhar um objeto até o shader ficar pronto. Fica à escolha de quem joga.
- Valores que a GPU não oferece ficam na lista sem poder ser escolhidos.
