# Configuração dos controles

## Abrir a tela

- Par, portátil ou Pro: segure **+ e −** por 0,6 s. Um Joy-Con sozinho: segure **SL e SR**.
- Toque: botão HUD, depois "Controles físicos".

Se uma fase está em andamento, ela é pausada. Ao fechar, o jogo continua na própria tela de pausa.

A tela mostra sempre o controle em uso. Os botões que a comandam são fixos, então nenhum mapeamento prende o jogador; o atalho para abri-la não pode ser apagado.

- **Botões:** duas opções por ação, até três botões juntos. Avisa sobre botão repetido, ação importante sem botão, direções opostas, mais de três botões e botão que o controle não tem.
- **Ajustes:** modelo de botões, deitado ou em pé, analógico que move, sensibilidade (50 a 200%), zona morta (0 a 60%), inverter eixos, vibração, juntar Joy-Con separados, pausar se o controle cair, testar os botões, restaurar o padrão.
- **Conectados:** todos os controles, a conexão e qual está em uso.

As mudanças valem na hora.

## Arquivo

`switch/sonic4-probe/game/controls.conf`, ao lado do `touch.conf`. Não tem relação com os saves de progresso. É gravado 0,7 s depois da última mudança ou ao fechar a tela, primeiro em um arquivo temporário. O jogo o relê em cerca de 1 s se outro programa o alterar.

```
version=1
pair=1
pause_on_loss=1

[pro]                       # handheld, pair, left, right, pro, other
hold=horizontal             # horizontal, vertical (só Joy-Con sozinho)
preset=custom               # position, letters, custom
stick=left                  # left, right, both
sensitivity=100 100         # esquerdo, direito; 50 a 200
dead_zone=12 12             # 0 a 60
invert_x=0
invert_y=0
vibration=100               # 0 a 100
jump=B,L+A                  # principal,alternativa; só com preset=custom
```

Ações: `jump action back super pause select up down left right l1 r1 l2 r2 l3 r3 menu`.

Botões: `A B X Y L3 R3 L R ZL ZR PLUS MINUS LEFT UP RIGHT DOWN SL SR LS_LEFT LS_UP LS_RIGHT LS_DOWN RS_LEFT RS_UP RS_RIGHT RS_DOWN`.

O que falta ou é inválido fica no padrão. `preset` deve vir antes das ações. Chaves desconhecidas não são preservadas ao gravar. O jogo grava o arquivo inteiro: se dois programas gravarem quase ao mesmo tempo, vale o último.

## Botão de confirmar do launcher

`PS3_ENTER_BUTTON` é aplicado pelo jogo depois deste mapeamento. Com "Pela letra", as duas trocas podem se anular nos menus. É uma hipótese; não foi testada.
