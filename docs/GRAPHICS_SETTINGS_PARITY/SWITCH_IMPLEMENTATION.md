# Nintendo Switch

O jogo do Switch é compilado a partir do renderizador do Android, com adaptações em `runtime/switch`. Por isso recebe a mesma implementação das opções, sobre Vulkan com o driver NVK.

## O que é próprio do Switch

- `runtime/switch/configure.py` inclui `runtime/common/graphics_settings`.
- A troca de imagens (`PS3RECOMP_VK_COPY_SWAP`) agora faz parte do renderizador de `runtime/android`; o Switch não aplica mais um patch próprio. A troca de imagens em cópias de tela cheia continua valendo e, com MSAA, só é usada onde é segura.
- O launcher escreve `play.env` só com o que difere do padrão, para não anular os padrões do jogo no console.

## Do launcher ao jogo

O launcher fecha para o jogo abrir. **Não há mudança ao vivo:** tudo vale no próximo início, e o subtítulo da página diz isso. Ao voltar, o launcher lê o log do jogo e mostra pedido, usado e motivo.

## Particularidades

- **Resolução automática** acompanha o modo: 720p nas mãos e 1080p na TV.
- **Modo de exibição** aparece apagado (sempre tela cheia). **GPU** aparece sem seletor (só há uma).
- **Guest SPIR-V** fica sempre ligado, com o motivo: sem ele o jogo não abre.
- **Mailbox** não é oferecido pela tela do console; o jogo usa VSync e diz isso.
- **Navegação** por direcional, A, B, L/R e ZL/ZR; toque também funciona.
