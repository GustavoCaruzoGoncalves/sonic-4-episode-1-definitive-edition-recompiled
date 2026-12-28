# Resultados dos testes

Data: 27/12/2026.

**Nenhum controle físico foi usado.** Os testes usam controles simulados, que informam ao sistema os
identificadores do modelo. Eles provam a identificação, os ícones e a troca; não provam a compatibilidade com um
aparelho real.

## Cenários pedidos

| # | Cenário | Linux | Android (Moto G9 Play) | Switch (console) | Windows |
|---|---|---|---|---|---|
| 1 | Início sem controle | ok, ícones de teclado | ok, ícones de toque | não testado | ok no Wine |
| 2 | Controle Xbox | ok: 360, One, Series | ok: One | não se aplica | não testado |
| 3 | Controle PlayStation | ok: PS3, PS4, PS5 | ok: Hori licenciado de PS4 | não se aplica | não testado |
| 4 | Controle Nintendo | ok: Pro | não testado | ok: Pro, Joy-Con | não testado |
| 5 | Troca entre dois controles | ok | ok, depois de uma correção | ok | não testado |
| 6 | Desconexão durante a fase | ok | ok, no menu de pausa da fase | não testado | não testado |
| 7 | Volta ao toque | não se aplica | ok | não testado | não se aplica |
| 8 | Mudança manual do design | ok, 12 estilos com o jogo aberto | ok | ok, no menu do jogo | ok no Wine, 3 estilos |
| 9 | Preferência guardada | ok | ok, após reiniciar | não testado | não testado |
| 10 | Remapeamento | não se aplica | não se aplica | só no teste de PC | não se aplica |
| 11 | Joy-Con sozinho e par | não se aplica | não se aplica | ok: esquerdo e par; direito só no teste de PC | não se aplica |
| 12 | Controle genérico | ok | ok | não testado | não testado |

- Os testes no console foram feitos por outra sessão de trabalho, com controles simulados: Ajuda e Opções, página 1
  de Como Jogar e Controles, a 59,92 FPS em três rodadas, como antes.
- No Moto G9 Play o jogo se manteve em 60 FPS nas telas capturadas da fase.
- No Android, o sistema recusou um DualShock 4 e um Pro Controller simulados, porque seus drivers esperam respostas
  do aparelho real. Isso não diz nada sobre os controles verdadeiros.
- No Wine, o executável Windows rodou a 60 FPS, com entradas gravadas. A leitura do modelo por XInput não foi exercitada.

## Testes automáticos

| Teste | Resultado |
|---|---|
| `runtime/common/glyphs/tests/run.sh` | passou, sem avisos de memória |
| `runtime/switch/controls/tests/run.sh` | passou |
| `runtime/switch/touch/tests/run.sh` | passou |
| `cargo test` do launcher | passou. Um teste de vídeo, alheio a este trabalho, falhou uma vez com o PC carregado e passou ao repetir |
| `cargo test --release` em `l10n` | passou. Sem `--release`, `layla::tests::round_trip` falha por um estouro no próprio teste, anterior a este trabalho |
| `scripts/check_i18n.py` | nenhuma chave faltando. Continua a avisar sobre nomes próprios não traduzidos, como já fazia |
| Compilação dos quatro runtimes e dos launchers de Linux, Windows, Android e Switch | passou |

## Defeitos encontrados e corrigidos

1. O segundo controle mudava os ícones, mas não comandava o jogo, que só lê a primeira porta.
2. No Android e no Windows, mesmo após essa correção, o jogo recebia "nada mudou" do segundo controle. Visto no
   telefone e corrigido lá; no Windows a mesma correção só foi compilada.
3. Um analógico preso segurava os ícones para sempre. Agora deixa de contar após 5 s.
4. Os nomes das linhas do menu do Switch estavam deslocados.
5. No Android, cada design de toque visto ficava na memória (cerca de 10 MB). Agora fica só o atual.

## Imagens

- [Estilos no Linux](screenshots/linux-all-styles.jpg)
- [Pausa e textos em português](screenshots/linux-pause-and-portuguese.jpg)
- [Designs de toque e pausa com controle, no telefone](screenshots/android-touch-designs-and-pause.jpg)
- [Configurações no telefone](screenshots/android-settings.jpg)
- [Estilo Nintendo escolhido à mão, com controle Xbox](screenshots/android-manual-style-nintendo-with-xbox-pad.jpg)
- [Launcher no Linux](screenshots/launcher-linux.jpg)
- [Executável Windows no Wine](screenshots/windows-exe-in-wine.jpg)
- [Menu do Switch, desenhado no PC](screenshots/switch-menu-host.jpg)

## Repetir

`runtime/common/glyphs/tests/virtual_pads.py` cria controles simulados para todo o sistema (Linux).
`tests/pads_inside.c` cria controles visíveis só para um processo, sem afetar outros programas.
