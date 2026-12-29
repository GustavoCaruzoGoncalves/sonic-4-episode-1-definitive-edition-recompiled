# Controles por movimento

O Special Stage do jogo original pode ser jogado inclinando o SIXAXIS. A opção sempre esteve no menu do jogo, mas o
runtime entregava um sensor parado, e ela não tinha efeito. Agora os sensores do controle, do celular ou do console
chegam ao jogo, que faz o resto com o próprio código.

## Situação

| Plataforma | Fonte | Situação |
|---|---|---|
| Switch portátil | Joy-Con encaixados | **Testado na mão** no console em 2026-12-29: gira e pula certo, sensibilidade aprovada |
| Switch na TV ou na mesa | Par de Joy-Con, um só (deitado ou em pé), Pro Controller | Compila; eixos testados com um serviço simulado. **Falta testar no console** |
| Android | Sensores do aparelho (Android 10+) ou do controle (Android 12+), à escolha do jogador | Aparelho **testado na mão** (Moto G75) em 2026-12-29, sensibilidade aprovada. **Falta testar um controle com sensor** |
| Windows | DualShock 4, DualSense, Switch Pro e Joy-Con, USB ou Bluetooth | Jogo iniciado no Wine; adaptador testado com SDL simulada. **Falta testar com controle real** |
| Linux | Qualquer controle que a SDL 2 informe ter acelerômetro | Jogo real testado com um controle simulado. **Falta testar com controle real** |

Só os dois modos marcados foram testados com hardware. O mantenedor aceitou a entrada na 1.1.0 sem os outros testes.

## O que o original faz

- **Opção:** Help & Options > Settings > Special Stage controls: "Directional buttons" ou "Motion sensor". Fica em
  `0x3C5688`, bit `0x200`, e o jogo a grava no save de sistema (bit `0x400000`). Não criamos outra.
- **Leitura:** quatro palavras do pacote do controle, 20 a 23: X, Y, Z e G. Em repouso: 512, 399, 512, 512; 113 unidades por g.
- **Inclinar para os lados** gira o labirinto, no Special Stage.
- **Um puxão vertical** acima de cerca de 1,4 g pula, com 30 passos de espera. Nesse modo, o Cross não pula.
- **O carrinho** de Lost Labyrinth 2 também lê a inclinação.
- O giroscópio (G) é entregue ao jogo, que não o usa nessas mecânicas.

**Diferença proposital:** no original, o carrinho lê a inclinação mesmo com a opção nos botões. Aqui, opção desligada
significa que nenhum sensor influencia o jogo, em nenhuma fase.

## Como funciona

```
Switch   nx_motion.c         ┐
Android  MotionSensors.java  │ motion_publish()   motion.c   motion_packet()   cellPad.c
Windows  windows_pads.c      ├──────────────────► (comum) ──────────────────► palavras 20 a 23 ► jogo
Linux    motion_pads.h (SDL) ┘ motion_source()
```

- `runtime/common/motion/motion.{h,c}`: formato único da amostra, conversão, filtros e estados. Não conhece plataforma nem jogo.
- `runtime/common/motion/motion_pads.h`: lê a opção do jogo, entrega as palavras e pede o aviso. Incluído pelos três `cellPad.c`.
- Cada adaptador só lê o hardware e publica. Com a opção desligada, os sensores ficam desligados.

### Estados

| Estado | Significado |
|---|---|
| Desligado | A opção do jogo está nos botões |
| Procurando | Ligada; o adaptador ainda não respondeu |
| Indisponível | Ligada; nada aqui tem sensor. O jogo recebe um controle em repouso |
| Esperando | Há sensor, mas ele não entrega dados |
| Funcionando | Amostras chegando |

Dois segundos após ligar a opção (ou perder o sensor) sem nada disponível, aparece um cartão na tela, uma vez, no idioma
do jogador. A opção continua salva.

### Eixos

Referência comum, vista por quem segura o controle: **+X direita, +Y para fora da face, +Z em direção ao jogador**.
Aceleração em g (parado e deitado: 0, +1, 0); giro em graus por segundo.

| Fonte | Conversão |
|---|---|
| SDL (Windows, Linux) | Já é a referência; m/s² e rad/s convertidos |
| Controle no Android | A mesma da SDL |
| Aparelho Android | `motion_from_screen()`, conforme a rotação da tela |
| Switch | acel. `(-x, -z, y)`, giro `(x, z, -y)`, voltas/s. Joy-Con deitado: mais 90° para o lado do trilho |
| Jogo | `512 - 113·a` em cada eixo; `G = 512 - yaw·123/90`; limites 0 a 1023 |

### Filtros e calibração

Não há suavização na inclinação lateral, para não criar atraso. Existe apenas:

- transição de 250 ms a partir do repouso quando um sensor começa;
- retorno ao repouso após 500 ms sem amostras;
- recusa de NaN, infinito e amostra toda zerada; limite de ±8 g;
- para aparelhos segurados em qualquer ângulo (celular, Joy-Con, portátil), a posição da gravidade entre Y e Z é tomada
  como "plana", com filtro de 500 ms. A inclinação lateral não é alterada.

