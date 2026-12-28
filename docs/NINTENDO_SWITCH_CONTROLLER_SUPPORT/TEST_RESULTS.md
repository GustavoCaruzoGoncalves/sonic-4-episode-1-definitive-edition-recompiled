# Resultados dos testes

## No PC

- `runtime/switch/controls/tests/run.sh`: mapeamento e tela aprovados, com verificação de memória. Inclui arquivo danificado, conflitos, combinações, captura, troca de controle no meio de uma captura e 16 idiomas.
- `runtime/switch/touch/tests/run.sh`: 93 verificações do toque aprovadas.

## No console, com controles virtuais

Switch V1, firmware 22.5.0, portátil. Trechos do log e capturas em `evidence/`.

| Teste | Resultado |
|---|---|
| Esquerdo e direito deitados: botões e quatro direções | Aprovado |
| SL, SR e SL+SR | Aprovado, com a ressalva de `DEVICE_COMPATIBILITY.md` |
| Um Joy-Con, depois o segundo: vira par | Aprovado |
| Dois separados, depois unidos pela configuração | Aprovado |
| Par desfeito pela configuração | Aprovado; a versão final evita uma pausa indevida nesse caso, e essa correção não foi testada dentro da fase |
| Perder metade do par com a tela aberta | Aprovado |
| Remapear com captura, aviso de conflito | Aprovado |
| Configuração mantida depois de fechar e abrir | Aprovado |
| Combinação L+A, ação vazia, modelo "Pela letra", Joy-Con em pé | Aprovado |
| Analógico direito, sensibilidade, zona morta e inversão | Aprovado |
| Abrir a tela na fase pausa; com o jogo já pausado continua pausado | Aprovado (o segundo caso falhou na primeira versão) |
| Perder o Pro na fase pausa | Aprovado |
| Fechar o jogo com controles virtuais ligados | Aprovado (derrubava o Sonic 4 Dev na primeira versão) |

## Desempenho

Ato 1 gravado, uma rodada, comparado a três rodadas anteriores do mesmo trajeto:

| | Antes (3 rodadas) | Com os controles |
|---|---|---|
| FPS médio | 59,92 a 59,93 | 59,93 |
| CPU por quadro | 26,1 a 26,9 ms | 26,7 ms |
| Quadros acima de 18 ms | 67 a 106 | 95 |
| Quadros acima de 20 ms | 1 | 2 |

A gravação não usa a leitura de controles. Medida à parte, no modo de jogo, a atualização completa (controles, toque e vibração) leva em média 0,03 a 0,04 ms a cada 4 ms, e cerca de 0,1 ms com a tela aberta. O máximo isolado foi de 10,5 ms, em uma thread separada da do jogo; a causa não foi investigada.

## Pendente: físico

Para cada controle: direções, analógicos, todos os botões, combinações, pausar, confirmar, voltar, remapear, trocar durante a fase, vibração, desligar e religar, reabrir o jogo.
- [ ] Joy-Con encaixados
- [ ] Joy-Con esquerdo sozinho
- [ ] Joy-Con direito sozinho
- [ ] Par de Joy-Con
- [ ] Pro Controller, por Bluetooth e por cabo
- [ ] Soltar e encaixar os Joy-Con durante a fase
- [ ] Tela de configuração na dock

## Ícones do jogo conforme o controle (27/12/2026, versão `v/gfx`)

Controles **simulados** no console; os reais continuam pendentes.

| Tela | Situação | Resultado |
|---|---|---|
| Ajuda e Opções, Como Jogar | Pro Controller | "Voltar" com A, "Virar página" com o direcional |
| Controles | Pro Controller | Desenho do controle e textos com A, B, L e direcional |
| Controles | Passar para o Joy-Con esquerdo sem sair da tela | Desenho deitado com SL e SR, setas na posição em que o jogador as vê |
| Controles | Ligar o Joy-Con direito | Vira par e volta a mostrar A e B |
| Menu de controles, Configurações | Linhas novas de ícones e de aparência do toque | Nome e valor certos |

Não conferidos no Switch: Joy-Con direito sozinho, mapa de zonas, escolha de ato, textos traduzidos e ícones depois
de remapear um botão.
