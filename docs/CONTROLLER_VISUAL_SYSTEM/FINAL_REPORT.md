# Relatório final

O jogo mostra os botões do dispositivo em uso e troca os ícones sem reiniciar, em Linux, Windows, Android e
Nintendo Switch. Todos usam a mesma biblioteca, `runtime/common/glyphs`. Falta testar com controles físicos.

## O que foi feito

- 14 conjuntos de ícones e 12 opções de estilo, com Automático como padrão.
- Identificação por VID/PID, com 470 aparelhos conhecidos, e um genérico para o resto.
- Escolha do dispositivo ativo pelo uso real, sem alternância constante. O controle em uso também comanda o jogo.
- Ícones trocados em menus, tutoriais, ilustrações de controle, mapa, escolha de ato, avisos e pausa, também nos
  textos traduzidos.
- Cinco designs para os botões de toque do Android, que somem enquanto um controle é usado.
- Escolha no launcher, na tela de toque do Android e no menu do Switch, em todos os idiomas do launcher.
- Ícones de licença CC0, com origem registrada.

O mapeamento dos comandos não mudou. O launcher não altera mais o `data.cpk` no Android.

## O que falta confirmar

1. **Controles físicos**, em qualquer plataforma.
2. **Windows real.** No Wine, só a exibição e a troca manual foram vistas; falta conectar controles.
3. **No console:** Joy-Con direito, remapeamento, mapa de zonas, textos traduzidos e o launcher do Switch.

## Limites conhecidos

- No Windows, controles PlayStation e Nintendo só funcionam por programas que os apresentam como Xbox, e aparecem
  com ícones de Xbox. O estilo pode ser escolhido à mão.
- Quando só o SDL identifica um Xbox, ele não separa One de Series: aparece o Xbox genérico.
- No Android, um controle recém-conectado pode levar até 3 s para ser notado.
- Remapeamentos feitos fora do jogo não são visíveis para ele.

## Arquivos que merecem atenção

- `cellPad.c` (Linux, Windows, Android): troca de portas, explicada em `PLATFORM_INTEGRATION.md`.
- `TouchControlsBitmaps.java` foi removido, porque `ButtonLook.java` o substitui. `scripts/extract_svg_images.py`
  ainda cita esse arquivo como saída.
- `android/launcher/Cargo.lock` foi atualizado, porque não incluía dependências novas do launcher.

Nenhum commit foi feito. Resultados detalhados em `TEST_RESULTS.md`.