No celular e no Switch portátil, a inclinação lateral conta 1,4 vez: a velocidade máxima vem com 46°, e não com os 90° do
original. A tela está junto com o controle, e inclinar tanto atrapalha ver o jogo. Pedido depois do teste na mão. Controles
soltos seguem o original, e o puxão do pulo não muda.

Não há tela de calibração. O acelerômetro tem a gravidade como referência e não acumula erro.

## Por plataforma

**Switch.** `nx_motion.c` usa o controle ativo, nunca o modo de tela. No par, lê a metade direita; se ela sumir, a esquerda.
Troca de controle, botão HOME e falha do serviço são tratados. Um sensor que não abre é tentado de novo a cada 3 s.

**Android.** Os sensores rodam em uma thread própria, a 200 Hz, e param em segundo plano. Em *Controles* no launcher e nas
opções dentro do jogo, o jogador escolhe **Controle** (padrão) ou **Este aparelho**; o outro serve se o escolhido não tiver
sensor. O Android só dá acesso aos sensores de controles a partir do 12 (API 31). Sem giroscópio, funciona do mesmo jeito.

**Windows.** O XInput não informa sensores. `windows_pads.c` lê os controles que os têm com uma SDL 2 estática, em uma thread
própria, nas portas 4 a 6. Isso também faz esses controles funcionarem no jogo sem outro programa. O XInput continua igual, e a SDL
não abre os controles dele. Sem `SONIC4_SDL2_SOURCE`, o CMake avisa e gera um jogo sem movimento; os scripts exigem a SDL.

**Linux.** Usa a SDL já existente e o controle que está sendo usado.

**DualSense e DualShock 4 por Bluetooth** só enviam sensores no "relatório completo". Ele é pedido quando a opção é ligada. No Windows,
isso pode deixar o controle irreconhecível para programas antigos (DirectInput) até ser reconectado.

## Limitações

- **Steam Input** apresenta um controle virtual sem sensores. Para usar movimento, desative-o para o jogo. A Steam não é necessária.
- **DS4Windows e similares** sem ocultar o controle original: ele aparece duas vezes, com e sem sensor, e o jogo usa o último acionado.
- Só o controle em uso conta. Um DualSense sobre a mesa não serve a quem joga com outro controle.
- Teclado, mouse, toque e controles comuns nunca simulam movimento.
- No Windows, três controles com sensor ao mesmo tempo, no máximo.

## Testes

Feitos em 2026-12-29:

| Teste | O que cobre |
|---|---|
| `runtime/common/motion/tests/test_motion.c` (`ctest -R motion`) | Indisponível, zeros, extremos, inválidos, desconexão, opção, transição, eixos, rotação; também com ASan, UBSan e TSan |
| `runtime/common/motion/tests/test_windows_pads.c` (Wine) | Portas, botões, vibração, sensores só do controle em uso, reconexão |
| `runtime/switch/controls/tests/run.sh` | Sete modos de segurar com a mesma inclinação, metade ausente, HOME, falha do serviço |
| `runtime/common/controls/test_pad_packets.c` | Palavras no pacote do Android, repouso imediato ao desligar, aviso único |
| Jogo real no Linux, controle simulado | Menu original, opção salva após reiniciar, rotação, puxão, espera do pulo, Cross, opção desligada, reconexão |
| Carrinho, código acionado por alteração de memória | A inclinação dá o mesmo movimento do direcional. A fase não foi jogada |
| Jogo real no Windows (Wine) | Inicia, carrega o save com a opção ligada e mostra o aviso |
| Save com a opção ligada na 1.0.0 (Linux) | Abre normalmente |

Custo medido no PC: 17 a 29 ns por amostra publicada e cerca de 2 ns por leitura do jogo, sem alocação.

Pendentes, todos com hardware:

- [x] Switch portátil e Moto G75, na mão, com a sensibilidade original.
- [x] Os mesmos dois, com a sensibilidade nova.
- [ ] Switch: par, cada Joy-Con sozinho (deitado e em pé), Pro, troca durante a fase, TV e mesa. Confirmar que o
      sistema não gira os eixos do Joy-Con deitado: isso foi suposto.
- [ ] Android: aparelho sem giroscópio, as duas orientações, segundo plano; controle com sensor e troca da fonte.
- [ ] Windows e Linux: DualShock 4, DualSense e Switch Pro, por USB e Bluetooth; Steam Input ligado e desligado.
- [ ] Percurso completo do carrinho em Lost Labyrinth 2, e um Special Stage do início ao fim.
- [ ] Efeito da opção nos Leaderboards.

## Versão

**1.1.0**, decidida em 2026-12-29 pela sessão de consolidação das versões, a quem o mantenedor delegou a escolha.

- É um recurso novo que recupera uma opção original, desligada por padrão. Os outros recursos previstos para a mesma versão
  também são novos, e a quantidade de recursos não muda o número.
- Saves e configurações da 1.x continuam compatíveis; um save com a opção ligada abre na 1.0.0.
- A 2.0.0 fica reservada para quando um save, uma configuração ou uma instalação da 1.x deixar de funcionar.
- Não entra na 1.0.1. A branch é rebaseada depois da tag `v1.0.1`; merge e push dependem do mantenedor.
