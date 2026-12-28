# Arquitetura de entrada

Três camadas, cada uma sem conhecer a de cima.

| Camada | Arquivos | Conhece o console? |
|---|---|---|
| Dispositivos: quais existem, tipo, estado físico, vibração | `runtime/switch/controls/nx_pads.{h,c}` | Sim (libnx) |
| Mapeamento: botões físicos para ações, analógicos, arquivo de configuração | `runtime/common/controls/pad_map.{h,c}` | Não; C puro, serve a qualquer plataforma |
| Tela de configuração | `runtime/switch/controls/pad_menu.{h,c}`, `pad_text*`, `nx_draw.{h,c}` | Não; é desenhada pelo `nx_touch_vk.c` |

`runtime/switch/src/nx_input.cpp` junta tudo a cada 4 ms, em uma única thread:

1. `nx_pads_read` lê os controles e escolhe o ativo (o último usado).
2. `pad_turn` gira o analógico de um Joy-Con deitado e `pad_apply` aplica a tabela do jogador.
3. Se a tela está aberta, ela recebe a entrada e o jogo não recebe nada.
4. O resultado se junta ao toque e vira uma palavra de 64 bits, que o jogo lê por `ps3_touch_pad_state`. Nenhuma fonte grava pela metade.

O jogo continua vendo só botões do controle de PS3; não há identificador físico no gameplay.

## Decisões

- **Sem SDL para controles.** O SDL também configurava o console para oito controles próprios e podia entregar botões sem mapear. `nx_audio.c` retira essas partes do `SDL_InitSubSystem`.
- **Sem alocação por quadro.** Tudo é estático. O laço de 4 ms já existia.
- **Pausa.** Uma fase pausada não executa passos (`nx_stage_steps`). O Start só é enviado enquanto a fase anda, no máximo três vezes; assim o jogo já pausado não é despausado.
- **Outras plataformas.** Nada em Linux, Windows ou Android foi alterado. O mapeamento fica disponível para elas, mas ainda não é usado lá.

## Testes no PC

`runtime/switch/controls/tests/run.sh [PASTA]` testa o mapeamento e a tela, e gera imagens dela em 16 idiomas.
