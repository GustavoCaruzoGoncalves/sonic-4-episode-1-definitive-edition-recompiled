# Velocidade do jogo e FPS

Como o Sonic 4 Episode I Recompiled mantém a velocidade original com qualquer
taxa de quadros. Código: `runtime/common/frame_timing/`, compartilhado por Linux,
Android e Windows.

## Como o jogo original funciona

O jogo já separa simulação e desenho em duas threads:

| Thread | Função | O que faz |
|---|---|---|
| Principal | `00145758` | Espera o próximo passo (`00149468`), publica a lista de desenho anterior (`00132BB4`), lê o controle e roda um passo fixo de 1/60 s |
| Desenho | `000E9D70` | Pega a lista mais nova (`00132990`), reproduz os comandos e faz o swap (`0013366C`) |

As listas ficam em um anel de quatro posições. Se não houver lista nova, a thread
de desenho repete a última; se houver mais de uma, usa a mais nova.

O ponto que ligava velocidade a FPS é a espera em `00149468`. Ela acorda com o
**fim de um swap ou com um timer de 16,67 ms**, o que vier primeiro, e descarta
os avisos que chegaram durante o passo. No console, o swap sempre termina a cada
vblank e reinicia o timer antes de ele disparar. No runtime, o swap atrasa às
vezes, os dois avisos disparam e a simulação ganha um passo.

O jogo não usa handler nem contador de vblank, e os passos não medem tempo: cada
um avança sempre 1/60 s.

## O que mudou

1. **Relógio da simulação** (`frame_clock.c`, hook em `00149468`): passo fixo de
   1001/60000 s (59,94 Hz), medido no relógio monotônico do sistema.
   - Atrasos são recuperados com passos normais em sequência, até 5 além do atual.
   - O atraso acima disso é descartado e sempre registrado no log
     (`[frame-timing] too slow to catch up`). Assim não há espiral de recuperação.
   - Um intervalo de mais de 30 passos é carregamento ou aplicativo suspenso: o
     relógio recomeça, sem rajada.
   - A fase acompanha o fim do swap, com correção de no máximo 0,1 ms por passo.
2. **Limite de apresentação**: `PS3RECOMP_FPS_LIMIT` diferente de 60 usa um
   segundo relógio só para concluir os flips. Em `0` (ilimitado), cada flip
   conclui assim que o quadro fica pronto. O vblank continua em 59,94 Hz. Com 60,
   o caminho é o de antes.
3. **Limite que o aparelho não alcança** (desde a 1.0.1, `frame_governor_swap`): acima de 60, a thread de
   desenho só repete a mesma imagem. Se o limite não é mantido por 2 s (menos de 90% dele e menos de 110
   quadros/s), a apresentação passa a 60 por 15 s e tenta de novo; cada nova falha dobra a espera, até 240 s.
   No Moto G75 em 1080p com limite 120, antes disso, o chefe final alternava quadros de cerca de 8 e 24 ms:
   o contador mostrava 60 e o jogo parecia travar. O registro mostra `[frame-timing] 120 fps cannot be kept`.
4. **Linux**: ao perder uma borda de vídeo, o relógio pula períodos inteiros em
   vez de deslocar a fase.

O código da lógica, da física, das animações e do áudio não foi alterado.

## Configuração

No launcher, em Gráficos, **Limite de FPS** (PC e Android):

| Opção | Valor enviado em `PS3RECOMP_FPS_LIMIT` |
|---|---|
| 60 (padrão), 90, 120, 144, 165, 240 | O próprio número |
| Personalizado | De 30 a 1000; fora disso, o valor vai para o extremo mais próximo. No Android, o controle vai até 240 |
| Ilimitado | `0` |

A escolha fica em `launcher_config.toml` (`fps_limit` e `fps_custom`) e vale a
partir da próxima abertura do jogo. Arquivos antigos, sem esses campos, usam 60.
No PC o launcher passa o valor pelo ambiente; no Android, por `files/bench.env`.

**Android:** antes, `Sonic4Activity` forçava a tela em 60 Hz. Agora ela escolhe o
modo mais lento que cobre o limite, ou o mais rápido disponível, e informa a taxa
em `PS3RECOMP_DISPLAY_HZ`. O runtime nunca apresenta acima dela, nem em Ilimitado.

Variáveis de diagnóstico, que o launcher não define:

| Variável | Efeito |
|---|---|
| `PS3RECOMP_SIM_CLOCK=original` | Volta à espera original do jogo, só para comparação |
| `PS3RECOMP_FRAME_TIMING=1` | Registra passos/s e swaps/s a cada 5 s |

## Integração no build

Não há passo manual. `runtime/common/ultrawide/Ultrawide.cmake`, incluído pelos
três `CMakeLists.txt`, acrescenta `frame_clock.c` e `frame_timing/guest_hooks.cpp`
ao runtime e aplica os hooks em cópias do código recompilado. Se um hook não puder
ser aplicado, a configuração do CMake para com erro. `scripts/build-linux.sh`,
`scripts/build-android.sh` e `runtime/windows/build_runtime.ps1` usam esse caminho.

