# Conexão e desconexão durante o jogo

A cada leitura, o estado de cada controle é pedido de novo ao console. Não há referência guardada a um controle que saiu; os botões dele deixam de valer na mesma leitura.

| Situação | O que acontece |
|---|---|
| Joy-Con sozinho, depois o segundo | Viram um par no mesmo jogador, com a configuração do par |
| Dois Joy-Con como jogadores separados | São unidos (`hidMergeSingleJoyAsDualJoy`), se "Juntar Joy-Con separados" estiver ligado |
| Metade do par cai | O que sobrou assume com a própria configuração; a fase pausa |
| O controle cai | Outro que for usado ou conectado em até 0,7 s assume sem pausa. Senão, a fase pausa e aparece um aviso |
| Dois controles conectados | Joga o último usado. O atual não é trocado enquanto algo nele estiver apertado |
| Troca com a tela aberta | A tela passa para o controle novo; uma captura pela metade é cancelada |

O toque reaparece como antes quando não há controle em uso.
