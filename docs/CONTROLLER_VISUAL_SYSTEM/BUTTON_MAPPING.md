# Botão, posição, ícone e ação

Quatro coisas separadas:

| Camada | Exemplo | Onde fica |
|---|---|---|
| Ação do jogo | pular, voltar, pausar | o próprio jogo |
| Botão lógico | ✕, ○, START (o que o jogo lê) | `cellPad.c` |
| Botão físico | o de baixo, o da direita | SDL, XInput, libnx |
| Ícone | A, B, ✕ | `runtime/common/glyphs` |

## Mapeamento padrão

O mapeamento é pela **posição**, e os ícones não o alteram.

| Lógico | Posição | Xbox | Nintendo | PlayStation | Teclado |
|---|---|---|---|---|---|
| ✕ | baixo | A | B | ✕ | Z |
| ○ | direita | B | A | ○ | X |
| □ | esquerda | X | Y | □ | A |
| △ | cima | Y | X | △ | S |
| L1 / R1 | ombros | LB / RB | L / R | L1 / R1 | Q / W |
| L2 / R2 | gatilhos | LT / RT | ZL / ZR | L2 / R2 | 1 / 2 |
| START | | Menu | + | Options | Enter |

Por isso "Voltar" (○) aparece como B no Xbox e como A no Nintendo: é o mesmo lugar, com outra letra.

## Remapeamento

No Switch, cada controle pode ser remapeado no menu do jogo. `glyph_map_of_profile`
(`runtime/common/glyphs/glyph_pad_map.c`) transforma a tabela do jogador em ícones, e o jogo mostra o botão que de
fato executa a ação. Uma ação feita por vários botões juntos mostra até três ícones. No PC e no Android o jogo não
tem remapeamento próprio, e um remapeamento feito por fora (Steam Input, por exemplo) não é visível para ele.

## Joy-Con sozinho

- Deitado, o Joy-Con esquerdo tem setas no lugar de A B X Y. O ícone mostra a seta **impressa** no botão.
- SL e SR têm ícones próprios.
- No Joy-Con direito, o único analógico é mostrado como R.
- Com um estilo que não é Nintendo, vale a posição com o controle na mão.
