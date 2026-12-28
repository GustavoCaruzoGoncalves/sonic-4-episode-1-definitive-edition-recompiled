# O que cada aparelho oferece

Medido nos aparelhos em 27/12/2026, pelo que o driver e a tela informaram ao jogo.

| Recurso | Linux (RTX 5060) | Windows (Wine, RTX 5060) | Android (Moto G52 e G9 Play, Adreno 610) | Switch (Tegra X1, NVK) |
|---|---|---|---|---|
| MSAA 2×, 4× | sim | sim | sim | sim |
| MSAA 8× | sim | sim | **não** | sim |
| Anisotropia até 16× | sim | sim | sim | sim |
| VSync (fifo) | sim | sim | sim | sim |
| Mailbox | não nesta tela | não nesta tela | sim | **não** |
| Immediate (sem VSync) | sim | sim | **não** | sim |
| Sombreamento por amostra (Ultra) | sim | sim | sim | sim, confirmado no log do console (`shader_quality requested=3 applied=3`) |
| Mais de uma GPU | possível | possível | não | não |
| Janela | sim | sim | não | não |
| OpenGL | sim | sim | não | não |
| Mudar com o jogo aberto | sim | sim | sim | não: o launcher fecha |

## Como o programa descobre

- **Antes de jogar:** o launcher consulta o driver Vulkan. No Switch os dados são fixos, porque só há uma GPU.
- **Ao jogar:** o runtime escreve no log o que encontrou (`[graphics] msaa_modes`, `[graphics] present_modes`) e, para cada opção, pedido, usado e motivo.
- **Depois de jogar:** o cartão "Em uso na última sessão" mostra isso, e as listas passam a bloquear o que a tela não oferece.

## Sem suporte ou não implementado

| Item | Situação | Motivo |
|---|---|---|
| Disable ZCull | sem efeito possível em todas | nenhum renderizador faz consultas de oclusão na GPU |
| Modo de exibição em Android e Switch | sem suporte | não existe janela |
| Guest SPIR-V desligado no Switch | sem suporte | o jogo não abre sem ele |
| FXAA, FSR, modos com interpretador de shader | **não implementados** em nenhuma | aparecem apagados, como já era no PC |
