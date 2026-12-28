# Resultados dos testes

27/12/2026. "Aplicada" significa que o renderizador confirmou o valor no log durante uma partida, não só que o menu salvou.

## Ambientes

| Plataforma | Onde | Observação |
|---|---|---|
| Linux | RTX 5060 | runtime real, jogando a fase 1 |
| Windows | mesmo PC, Wine 9.0 | **não é Windows nativo**: não havia máquina disponível |
| Android | Moto G52 (aparelho pedido) e Moto G9 Play | ambos Adreno 610 |
| Switch | console físico | fase 1, entrada gravada |

## FPS por opção

Fase 1, limite de 60. Android: média dos últimos 15 s, que incluem o começo da fase; compare só com a linha "Padrão" da mesma coluna.

| Opções | Moto G52 | Switch |
|---|---|---|
| Padrão | 58,9 | 59,9 |
| MSAA 2× | 46,0 (com aniso 16×) | 59,9 |
| MSAA 4× | 41,9 (com Alta) | 40,7 |
| MSAA 8× | recusado, usa 4× (G9) | 16,0 |
| Anisotropia 16× + Alta | medida junto com MSAA | 59,9 |
| WCB | medido junto com WDB e RDB | 59,9 |
| WDB + RDB | 39,8 (com WCB) | 17,0 |
| RCB | 14,3 | 11,7 |
| Strict Rendering | 35,3 | 53,9 |
| Multithreaded RSX | 36,5 | 59,9 |
| Async, 3 threads (Switch: 2) | 58,1 | 59,9 |
| Strict GPU Sync + Full Barrier | mudança ao vivo confirmada | 59,9 |
| 540 linhas, filtro nearest | 59,3 (com Baixa) | 59,9 |
| Sem Draw Batching e sem Direct Present | 14,2 | 28,1 |
| Immediate, sem limite | recusado pela tela | 115 |
| Limite de 30 | 30,0 (G9) | 30,0 |
| Frame Wait 30 ms | 21,4 (G9) | 21,4 |

No PC as mesmas opções ficam em 60 fps. Sem limite: 277 no Linux e 226 no Wine.

## Por opção

| Etapa | Como foi provada |
|---|---|
| Aparece | telas nas quatro plataformas (`screenshots/`) |
| Editável | clique no PC, toque no Android, controle no Switch; as 32 linhas usam os mesmos poucos controles, e nem todas foram clicadas uma a uma |
| Salva e sobrevive ao reinício | teste automático: cada uma das 28 opções com variável própria é mudada, salva, relida e conferida na saída. Na tela: Strict GPU Sync no PC; Strict no Android; anisotropia, Strict GPU Sync, MSAA e MT no Switch |
| Chega ao runtime | PC: uma partida aberta pelo launcher com 25 valores trocados de uma vez, lidos no ambiente do processo e confirmados pelo renderizador. Android e Switch: partidas com o arquivo de opções, também confirmadas |
| Muda o comportamento | tabela abaixo |
| Ao vivo | nove opções, no PC e nos dois Motorolas |

| Opção | O que se observou |
|---|---|
| Resolução | 540 linhas e 1600 × 900 aplicadas |
| PS3 Resolution | o jogo recebe 720 ou 1080; a imagem não muda, porque ele sempre desenha em 1080 |
| Filtro, anisotropia | pixels diferentes no PC (anisotropia: 0,7 a 2,2 % da imagem); aplicadas ao vivo em PC e Android |
| Present Mode | immediate passa de 60 fps no PC e no Switch; recusado com motivo onde a tela não oferece |
| Limite de FPS, Frame Wait | 30 fps e 21,4 fps, como calculado |
| Strict GPU Sync, Full Barrier | confirmadas no log; FPS igual no Switch |
| Draw Batching, Direct Present | desligados juntos: 28 fps no Switch, 14 no G52 |
| Telemetria | as linhas `[RSX FPS]` somem e voltam |
| Cache em disco | desligado, o arquivo não é lido nem gravado (PC). "Limpar Cache" apaga (PC) |
| MSAA | cerca de 1 % dos pixels muda, nas bordas; custo medido em cada nível |
| Shader Mode, threads | número de threads criadas igual ao pedido |
| Shader Quality | Baixa e Alta mudam a nitidez das texturas; Ultra com MSAA muda 67 % dos pixels, quase todos por pouco |
| WCB, WDB, RCB, RDB, Strict | imagem igual neste jogo, que não depende deles; o custo prova que rodam |
| Multithreaded RSX | a apresentação passa para outra thread |
| Renderer | Vulkan e OpenGL abrem e jogam a 60 fps no PC |
| GPU | só há uma GPU no PC de teste: o nome chega, a troca **não foi testada** |
| Proporção, Ultrawide, Guest SPIR-V | já existiam; conferi só a entrega ao jogo |

## Do botão "Jogar" até o renderizador

- **PC:** opções escolhidas no launcher, jogo aberto por ele, três mudanças com o jogo rodando. As três apareceram no log e o jogo seguiu a 59,94 fps.
- **Switch:** só com o controle, anisotropia 16×, Strict GPU Sync, MSAA automático e MT. O jogo confirmou os quatro; ao reabrir, os valores estavam salvos.
- **Android:** a chave Strict foi tocada na tela e salva. As opções em jogo foram dadas pelo mesmo arquivo que o launcher escreve. **Falta** uma partida iniciada pelo botão do launcher.

## Testes automáticos

- Renderizadores: 16 conjuntos de opções com validação do Vulkan. Android e Linux: 0 falhas e 0 mensagens. Windows: 14 limpos; os 2 de Async só falham em "tantas threads quanto pedido", porque esse teste roda no Linux e o Async do Windows usa threads do Windows. No executável real, em Wine, as 4 threads pedidas foram criadas.
- Launcher: 108 passam, 0 falham, 1 ignorado.
- `scripts/check_i18n.py` falha, e já falhava igual antes deste trabalho.

## Defeitos achados pelos testes e corrigidos

1. Com Multithreaded RSX ligado, a telemetria de FPS não era escrita (Windows, Linux e Android).
2. No Android, rolar a página com o dedo sobre um controle deslizante mudava o valor.
3. No Switch, MT e threads de shader estavam bloqueados "por falta de núcleos". Medidos, não perdem desempenho; foram liberados.
4. No Switch, o menu dizia que só havia MSAA 1× e citava o Android.
5. Os motivos do renderizador apareciam sempre em inglês; agora seguem os 16 idiomas.
6. No PC, desligar o cache de pipeline em disco não desligava nada: o jogo gravava em outra pasta.
7. Ultra sem Anti-Aliasing era dado como completo; agora o jogo diz que só as texturas ficam mais nítidas.

## Medições posteriores no Switch

| Configuração | FPS | Observação |
|---|---|---|
| Padrão | 59,92 | quadro mais longo de 23,6 a 24,7 ms |
| MSAA 2× + anisotropia 16× (3 rodadas) | 59,91 a 59,92 | quadro mais longo de 45 a 46,6 ms; CPU de 28,8 a 30,1 ms contra 26,2 a 27,1 ms; 1,5 a 2 °C mais quente |
| Ultra + MSAA 2× (1 rodada) | 58,1 | 11 s abaixo de 55 FPS |
| Multithreaded RSX + shader assíncrono | 59,88 | 16 a 19 quadros acima de 20 ms no trecho da parede, contra 2 ou 3 no padrão |

Por causa da última linha, Multithreaded RSX e o modo assíncrono voltaram a ficar bloqueados no Switch, com o motivo escrito no menu. Isto substitui o item 3 acima: a média não mostrava os atrasos.