`scripts/package-linux.sh` e `scripts/package-windows.sh` recusam um runtime antigo, sem
esse suporte, em vez de empacotá-lo.

`runtime/common/` ainda não está no Git: sem ela, um clone novo não compila.

## Medições

Passos/s é a velocidade da simulação; o correto é 59,94. "Distância" é o quanto a
câmera andou com o direcional à direita por 90 passos, no início do Splash Hill 1.

| Plataforma | Situação | Quadros/s | Passos/s | Distância |
|---|---|---|---|---|
| Linux, relógio original | sem limite artificial | 58 | **69 a 70** | 173,6 |
| Linux, relógio original | `PS3_FRAME_WAIT=10` | 37 | **75** | não medida |
| Linux, relógio original | `PS3_FRAME_WAIT=33` | 23 | **65 a 67** | não medida |
| Linux, relógio novo | `PS3_FRAME_WAIT=33` | 24 | 59,95 | 146,5 |
| Linux, relógio novo | limite 60 | 56 | 59,94 | 146,5 |
| Linux, relógio novo | limite 90 | 78 | 59,94 | 146,5 |
| Linux, relógio novo | limite 120 | 96 | 59,94 | 146,5 |
| Linux, relógio novo | limite 144 | 142 | 59,94 | 146,5 |
| Linux, relógio novo | engasgos de 60 ms a cada 0,5 s | 52 a 57 | 59,94, nada descartado | não medida |
| Linux, relógio novo | engasgos de 200 ms a cada 0,5 s | 42 | 53,94, descartes no log | não medida |
| Windows (Wine), relógio novo | limite 60, telas iniciais | 60 | 59,94 | não medida |
| Windows (Wine), relógio novo | limite 120, telas iniciais | 114 | 59,94 | não medida |
| Moto G42, relógio original | fase | 45 a 52 | **57 a 63** | não medida |
| Moto G42, relógio novo | menus | 47 a 60 | 59,8 a 60,0 | não medida |
| Moto G42, relógio novo | fase | 38 a 47 | 59,2 a 59,95 | não medida |
| Moto G42, relógio novo | limite 120, tela de título | 56 a 60 (tela de 60 Hz) | 59,8 a 60,0 | não medida |

A distância foi lida 2,6 s reais depois do comando. No relógio original o jogo
acelerado já tinha andado mais nesse intervalo; a causa exata da diferença não foi
isolada. As medidas do Linux a 60, 90 e 120 foram feitas com
quatro ou cinco cópias do jogo abertas, por isso o FPS ficou abaixo do limite.
O relógio do HUD confirma: no original, 14,15 s de jogo em 12 s reais; no novo,
6,2 s em 6,2 s.

Limites novos, com o valor escolhido no launcher ou pelo ambiente:

| Plataforma | Limite | Quadros/s | Passos/s |
|---|---|---|---|
| Linux, fase | 45 | 45 | 59,94 |
| Linux, fase | 75 | 65 a 66 (três cópias abertas) | 59,94 |
| Linux, fase | Ilimitado | 325 a 329 | 59,94 |
| Windows (Wine), telas iniciais | Ilimitado | 180 | 59,94 |
| Moto G42, título | 45, pelo launcher | 43 a 45 | 59,94 |
| Moto G42, título | Ilimitado, pelo launcher | 57 a 59 (tela de 60 Hz) | 59,9 |

## Limitações

- **Acima de 60 FPS o movimento não fica mais fluido.** A lógica produz 60
  estados por segundo; os quadros extras repetem o último. O ganho é de latência,
  ao custo de mais uso de GPU.
- **Não há interpolação.** A lista de desenho contém comandos já prontos, com
  matrizes finais e vértices calculados pela CPU, sem identificar o objeto a que
  pertencem. Interpolar exigiria: identificar cada objeto nas funções que gravam
  a lista `0x3C6730`; parear os comandos de duas listas seguidas; interpolar
  câmera, matrizes e ossos; tratar teleportes, cortes de câmera, partículas e HUD;
  e atrasar a imagem em um passo. Um pareamento errado produz movimento falso ou
  corrupção visual.
- **Se um passo da lógica demorar mais de 16,68 ms continuamente**, o jogo ainda
  desacelera. Só um processador mais rápido, ou uma lógica mais barata, resolve.
- **VSync**: em uma tela de 60 Hz com VSync, a apresentação fica limitada a 60. A
  velocidade do jogo não muda.
- `PS3_FRAME_WAIT` maior que 0 (só no Linux) reduz o FPS e faz o limite ser ignorado.
- Telas Android acima de 60 Hz não foram testadas: o Moto G42 é de 60 Hz.

## Testes

`frame_clock` e `ultrawide_guest_hooks` no CTest do runtime Linux. O primeiro
simula swaps de 20 a 240 FPS, engasgos de 50 e 200 ms, carregamento e sobrecarga
contínua. Os testes do launcher cobrem a gravação e o envio do limite.
