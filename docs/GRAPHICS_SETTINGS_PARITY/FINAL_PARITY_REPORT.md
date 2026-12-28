# Relatório final de paridade

Windows, Linux, Android e Switch têm agora a mesma lista de opções, nas mesmas três categorias, com o mesmo código de definição, tela, gravação e leitura. As opções foram testadas em partidas reais nas quatro; o Windows, só em Wine.

## Matriz

- **sim**: funciona e foi confirmada em partida
- **próx.**: funciona, vale no próximo início; **ao vivo**: muda com o jogo aberto
- **apagada**: visível, desabilitada, com o motivo na tela

| Opção | Windows (Wine) | Linux | Android | Switch |
|---|---|---|---|---|
| Renderer | sim, próx. | sim, próx. | só Vulkan, informado | só Vulkan, informado |
| GPU | entregue, troca não testada | entregue, troca não testada | nome, sem seletor | nome, sem seletor |
| PS3 Resolution | sim, próx. | sim, próx. | sim, próx. | sim, próx. |
| Resolução e personalizada | sim, próx. | sim, próx. | sim, próx. | sim, próx. |
| Resolução da cena 3D | não se aplica | não se aplica | já existia | já existia |
| Modo de exibição | sim, próx. | sim, próx. | apagada | apagada |
| Proporção, Ultrawide | já existia | já existia | já existia | já existia |
| Filtro de escala | sim, ao vivo | sim, ao vivo | sim, ao vivo | sim, próx. |
| Anisotropia | sim, ao vivo | sim, ao vivo | sim, ao vivo | sim, próx. |
| Present Mode | sim, ao vivo | sim, ao vivo | sim, ao vivo; sem immediate | sim, próx.; sem mailbox |
| Limite de FPS, Frame Wait | sim, ao vivo | sim, ao vivo | sim, ao vivo | sim, próx. |
| Strict GPU Sync, Full Barrier | sim, ao vivo | sim, ao vivo | sim, ao vivo | sim, próx. |
| Draw Batching | sim, próx. | sim, próx. | sim, próx. | sim, próx. |
| Direct Present | sim, próx. | sim, próx. | sim, próx. | sim, próx. |
| Guest SPIR-V | já existia | já existia | já existia | apagada, sempre ligada |
| Telemetria de FPS | sim, ao vivo | sim, ao vivo | sim, ao vivo | sim, próx. |
| Cache em disco | sim, próx. | sim, próx. | já existia | já existia |
| Limpar cache | mesmo código do Linux | sim | já existia | já existia |
| MSAA 2×, 4× | sim, próx. | sim, próx. | sim, próx. | sim, próx.; 4× a 41 fps |
| MSAA 8× | sim, próx. | sim, próx. | valor bloqueado: a GPU não tem | sim, próx.; 16 fps |
| Shader Mode, threads | sim, próx. | sim, próx. | sim, próx. | só Síncrono; Async bloqueado: causa atrasos |
| Shader Quality | sim | sim | sim | sim, até Ultra |
| WCB, WDB, RCB, RDB | sim, próx. | sim, próx. | sim, próx. | sim, próx. |
| Strict Rendering | sim, próx. | sim, próx. | sim, próx. | sim, próx. |
| Multithreaded RSX | sim, próx. | sim, próx. | sim, próx.; mais lento | bloqueada: causa atrasos |
| Disable ZCull | apagada | apagada | apagada | apagada |

## O que ainda falta

1. **Windows nativo.** Só foi testado em Wine, com a placa NVIDIA. Precisa de uma rodada numa máquina com Windows.
2. **Troca de GPU no PC.** Exige um computador com duas GPUs.

## Decisões para quem mantém o projeto

- `native_guard.cpp` e `module_hooks.cpp` exigiam vídeo em 720p; agora exigem o modo configurado. Precisa de validação.
- Em Android e Switch o padrão do Shader Mode é Síncrono, porque o Async deixa de desenhar um objeto até o shader ficar pronto.
- RCB, WDB e RDB custam caro: 11 a 17 fps no Switch, RCB a 14 no G52 e a 30 no PC com RTX 5060. Ficam disponíveis e desligados.
- Multithreaded RSX é mais lento na Adreno 610 (36,5 contra 58,9 fps). Fica disponível e desligado.

## Fora do que foi feito

FXAA, FSR e os modos com interpretador de shader não existem em nenhuma plataforma e continuam apagados. Nenhum commit foi feito. OpenGL ES não voltou ao Android.

Depois deste trabalho, o menu ganhou a configuração automática em Windows, Linux e Android: [AUTO_GRAPHICS_OPTIMIZATION](../AUTO_GRAPHICS_OPTIMIZATION/FINAL_REPORT.md).
