# Designs de controle

O jogo guarda as instruções de botão como texturas prontas do PS3. O sistema visual reconhece essas
texturas pelo conteúdo e as redesenha com os ícones do dispositivo em uso. Os arquivos do jogo não mudam.

## Conjuntos de ícones

Cada conjunto tem até 24 ícones de 96×96 px com transparência, em `runtime/common/glyphs/glyph_pack.inc`
(190 imagens, cerca de 1,4 MiB). Quando um controle não tem um botão, o ícone não existe.

| Conjunto | Usado para | Botões de ação (baixo, direita, esquerda, cima) | Ombros e gatilhos |
|---|---|---|---|
| `touch` | tela de toque, design clássico | símbolos dos botões da tela | não há |
| `switch` | Pro Controller e estilo Nintendo Switch | B A Y X | L R ZL ZR |
| `joycon` | par de Joy-Con e Joy-Con sozinho | B A Y X, ou as setas do Joy-Con esquerdo | L R ZL ZR SL SR |
| `xbox360` | Xbox 360 | A B X Y coloridos | LB RB LT RT |
| `xboxone` | Xbox One | A B X Y | LB RB LT RT |
| `xboxseries` | Xbox Series X/S | A B X Y | LB RB LT RT |
| `xbox` | Xbox sem modelo definido | A B X Y | LB RB LT RT |
| `ps3` | PlayStation 3 | ✕ ○ □ △ | L1 R1 L2 R2, Start e Select |
| `ps4` | PlayStation 4 | ✕ ○ □ △ | L1 R1 L2 R2, Options e Share |
| `ps5` | PlayStation 5 | ✕ ○ □ △ claros | L1 R1 L2 R2, Options e Create |
| `playstation` | PlayStation sem modelo definido | ✕ ○ □ △ | L1 R1 L2 R2 |
| `generic` | controle desconhecido | quatro pontos, com o do botão aceso | L1 R1 L2 R2 |
| `letters` | controles com A B X Y sem cor | A B X Y | LB RB LT RT |
| `keyboard` | teclado, no PC sem controle | Z X A S | Q W 1 2 |

O conjunto genérico mostra a **posição** do botão, porque a letra impressa nele é desconhecida.

## Opção "Estilo dos botões do controle"

| Valor em `glyphs.conf` | Nome |
|---|---|
| `auto` (padrão) | Automático |
| `switch` | Nintendo Switch |
| `xbox360`, `xboxone`, `xboxseries`, `xbox` | Xbox 360, One, Series X\|S, genérico |
| `ps3`, `ps4`, `ps5`, `playstation` | PlayStation 3, 4, 5, genérico |
| `generic` | Controle genérico |
| `letters` | controles com A B X Y sem cor | A B X Y | LB RB LT RT |

Um estilo escolhido à mão vale para qualquer controle, mesmo que ele seja reconhecido como outro. Enquanto a
pessoa joga pelo toque, os ícones seguem o design dos botões da tela.

## Regras visuais

- O ícone ocupa o mesmo lugar e a mesma altura do original, então o texto ao lado não se move.
- As duas ilustrações de controle (Controles e Como Jogar) trocam também a silhueta: PlayStation, Xbox, Pro,
  Joy-Con, telefone ou teclado.
- Um conjunto novo entra em `SETS`, no gerador `scripts/gen_controller_glyphs.py`, e na lista `GSET_*` de
  `runtime/common/glyphs/glyphs.h`, na mesma ordem.
