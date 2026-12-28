# Botões de toque no Android

| Design | Pular | Ação | Voltar | Super Sonic | Pausa |
|---|---|---|---|---|---|
| Clássico (padrão) | Sonic girando | estrela | seta | Super Sonic | PAUSE |
| Nintendo | B | Y | A | X | + |
| Xbox | A | X | B | Y | Menu |
| PlayStation | ✕ | □ | ○ | △ | Options |
| Genérico | ponto de baixo | ponto da esquerda | ponto da direita | ponto de cima | Menu |

Só a imagem muda. Posição, tamanho, área de toque, opacidade e comando são os mesmos em todos.

## Comportamento

- Quando um controle físico passa a ser usado, os botões de toque desaparecem aos poucos.
- Eles voltam ao tocar na tela, e **o primeiro toque já funciona**. Voltam também quando o controle é desconectado.
- No modo de edição ficam sempre visíveis.
- As instruções do jogo acompanham o design enquanto se joga pelo toque.

## Onde escolher

- Launcher: Configurações, Áudio & Controle, "Visual dos botões de toque".
- Durante o jogo: segurar o botão HUD, na tela "Controles de toque".

As duas telas gravam o mesmo arquivo, e o jogo aberto aplica a mudança em até meio segundo. No Switch, a opção
equivalente fica no menu de controles do jogo.

Código: `ButtonLook.java` (preferência e imagens), `TouchControlsView.java`, `TouchControlElement.java`.
Imagens: `android/app/src/main/res/raw/pad_*.png`, criadas pelo mesmo gerador dos ícones.
