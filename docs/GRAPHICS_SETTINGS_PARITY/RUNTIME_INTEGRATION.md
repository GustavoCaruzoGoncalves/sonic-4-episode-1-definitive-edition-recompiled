# Integração com o runtime

## Módulo comum

`runtime/common/graphics_settings` é compilado nos quatro runtimes (`GraphicsSettings.cmake`; no Switch, `runtime/switch/configure.py`). Ele não conhece Vulkan.

- `gfx_live(opção)`: valor atual de uma opção que pode mudar.
- `gfx_live_poll()`: uma vez por quadro; relê o arquivo de `PS3RECOMP_GRAPHICS_CONFIG` no máximo duas vezes por segundo e devolve o que mudou.
- `gfx_msaa`, `gfx_shader_async`, `gfx_shader_workers`, `gfx_flag`, `gfx_video_1080`: lidas no início.
- `gfx_report`: diz o que foi pedido, o que foi usado e por quê.

O arquivo ao vivo tem linhas `CHAVE=VALOR` com as mesmas chaves do ambiente e **vence** o ambiente para as nove opções que mudam na hora. No PC é `Config/graphics_live.conf`; no Android é o próprio `files/bench.env`. O launcher grava em arquivo temporário e renomeia, então o jogo nunca lê metade.

Para medir com variáveis próprias, passe `PS3RECOMP_GRAPHICS_CONFIG=` vazio.

## O que o jogo escreve no log

```
[graphics] option=msaa requested=8 applied=4 reason=...
[graphics] present_modes fifo=1 mailbox=0 immediate=1
[graphics] msaa_modes 2=1 4=1 8=0
[graphics] live PS3RECOMP_FPS_LIMIT: 60 -> 30
```

O launcher lê essas linhas para saber o que oferecer da próxima vez.

## Como cada opção age

| Opção | Efeito real |
|---|---|
| MSAA | cada alvo ganha uma segunda imagem com as amostras; o passe desenha nela e resolve para a imagem comum, que é a que todo o resto lê |
| Anisotropia, qualidade | os samplers são refeitos na mudança |
| Present Mode | o swapchain é refeito; se a superfície não oferece o modo, fica em FIFO e relata |
| Limite de FPS, Frame Wait | mudam o período do relógio de apresentação (`frame_clock_present_period`); a simulação continua em 59,94 Hz |
| Async, workers | uma fila de compilação com N threads; os draws cujo pipeline não está pronto ficam de fora |
| Strict GPU Sync | espera a GPU ao fim de cada lote |
| Full Barrier | barreira de memória completa entre lotes |
| WCB, WDB | percebem escrita da CPU na memória do alvo e a levam à GPU |
| RCB, RDB | copiam o alvo da GPU para a memória do jogo a cada quadro |
| Strict Rendering | liga sincronização e barreira completas e desliga atalhos |
| Multithreaded RSX | a apresentação passa para uma thread própria |

## Guardas do modo de vídeo

`native_guard.cpp` e `module_hooks.cpp` paravam o jogo em qualquer modo que não fosse 720p. Agora exigem o modo **configurado** (720p ou 1080p) e continuam parando nos outros. Pelas regras de `AGENTS.md`, isso pede a validação de quem mantém o projeto.

## Cache de pipeline

`PS3RECOMP_VK_PIPELINE_CACHE` recebe o caminho do arquivo. No PC, `off` mantém o cache só na memória; sem valor, o runtime usa `ps3recomp_pipeline.cache` na pasta de trabalho.

## Telemetria com Multithreaded RSX

A thread de apresentação anota quando cada quadro foi mostrado, e a thread do renderizador faz a conta e escreve `[RSX FPS]`.
