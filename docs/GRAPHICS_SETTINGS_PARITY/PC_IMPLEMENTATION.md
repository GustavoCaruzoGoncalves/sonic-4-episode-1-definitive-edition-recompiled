# PC: Windows e Linux

O PC já tinha a maior parte das opções. O que faltava era fazer várias delas valerem de verdade, aplicar ao vivo e dizer o que foi usado.

## O que mudou no runtime

Vale para `runtime/linux/ps3-native` e `runtime/windows/ps3-native`.

| Mudança | Arquivos |
|---|---|
| Leitura única das opções, mudança ao vivo e relato `[graphics]` | `runtime/common/graphics_settings/`, ligado no `CMakeLists.txt` de cada um |
| Renderizador Vulkan usa essa leitura | `external/ps3recomp/libs/video/rsx_vulkan_backend.c` |
| Limite de FPS e frame wait mudam com o jogo aberto, também em OpenGL | `runtime/common/frame_timing/frame_clock.[ch]` |
| PS3 Resolution chega ao jogo (720p ou 1080p) | `cellVideoOut.c`; `native_guard.cpp`, `module_hooks.cpp` e `main.cpp` no Windows |

**Precisa da validação de quem mantém o projeto:** as verificações de `native_guard.cpp` e `module_hooks.cpp` exigiam 1280 × 720 fixo. Agora exigem o modo de vídeo configurado. Elas continuam barrando qualquer outro valor.

## Do launcher ao jogo

1. O launcher salva em `Config/launcher_config.toml`.
2. Ao abrir o jogo, passa as opções como variáveis de ambiente e informa em `PS3RECOMP_GRAPHICS_CONFIG` o caminho de `Config/graphics_live.conf`.
3. Com o jogo aberto, mudar uma opção "na hora" regrava esse arquivo. O runtime percebe, aplica e escreve `[graphics] live NOME: antes -> depois`.
4. O launcher lê as linhas `[graphics]` do log e mostra pedido, usado e motivo no cartão "Em uso na última sessão".

## Particularidades

- **OpenGL continua funcionando** nos dois sistemas. As opções que só existem em Vulkan ficam apagadas, com o motivo.
- **Seleção de GPU** só existe no PC, porque só ali há mais de uma GPU possível.
- **Present mode** depende da tela. Quando a superfície não oferece o modo pedido, o jogo usa VSync e diz `not offered by this display surface`.
- **Strict Rendering** liga também a sincronização e a barreira completa; o relato mostra isso como motivo.
- **Async** é o padrão no PC, como antes. Um objeto novo pode aparecer alguns quadros depois.
